# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
Merge the documents of several transport_viz agents into one (#556).

Pure functions on already parsed JSON: no I/O, no clock, standard library only. The fetching
and the clock samples belong to ``transport_viz_hosts``; this module gets them as arguments.

Ownership is decided per participant (GUID prefix). A document claims a participant when the
participant's ``host_id`` equals the document's ``local_host_id``. The ``writer_host`` and
``reader_host`` of a pair are relative to one document and are never used. Addresses are not
used either: two agents on one host have the same addresses, and bridge addresses repeat
across hosts.

* one claimant: ``assigned``, the owner is that agent
* several claimants: ``ambiguous``, no owner, and a ``host-id-collision`` warning
* no claimant: ``unclaimed``, no owner. This does not mean "another host".

Pairs are keyed by (domain, writer, reader). The flags are ``ambiguous`` (an end is
ambiguous), ``views-disagree`` (the compared views name different transports) and
``one-sided`` (a single agent saw the pair although it is not the owner of both ends, and at
least two agents have a document of the domain).
"""
import collections
import hashlib
import statistics

MERGED_SCHEMA_VERSION = 1
SUPPORTED_SCHEMA_VERSION = 1
CLOCK_WINDOW = 16
INTERVAL_WINDOW = 8
STALE_FACTOR = 3

USABLE_STATES = ('connected', 'stale')


def agent_ids(keys, names):
    """
    Return one id per agent: its name, or the name and a hash of the key when names repeat.

    The suffix is the first 6 hex digits of the SHA-256 of the key (the URL), so the id of an
    agent does not depend on the order of ``--agent``. Every agent of a repeated name gets it.
    """
    counts = collections.Counter(names)
    ids = []
    for key, name in zip(keys, names):
        if counts[name] > 1:
            ids.append('%s-%s' % (name, hashlib.sha256(key.encode('utf-8')).hexdigest()[:6]))
        else:
            ids.append(name)
    return ids


class ClockEstimator:
    """
    Estimate the clock offset of one agent from the sample with the smallest round trip.

    ``add`` takes ``t_ns`` (the agent's ``X-Transport-Viz-Time-Ns``), ``w0`` and ``w1`` (the
    wall clock of this host at send and when the headers arrive) and ``m0`` and ``m1`` (the
    monotonic clock at the same moments). The round trip is ``m1 - m0``, so a step of the
    wall clock does not change it. Only the last ``window`` samples are kept.
    """

    def __init__(self, window=CLOCK_WINDOW):
        """Keep at most ``window`` samples."""
        self.window = window
        self._samples = []

    def add(self, t_ns, w0, w1, m0, m1):
        """Add one sample."""
        rtt = max(0, m1 - m0)
        offset = t_ns - (w0 + w1) // 2
        self._samples.append((rtt, offset))
        del self._samples[:-self.window]

    def best(self):
        """Return the estimate of the lowest-RTT sample, or None without samples."""
        if not self._samples:
            return None
        rtt, offset = min(self._samples, key=lambda s: s[0])
        return {'offset_ns': offset, 'error_ns': rtt // 2, 'rtt_ns': rtt,
                'samples': len(self._samples)}


class HostTracker:
    """
    Decide the state of one agent that is polled repeatedly; the clock comes as arguments.

    ``success`` and ``failure`` take ``now_ns`` (a monotonic time). The interval is the median
    of the last ``INTERVAL_WINDOW`` gaps of ``observed_at_ns``. When more than
    ``STALE_FACTOR`` intervals of monotonic time passed since the last new document, the host
    is ``stale`` if the last GET succeeded (the document is kept) and ``unreachable`` if it
    failed (the document is dropped, ``error`` is set). Failures within that time change
    nothing. With fewer than two documents there is no interval, so no ``stale``, and a failure
    is ``unreachable`` at once. A new ``boot_id`` drops only the interval history.
    """

    def __init__(self, key, name):
        """Track the agent of ``key`` (its URL) called ``name``."""
        self.key = key
        self.name = name
        self.document = None
        self.clock = None
        self.error = None
        self._observed = []
        self._boot_id = None
        self._last_new = None
        self._last_ok = False

    def success(self, document, clock, now_ns):
        """Record a GET that returned ``document``; return True if it is a new document."""
        agent = document.get('agent') if isinstance(document, dict) else None
        boot_id = agent.get('boot_id') if isinstance(agent, dict) else None
        observed = document.get('observed_at_ns') if isinstance(document, dict) else None
        self._last_ok = True
        self.error = None
        self.clock = clock
        if self.document is not None and boot_id != self._boot_id:
            self._observed = []
        self._boot_id = boot_id
        is_new = (self.document is None or observed is None
                  or not self._observed or observed != self._observed[-1])
        self.document = document
        if is_new:
            self._last_new = now_ns
            if isinstance(observed, int):
                self._observed.append(observed)
                del self._observed[:-(INTERVAL_WINDOW + 1)]
        return is_new

    def failure(self, error, now_ns):
        """Record a GET that failed with the text ``error``."""
        self._last_ok = False
        self.error = error
        if self._last_new is None:
            self._last_new = now_ns

    def interval_ns(self):
        """Return the median gap of ``observed_at_ns``, or None before two documents."""
        gaps = [b - a for a, b in zip(self._observed, self._observed[1:]) if b > a]
        return statistics.median(gaps) if gaps else None

    def host(self, now_ns):
        """Return the input of ``merge`` for this agent at the monotonic time ``now_ns``."""
        interval = self.interval_ns()
        state = 'connected'
        if self.document is None:
            state = 'unreachable'
        elif interval is None:
            if not self._last_ok:
                state = 'unreachable'
        elif now_ns - self._last_new > STALE_FACTOR * interval:
            state = 'stale' if self._last_ok else 'unreachable'
        entry = {'key': self.key, 'name': self.name, 'state': state}
        if state == 'unreachable':
            entry['error'] = self.error or 'no document yet'
        else:
            entry['document'] = self.document
            if self.clock is not None:
                entry['clock'] = self.clock
        return entry


def _prefix(guid):
    return guid.split('|', 1)[0]


def _participants_of(document):
    """Return {guid_prefix: host_id} of the participants a document lists."""
    found = {}
    for p in document.get('participants') or []:
        prefix = p.get('guid_prefix')
        if prefix:
            found.setdefault(prefix, p.get('host_id') or '')
    # Endpoints name their participant too; a pair never ends at an unlisted participant.
    for topic in document.get('topics') or []:
        for end in (topic.get('writers') or []) + (topic.get('readers') or []):
            prefix = end.get('participant_guid_prefix')
            if prefix:
                found.setdefault(prefix, end.get('host_id') or '')
    return found


def _host_entry(host, host_id, state, error):
    document = host.get('document')
    entry = {'key': host['key'], 'id': host_id, 'name': host['name'], 'state': state}
    if isinstance(document, dict):
        agent = document.get('agent')
        entry['boot_id'] = agent.get('boot_id') if isinstance(agent, dict) else None
        entry['local_host_id'] = document.get('local_host_id')
        entry['domain'] = document.get('domain')
    if host.get('clock') is not None:
        entry['clock'] = dict(host['clock'])
    if error:
        entry['error'] = error
    if 'document' in host:
        entry['document'] = document
    return entry


def _state_of(host):
    """Return (state, error): a document of another schema_version is incompatible."""
    state = host.get('state', 'connected')
    error = host.get('error')
    if state not in USABLE_STATES:
        return state, error
    document = host.get('document')
    version = document.get('schema_version') if isinstance(document, dict) else None
    if version != SUPPORTED_SCHEMA_VERSION:
        return 'incompatible', ('schema_version %r, only %d is understood'
                                % (version, SUPPORTED_SCHEMA_VERSION))
    return state, error


def merge(hosts, now_ns):
    """
    Merge the hosts into one document (merged_schema_version 1).

    ``hosts`` is a list of ``{key, name, state, document, clock, error}`` in the order of
    ``--agent``; ``clock`` and ``error`` are optional. Only ``connected`` and ``stale`` hosts
    with a supported ``schema_version`` take part; the others are listed with their state.
    ``hosts[]`` keep the given order, everything else is sorted by its key.
    """
    ids = agent_ids([h['key'] for h in hosts], [h['name'] for h in hosts])
    entries = []
    docs = []  # (agent id, document) of the hosts that take part
    for host, host_id in zip(hosts, ids):
        state, error = _state_of(host)
        entries.append(_host_entry(host, host_id, state, error))
        if state in USABLE_STATES:
            docs.append((host_id, host['document']))
    participants, warnings = _merge_participants(docs, ids)
    by_prefix = {p['guid_prefix']: p for p in participants}
    return {
        'merged_schema_version': MERGED_SCHEMA_VERSION,
        'observed_at_ns': now_ns,
        'hosts': entries,
        'participants': participants,
        'pairs': _merge_pairs(docs, by_prefix),
        'warnings': warnings,
    }


def _merge_participants(docs, ids):
    order = {host_id: i for i, host_id in enumerate(ids)}
    table = {}
    for host_id, document in docs:
        local = document.get('local_host_id')
        for prefix, participant_host_id in _participants_of(document).items():
            row = table.setdefault(prefix, {'host_id': participant_host_id,
                                            'claimed_by': [], 'seen_by': []})
            if not row['host_id']:
                row['host_id'] = participant_host_id
            row['seen_by'].append(host_id)
            if local and participant_host_id == local:
                if not row['claimed_by']:
                    # its own agent knows; with DDS Security the others may have guessed (#648)
                    row['host_id'] = participant_host_id
                row['claimed_by'].append(host_id)
    participants = []
    collisions = collections.defaultdict(list)
    for prefix in sorted(table):
        row = table[prefix]
        claimed = sorted(set(row['claimed_by']), key=order.get)
        if len(claimed) == 1:
            ownership, owner = 'assigned', claimed[0]
        elif claimed:
            ownership, owner = 'ambiguous', None
            collisions[tuple(claimed)].append(row['host_id'])
        else:
            ownership, owner = 'unclaimed', None
        participants.append({
            'guid_prefix': prefix, 'host_id': row['host_id'], 'owner': owner,
            'ownership': ownership, 'claimed_by': claimed,
            'seen_by': sorted(set(row['seen_by']), key=order.get)})
    warnings = []
    for claimants, host_ids in sorted(collisions.items()):
        detail = ('%d participant(s) with host_id %s are claimed by all of these agents; '
                  'their local_host_id is the same')
        warnings.append({
            'code': 'host-id-collision', 'hosts': list(claimants),
            'detail': detail % (len(host_ids), ', '.join(sorted(set(host_ids))))})
    return participants, warnings


def _merge_pairs(docs, by_prefix):
    domain_hosts = collections.Counter(d.get('domain') for _, d in docs)
    order = {host_id: i for i, (host_id, _) in enumerate(docs)}
    found = {}
    for host_id, document in docs:
        domain = document.get('domain')
        for topic in document.get('topics') or []:
            for pair in topic.get('pairs') or []:
                key = (domain, pair['writer_guid'], pair['reader_guid'])
                row = found.setdefault(key, {'topic': topic.get('topic', ''), 'views': {}})
                row['views'].setdefault(host_id, {
                    'host': host_id,
                    'transport': pair.get('transport', ''),
                    'confidence': pair.get('confidence', ''),
                    'problem_codes': list(pair.get('problem_codes') or [])})
    pairs = []
    for key in sorted(found, key=lambda k: (k[0] is None, k[0] or 0, k[1], k[2])):
        domain, writer, reader = key
        row = found[key]
        views = sorted(row['views'].values(), key=lambda v: order[v['host']])
        seen_by = [v['host'] for v in views]
        w = by_prefix.get(_prefix(writer))
        r = by_prefix.get(_prefix(reader))
        flags, authority = _judge(w, r, views, seen_by, domain_hosts[domain])
        pairs.append({
            'domain': domain, 'writer': writer, 'reader': reader, 'topic': row['topic'],
            'seen_by': seen_by, 'flags': flags,
            'writer_owner': w['owner'] if w else None,
            'reader_owner': r['owner'] if r else None,
            'authority': authority, 'views': views})
    return pairs


def _judge(w, r, views, seen_by, domain_host_count):
    """Return (flags, authority) of one pair."""
    w_owner = w['owner'] if w else None
    r_owner = r['owner'] if r else None
    authority = w_owner if w_owner is not None and w_owner == r_owner else None
    flags = []
    if any(e is not None and e['ownership'] == 'ambiguous' for e in (w, r)):
        flags.append('ambiguous')
    if len(seen_by) == 1 and authority != seen_by[0] and domain_host_count >= 2:
        flags.append('one-sided')
    if authority is not None:
        compared = []  # the owner's view is the answer; the others only guess at it
    elif w_owner is not None and r_owner is not None:
        compared = [v for v in views if v['host'] in (w_owner, r_owner)]
    else:
        compared = views
    if len({v['transport'] for v in compared}) > 1:
        flags.append('views-disagree')
    return sorted(flags), authority
