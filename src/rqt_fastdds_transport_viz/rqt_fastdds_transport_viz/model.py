# Copyright 2026 atinfinity
# SPDX-License-Identifier: Apache-2.0
"""
What the plugin shows of a ``transport_viz --json`` document (no Qt here).

The only file that reads the keys of a document, and of a ``doctor --json`` report. The binary
decides the transports, the severities and the problems; this copies them into rows. Nodes of
the observed system choose the names, so every string is cut and loses its control characters.
"""
import collections
import math
import re
import unicodedata

MAX_ROWS = 5000                 # rows of one frame, topics and pairs
MAX_NAME = 256                  # characters of a name of the observed system
MAX_CODE = 80                   # characters of a reason code or another short value
MAX_LONG = 1000                 # characters of a description or a remedy
MAX_CODES = 40                  # codes of one pair
MAX_TOPICS = 100                # topics named for one problem of a report
# control, format, surrogate and unassigned characters, and the separators
NOT_SHOWN = ('Cc', 'Cf', 'Cs', 'Cn', 'Zl', 'Zp', 'Zs')
HOLD = 3                        # frames a change stays marked, as in the CLI

ADDED, CHANGED, REMOVED = '+', '~', '-'

TopicRow = collections.namedtuple(
    'TopicRow', 'key name transports latency codes problem pairs')
PairRow = collections.namedtuple(
    'PairRow', 'key name transport confidence measured latency hz codes problem change')
Rows = collections.namedtuple('Rows', 'topics hidden filter_error summary')
ProblemRow = collections.namedtuple(
    'ProblemRow', 'severity code pairs topics problem detail')
Report = collections.namedtuple('Report', 'problems summary')


def text(value, limit=MAX_NAME):
    """Return ``value`` as one line of at most ``limit`` characters."""
    value = '' if value is None else str(value)[:limit + 1]
    # e.g. line feeds and bidirectional overrides; a text widget alters Cn and Zs
    value = ''.join(' ' if unicodedata.category(c) in NOT_SHOWN else c for c in value)
    return value if len(value) <= limit else value[:limit - 1] + '…'


def _list(value):
    return value if isinstance(value, list) else []


def _dict(value):
    return value if isinstance(value, dict) else {}


def _dicts(value):
    return [v for v in _list(value) if isinstance(v, dict)]


def _strings(value):
    return [v for v in _list(value) if isinstance(v, str)]


def _codes(value):
    return [text(c, MAX_CODE) for c in _strings(value)[:MAX_CODES]]


def _id(value):
    """Return a value of a key; a whole name, as two of them may differ behind the limit."""
    return value if isinstance(value, str) else ''


def pair_key(topic, pair):
    """Return what identifies a pair between two frames."""
    return (_id(topic), _id(pair.get('writer_guid')), _id(pair.get('reader_guid')))


def topic_key(topic):
    """Return what identifies a topic between two frames."""
    return (_id(topic.get('dds_topic')), _id(topic.get('type')))


def _endpoint(pair, side):
    """Return the node of a side or, where there is none, what the command line shows."""
    node = _id(pair.get(f'{side}_node'))
    if node:
        return text(node)
    # a removed pair has no host
    host = _id(pair.get(f'{side}_host'))
    guid = _id(pair.get(f'{side}_guid'))[:11]
    return text(f'guid:{guid}..' + (f'@{host}' if host else ''))


def _pair_name(pair):
    return f"{_endpoint(pair, 'writer')} -> {_endpoint(pair, 'reader')}"


def _topic_name(topic):
    name = text(topic.get('topic'))
    kind = topic.get('kind')
    if kind in ('service', 'action'):
        direction = {'to_server': ', to server', 'to_client': ', to client'}
        name += f" [{kind}{direction.get(topic.get('direction'), '')}]"
    return name


def _locator(locator):
    if not isinstance(locator, dict):
        return ''
    kind = text(locator.get('kind'), MAX_CODE)
    port = text(locator.get('port'), MAX_CODE)
    if kind == 'SHM':           # a /dev/shm port, not an address
        return f'SHM port {port}'
    group = ' (multicast)' if locator.get('multicast') is True else ''
    return f"{kind} {text(locator.get('address'), MAX_CODE)}:{port}{group}"


def _number(value, scale=1.0):
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return None
    try:
        return f'{float(value) * scale:.6g}'
    except OverflowError:
        return None


def _finite(value):
    """Return a number of a document as a float, or None."""
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return None
    try:
        value = float(value)
    except OverflowError:
        return None
    return value if math.isfinite(value) else None


def _count(value):
    """Return a counter as its digits, or ''."""
    value = _finite(value)
    return '' if value is None or value < 0 else f'{value:.0f}'


