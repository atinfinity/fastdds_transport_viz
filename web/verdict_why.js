// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The one sentence under the verdict of a pair that says why (#441): what the data path is and the
// cause of it, or of what is wrong. Web-only wording: verdicts.js (the sentences of verdict.cpp)
// stays untouched, and these are written from the descriptions of decision.cpp, not from it.
// A script and not a document that is fetched: the page opens from file://.
// `{transport}` is the one placeholder: the transport of the pair (UDPv4, TCPv6, ...).

(function (root) {
  'use strict';

  const NET = ['UDPv4', 'UDPv6', 'TCPv4', 'TCPv6'];

  // what is wrong, by the code that decides the level (the first finding)
  const PROBLEM = {
    'datasharing-data-submessages-sent': 'Both sides offer data sharing, but the writer still sent the samples through a transport.',
    'datasharing-domain-ids-mismatch': 'Both sides offer data sharing, but their domain ids do not overlap, so a transport is used.',
    'datasharing-not-used': 'Both sides announced data sharing, yet the measured traffic shows another transport.',
    'delivered-without-measured-traffic': 'Samples reached the reader, but no packet of this pair was counted to show the transport.',
    'discovery-multicast-over-wifi': 'Multicast discovery over Wi-Fi may be slow or incomplete, because some access points do not forward it.',
    'discovery-traffic-dominant': 'Most of what the nodes send is discovery, which is not a fault by itself.',
    'host-counters-unreadable': 'The kernel network counters could not be read, so some of the traffic figures are unknown.',
    'host-id-match-but-ip-differs': 'Same host id, no shared IP: disjoint interface whitelists block discovery, or two hosts share a colliding id.',
    'interface-whitelist-unknown': 'The profile lists an interface this host does not have, so that transport may have none left.',
    'ip-reassembly-failed': 'The kernel could not put IP fragments back together, so large samples may be lost on the way.',
    'latency-clock-skew-suspected': 'A sample seemed to arrive before it was sent, so the clocks of the two hosts probably differ.',
    'measured-locator-mismatch': 'The packets went to another locator of the reader than the one the tool expected.',
    'measured-transport-mismatch': 'The packets used another transport than the one the discovery data predicted.',
    'multicast-unavailable': 'No network interface here has the multicast flag, so nodes on other hosts may not be found.',
    'no-common-transport': 'The writer has no locator the reader can use, so no data can flow.',
    'no-matching-reader': 'No subscriber of this topic was found, so nothing receives the samples.',
    'no-matching-writer': 'No publisher of this topic was found, so the reader has nothing to receive.',
    'no-traffic-observed': 'No packet of this pair was seen while observing, so its transport is only predicted.',
    'qos-incompatible': 'The QoS of the two sides cannot be matched, so no data flows between them.',
    'qos-incompatible-but-delivered': 'The announced QoS should block this pair, yet the reader received samples.',
    'qos-incompatible-deadline': 'The writer promises a longer deadline than the reader asks for, so they never match.',
    'qos-incompatible-durability': 'The writer offers a weaker durability than the reader requires, so they never match.',
    'qos-incompatible-liveliness': 'The writer offers weaker liveliness than the reader requires, so they never match.',
    'qos-incompatible-ownership': 'The two sides use different ownership kinds, so they never match.',
    'qos-incompatible-partition': 'The two sides share no partition name, so they never match.',
    'qos-incompatible-reliability': 'The reader requires RELIABLE and the writer offers only BEST_EFFORT, so they never match.',
    'reader-no-shm-locator': 'The reader\'s participant runs without SHM, as with FASTDDS_BUILTIN_TRANSPORTS=UDPv4 or a profile without it.',
    'rtps-packets-lost': 'The link between the two participants dropped packets, so samples may arrive late or never.',
    'rtps-sent-absent': 'Some traffic counters did not arrive in time, so the packets of this pair may be missing.',
    'shm-ipc-namespace-split': 'Both sides chose shared memory, but each sees its own /dev/shm, so nothing arrives.',
    'shm-ipc-namespace-split-but-delivered': 'The two sides look split by /dev/shm, yet samples arrived, so the tool is probably wrong.',
    'shm-ipc-namespace-split-but-non-shm-traffic': 'The two sides look split by /dev/shm, yet other packets flowed, so the tool may be wrong.',
    'shm-nearly-full': 'The shared memory directory is nearly full, so participants may fail or fall back to UDP.',
    'shm-not-visible': 'The /dev/shm here is not the one of some nodes, so their shared memory cannot be checked.',
    'shm-stale-files': 'Dead processes left Fast DDS files behind, and they keep taking space in /dev/shm.',
    'socket-buffer-too-small': 'The profile asks for a bigger socket buffer than the kernel allows, so it overflows sooner.',
    'stats-not-enabled-on-writer': 'The tool received no statistics from the writer\'s node, so its traffic was not measured.',
    'stats-samples-lost': 'Some counter samples were lost, so some pairs may show no measured packet.',
    'stats-writer-instance-limit-suspected': 'The statistics writer may have hit its instance limit, so the counters may be incomplete.',
    'type-hash-mismatch': 'The two sides built the message from different definitions, so the reader gets nothing usable.',
    'type-information-mismatch': 'The two sides describe the type differently, so Fast DDS 3.x never matches them.',
    'type-information-mismatch-but-delivered': 'The two types look different, yet samples arrived, so the tool is probably wrong.',
    'type-name-mismatch': 'The two sides use different type names, so Fast DDS never matches them.',
    'type-name-mismatch-but-delivered': 'The type names differ, yet samples arrived, so the tool is probably wrong.',
    'udp-fragmentation-heavy': 'Large samples leave in many IP fragments, and one lost fragment costs the whole sample.',
    'udp-receive-buffer-overflow': 'A UDP receive buffer was full, so the reader\'s socket dropped datagrams.',
    'writer-no-shm-locator': 'The writer\'s participant runs without SHM, as with FASTDDS_BUILTIN_TRANSPORTS=UDPv4 or a profile without it.',
    'discovery-participants-high': 'So many participants discover each other that discovery traffic grows with the square of them.',
  };

  // an error pair without a code of its own
  const NONE_DEFAULT = 'These two endpoints do not exchange data; the rows below show what was seen.';
  // a transport this viewer does not know
  const OK_DEFAULT = 'The data goes over {transport}.';

  const rule = (transports, has, text) => ({ transports, has, text });
  // ok / ok?: the first rule whose transports hold the one of the pair and whose codes are all in
  // `reasons` wins; the order is the precedence
  const OK = [
    rule(null, ['intra-process'], 'Writer and reader are in one process, so the samples never leave it.'),
    rule(['DATA_SHARING'], ['datasharing-confirmed-no-data-submessages'], 'Both sides enable data sharing on one host, and the traffic confirms it.'),
    rule(['DATA_SHARING'], ['datasharing-confirmed-no-traffic'], 'Both sides enable data sharing on one host, and the traffic confirms it.'),
    rule(['DATA_SHARING'], ['datasharing-unverified-by-traffic'], 'Both sides enable data sharing on one host, but no traffic has confirmed it yet.'),
    rule(['DATA_SHARING'], ['datasharing-ambiguous-mixed-readers'], 'Both sides enable data sharing on one host, but other readers hide whether it was used.'),
    rule(['DATA_SHARING'], ['datasharing-ambiguous-participant-traffic'], 'Both sides enable data sharing on one host, but other traffic hides whether it was used.'),
    rule(['SHM'], ['both-shm-locators'], 'Both are on the same host and both offer shared memory.'),
    rule(NET, ['different-host'], 'The two are on different hosts, so the data goes over the network ({transport}).'),
    // reached by legacy documents (no severities) or by documents that lower the code to info
    rule(NET, ['writer-no-shm-locator', 'reader-no-shm-locator'], 'Same host, but neither side offers shared memory, so {transport} is used.'),
    rule(NET, ['writer-no-shm-locator'], 'Same host, but the writer does not offer shared memory, so {transport} is used.'),
    rule(NET, ['reader-no-shm-locator'], 'Same host, but the reader does not offer shared memory, so {transport} is used.'),
    ...NET.map((t) => rule([t], [`common-${t.toLowerCase()}-locator`], 'Both sides have a {transport} locator in common.')),
    rule(['SHM'], [], 'Both are on the same host, so the data goes through shared memory.'),
    rule(['DATA_SHARING'], [], 'Both sides enable data sharing on one host, so the data is not copied.'),
    ...NET.map((t) => rule([t], [], 'The data goes over {transport}.')),
  ];

  const first = (text) => {
    const s = String(text || '').split(/[.;]\s/)[0].replace(/[.;]\s*$/, '').trim();
    return s ? `${s}.` : '';
  };
  const own = (o, k) => (o && typeof o === 'object' && Object.prototype.hasOwnProperty.call(o, k) ? o[k] : undefined);

  /**
   * {text, from} of a pair: its sentence of why, `from` = 'finding' (the code that decides the
   * level), 'ok' (the transport and reasons), 'default', or 'fallback' (the first sentence of the
   * document's description of a code newer than this table, '' if it has none). `verdict` is
   * pairVerdict(pair, doc), `descriptions` the document's reason_code_descriptions.
   */
  function whyOf(pair, verdict, descriptions) {
    const p = pair || {};
    const fill = (t) => t.replace(/\{transport\}/g, String(p.transport));
    const level = verdict && verdict.level;
    if (level === 'warning' || level === 'error') {
      const f = verdict.findings && verdict.findings[0];
      if (!f) return { text: NONE_DEFAULT, from: 'default' };
      const known = own(PROBLEM, f.code);
      if (known) return { text: fill(known), from: 'finding' };
      return { text: first(own(descriptions, f.code)), from: 'fallback' };
    }
    const reasons = Array.isArray(p.reasons) ? p.reasons : [];
    for (const r of OK) {
      if ((!r.transports || r.transports.includes(p.transport)) && r.has.every((c) => reasons.includes(c))) {
        return { text: fill(r.text), from: 'ok' };
      }
    }
    return { text: fill(OK_DEFAULT), from: 'default' };
  }

  const API = { PROBLEM, OK, NONE_DEFAULT, OK_DEFAULT, whyOf };
  root.TRANSPORT_VIZ_VERDICT_WHY = API;
  if (typeof module !== 'undefined' && module.exports) module.exports = API;
})(typeof globalThis !== 'undefined' ? globalThis : this);
