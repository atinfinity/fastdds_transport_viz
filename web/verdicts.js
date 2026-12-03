// Copyright 2026 atinfinity
// SPDX-License-Identifier: Apache-2.0
//
// The short sentence of each reason code, as the simple view of the CLI prints it (#299):
// the table of verdict.cpp, which web/test/fixtures/verdict/sentences.json holds both to.
// A script and not a document that is fetched: the page opens from file://.

(function (root) {
  'use strict';

  const VERDICTS = {
    'datasharing-data-submessages-sent': 'zero-copy was announced but not used',
    'datasharing-domain-ids-mismatch': 'no zero-copy: the data-sharing domain ids differ',
    'datasharing-not-used': 'zero-copy was announced, the measured transport is shown',
    'delivered-without-measured-traffic': 'samples arrived, their transport was not measured',
    'discovery-multicast-over-wifi': 'nodes here use multicast discovery on a Wi-Fi interface',
    'discovery-participants-high': 'many participants discover each other (40 or more)',
    'discovery-traffic-dominant': 'discovery is most of what the nodes send',
    'host-counters-unreadable': 'some network counters of the kernel are unknown',
    'host-id-match-but-ip-differs': 'same host id, but no IP address in common',
    'interface-whitelist-unknown': 'the profile\'s interface whitelist has an unknown entry',
    'ip-reassembly-failed': 'IP fragments were not reassembled (maybe not DDS traffic)',
    'latency-clock-skew-suspected': 'negative latency: the clocks of the hosts may differ',
    'measured-locator-mismatch': 'the traffic went to another locator of the reader',
    'measured-transport-mismatch': 'the traffic used another transport than predicted',
    'multicast-unavailable': 'no network interface here has the multicast flag',
    'no-common-transport': 'the two sides have no transport in common',
    'no-matching-reader': 'no subscriber',
    'no-matching-writer': 'no publisher',
    'no-traffic-observed': 'no packets seen while observing',
    'qos-incompatible': 'the QoS of the two sides is incompatible',
    'qos-incompatible-but-delivered': 'the QoS looks incompatible, yet samples arrived',
    'qos-incompatible-deadline': 'the writer\'s deadline is longer than the reader requests',
    'qos-incompatible-durability': 'the writer\'s durability is weaker than the reader requests',
    'qos-incompatible-liveliness': 'the writer\'s liveliness does not satisfy the reader',
    'qos-incompatible-ownership': 'the two sides have different ownership kinds',
    'qos-incompatible-partition': 'the two sides have no partition in common',
    'qos-incompatible-reliability': 'the writer is BEST_EFFORT, the reader requests RELIABLE',
    'reader-no-shm-locator': 'same host, but the reader has no shared memory transport',
    'rtps-packets-lost': 'packets between the two participants were lost',
    'rtps-sent-absent': 'some traffic counters did not arrive in time',
    'shm-ipc-namespace-split': 'the two sides use different /dev/shm (IPC namespaces)',
    'shm-ipc-namespace-split-but-delivered': '/dev/shm looks different, yet samples arrived',
    'shm-ipc-namespace-split-but-non-shm-traffic': '/dev/shm looks different, yet there was other traffic',
    'shm-nearly-full': 'the shared-memory directory is nearly full',
    'shm-not-visible': 'the /dev/shm here is not the one of some nodes',
    'shm-stale-files': 'files of Fast DDS that nobody uses any more',
    'socket-buffer-too-small': 'the profile asks for a socket buffer the kernel caps',
    'stats-not-enabled-on-writer': 'no statistics received from the writer\'s node',
    'stats-samples-lost': 'some traffic counters were lost',
    'stats-writer-instance-limit-suspected': 'the writer\'s statistics may be incomplete',
    'type-hash-mismatch': 'the message definitions differ (type hash)',
    'type-information-mismatch': 'the message definitions differ (TypeInformation)',
    'type-information-mismatch-but-delivered': 'the message definitions look different, yet samples arrived',
    'type-name-mismatch': 'the two sides use different message types',
    'type-name-mismatch-but-delivered': 'the message types differ, yet samples arrived',
    'udp-fragmentation-heavy': 'UDP datagrams leave in many IP fragments',
    'udp-receive-buffer-overflow': 'a UDP receive buffer was full and dropped datagrams',
    'writer-no-shm-locator': 'same host, but the writer has no shared memory transport',
  };
  root.TRANSPORT_VIZ_VERDICTS = VERDICTS;
  if (typeof module !== 'undefined' && module.exports) module.exports = VERDICTS;
})(typeof globalThis !== 'undefined' ? globalThis : this);