def _seconds(value):
    """Return a time as the LATENCY column of the command line has it: '127 µs'."""
    value = _finite(value)
    if value is None:
        return ''
    scaled, unit = abs(value) * 1e9, 0
    while scaled >= 1000 and unit < 3:
        scaled /= 1000
        unit += 1
    digits = 2 if scaled < 10 else 1 if scaled < 100 else 0
    return f"{'-' if value < 0 else ''}{scaled:.{digits}f} {('ns', 'µs', 'ms', 's')[unit]}"


def _rate(value, least):
    """Return a rate as the HZ column of the command line has it: '120', '9.9', '≥120'."""
    value = _finite(value)
    if value is None:
        return ''
    return ('≥' if least is True else '') + f'{value:.{0 if value >= 100 else 1}f}'


class Marks:
    """The changes of the last HOLD frames: what `holdChanges()` of web/model.js does."""

    def __init__(self):
        self._marks = {}        # pair key -> (mark, frames left)
        self._removed = {}      # pair key -> (name, frames left)

    def apply(self, changes):
        """Take the changes of a new frame."""
        self._marks = {k: (m, n - 1) for k, (m, n) in self._marks.items() if n > 1}
        self._removed = {k: (m, n - 1) for k, (m, n) in self._removed.items() if n > 1}
        changes = _dict(changes)
        for p in _dicts(changes.get('added_pairs')):
            self._set(p, ADDED)
        for p in _dicts(changes.get('changed_pairs')):
            before = text(_dict(p.get('from')).get('transport'), MAX_CODE)
            after = text(_dict(p.get('to')).get('transport'), MAX_CODE)
            self._set(p, CHANGED + (f' {before} -> {after}' if before != after else ''))
        for p in _dicts(changes.get('removed_pairs')):
            key = pair_key(p.get('topic'), p)
            self._marks.pop(key, None)
            self._removed[key] = (_pair_name(p), HOLD)

    def _set(self, pair, mark):
        key = pair_key(pair.get('topic'), pair)
        self._removed.pop(key, None)
        self._marks[key] = (mark, HOLD)

    def of(self, key):
        """Return the mark of a pair, or ''."""
        return self._marks.get(key, ('', 0))[0]

    def removed(self):
        """Return {key: name} of the pairs that are gone."""
        return {k: name for k, (name, _) in self._removed.items()}


