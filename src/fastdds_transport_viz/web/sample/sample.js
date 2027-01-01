// Generated from sample.json so that the viewer can show it when opened from file://
window.TRANSPORT_VIZ_SAMPLE = {
 "decision_rules": {
  "end_notes": [
   "intra-process"
  ],
  "measured": {
   "end_notes": [
    "rtps-packets-lost",
    "latency-clock-skew-suspected",
    "measured-udpv4-traffic",
    "measured-udpv6-traffic",
    "measured-tcpv4-traffic",
    "measured-tcpv6-traffic",
    "measured-shm-traffic",
    "measured-unknown-traffic"
   ],
   "start": "matched",
   "steps": [
    {
     "facts": [
      "type",
      "qos",
      "delivery"
     ],
     "id": "matched",
     "notes": [
      "type-name-mismatch-but-delivered",
      "type-information-mismatch-but-delivered",
      "qos-incompatible-but-delivered"
     ],
     "outcomes": [
      {
       "codes": [
        "type-name-mismatch",
        "type-information-mismatch",
        "qos-incompatible"
       ],
       "end": "unchanged",
       "id": "unmatched",
       "label": "no, there is nothing to measure"
      },
      {
       "codes": [],
       "id": "matched",
       "label": "no mismatch found",
       "next": "ipc"
      }
     ],
     "question": "Does Fast DDS match the endpoints?"
    },
    {
     "facts": [
      "ipc",
      "delivery",
      "traffic"
     ],
     "id": "ipc",
     "notes": [
      "shm-ipc-namespace-split-but-delivered",
      "shm-ipc-namespace-split-but-non-shm-traffic"
     ],
     "outcomes": [
      {
       "codes": [
        "shm-ipc-namespace-split"
       ],
       "end": "unchanged",
       "id": "split",
       "label": "yes, traffic is expected and only a delivery contradicts it"
      },
      {
       "codes": [],
       "id": "none",
       "label": "no",
       "next": "stats"
      }
     ],
     "question": "Was a split of IPC namespaces predicted?"
    },
    {
     "facts": [
      "stats_writer"
     ],
     "id": "stats",
     "notes": [],
     "outcomes": [
      {
       "codes": [
        "stats-not-enabled-on-writer"
       ],
       "end": "unchanged",
       "id": "off",
       "label": "no, nothing was measured"
      },
      {
       "codes": [],
       "id": "on",
       "label": "yes",
       "next": "process"
      }
     ],
     "question": "Does the writer's participant publish statistics?"
    },
    {
     "facts": [
      "traffic",
      "delivery"
     ],
     "id": "process",
     "notes": [
      "no-traffic-observed"
     ],
     "outcomes": [
      {
       "codes": [
        "intra-process"
       ],
       "end": "unchanged",
       "id": "inside",
       "label": "yes, and no packet left it"
      },
      {
       "codes": [],
       "id": "outside",
       "label": "no, or a packet left it",
       "next": "datasharing"
      }
     ],
     "question": "Do the samples stay inside one process?"
    },
    {
     "facts": [
      "data_sharing",
      "delivery",
      "traffic",
      "data_count"
     ],
     "id": "datasharing",
     "notes": [
      "datasharing-not-used"
     ],
     "outcomes": [
      {
       "codes": [
        "datasharing-confirmed-no-traffic"
       ],
       "end": "confirmed",
       "id": "no-traffic",
       "label": "delivered without a packet to the reader"
      },
      {
       "codes": [
        "datasharing-confirmed-no-data-submessages"
       ],
       "end": "confirmed",
       "id": "no-data",
       "label": "delivered, the writer sent no DATA through a transport"
      },
      {
       "codes": [
        "datasharing-data-submessages-sent"
       ],
       "end": "replaced",
       "id": "data-sent",
       "label": "the writer sent DATA through a transport"
      },
      {
       "codes": [
        "datasharing-ambiguous-mixed-readers"
       ],
       "end": "unchanged",
       "id": "mixed-readers",
       "label": "the writer has readers that are not data-sharing"
      },
      {
       "codes": [
        "datasharing-ambiguous-participant-traffic"
       ],
       "end": "unchanged",
       "id": "participant-traffic",
       "label": "packets to the reader, which DATA_COUNT cannot tell apart"
      },
      {
       "codes": [
        "datasharing-no-delivery-observed"
       ],
       "end": "unchanged",
       "id": "no-delivery",
       "label": "no delivery and no packet"
      },
      {
       "codes": [],
       "id": "not-predicted",
       "label": "not predicted",
       "next": "traffic"
      }
     ],
     "question": "Is data-sharing predicted, and what do the counters say of it?"
    },
    {
     "facts": [
      "traffic",
      "delivery",
      "stats_writer"
     ],
     "id": "traffic",
     "notes": [
      "stats-writer-instance-limit-suspected",
      "delivered-without-measured-traffic",
      "no-traffic-observed"
     ],
     "outcomes": [
      {
       "codes": [
        "measured-udpv4-traffic",
        "measured-udpv6-traffic",
        "measured-tcpv4-traffic",
        "measured-tcpv6-traffic",
        "measured-shm-traffic",
        "measured-unknown-traffic"
       ],
       "id": "some",
       "label": "yes",
       "next": "kind"
      },
      {
       "codes": [],
       "end": "unchanged",
       "id": "none",
       "label": "no"
      }
     ],
     "question": "Did RTPS_SENT count packets to the reader's locators?"
    },
    {
     "facts": [
      "traffic"
     ],
     "id": "kind",
     "notes": [
      "delivered-without-measured-traffic",
      "measured-locator-mismatch"
     ],
     "outcomes": [
      {
       "codes": [],
       "end": "confirmed",
       "id": "yes",
       "label": "yes"
      },
      {
       "codes": [
        "measured-transport-mismatch"
       ],
       "end": "unchanged",
       "id": "no",
       "label": "no"
      }
     ],
     "question": "Is the predicted transport one of the kinds measured?"
    }
   ]
  },
  "start": "type",
  "steps": [
   {
    "facts": [
     "type"
    ],
    "id": "type",
    "notes": [
     "type-names-differ-same-type",
     "type-hash-mismatch"
    ],
    "outcomes": [
     {
      "codes": [
       "type-name-mismatch",
       "type-information-mismatch"
      ],
      "end": "NONE",
      "id": "different",
      "label": "no, never matched"
     },
     {
      "codes": [],
      "id": "same",
      "label": "no mismatch found",
      "next": "qos"
     }
    ],
    "question": "Do the endpoints have the same type?"
   },
   {
    "facts": [
     "qos"
    ],
    "id": "qos",
    "notes": [
     "qos-incompatible-reliability",
     "qos-incompatible-durability",
     "qos-incompatible-deadline",
     "qos-incompatible-liveliness",
     "qos-incompatible-ownership",
     "qos-incompatible-partition"
    ],
    "outcomes": [
     {
      "codes": [
       "qos-incompatible"
      ],
      "end": "NONE",
      "id": "incompatible",
      "label": "no, never matched"
     },
     {
      "codes": [],
      "id": "compatible",
      "label": "no incompatible policy found",
      "next": "host"
     }
    ],
    "question": "Does the writer offer the QoS the reader requests?"
   },
   {
    "facts": [
     "host_id"
    ],
    "id": "host",
    "notes": [
     "host-id-match-but-ip-differs",
     "shm-locators-ignored-across-hosts",
     "host-inferred-from-addresses"
    ],
    "outcomes": [
     {
      "codes": [
       "same-host-guid"
      ],
      "id": "same",
      "label": "yes",
      "next": "datasharing"
     },
     {
      "codes": [
       "different-host"
      ],
      "id": "different",
      "label": "no, shared memory is not an option",
      "next": "network"
     }
    ],
    "question": "Same host?"
   },
   {
    "facts": [
     "data_sharing"
    ],
    "id": "datasharing",
    "notes": [
     "type-unbounded",
     "datasharing-domain-ids-match",
     "datasharing-domain-ids-unknown"
    ],
    "outcomes": [
     {
      "codes": [
       "datasharing-disabled-writer",
       "datasharing-disabled-reader"
      ],
      "id": "off",
      "label": "no, off at an endpoint",
      "next": "shm"
     },
     {
      "codes": [
       "datasharing-qos-unknown"
      ],
      "id": "unknown",
      "label": "not known",
      "next": "shm"
     },
     {
      "codes": [
       "datasharing-domain-ids-mismatch"
      ],
      "id": "disjoint",
      "label": "yes, but without a common domain id",
      "next": "shm"
     },
     {
      "codes": [
       "datasharing-qos-enabled-both"
      ],
      "id": "on",
      "label": "yes",
      "next": "datasharing-ipc"
     }
    ],
    "question": "Is data-sharing on at both endpoints?"
   },
   {
    "facts": [
     "ipc"
    ],
    "id": "datasharing-ipc",
    "notes": [
     "both-shm-locators",
     "shm-port-collision",
     "shm-reader-port-not-visible",
     "shm-writer-port-not-visible",
     "datasharing-reader-segment-not-visible",
     "datasharing-writer-segment-not-visible",
     "datasharing-unverified-by-traffic"
    ],
    "outcomes": [
     {
      "codes": [
       "shm-ipc-namespace-split"
      ],
      "end": "NONE",
      "id": "split",
      "label": "yes, the samples are lost"
     },
     {
      "codes": [],
      "end": "DATA_SHARING",
      "id": "not-seen",
      "label": "no split seen"
     }
    ],
    "question": "Are the endpoints in different IPC namespaces?"
   },
   {
    "facts": [
     "shm_locators"
    ],
    "id": "shm",
    "notes": [],
    "outcomes": [
     {
      "codes": [
       "both-shm-locators"
      ],
      "id": "both",
      "label": "yes",
      "next": "shm-ipc"
     },
     {
      "codes": [
       "writer-no-shm-locator",
       "reader-no-shm-locator"
      ],
      "id": "not-both",
      "label": "no",
      "next": "network"
     }
    ],
    "question": "Do both participants announce a SHM locator?"
   },
   {
    "facts": [
     "ipc"
    ],
    "id": "shm-ipc",
    "notes": [
     "shm-port-collision",
     "shm-reader-port-not-visible",
     "shm-writer-port-not-visible"
    ],
    "outcomes": [
     {
      "codes": [
       "shm-ipc-namespace-split"
      ],
      "end": "NONE",
      "id": "split",
      "label": "yes, the samples are lost"
     },
     {
      "codes": [],
      "end": "SHM",
      "id": "not-seen",
      "label": "no split seen"
     }
    ],
    "question": "Are the participants in different IPC namespaces?"
   },
   {
    "facts": [
     "network_locators"
    ],
    "id": "network",
    "notes": [],
    "outcomes": [
     {
      "codes": [
       "common-udpv4-locator"
      ],
      "end": "UDPv4",
      "id": "udpv4",
      "label": "a UDPv4 one"
     },
     {
      "codes": [
       "common-udpv6-locator"
      ],
      "end": "UDPv6",
      "id": "udpv6",
      "label": "a UDPv6 one"
     },
     {
      "codes": [
       "common-tcpv4-locator"
      ],
      "end": "TCPv4",
      "id": "tcpv4",
      "label": "a TCPv4 one"
     },
     {
      "codes": [
       "common-tcpv6-locator"
      ],
      "end": "TCPv6",
      "id": "tcpv6",
      "label": "a TCPv6 one"
     },
     {
      "codes": [
       "same-host-locators-hidden"
      ],
      "end": "UDPv4",
      "id": "hidden",
      "label": "not shown to the tool, UDPv4 is what remains"
     },
     {
      "codes": [
       "local-locators-hidden"
      ],
      "id": "local-hidden",
      "label": "not shown to the tool for the end on this host",
      "next": "local-hidden"
     },
     {
      "codes": [
       "no-common-transport"
      ],
      "end": "NONE",
      "id": "none",
      "label": "none"
     }
    ],
    "question": "Which network locator of the reader can the writer speak?"
   },
   {
    "facts": [
     "network_locators"
    ],
    "id": "local-hidden",
    "notes": [],
    "outcomes": [
     {
      "codes": [],
      "end": "UDPv4",
      "id": "udpv4",
      "label": "a UDPv4 one"
     },
     {
      "codes": [
       "remote-udpv6-only"
      ],
      "end": "UDPv6",
      "id": "udpv6",
      "label": "UDPv6 ones only"
     }
    ],
    "question": "Which UDP locator does the end on the other host announce?"
   }
  ],
  "version": 1
 },
 "discovery": {
  "announced_not_discovered": 0,
  "complete": true,
  "discovery_server_env": "",
  "discovery_servers": [],
  "easy_mode": "",
  "endpoints": 164,
  "events": 174,
  "observer_protocol": "SIMPLE",
  "stopped_on": "settled"
 },
 "domain": 0,
 "local_host_id": "010f40ec",
 "observation_seconds": 8.027546845,
 "observed_at": "2026-09-22T04:01:17Z",
 "participants": [
  {
   "discovery_protocol": "SIMPLE",
   "discovery_server": null,
   "guid_prefix": "01.0f.40.ec.17.01.83.33.00.00.00.00",
   "host": "6dfc8fe8f981",
   "host_id": "010f40ec",
   "host_name": "6dfc8fe8f981:15782119648349519872",
   "metatraffic_locators": [
    {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7420
    }
   ],
   "name": "/",
   "own": true,
   "shm_ports": [
    {
     "announced_by": 1,
     "lock": "own",
     "port": 7004,
     "proof": false
    },
    {
     "announced_by": 1,
     "lock": "own",
     "port": 7421,
     "proof": false
    }
   ],
   "shm_visibility": "unprobed",
   "vendor": "eProsima"
  },
  {
   "discovery_protocol": "",
   "discovery_server": null,
   "guid_prefix": "01.0f.40.ec.17.01.83.33.01.00.00.00",
   "host": "6dfc8fe8f981",
   "host_id": "010f40ec",
   "host_name": "6dfc8fe8f981:15782119648349519872",
   "metatraffic_locators": [],
   "name": "",
   "own": true,
   "shm_ports": [],
   "shm_visibility": "unprobed",
   "vendor": ""
  },
  {
   "discovery_protocol": "SIMPLE",
   "discovery_server": null,
   "guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
   "host": "6dfc8fe8f981",
   "host_id": "010f40ec",
   "host_name": "6dfc8fe8f981:15782119648349519872",
   "metatraffic_locators": [
    {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7410
    }
   ],
   "name": "/",
   "own": false,
   "shm_ports": [
    {
     "announced_by": 1,
     "lock": "held",
     "port": 7002,
     "proof": false
    },
    {
     "announced_by": 1,
     "lock": "held",
     "port": 7411,
     "proof": true
    }
   ],
   "shm_visibility": "visible",
   "vendor": "eProsima"
  },
  {
   "discovery_protocol": "SIMPLE",
   "discovery_server": null,
   "guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
   "host": "6dfc8fe8f981",
   "host_id": "010f40ec",
   "host_name": "6dfc8fe8f981:15782119648349519872",
   "metatraffic_locators": [
    {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7412
    }
   ],
   "name": "/",
   "own": false,
   "shm_ports": [
    {
     "announced_by": 1,
     "lock": "held",
     "port": 7001,
     "proof": false
    },
    {
     "announced_by": 1,
     "lock": "held",
     "port": 7413,
     "proof": true
    }
   ],
   "shm_visibility": "visible",
   "vendor": "eProsima"
  },
  {
   "discovery_protocol": "SIMPLE",
   "discovery_server": null,
   "guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
   "host": "6dfc8fe8f981",
   "host_id": "010f40ec",
   "host_name": "6dfc8fe8f981:15782119648349519872",
   "metatraffic_locators": [
    {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7418
    }
   ],
   "name": "/",
   "own": false,
   "shm_ports": [],
   "shm_visibility": "unprobed",
   "vendor": "eProsima"
  },
  {
   "discovery_protocol": "SIMPLE",
   "discovery_server": null,
   "guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
   "host": "6dfc8fe8f981",
   "host_id": "010f40ec",
   "host_name": "6dfc8fe8f981:15782119648349519872",
   "metatraffic_locators": [
    {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7414
    }
   ],
   "name": "/",
   "own": false,
   "shm_ports": [
    {
     "announced_by": 1,
     "lock": "held",
     "port": 7003,
     "proof": false
    },
    {
     "announced_by": 1,
     "lock": "held",
     "port": 7415,
     "proof": true
    }
   ],
   "shm_visibility": "visible",
   "vendor": "eProsima"
  },
  {
   "discovery_protocol": "SIMPLE",
   "discovery_server": null,
   "guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
   "host": "6dfc8fe8f981",
   "host_id": "010f40ec",
   "host_name": "6dfc8fe8f981:15782119648349519872",
   "metatraffic_locators": [
    {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7416
    }
   ],
   "name": "/",
   "own": false,
   "shm_ports": [
    {
     "announced_by": 1,
     "lock": "held",
     "port": 7000,
     "proof": false
    },
    {
     "announced_by": 1,
     "lock": "held",
     "port": 7417,
     "proof": true
    }
   ],
   "shm_visibility": "visible",
   "vendor": "eProsima"
  }
 ],
 "reason_code_descriptions": {
  "both-shm-locators": "Both endpoints announce a SHM locator. On the same host Fast DDS then uses the shared memory transport exclusively for user data (discovery still goes over UDP).",
  "common-udpv4-locator": "The reader announces a UDPv4 locator and the writer speaks UDPv4.",
  "datasharing-confirmed-no-data-submessages": "HISTORY_LATENCY statistics prove samples reached the reader while the writer's DATA_COUNT did not grow: no DATA submessage left through a transport, so zero-copy data-sharing delivery is confirmed (needs DATA_COUNT_TOPIC on the observed nodes).",
  "datasharing-disabled-writer": "The writer announces data-sharing OFF (explicitly disabled, or AUTO resolved to OFF because the type is unbounded / the history memory policy is not preallocated).",
  "datasharing-domain-ids-match": "The data-sharing domain ids announced by writer and reader intersect, which is required for zero-copy delivery to be matched.",
  "datasharing-qos-enabled-both": "Both endpoints announce data-sharing ON or AUTO. Fast DDS resolves AUTO before discovery, so this means both sides consider themselves data-sharing capable.",
  "intra-process": "Writer and reader live in one process (the first 8 bytes of their GUID prefixes are equal), so Fast DDS hands every sample over inside the process and sends no packet at all. That path beats data-sharing too: the writer still fills its shared-memory history, but it never notifies the reader through the segment. The statistics follow: HISTORY_LATENCY and PUBLICATION_THROUGHPUT are published, RTPS_SENT and DATA_COUNT are not, which is why such a pair shows a delivery proof and no measured packet. The transport column keeps what the locators would carry if the two ended up in different processes.",
  "measured-shm-traffic": "Statistics show RTPS packets from the writer's participant to the reader's SHM locator.",
  "measured-udpv4-traffic": "Statistics show RTPS packets from the writer's participant to the reader's UDPv4 locator.",
  "no-matching-reader": "No subscription was discovered for this topic.",
  "no-traffic-observed": "The writer's participant publishes statistics but sent no packets to any locator of the reader during the observation window. On a large system it can also mean that the tool did not receive the samples that would have shown the traffic: the document-level stats-samples-lost warning and stats.samples_lost say whether any were lost (the counters are shared by all statistics readers, so the loss cannot be attributed to this pair).",
  "reader-no-shm-locator": "The reader's participant announces no SHM locator: SHM transport is not instantiated on its side (e.g. FASTDDS_BUILTIN_TRANSPORTS=UDPv4, or an XML profile without SHM).",
  "same-host-guid": "Writer and reader GUID prefixes share the same first 4 bytes, which is how Fast DDS decides both participants run on the same host.",
  "shm-stale-files": "Fast DDS files in the shared-memory directory whose lock nobody holds: their owner process ended without cleaning up (a crash or a kill). They keep consuming /dev/shm.",
  "writer-no-shm-locator": "The writer's participant announces no SHM locator: SHM transport is not instantiated on its side (e.g. FASTDDS_BUILTIN_TRANSPORTS=UDPv4, or an XML profile without SHM)."
 },
 "reason_code_remedies": {
  "both-shm-locators": null,
  "common-udpv4-locator": null,
  "datasharing-confirmed-no-data-submessages": null,
  "datasharing-disabled-writer": "Enable data-sharing on the writer: <data_sharing><kind>AUTOMATIC</kind> in its data_writer XML profile, a bounded (fixed-size) message type and a PREALLOCATED or PREALLOCATED_WITH_REALLOC <historyMemoryPolicy>.",
  "datasharing-domain-ids-match": null,
  "datasharing-qos-enabled-both": null,
  "intra-process": null,
  "measured-shm-traffic": null,
  "measured-udpv4-traffic": null,
  "no-matching-reader": "Start a subscription on this topic, or check the topic name, namespace and remappings of the node expected to subscribe to it.",
  "no-traffic-observed": "Make the writer publish during the observation (an idle topic has nothing to measure), or use a longer --timeout.",
  "reader-no-shm-locator": "Enable SHM on the reader's participant: unset FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM <transport_descriptor> to its XML participant profile.",
  "same-host-guid": null,
  "shm-stale-files": "Run 'fastdds shm clean' to remove the files whose owner is gone.",
  "writer-no-shm-locator": "Enable SHM on the writer's participant: unset FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM <transport_descriptor> to its XML participant profile."
 },
 "reason_code_severities": {
  "both-shm-locators": "info",
  "common-udpv4-locator": "info",
  "datasharing-confirmed-no-data-submessages": "info",
  "datasharing-disabled-writer": "info",
  "datasharing-domain-ids-match": "info",
  "datasharing-qos-enabled-both": "info",
  "intra-process": "info",
  "measured-shm-traffic": "info",
  "measured-udpv4-traffic": "info",
  "no-matching-reader": "info",
  "no-traffic-observed": "info",
  "reader-no-shm-locator": "warning",
  "same-host-guid": "info",
  "shm-stale-files": "warning",
  "writer-no-shm-locator": "warning"
 },
 "schema_version": 1,
 "shm": {
  "available": true,
  "checked_ports": [
   7000,
   7001,
   7002,
   7003,
   7411,
   7413,
   7415,
   7417
  ],
  "datasharing_histories": 1,
  "datasharing_notifications": 1,
  "datasharing_unmatched": 0,
  "fastdds_bytes": 5102448,
  "free_bytes": 16630108160,
  "missing_ports": [],
  "nodes_visible": true,
  "other_host_participants": 0,
  "path": "/dev/shm",
  "ports": 13,
  "segments": 8,
  "stale_ports": 0,
  "stale_segments": 2,
  "total_bytes": 16668626944,
  "unknown_ports": [],
  "used_bytes": 38518784,
  "warnings": [
   "shm-stale-files"
  ]
 },
 "stats": {
  "data_count": {
   "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.01.03": {
    "first": 49,
    "last": 49,
    "samples": 1
   },
   "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.10.03": {
    "first": 26,
    "last": 26,
    "samples": 1
   },
   "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.01.03": {
    "first": 42,
    "last": 42,
    "samples": 1
   },
   "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.10.03": {
    "first": 10,
    "last": 10,
    "samples": 1
   },
   "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.01.03": {
    "first": 52,
    "last": 53,
    "samples": 2
   },
   "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.10.03": {
    "first": 42,
    "last": 42,
    "samples": 1
   },
   "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.01.03": {
    "first": 49,
    "last": 49,
    "samples": 1
   },
   "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.10.03": {
    "first": 22,
    "last": 22,
    "samples": 1
   },
   "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.14.03": {
    "first": 10,
    "last": 26,
    "samples": 9
   },
   "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.01.03": {
    "first": 46,
    "last": 46,
    "samples": 1
   },
   "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.10.03": {
    "first": 8,
    "last": 8,
    "samples": 1
   }
  },
  "enabled": true,
  "lost": [],
  "measurable_pairs": 43,
  "measured_instances": 14,
  "pairs_delivered": 2,
  "pairs_delivered_absent": 0,
  "pairs_delivered_unmeasured": 0,
  "participants_with_stats": [
   "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
   "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
   "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
   "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
   "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
  ],
  "physical": {
   "01.0f.40.ec.c6.00.4b.a1.00.00.00.00": {
    "host": "6dfc8fe8f981:15782119648349519872",
    "process": "198",
    "user": "root"
   },
   "01.0f.40.ec.c7.00.27.5b.00.00.00.00": {
    "host": "6dfc8fe8f981:15782119648349519872",
    "process": "199",
    "user": "root"
   },
   "01.0f.40.ec.c8.00.2e.e8.00.00.00.00": {
    "host": "6dfc8fe8f981:15782119648349519872",
    "process": "200",
    "user": "root"
   },
   "01.0f.40.ec.c9.00.ca.c1.00.00.00.00": {
    "host": "6dfc8fe8f981:15782119648349519872",
    "process": "201",
    "user": "root"
   },
   "01.0f.40.ec.ca.00.f8.d0.00.00.00.00": {
    "host": "6dfc8fe8f981:15782119648349519872",
    "process": "202",
    "user": "root"
   }
  },
  "samples": 570,
  "samples_lost": 0,
  "samples_lost_at_start": 14,
  "samples_lost_latency": 0,
  "samples_rejected": 0,
  "settled": true,
  "settled_at_s": 8.027452233,
  "statistics_writers": [
   {
    "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
    "topic": "_fastdds_statistics_acknack_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
    "topic": "_fastdds_statistics_data_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
    "topic": "_fastdds_statistics_gap_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
    "topic": "_fastdds_statistics_heartbeat_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
    "topic": "_fastdds_statistics_history2history_latency"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
    "topic": "_fastdds_statistics_nackfrag_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
    "topic": "_fastdds_statistics_physical_data"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
    "topic": "_fastdds_statistics_resent_datas"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
    "topic": "_fastdds_statistics_rtps_lost"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
    "topic": "_fastdds_statistics_rtps_sent"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
    "topic": "_fastdds_statistics_acknack_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
    "topic": "_fastdds_statistics_data_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
    "topic": "_fastdds_statistics_gap_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
    "topic": "_fastdds_statistics_heartbeat_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
    "topic": "_fastdds_statistics_history2history_latency"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
    "topic": "_fastdds_statistics_nackfrag_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
    "topic": "_fastdds_statistics_physical_data"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
    "topic": "_fastdds_statistics_resent_datas"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
    "topic": "_fastdds_statistics_rtps_lost"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
    "topic": "_fastdds_statistics_rtps_sent"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
    "topic": "_fastdds_statistics_acknack_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
    "topic": "_fastdds_statistics_data_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
    "topic": "_fastdds_statistics_gap_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
    "topic": "_fastdds_statistics_heartbeat_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
    "topic": "_fastdds_statistics_history2history_latency"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
    "topic": "_fastdds_statistics_nackfrag_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
    "topic": "_fastdds_statistics_physical_data"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
    "topic": "_fastdds_statistics_resent_datas"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
    "topic": "_fastdds_statistics_rtps_lost"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
    "topic": "_fastdds_statistics_rtps_sent"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
    "topic": "_fastdds_statistics_acknack_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
    "topic": "_fastdds_statistics_data_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
    "topic": "_fastdds_statistics_gap_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
    "topic": "_fastdds_statistics_heartbeat_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
    "topic": "_fastdds_statistics_history2history_latency"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
    "topic": "_fastdds_statistics_nackfrag_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
    "topic": "_fastdds_statistics_physical_data"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
    "topic": "_fastdds_statistics_resent_datas"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
    "topic": "_fastdds_statistics_rtps_lost"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
    "topic": "_fastdds_statistics_rtps_sent"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
    "topic": "_fastdds_statistics_acknack_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
    "topic": "_fastdds_statistics_data_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
    "topic": "_fastdds_statistics_gap_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
    "topic": "_fastdds_statistics_heartbeat_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
    "topic": "_fastdds_statistics_history2history_latency"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
    "topic": "_fastdds_statistics_nackfrag_count"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
    "topic": "_fastdds_statistics_physical_data"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
    "topic": "_fastdds_statistics_resent_datas"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
    "topic": "_fastdds_statistics_rtps_lost"
   },
   {
    "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
    "topic": "_fastdds_statistics_rtps_sent"
   }
  ],
  "throughput": {},
  "traffic": [
   {
    "bytes": 5352.0,
    "bytes_first": 5352.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7004
    },
    "packets": 24,
    "packets_first": 24,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 23992.0,
    "bytes_first": 22468.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7412
    },
    "packets": 50,
    "packets_first": 47,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 25348.0,
    "bytes_first": 23824.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7414
    },
    "packets": 54,
    "packets_first": 51,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 25348.0,
    "bytes_first": 23824.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7416
    },
    "packets": 54,
    "packets_first": 51,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 24964.0,
    "bytes_first": 23440.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7418
    },
    "packets": 49,
    "packets_first": 46,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 1528.0,
    "bytes_first": 1528.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7419
    },
    "packets": 12,
    "packets_first": 12,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 19576.0,
    "bytes_first": 18052.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7420
    },
    "packets": 17,
    "packets_first": 14,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 19704.0,
    "bytes_first": 18180.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7422
    },
    "packets": 18,
    "packets_first": 15,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 716.0,
    "bytes_first": 716.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7423
    },
    "packets": 3,
    "packets_first": 3,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 4572.0,
    "bytes_first": 3048.0,
    "dst_locator": {
     "address": "239.255.0.1",
     "kind": "UDPv4",
     "port": 7400
    },
    "packets": 9,
    "packets_first": 6,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 6268.0,
    "bytes_first": 6268.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7000
    },
    "packets": 30,
    "packets_first": 30,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 5680.0,
    "bytes_first": 5680.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7001
    },
    "packets": 28,
    "packets_first": 28,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 5984.0,
    "bytes_first": 5984.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7003
    },
    "packets": 28,
    "packets_first": 28,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 956.0,
    "bytes_first": 956.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7004
    },
    "packets": 5,
    "packets_first": 5,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 18908.0,
    "bytes_first": 10228.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7413
    },
    "packets": 146,
    "packets_first": 76,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 3564.0,
    "bytes_first": 3564.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7415
    },
    "packets": 18,
    "packets_first": 18,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 4372.0,
    "bytes_first": 4372.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7417
    },
    "packets": 21,
    "packets_first": 21,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 1008.0,
    "bytes_first": 1008.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7421
    },
    "packets": 8,
    "packets_first": 8,
    "src_participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00"
   },
   {
    "bytes": 4164.0,
    "bytes_first": 4164.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7004
    },
    "packets": 18,
    "packets_first": 18,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 23976.0,
    "bytes_first": 22452.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7410
    },
    "packets": 50,
    "packets_first": 47,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 23976.0,
    "bytes_first": 22452.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7414
    },
    "packets": 50,
    "packets_first": 47,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 25348.0,
    "bytes_first": 23824.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7416
    },
    "packets": 54,
    "packets_first": 51,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 24804.0,
    "bytes_first": 23280.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7418
    },
    "packets": 47,
    "packets_first": 44,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 1528.0,
    "bytes_first": 1528.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7419
    },
    "packets": 12,
    "packets_first": 12,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 19656.0,
    "bytes_first": 18132.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7420
    },
    "packets": 18,
    "packets_first": 15,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 19784.0,
    "bytes_first": 18260.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7422
    },
    "packets": 19,
    "packets_first": 16,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 716.0,
    "bytes_first": 716.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7423
    },
    "packets": 3,
    "packets_first": 3,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 4572.0,
    "bytes_first": 3048.0,
    "dst_locator": {
     "address": "239.255.0.1",
     "kind": "UDPv4",
     "port": 7400
    },
    "packets": 9,
    "packets_first": 6,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 5984.0,
    "bytes_first": 5984.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7000
    },
    "packets": 28,
    "packets_first": 28,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 5396.0,
    "bytes_first": 5396.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7002
    },
    "packets": 26,
    "packets_first": 26,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 5096.0,
    "bytes_first": 5096.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7003
    },
    "packets": 24,
    "packets_first": 24,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 956.0,
    "bytes_first": 956.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7004
    },
    "packets": 5,
    "packets_first": 5,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 1388.0,
    "bytes_first": 1388.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7411
    },
    "packets": 11,
    "packets_first": 11,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 1264.0,
    "bytes_first": 1264.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7415
    },
    "packets": 10,
    "packets_first": 10,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 3916.0,
    "bytes_first": 3916.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7417
    },
    "packets": 18,
    "packets_first": 18,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 756.0,
    "bytes_first": 756.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7421
    },
    "packets": 6,
    "packets_first": 6,
    "src_participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00"
   },
   {
    "bytes": 6320.0,
    "bytes_first": 6208.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7000
    },
    "packets": 30,
    "packets_first": 29,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 6320.0,
    "bytes_first": 6208.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7001
    },
    "packets": 30,
    "packets_first": 29,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 6320.0,
    "bytes_first": 6208.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7002
    },
    "packets": 30,
    "packets_first": 29,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 5728.0,
    "bytes_first": 5616.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7003
    },
    "packets": 28,
    "packets_first": 27,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 832.0,
    "bytes_first": 240.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7005
    },
    "packets": 4,
    "packets_first": 2,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 23336.0,
    "bytes_first": 21896.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7410
    },
    "packets": 50,
    "packets_first": 47,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 4152.0,
    "bytes_first": 3904.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7411
    },
    "packets": 19,
    "packets_first": 17,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 23336.0,
    "bytes_first": 21896.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7412
    },
    "packets": 50,
    "packets_first": 47,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 4152.0,
    "bytes_first": 3904.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7413
    },
    "packets": 19,
    "packets_first": 17,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 22808.0,
    "bytes_first": 21368.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7414
    },
    "packets": 49,
    "packets_first": 46,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 3540.0,
    "bytes_first": 3044.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7415
    },
    "packets": 22,
    "packets_first": 18,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 23336.0,
    "bytes_first": 21896.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7416
    },
    "packets": 50,
    "packets_first": 47,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 4276.0,
    "bytes_first": 3904.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7417
    },
    "packets": 20,
    "packets_first": 17,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 18516.0,
    "bytes_first": 17076.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7420
    },
    "packets": 16,
    "packets_first": 13,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 880.0,
    "bytes_first": 380.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7421
    },
    "packets": 7,
    "packets_first": 3,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 18644.0,
    "bytes_first": 17080.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7422
    },
    "packets": 17,
    "packets_first": 13,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 832.0,
    "bytes_first": 720.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7423
    },
    "packets": 4,
    "packets_first": 3,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 4320.0,
    "bytes_first": 2880.0,
    "dst_locator": {
     "address": "239.255.0.1",
     "kind": "UDPv4",
     "port": 7400
    },
    "packets": 9,
    "packets_first": 6,
    "src_participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00"
   },
   {
    "bytes": 5200.0,
    "bytes_first": 5200.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7004
    },
    "packets": 23,
    "packets_first": 23,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 25268.0,
    "bytes_first": 23744.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7410
    },
    "packets": 54,
    "packets_first": 51,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 23896.0,
    "bytes_first": 22372.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7412
    },
    "packets": 50,
    "packets_first": 47,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 23900.0,
    "bytes_first": 22376.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7416
    },
    "packets": 50,
    "packets_first": 47,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 24880.0,
    "bytes_first": 23356.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7418
    },
    "packets": 49,
    "packets_first": 46,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 4044.0,
    "bytes_first": 2464.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7419
    },
    "packets": 31,
    "packets_first": 19,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 19496.0,
    "bytes_first": 1264.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7420
    },
    "packets": 17,
    "packets_first": 7,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 19624.0,
    "bytes_first": 17976.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7422
    },
    "packets": 18,
    "packets_first": 14,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 824.0,
    "bytes_first": 824.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7423
    },
    "packets": 4,
    "packets_first": 4,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 4572.0,
    "bytes_first": 3048.0,
    "dst_locator": {
     "address": "239.255.0.1",
     "kind": "UDPv4",
     "port": 7400
    },
    "packets": 9,
    "packets_first": 6,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 5520.0,
    "bytes_first": 5520.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7000
    },
    "packets": 27,
    "packets_first": 27,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 5520.0,
    "bytes_first": 5520.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7001
    },
    "packets": 27,
    "packets_first": 27,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 6104.0,
    "bytes_first": 6104.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7002
    },
    "packets": 29,
    "packets_first": 29,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 824.0,
    "bytes_first": 824.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7004
    },
    "packets": 4,
    "packets_first": 4,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 3952.0,
    "bytes_first": 3704.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7411
    },
    "packets": 19,
    "packets_first": 17,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 2740.0,
    "bytes_first": 2256.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7413
    },
    "packets": 16,
    "packets_first": 12,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 5520.0,
    "bytes_first": 3692.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7417
    },
    "packets": 37,
    "packets_first": 23,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 880.0,
    "bytes_first": 632.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7421
    },
    "packets": 7,
    "packets_first": 5,
    "src_participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00"
   },
   {
    "bytes": 4164.0,
    "bytes_first": 4164.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7004
    },
    "packets": 18,
    "packets_first": 18,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 25136.0,
    "bytes_first": 23612.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7410
    },
    "packets": 52,
    "packets_first": 49,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 25216.0,
    "bytes_first": 23692.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7412
    },
    "packets": 53,
    "packets_first": 50,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 25324.0,
    "bytes_first": 23800.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7414
    },
    "packets": 54,
    "packets_first": 51,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 24832.0,
    "bytes_first": 23308.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7418
    },
    "packets": 48,
    "packets_first": 45,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 1640.0,
    "bytes_first": 1640.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7419
    },
    "packets": 13,
    "packets_first": 13,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 19604.0,
    "bytes_first": 18080.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7420
    },
    "packets": 18,
    "packets_first": 15,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 19732.0,
    "bytes_first": 18208.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7422
    },
    "packets": 19,
    "packets_first": 16,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 716.0,
    "bytes_first": 716.0,
    "dst_locator": {
     "address": "127.0.0.1",
     "kind": "UDPv4",
     "port": 7423
    },
    "packets": 3,
    "packets_first": 3,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 4572.0,
    "bytes_first": 3048.0,
    "dst_locator": {
     "address": "239.255.0.1",
     "kind": "UDPv4",
     "port": 7400
    },
    "packets": 9,
    "packets_first": 6,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 6284.0,
    "bytes_first": 6284.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7001
    },
    "packets": 30,
    "packets_first": 30,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 5984.0,
    "bytes_first": 5984.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7002
    },
    "packets": 28,
    "packets_first": 28,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 5984.0,
    "bytes_first": 5984.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7003
    },
    "packets": 28,
    "packets_first": 28,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 956.0,
    "bytes_first": 956.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7004
    },
    "packets": 5,
    "packets_first": 5,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 1640.0,
    "bytes_first": 1640.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7411
    },
    "packets": 13,
    "packets_first": 13,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 3448.0,
    "bytes_first": 3448.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7413
    },
    "packets": 17,
    "packets_first": 17,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 2376.0,
    "bytes_first": 2004.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7415
    },
    "packets": 19,
    "packets_first": 16,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   },
   {
    "bytes": 1152.0,
    "bytes_first": 1152.0,
    "dst_locator": {
     "address": "",
     "kind": "SHM",
     "port": 7421
    },
    "packets": 9,
    "packets_first": 9,
    "src_participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00"
   }
  ],
  "warnings": [],
  "writers_announced": 5,
  "writers_heard": 5,
  "writers_incompatible_qos": 0
 },
 "topics": [
  {
   "dds_topic": "rt/bounded",
   "direction": "",
   "group": "",
   "is_ros_topic": true,
   "kind": "topic",
   "latency_s": 0.00012662156338028168,
   "lost_packets": 0,
   "pairs": [
    {
     "confidence": "certain",
     "locator": null,
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 1388.0,
      "data_submessages": 0,
      "delivered": true,
      "delivered_per_s": 9.99983549388669,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 71,
      "latency_s": {
       "last": 0.00014114000000000002,
       "max": 0.00017484300000000002,
       "mean": 0.00012662156338028168,
       "min": 6.646000000000001e-05,
       "samples": 71
      },
      "locators": [
       {
        "address": "",
        "bytes": 0.0,
        "kind": "SHM",
        "packets": 0,
        "port": 7411
       }
      ],
      "packets": 0,
      "packets_total": 11,
      "reliability": {
       "acknacks": 70,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "datasharing-confirmed-no-data-submessages",
      "datasharing-domain-ids-match",
      "datasharing-qos-enabled-both",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.14.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/bounded_sub",
     "reasons": [
      "same-host-guid",
      "datasharing-qos-enabled-both",
      "datasharing-domain-ids-match",
      "datasharing-confirmed-no-data-submessages"
     ],
     "transport": "DATA_SHARING",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.14.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/bounded_pub"
    }
   ],
   "readers": [
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "visible",
     "dds_topic": "rt/bounded",
     "dds_type": "std_msgs::msg::dds_::Int32_",
     "guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.14.04",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/bounded_sub",
     "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
     "process": "198",
     "qos": {
      "data_sharing": "ON",
      "data_sharing_domain_ids": [
       15782119648349519872
      ],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/bounded",
     "ros_type": "std_msgs/msg/Int32",
     "type_hash": "RIHS01_b6578ded3c58c626cfe8d1a6fb6e04f706f97e9f03d2727c9ff4e74b1cef0deb",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7411
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7411
      }
     ]
    }
   ],
   "resent_datas": 0,
   "throughput_bytes_per_s": null,
   "topic": "/bounded",
   "type": "std_msgs/msg/Int32",
   "unmatched_reasons": [],
   "writers": [
    {
     "datasharing_history_bytes": 3928,
     "datasharing_segment_visibility": "visible",
     "dds_topic": "rt/bounded",
     "dds_type": "std_msgs::msg::dds_::Int32_",
     "guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.14.03",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/bounded_pub",
     "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
     "process": "199",
     "qos": {
      "data_sharing": "ON",
      "data_sharing_domain_ids": [
       15782119648349519872
      ],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/bounded",
     "ros_type": "std_msgs/msg/Int32",
     "type_hash": "RIHS01_b6578ded3c58c626cfe8d1a6fb6e04f706f97e9f03d2727c9ff4e74b1cef0deb",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7413
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7413
      }
     ]
    }
   ]
  },
  {
   "dds_topic": "rt/chatter",
   "direction": "",
   "group": "",
   "is_ros_topic": true,
   "kind": "topic",
   "latency_s": 0.00020958337500000002,
   "lost_packets": 0,
   "pairs": [
    {
     "confidence": "certain",
     "locator": {
      "address": "127.0.0.1",
      "kind": "UDPv4",
      "multicast": false,
      "port": 7419
     },
     "measured": {
      "available": true,
      "bytes": 1580.0,
      "bytes_total": 4044.0,
      "data_submessages": 16,
      "delivered": true,
      "delivered_per_s": 0.9999798029482996,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 8,
      "latency_s": {
       "last": 0.000267897,
       "max": 0.000267897,
       "mean": 0.00020958337500000002,
       "min": 0.000152991,
       "samples": 8
      },
      "locators": [
       {
        "address": "127.0.0.1",
        "bytes": 1580.0,
        "kind": "UDPv4",
        "packets": 12,
        "port": 7419
       }
      ],
      "packets": 12,
      "packets_total": 31,
      "reliability": {
       "acknacks": 3,
       "gaps": 0,
       "heartbeats": 3,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "UDPv4"
      ]
     },
     "problem_codes": [
      "common-udpv4-locator",
      "datasharing-disabled-writer",
      "measured-udpv4-traffic",
      "reader-no-shm-locator",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.14.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/listener_udp",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "reader-no-shm-locator",
      "common-udpv4-locator",
      "measured-udpv4-traffic"
     ],
     "transport": "UDPv4",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.14.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/talker"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7417
     },
     "measured": {
      "available": true,
      "bytes": 1828.0,
      "bytes_total": 5520.0,
      "data_submessages": 16,
      "delivered": true,
      "delivered_per_s": 0.9999864103256729,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 8,
      "latency_s": {
       "last": 0.000230773,
       "max": 0.000230773,
       "mean": 0.00019868650000000004,
       "min": 0.00016311,
       "samples": 8
      },
      "locators": [
       {
        "address": "",
        "bytes": 1828.0,
        "kind": "SHM",
        "packets": 14,
        "port": 7417
       }
      ],
      "packets": 14,
      "packets_total": 37,
      "reliability": {
       "acknacks": 3,
       "gaps": 0,
       "heartbeats": 3,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "measured-shm-traffic",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.14.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/listener",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "measured-shm-traffic"
     ],
     "transport": "SHM",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.14.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/talker"
    }
   ],
   "readers": [
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/chatter",
     "dds_type": "std_msgs::msg::dds_::String_",
     "guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.14.04",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/listener_udp",
     "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
     "process": "200",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/chatter",
     "ros_type": "std_msgs/msg/String",
     "type_hash": "RIHS01_df668c740482bbd48fb39d76a70dfd4bd59db1288021743503259e948f6b1a18",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7419
      }
     ]
    },
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/chatter",
     "dds_type": "std_msgs::msg::dds_::String_",
     "guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.14.04",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/listener",
     "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
     "process": "202",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/chatter",
     "ros_type": "std_msgs/msg/String",
     "type_hash": "RIHS01_df668c740482bbd48fb39d76a70dfd4bd59db1288021743503259e948f6b1a18",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7417
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7417
      }
     ]
    }
   ],
   "resent_datas": 0,
   "throughput_bytes_per_s": null,
   "topic": "/chatter",
   "type": "std_msgs/msg/String",
   "unmatched_reasons": [],
   "writers": [
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/chatter",
     "dds_type": "std_msgs::msg::dds_::String_",
     "guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.14.03",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/talker",
     "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
     "process": "201",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/chatter",
     "ros_type": "std_msgs/msg/String",
     "type_hash": "RIHS01_df668c740482bbd48fb39d76a70dfd4bd59db1288021743503259e948f6b1a18",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7415
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7415
      }
     ]
    }
   ]
  },
  {
   "dds_topic": "rt/parameter_events",
   "direction": "",
   "group": "",
   "is_ros_topic": true,
   "kind": "topic",
   "latency_s": null,
   "lost_packets": 0,
   "pairs": [
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7411
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 0.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [],
      "packets": 0,
      "packets_total": 0,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": []
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "intra-process",
      "no-traffic-observed",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/bounded_sub",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "intra-process"
     ],
     "transport": "SHM",
     "warnings": [
      "no-traffic-observed"
     ],
     "writer_guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/bounded_sub"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7413
     },
     "measured": {
      "available": true,
      "bytes": 8680.0,
      "bytes_total": 18908.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "",
        "bytes": 8680.0,
        "kind": "SHM",
        "packets": 70,
        "port": 7413
       }
      ],
      "packets": 70,
      "packets_total": 146,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "measured-shm-traffic",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/bounded_pub",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "measured-shm-traffic"
     ],
     "transport": "SHM",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/bounded_sub"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "127.0.0.1",
      "kind": "UDPv4",
      "multicast": false,
      "port": 7419
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 1528.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "127.0.0.1",
        "bytes": 0.0,
        "kind": "UDPv4",
        "packets": 0,
        "port": 7419
       }
      ],
      "packets": 0,
      "packets_total": 12,
      "reliability": {
       "acknacks": 1,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "UDPv4"
      ]
     },
     "problem_codes": [
      "common-udpv4-locator",
      "datasharing-disabled-writer",
      "measured-udpv4-traffic",
      "reader-no-shm-locator",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/listener_udp",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "reader-no-shm-locator",
      "common-udpv4-locator",
      "measured-udpv4-traffic"
     ],
     "transport": "UDPv4",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/bounded_sub"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7415
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 3564.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "",
        "bytes": 0.0,
        "kind": "SHM",
        "packets": 0,
        "port": 7415
       }
      ],
      "packets": 0,
      "packets_total": 18,
      "reliability": {
       "acknacks": 1,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "measured-shm-traffic",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/talker",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "measured-shm-traffic"
     ],
     "transport": "SHM",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/bounded_sub"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7417
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 4372.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "",
        "bytes": 0.0,
        "kind": "SHM",
        "packets": 0,
        "port": 7417
       }
      ],
      "packets": 0,
      "packets_total": 21,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "measured-shm-traffic",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/listener",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "measured-shm-traffic"
     ],
     "transport": "SHM",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/bounded_sub"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7411
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 1388.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "",
        "bytes": 0.0,
        "kind": "SHM",
        "packets": 0,
        "port": 7411
       }
      ],
      "packets": 0,
      "packets_total": 11,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "measured-shm-traffic",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/bounded_sub",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "measured-shm-traffic"
     ],
     "transport": "SHM",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/bounded_pub"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7413
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 0.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [],
      "packets": 0,
      "packets_total": 0,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": []
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "intra-process",
      "no-traffic-observed",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/bounded_pub",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "intra-process"
     ],
     "transport": "SHM",
     "warnings": [
      "no-traffic-observed"
     ],
     "writer_guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/bounded_pub"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "127.0.0.1",
      "kind": "UDPv4",
      "multicast": false,
      "port": 7419
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 1528.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "127.0.0.1",
        "bytes": 0.0,
        "kind": "UDPv4",
        "packets": 0,
        "port": 7419
       }
      ],
      "packets": 0,
      "packets_total": 12,
      "reliability": {
       "acknacks": 1,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "UDPv4"
      ]
     },
     "problem_codes": [
      "common-udpv4-locator",
      "datasharing-disabled-writer",
      "measured-udpv4-traffic",
      "reader-no-shm-locator",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/listener_udp",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "reader-no-shm-locator",
      "common-udpv4-locator",
      "measured-udpv4-traffic"
     ],
     "transport": "UDPv4",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/bounded_pub"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7415
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 1264.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "",
        "bytes": 0.0,
        "kind": "SHM",
        "packets": 0,
        "port": 7415
       }
      ],
      "packets": 0,
      "packets_total": 10,
      "reliability": {
       "acknacks": 1,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "measured-shm-traffic",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/talker",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "measured-shm-traffic"
     ],
     "transport": "SHM",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/bounded_pub"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7417
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 3916.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "",
        "bytes": 0.0,
        "kind": "SHM",
        "packets": 0,
        "port": 7417
       }
      ],
      "packets": 0,
      "packets_total": 18,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "measured-shm-traffic",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/listener",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "measured-shm-traffic"
     ],
     "transport": "SHM",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/bounded_pub"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "127.0.0.1",
      "kind": "UDPv4",
      "multicast": false,
      "port": 7411
     },
     "measured": {
      "available": true,
      "bytes": 248.0,
      "bytes_total": 4152.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "127.0.0.1",
        "bytes": 248.0,
        "kind": "UDPv4",
        "packets": 2,
        "port": 7411
       }
      ],
      "packets": 2,
      "packets_total": 19,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 1,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "UDPv4"
      ]
     },
     "problem_codes": [
      "common-udpv4-locator",
      "datasharing-disabled-writer",
      "measured-udpv4-traffic",
      "same-host-guid",
      "writer-no-shm-locator"
     ],
     "reader_guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/bounded_sub",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "writer-no-shm-locator",
      "common-udpv4-locator",
      "measured-udpv4-traffic"
     ],
     "transport": "UDPv4",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/listener_udp"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "127.0.0.1",
      "kind": "UDPv4",
      "multicast": false,
      "port": 7413
     },
     "measured": {
      "available": true,
      "bytes": 248.0,
      "bytes_total": 4152.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "127.0.0.1",
        "bytes": 248.0,
        "kind": "UDPv4",
        "packets": 2,
        "port": 7413
       }
      ],
      "packets": 2,
      "packets_total": 19,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 1,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "UDPv4"
      ]
     },
     "problem_codes": [
      "common-udpv4-locator",
      "datasharing-disabled-writer",
      "measured-udpv4-traffic",
      "same-host-guid",
      "writer-no-shm-locator"
     ],
     "reader_guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/bounded_pub",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "writer-no-shm-locator",
      "common-udpv4-locator",
      "measured-udpv4-traffic"
     ],
     "transport": "UDPv4",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/listener_udp"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "127.0.0.1",
      "kind": "UDPv4",
      "multicast": false,
      "port": 7419
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 0.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [],
      "packets": 0,
      "packets_total": 0,
      "reliability": {
       "acknacks": 1,
       "gaps": 0,
       "heartbeats": 1,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": []
     },
     "problem_codes": [
      "common-udpv4-locator",
      "datasharing-disabled-writer",
      "intra-process",
      "no-traffic-observed",
      "reader-no-shm-locator",
      "same-host-guid",
      "writer-no-shm-locator"
     ],
     "reader_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/listener_udp",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "writer-no-shm-locator",
      "reader-no-shm-locator",
      "common-udpv4-locator",
      "intra-process"
     ],
     "transport": "UDPv4",
     "warnings": [
      "no-traffic-observed"
     ],
     "writer_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/listener_udp"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "127.0.0.1",
      "kind": "UDPv4",
      "multicast": false,
      "port": 7415
     },
     "measured": {
      "available": true,
      "bytes": 496.0,
      "bytes_total": 3540.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "127.0.0.1",
        "bytes": 496.0,
        "kind": "UDPv4",
        "packets": 4,
        "port": 7415
       }
      ],
      "packets": 4,
      "packets_total": 22,
      "reliability": {
       "acknacks": 1,
       "gaps": 0,
       "heartbeats": 1,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "UDPv4"
      ]
     },
     "problem_codes": [
      "common-udpv4-locator",
      "datasharing-disabled-writer",
      "measured-udpv4-traffic",
      "same-host-guid",
      "writer-no-shm-locator"
     ],
     "reader_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/talker",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "writer-no-shm-locator",
      "common-udpv4-locator",
      "measured-udpv4-traffic"
     ],
     "transport": "UDPv4",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/listener_udp"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "127.0.0.1",
      "kind": "UDPv4",
      "multicast": false,
      "port": 7417
     },
     "measured": {
      "available": true,
      "bytes": 372.0,
      "bytes_total": 4276.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "127.0.0.1",
        "bytes": 372.0,
        "kind": "UDPv4",
        "packets": 3,
        "port": 7417
       }
      ],
      "packets": 3,
      "packets_total": 20,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 1,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "UDPv4"
      ]
     },
     "problem_codes": [
      "common-udpv4-locator",
      "datasharing-disabled-writer",
      "measured-udpv4-traffic",
      "same-host-guid",
      "writer-no-shm-locator"
     ],
     "reader_guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/listener",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "writer-no-shm-locator",
      "common-udpv4-locator",
      "measured-udpv4-traffic"
     ],
     "transport": "UDPv4",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/listener_udp"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7411
     },
     "measured": {
      "available": true,
      "bytes": 248.0,
      "bytes_total": 3952.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "",
        "bytes": 248.0,
        "kind": "SHM",
        "packets": 2,
        "port": 7411
       }
      ],
      "packets": 2,
      "packets_total": 19,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 1,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "measured-shm-traffic",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/bounded_sub",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "measured-shm-traffic"
     ],
     "transport": "SHM",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/talker"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7413
     },
     "measured": {
      "available": true,
      "bytes": 484.0,
      "bytes_total": 2740.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "",
        "bytes": 484.0,
        "kind": "SHM",
        "packets": 4,
        "port": 7413
       }
      ],
      "packets": 4,
      "packets_total": 16,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 1,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "measured-shm-traffic",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/bounded_pub",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "measured-shm-traffic"
     ],
     "transport": "SHM",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/talker"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "127.0.0.1",
      "kind": "UDPv4",
      "multicast": false,
      "port": 7419
     },
     "measured": {
      "available": true,
      "bytes": 1580.0,
      "bytes_total": 4044.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "127.0.0.1",
        "bytes": 1580.0,
        "kind": "UDPv4",
        "packets": 12,
        "port": 7419
       }
      ],
      "packets": 12,
      "packets_total": 31,
      "reliability": {
       "acknacks": 1,
       "gaps": 0,
       "heartbeats": 1,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "UDPv4"
      ]
     },
     "problem_codes": [
      "common-udpv4-locator",
      "datasharing-disabled-writer",
      "measured-udpv4-traffic",
      "reader-no-shm-locator",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/listener_udp",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "reader-no-shm-locator",
      "common-udpv4-locator",
      "measured-udpv4-traffic"
     ],
     "transport": "UDPv4",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/talker"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7415
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 0.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [],
      "packets": 0,
      "packets_total": 0,
      "reliability": {
       "acknacks": 1,
       "gaps": 0,
       "heartbeats": 1,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": []
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "intra-process",
      "no-traffic-observed",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/talker",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "intra-process"
     ],
     "transport": "SHM",
     "warnings": [
      "no-traffic-observed"
     ],
     "writer_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/talker"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7417
     },
     "measured": {
      "available": true,
      "bytes": 1828.0,
      "bytes_total": 5520.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "",
        "bytes": 1828.0,
        "kind": "SHM",
        "packets": 14,
        "port": 7417
       }
      ],
      "packets": 14,
      "packets_total": 37,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 1,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "measured-shm-traffic",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/listener",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "measured-shm-traffic"
     ],
     "transport": "SHM",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/talker"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7411
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 1640.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "",
        "bytes": 0.0,
        "kind": "SHM",
        "packets": 0,
        "port": 7411
       }
      ],
      "packets": 0,
      "packets_total": 13,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "measured-shm-traffic",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/bounded_sub",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "measured-shm-traffic"
     ],
     "transport": "SHM",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/listener"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7413
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 3448.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "",
        "bytes": 0.0,
        "kind": "SHM",
        "packets": 0,
        "port": 7413
       }
      ],
      "packets": 0,
      "packets_total": 17,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "measured-shm-traffic",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/bounded_pub",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "measured-shm-traffic"
     ],
     "transport": "SHM",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/listener"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "127.0.0.1",
      "kind": "UDPv4",
      "multicast": false,
      "port": 7419
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 1640.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "127.0.0.1",
        "bytes": 0.0,
        "kind": "UDPv4",
        "packets": 0,
        "port": 7419
       }
      ],
      "packets": 0,
      "packets_total": 13,
      "reliability": {
       "acknacks": 1,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "UDPv4"
      ]
     },
     "problem_codes": [
      "common-udpv4-locator",
      "datasharing-disabled-writer",
      "measured-udpv4-traffic",
      "reader-no-shm-locator",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/listener_udp",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "reader-no-shm-locator",
      "common-udpv4-locator",
      "measured-udpv4-traffic"
     ],
     "transport": "UDPv4",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/listener"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7415
     },
     "measured": {
      "available": true,
      "bytes": 372.0,
      "bytes_total": 2376.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [
       {
        "address": "",
        "bytes": 372.0,
        "kind": "SHM",
        "packets": 3,
        "port": 7415
       }
      ],
      "packets": 3,
      "packets_total": 19,
      "reliability": {
       "acknacks": 1,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": [
       "SHM"
      ]
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "measured-shm-traffic",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/talker",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "measured-shm-traffic"
     ],
     "transport": "SHM",
     "warnings": [],
     "writer_guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/listener"
    },
    {
     "confidence": "certain",
     "locator": {
      "address": "",
      "kind": "SHM",
      "multicast": false,
      "port": 7417
     },
     "measured": {
      "available": true,
      "bytes": 0.0,
      "bytes_total": 0.0,
      "data_submessages": 0,
      "delivered": false,
      "delivered_per_s": null,
      "delivered_per_s_lower_bound": false,
      "delivered_per_s_window_s": 8.027546845,
      "delivered_samples": 0,
      "latency_s": null,
      "locators": [],
      "packets": 0,
      "packets_total": 0,
      "reliability": {
       "acknacks": 0,
       "gaps": 0,
       "heartbeats": 0,
       "lost_packets": 0,
       "nackfrags": 0,
       "resent_datas": 0
      },
      "throughput_bytes_per_s": null,
      "transports": []
     },
     "problem_codes": [
      "both-shm-locators",
      "datasharing-disabled-writer",
      "intra-process",
      "no-traffic-observed",
      "same-host-guid"
     ],
     "reader_guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.11.04",
     "reader_host": "6dfc8fe8f981",
     "reader_node": "/listener",
     "reasons": [
      "same-host-guid",
      "datasharing-disabled-writer",
      "both-shm-locators",
      "intra-process"
     ],
     "transport": "SHM",
     "warnings": [
      "no-traffic-observed"
     ],
     "writer_guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.10.03",
     "writer_host": "6dfc8fe8f981",
     "writer_node": "/listener"
    }
   ],
   "readers": [
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/parameter_events",
     "dds_type": "rcl_interfaces::msg::dds_::ParameterEvent_",
     "guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.11.04",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/bounded_sub",
     "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
     "process": "198",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/parameter_events",
     "ros_type": "rcl_interfaces/msg/ParameterEvent",
     "type_hash": "RIHS01_043e627780fcad87a22d225bc2a037361dba713fca6a6b9f4b869a5aa0393204",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7411
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7411
      }
     ]
    },
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/parameter_events",
     "dds_type": "rcl_interfaces::msg::dds_::ParameterEvent_",
     "guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.11.04",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/bounded_pub",
     "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
     "process": "199",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/parameter_events",
     "ros_type": "rcl_interfaces/msg/ParameterEvent",
     "type_hash": "RIHS01_043e627780fcad87a22d225bc2a037361dba713fca6a6b9f4b869a5aa0393204",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7413
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7413
      }
     ]
    },
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/parameter_events",
     "dds_type": "rcl_interfaces::msg::dds_::ParameterEvent_",
     "guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.11.04",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/listener_udp",
     "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
     "process": "200",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/parameter_events",
     "ros_type": "rcl_interfaces/msg/ParameterEvent",
     "type_hash": "RIHS01_043e627780fcad87a22d225bc2a037361dba713fca6a6b9f4b869a5aa0393204",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7419
      }
     ]
    },
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/parameter_events",
     "dds_type": "rcl_interfaces::msg::dds_::ParameterEvent_",
     "guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.11.04",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/talker",
     "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
     "process": "201",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/parameter_events",
     "ros_type": "rcl_interfaces/msg/ParameterEvent",
     "type_hash": "RIHS01_043e627780fcad87a22d225bc2a037361dba713fca6a6b9f4b869a5aa0393204",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7415
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7415
      }
     ]
    },
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/parameter_events",
     "dds_type": "rcl_interfaces::msg::dds_::ParameterEvent_",
     "guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.11.04",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/listener",
     "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
     "process": "202",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/parameter_events",
     "ros_type": "rcl_interfaces/msg/ParameterEvent",
     "type_hash": "RIHS01_043e627780fcad87a22d225bc2a037361dba713fca6a6b9f4b869a5aa0393204",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7417
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7417
      }
     ]
    }
   ],
   "resent_datas": 0,
   "throughput_bytes_per_s": null,
   "topic": "/parameter_events",
   "type": "rcl_interfaces/msg/ParameterEvent",
   "unmatched_reasons": [],
   "writers": [
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/parameter_events",
     "dds_type": "rcl_interfaces::msg::dds_::ParameterEvent_",
     "guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.10.03",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/bounded_sub",
     "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
     "process": "198",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/parameter_events",
     "ros_type": "rcl_interfaces/msg/ParameterEvent",
     "type_hash": "RIHS01_043e627780fcad87a22d225bc2a037361dba713fca6a6b9f4b869a5aa0393204",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7411
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7411
      }
     ]
    },
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/parameter_events",
     "dds_type": "rcl_interfaces::msg::dds_::ParameterEvent_",
     "guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.10.03",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/bounded_pub",
     "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
     "process": "199",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/parameter_events",
     "ros_type": "rcl_interfaces/msg/ParameterEvent",
     "type_hash": "RIHS01_043e627780fcad87a22d225bc2a037361dba713fca6a6b9f4b869a5aa0393204",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7413
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7413
      }
     ]
    },
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/parameter_events",
     "dds_type": "rcl_interfaces::msg::dds_::ParameterEvent_",
     "guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.10.03",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/listener_udp",
     "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
     "process": "200",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/parameter_events",
     "ros_type": "rcl_interfaces/msg/ParameterEvent",
     "type_hash": "RIHS01_043e627780fcad87a22d225bc2a037361dba713fca6a6b9f4b869a5aa0393204",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7419
      }
     ]
    },
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/parameter_events",
     "dds_type": "rcl_interfaces::msg::dds_::ParameterEvent_",
     "guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.10.03",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/talker",
     "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
     "process": "201",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/parameter_events",
     "ros_type": "rcl_interfaces/msg/ParameterEvent",
     "type_hash": "RIHS01_043e627780fcad87a22d225bc2a037361dba713fca6a6b9f4b869a5aa0393204",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7415
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7415
      }
     ]
    },
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/parameter_events",
     "dds_type": "rcl_interfaces::msg::dds_::ParameterEvent_",
     "guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.10.03",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/listener",
     "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
     "process": "202",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "VOLATILE",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/parameter_events",
     "ros_type": "rcl_interfaces/msg/ParameterEvent",
     "type_hash": "RIHS01_043e627780fcad87a22d225bc2a037361dba713fca6a6b9f4b869a5aa0393204",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7417
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7417
      }
     ]
    }
   ]
  },
  {
   "dds_topic": "rt/rosout",
   "direction": "",
   "group": "",
   "is_ros_topic": true,
   "kind": "topic",
   "latency_s": null,
   "lost_packets": null,
   "pairs": [],
   "readers": [],
   "resent_datas": null,
   "throughput_bytes_per_s": null,
   "topic": "/rosout",
   "type": "rcl_interfaces/msg/Log",
   "unmatched_reasons": [
    "no-matching-reader"
   ],
   "writers": [
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/rosout",
     "dds_type": "rcl_interfaces::msg::dds_::Log_",
     "guid": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00|00.00.03.03",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/bounded_sub",
     "participant_guid_prefix": "01.0f.40.ec.c6.00.4b.a1.00.00.00.00",
     "process": "198",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "TRANSIENT_LOCAL",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/rosout",
     "ros_type": "rcl_interfaces/msg/Log",
     "type_hash": "RIHS01_e28ce254ca8abc06abf92773b74602cdbf116ed34fbaf294fb9f81da9f318eac",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7411
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7411
      }
     ]
    },
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/rosout",
     "dds_type": "rcl_interfaces::msg::dds_::Log_",
     "guid": "01.0f.40.ec.c7.00.27.5b.00.00.00.00|00.00.03.03",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/bounded_pub",
     "participant_guid_prefix": "01.0f.40.ec.c7.00.27.5b.00.00.00.00",
     "process": "199",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "TRANSIENT_LOCAL",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/rosout",
     "ros_type": "rcl_interfaces/msg/Log",
     "type_hash": "RIHS01_e28ce254ca8abc06abf92773b74602cdbf116ed34fbaf294fb9f81da9f318eac",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7413
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7413
      }
     ]
    },
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/rosout",
     "dds_type": "rcl_interfaces::msg::dds_::Log_",
     "guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.03.03",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/listener_udp",
     "participant_guid_prefix": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00",
     "process": "200",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "TRANSIENT_LOCAL",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/rosout",
     "ros_type": "rcl_interfaces/msg/Log",
     "type_hash": "RIHS01_e28ce254ca8abc06abf92773b74602cdbf116ed34fbaf294fb9f81da9f318eac",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7419
      }
     ]
    },
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/rosout",
     "dds_type": "rcl_interfaces::msg::dds_::Log_",
     "guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.03.03",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/talker",
     "participant_guid_prefix": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00",
     "process": "201",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "TRANSIENT_LOCAL",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/rosout",
     "ros_type": "rcl_interfaces/msg/Log",
     "type_hash": "RIHS01_e28ce254ca8abc06abf92773b74602cdbf116ed34fbaf294fb9f81da9f318eac",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7415
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7415
      }
     ]
    },
    {
     "datasharing_history_bytes": null,
     "datasharing_segment_visibility": "unprobed",
     "dds_topic": "rt/rosout",
     "dds_type": "rcl_interfaces::msg::dds_::Log_",
     "guid": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00|00.00.03.03",
     "host": "6dfc8fe8f981",
     "host_id": "010f40ec",
     "host_name": "6dfc8fe8f981:15782119648349519872",
     "multicast_locators": [],
     "node": "/listener",
     "participant_guid_prefix": "01.0f.40.ec.ca.00.f8.d0.00.00.00.00",
     "process": "202",
     "qos": {
      "data_sharing": "OFF",
      "data_sharing_domain_ids": [],
      "deadline_s": null,
      "durability": "TRANSIENT_LOCAL",
      "liveliness": "AUTOMATIC",
      "liveliness_lease_s": null,
      "ownership": "SHARED",
      "partitions": [],
      "reliability": "RELIABLE"
     },
     "ros_topic": "/rosout",
     "ros_type": "rcl_interfaces/msg/Log",
     "type_hash": "RIHS01_e28ce254ca8abc06abf92773b74602cdbf116ed34fbaf294fb9f81da9f318eac",
     "type_information_hash": "",
     "type_information_minimal_hash": "",
     "unicast_locators": [
      {
       "address": "",
       "kind": "SHM",
       "port": 7417
      },
      {
       "address": "127.0.0.1",
       "kind": "UDPv4",
       "port": 7417
      }
     ]
    }
   ]
  }
 ]
};