class Model:
    """The latest document and the marks of the changes before it."""

    def __init__(self):
        self.document = None
        self.marks = Marks()

    def apply(self, document):
        """Take a new document; ValueError if it has no topics."""
        if not isinstance(document, dict) or not isinstance(document.get('topics'), list):
            raise ValueError('not a transport_viz document')
        self.marks.apply(document.get('changes'))
        self.document = document

    def _severity(self, code):
        severity = _dict(self.document.get('reason_code_severities')).get(code)
        return severity if severity in ('info', 'warning', 'error') else None

    def _split(self, pair):
        """Return (the codes `doctor` rates above info, the other codes) of a pair."""
        warnings = _strings(pair.get('warnings'))
        if isinstance(pair.get('problem_codes'), list):
            # an unknown severity is never dropped
            problems = [c for c in _strings(pair['problem_codes']) if self._severity(c) != 'info']
        else:                   # a document of an earlier version
            problems = warnings
        seen = set(problems)
        rest = dict.fromkeys(warnings + _strings(pair.get('reasons')))
        return problems, [c for c in rest if c not in seen]

    def _pair_row(self, topic, pair):
        key = pair_key(topic.get('topic'), pair)
        problems, rest = self._split(pair)
        shown = _codes(problems)
        more = len(problems) - len(shown) + len(rest)
        codes = ', '.join(shown + ([f'+{more}'] if more else []))
        measured = _dict(pair.get('measured'))
        ran = latency = hz = ''
        if self._stats():
            kinds = _list(measured.get('transports')) if measured.get('available') else []
            ran = '+'.join(_codes(kinds)) or '-'
            latency = _seconds(_dict(measured.get('latency_s')).get('mean')) or '-'
            hz = _rate(measured.get('delivered_per_s'),
                       measured.get('delivered_per_s_lower_bound')) or '-'
        return PairRow(
            key, _pair_name(pair), text(pair.get('transport'), MAX_CODE),
            text(pair.get('confidence'), MAX_CODE), ran, latency, hz, codes,
            bool(problems) or pair.get('transport') == 'NONE', self.marks.of(key))

    def _stats(self):
        return _dict(self.document.get('stats')).get('enabled') is True

    def rows(self, filter_text='', problems_only=False):
        """Return the Rows of the latest document."""
        expression, error = None, None
        if filter_text:
            try:
                expression = re.compile(filter_text)
            except (re.error, RecursionError, OverflowError) as e:
                error = text(f'invalid filter: {e}')
        removed = {}
        for key, name in self.marks.removed().items():
            removed.setdefault(key[0], []).append((key, name))
        topics, hidden, room = [], 0, MAX_ROWS
        counts = collections.Counter()
        all_topics = _dicts(self.document['topics'])
        for topic in all_topics:
            name = _id(topic.get('topic'))
            by_name = expression is None or expression.search(name)
            unmatched = _codes(topic.get('unmatched_reasons'))
            problem = any(
                self._severity(c) != 'info' for c in _strings(topic.get('unmatched_reasons')))
            pairs = []
            for pair in _dicts(topic.get('pairs')):
                row = self._pair_row(topic, pair)
                counts['pairs'] += 1
                counts['problems'] += row.problem
                if (by_name or self._matches(expression, pair)) and (
                        row.problem or not problems_only):
                    pairs.append(row)
            transports = collections.Counter(p.transport for p in pairs)
            # the ones that are gone, under the first topic of that name
            for key, gone in removed.pop(name, []):
                if not problems_only and (by_name or expression.search(gone)):
                    pairs.append(PairRow(key, gone, '', '', '', '', '', '', False, REMOVED))
            if not pairs and not (by_name and (problem or not problems_only)):
                continue
            row = TopicRow(
                topic_key(topic), _topic_name(topic),
                ', '.join(t + (f' x{n}' if n > 1 else '') for t, n in sorted(transports.items())),
                # of its slowest pair, as the command line
                (_seconds(topic.get('latency_s')) or '-') if self._stats() else '',
                ', '.join(unmatched), problem or any(p.problem for p in pairs),
                pairs[:max(room - 1, 0)])
            if room > 0:
                topics.append(row)
            hidden += len(pairs) - len(row.pairs) + (room <= 0)
            room -= 1 + len(row.pairs)
        # a topic that is gone with its last pair
        for name, gone in removed.items():
            kept = [PairRow(k, n, '', '', '', '', '', '', False, REMOVED) for k, n in gone
                    if expression is None or expression.search(name) or expression.search(n)]
            if kept and not problems_only:
                shown = kept[:max(room - 1, 0)]
                if room > 0:
                    topics.append(TopicRow((name, None), text(name), '', '', '', False, shown))
                hidden += len(kept) - len(shown) + (room <= 0)
                room -= 1 + len(shown)
        return Rows(topics, hidden, error, self._summary(len(all_topics), counts))

    @staticmethod
    def _matches(expression, pair):
        return any(
            expression.search(_id(pair.get(f'{side}_node')) or _endpoint(pair, side))
            for side in ('writer', 'reader'))

    def _summary(self, topics, counts):
        doc = self.document
        changes = _dict(doc.get('changes'))
        parts = [
            f"domain {text(doc.get('domain'), MAX_CODE)}",
            text(doc.get('observed_at'), MAX_CODE),
            f"{topics} topics, {counts['pairs']} pairs, {counts['problems']} with problems",
            ' '.join(f'{mark}{len(_list(changes.get(k)))}' for mark, k in (
                (ADDED, 'added_pairs'), (CHANGED, 'changed_pairs'), (REMOVED, 'removed_pairs'))),
        ]
        if _dict(doc.get('discovery')).get('complete') is False:
            parts.append('discovery incomplete')
        return ' | '.join(parts)

    def _code_lines(self, codes):
        descriptions = _dict(self.document.get('reason_code_descriptions'))
        remedies = _dict(self.document.get('reason_code_remedies'))
        lines = []
        for raw in codes[:MAX_CODES]:
            severity = self._severity(raw)
            lines.append(text(raw, MAX_CODE) + (f' [{severity}]' if severity else ''))
            if isinstance(descriptions.get(raw), str):
                lines.append('    ' + text(descriptions[raw], MAX_LONG))
            if isinstance(remedies.get(raw), str):
                lines.append('    fix: ' + text(remedies[raw], MAX_LONG))
        if len(codes) > MAX_CODES:
            lines.append(f'{len(codes) - MAX_CODES} more codes')
        return lines

    def detail(self, key):
        """Return the text about the pair or the topic of a row, or '' if it is gone."""
        if self.document is None or key is None:
            return ''
        for topic in _dicts(self.document['topics']):
            if len(key) == 2 and topic_key(topic) == key:
                return '\n'.join(self._topic_detail(topic))
            if len(key) == 3 and _id(topic.get('topic')) == key[0]:
                for pair in _dicts(topic.get('pairs')):
                    if pair_key(topic.get('topic'), pair) == key:
                        return '\n'.join(self._pair_detail(topic, pair))
        return ''

    def _topic_detail(self, topic):
        lines = [
            f'topic: {_topic_name(topic)}',
            f"DDS: {text(topic.get('dds_topic'))}",
            f"type: {text(topic.get('type'))}",
            f"writers: {len(_list(topic.get('writers')))}, "
            f"readers: {len(_list(topic.get('readers')))}, "
            f"pairs: {len(_list(topic.get('pairs')))}",
        ]
        return lines + self._section(_strings(topic.get('unmatched_reasons')))

    def _section(self, codes):
        return ['', *self._code_lines(codes)] if codes else []

    def _pair_detail(self, topic, pair):
        lines = [
            f'topic: {_topic_name(topic)}',
            f"type: {text(topic.get('type'))}",
        ]
        for side in ('writer', 'reader'):
            node = text(pair.get(f'{side}_node')) or 'no node name'
            lines.append(
                f"{side}: {node} on {text(pair.get(f'{side}_host'))}"
                f" ({text(pair.get(f'{side}_guid'), MAX_CODE)})")
        predicted = (f"predicted: {text(pair.get('transport'), MAX_CODE)}, "
                     f"{text(pair.get('confidence'), MAX_CODE)}")
        locator = _locator(pair.get('locator'))
        lines.append(predicted + (f', {locator}' if locator else ''))
        mark = self.marks.of(pair_key(topic.get('topic'), pair))
        if mark:
            lines.append(f'change: {mark}')
        lines += self._measured_lines(pair)
        problems, rest = self._split(pair)
        return lines + self._section(problems) + self._section(rest)

    def _measured_lines(self, pair):
        if not self._stats():
            return []
        measured = _dict(pair.get('measured'))
        if not measured.get('available'):
            return ['measured: nothing']
        lines = []
        kinds = '+'.join(_codes(measured.get('transports'))) or 'no packets'
        where = [x for x in map(_locator, _list(measured.get('locators'))[:MAX_CODES]) if x]
        lines.append(f'measured: {kinds}' + (f", {', '.join(where)}" if where else ''))
        delivered = _number(measured.get('delivered_per_s'))
        if delivered:
            least = measured.get('delivered_per_s_lower_bound') is True
            lines.append(f"delivered: {'at least ' if least else ''}{delivered} samples/s")
        latency = _number(_dict(measured.get('latency_s')).get('mean'), 1e6)
        if latency:
            lines.append(f'latency: {latency} us (mean)')
        lost = _number(_dict(measured.get('reliability')).get('lost_packets'))
        if lost:
            lines.append(f'lost: {lost} packets between the two participants')
        packets, size = _count(measured.get('packets')), _count(measured.get('bytes'))
        if packets and size:
            lines.append(f'sent: {packets} packets, {size} bytes to the locators of the reader')
        return lines


def report(document):
    """Return the Report of a ``transport_viz doctor --json`` document; ValueError if none."""
    if not isinstance(document, dict) or not isinstance(document.get('problems'), list):
        raise ValueError('not a doctor report')
    problems, counts = [], collections.Counter()
    for problem in _dicts(document['problems']):
        severity = text(problem.get('severity'), MAX_CODE)
        counts[severity] += 1
        code = text(problem.get('code'), MAX_CODE)
        pairs = _count(problem.get('pairs'))
        names = _strings(problem.get('topics'))
        lines = [code + (f' [{severity}]' if severity else '')]
        if isinstance(problem.get('description'), str):
            lines.append('    ' + text(problem['description'], MAX_LONG))
        if isinstance(problem.get('remedy'), str):
            lines.append('    fix: ' + text(problem['remedy'], MAX_LONG))
        lines += ['', f"pairs: {pairs or '?'}, topics: {len(names)}"]
        lines += ['    ' + text(name) for name in names[:MAX_TOPICS]]
        if len(names) > MAX_TOPICS:
            lines.append(f'    {len(names) - MAX_TOPICS} more topics')
        problems.append(ProblemRow(
            severity, code, pairs, str(len(names)),
            # a severity that is not known is never taken for info
            severity != 'info', '\n'.join(lines)))
    other = len(problems) - sum(counts[s] for s in ('error', 'warning', 'info'))
    hidden = len(problems) - MAX_ROWS
    summary = ' | '.join([
        f"worst: {text(document.get('worst'), MAX_CODE)}",
        f"{counts['error']} errors, {counts['warning']} warnings, {counts['info']} info"
        + (f', {other} other' if other else ''),
        f"{_count(document.get('pairs')) or '?'} pairs, "
        f"{_count(document.get('topics')) or '?'} topics",
    ] + ([f'{hidden} more rows not shown'] if hidden > 0 else []))
    return Report(problems[:MAX_ROWS], summary)
