# 症状から引く {#troubleshooting-by-symptom}

> 英語版が正です。この文書は 2026-12-13 時点の英語版に対応しています。

<!-- test_decision は、各節 ({#anchor}) の表の行の 2 列目にあるバッククォートの語だけを読む。
     `ros2 transport codes` のコードは、少なくとも 1 回は現れること。 -->

症状から探し、ツールが表示したコードを引いてください。コードは `ros2 transport --explain` で
分かり、各コードの文言は `ros2 transport codes` で読めます。「行き先」の列は、扱っている節か設定を指します。
再現手順のある事例は[よくある落とし穴](pitfalls.ja.md)にあります。全コードの説明と対処は[理由コード](reason-codes.ja.md)にあります。

## SHM のはずが UDP になる {#shm-not-used}

| ツールの表示 | コード | 行き先 |
|---|---|---|
| ノード間で IPC 名前空間が異なる | `shm-ipc-namespace-split`, `shm-ipc-namespace-split-but-delivered`, `shm-ipc-namespace-split-but-non-shm-traffic` | [コンテナ](pitfalls.ja.md#containers-without-a-shared-ipc-namespace) |
| SHM のポートが見えない、または衝突している | `shm-port-collision`, `shm-reader-port-not-visible`, `shm-writer-port-not-visible`, `shm-not-visible` | [コンテナ](pitfalls.ja.md#containers-without-a-shared-ipc-namespace) |
| 片側に SHM の locator がない | `writer-no-shm-locator`, `reader-no-shm-locator` | `FASTDDS_BUILTIN_TRANSPORTS` |
| data-sharing のセグメントが見えない | `datasharing-reader-segment-not-visible`, `datasharing-writer-segment-not-visible` | [data-sharing のページ](data-sharing.ja.md) |
| /dev/shm に残ったファイル | `shm-stale-files`, `shm-nearly-full` | [残ったファイル](pitfalls.ja.md#stale-files-of-killed-nodes) |
| 実測の transport が予測と違う | `measured-transport-mismatch` | [statistics のページ](statistics.ja.md) |

## コンテナ間で遅い {#slow-in-docker}

Docker と Kubernetes の構成ごとの結果は[コンテナと Kubernetes](containers.ja.md)にあります。

| ツールの表示 | コード | 行き先 |
|---|---|---|
| 同じマシンなのに UDP | `different-host`, `common-udpv4-locator`, `common-udpv6-locator`, `measured-udpv4-traffic`, `measured-udpv6-traffic` | [コンテナ](pitfalls.ja.md#containers-without-a-shared-ipc-namespace) |
| ホストが ID では同一、アドレスでは別と判定される | `host-id-match-but-ip-differs` | [コンテナ](pitfalls.ja.md#containers-without-a-shared-ipc-namespace) |

## 両方のノードが動いているのに何も届かない {#no-data}

| ツールの表示 | コード | 行き先 |
|---|---|---|
| 両側の QoS が合わない | `qos-incompatible`, `qos-incompatible-reliability`, `qos-incompatible-durability`, `qos-incompatible-deadline`, `qos-incompatible-liveliness`, `qos-incompatible-ownership`, `qos-incompatible-partition`, `qos-incompatible-but-delivered` | [QoS](pitfalls.ja.md#qos-that-does-not-match) |
| topic に writer しかない、または reader しかない | `no-matching-writer`, `no-matching-reader` | [QoS](pitfalls.ja.md#qos-that-does-not-match) |
| 型名やハッシュが違う | `type-name-mismatch`, `type-name-mismatch-but-delivered`, `type-hash-mismatch`, `type-information-mismatch`, `type-information-mismatch-but-delivered` | [仕組み](how-it-works.ja.md#decision-rules) |
| 共通の transport がない | `no-common-transport` | [仕組み](how-it-works.ja.md#decision-rules) |
| インターフェースのホワイトリストがどれにも一致しない | `interface-whitelist-unknown` | [ホワイトリスト](pitfalls.ja.md#an-interface-whitelist-entry-that-matches-nothing) |
| 通信が観測されない | `no-traffic-observed` | 観測中に writer に publish させる、または `--timeout` を延ばす |
| コンテナ間でサンプルが失われる | `shm-ipc-namespace-split` | [コンテナ](pitfalls.ja.md#containers-without-a-shared-ipc-namespace) |

## 1 台では動くのに、ホストをまたぐと動かない {#works-on-one-host-not-across}

| ツールの表示 | コード | 行き先 |
|---|---|---|
| 両側が別のホストと判定される | `different-host`, `shm-locators-ignored-across-hosts` | [コンテナ](pitfalls.ja.md#containers-without-a-shared-ipc-namespace) |
| 共通なのが IPv6 か TCP の locator だけ | `remote-udpv6-only`, `common-tcpv4-locator`, `common-tcpv6-locator` | [仕組み](how-it-works.ja.md#hosts-and-addresses) |
| マルチホームのホストで別のインターフェースが使われた | `measured-locator-mismatch` | [ホワイトリスト](pitfalls.ja.md#an-interface-whitelist-entry-that-matches-nothing) |
| マルチキャストが届かない | `multicast-unavailable`, `discovery-multicast-over-wifi` | [discovery](pitfalls.ja.md#when-discovery-is-the-load) |
| ホワイトリストがインターフェースを除外している | `interface-whitelist-unknown` | [ホワイトリスト](pitfalls.ja.md#an-interface-whitelist-entry-that-matches-nothing) |

## 大きなメッセージが遅れる、または届かない {#large-messages-late}

| ツールの表示 | コード | 行き先 |
|---|---|---|
| 回線でパケットが落ちる | `rtps-packets-lost`, `udp-fragmentation-heavy` | [パケットを落とす回線](pitfalls.ja.md#large-messages-over-a-lossy-link) |
| カーネルが UDP やフラグメントを落とす | `udp-receive-buffer-overflow`, `ip-reassembly-failed`, `socket-buffer-too-small`, `host-counters-unreadable` | [受信バッファ](pitfalls.ja.md#a-receive-buffer-that-overflows) |
| レイテンシがクロックのずれかもしれない | `latency-clock-skew-suspected` | [statistics のページ](statistics.ja.md) |

## data-sharing のはずが使われない {#data-sharing-not-used}

| ツールの表示 | コード | 行き先 |
|---|---|---|
| data-sharing が無効、または型が unbounded | `datasharing-disabled-writer`, `datasharing-disabled-reader`, `type-unbounded` | [Data-sharing](pitfalls.ja.md#data-sharing-expected-shm-shown) |
| QoS やドメイン ID で決まる | `datasharing-qos-unknown`, `datasharing-qos-enabled-both`, `datasharing-domain-ids-match`, `datasharing-domain-ids-unknown`, `datasharing-domain-ids-mismatch` | [data-sharing のページ](data-sharing.ja.md) |
| 実測の通信で予測を確かめた | `datasharing-unverified-by-traffic`, `datasharing-confirmed-no-traffic`, `datasharing-confirmed-no-data-submessages`, `datasharing-ambiguous-mixed-readers`, `datasharing-data-submessages-sent`, `datasharing-not-used`, `datasharing-ambiguous-participant-traffic`, `datasharing-no-delivery-observed` | [Data-sharing](pitfalls.ja.md#data-sharing-expected-shm-shown) |
| 両ノードが同じプロセスにある | `intra-process` | [仕組み](how-it-works.ja.md#intra-process-delivery) |

## 計測できない {#stats-missing}

| ツールの表示 | コード | 行き先 |
|---|---|---|
| writer が 10 インスタンスの上限に達した | `stats-writer-instance-limit-suspected` | [インスタンスの上限](pitfalls.ja.md#unmeasured-pairs-the-10-instance-limit) |
| writer が statistics を出していない | `stats-not-enabled-on-writer` | `FASTDDS_STATISTICS` |
| writer のカウンタが遅れて届く | `rtps-sent-absent` | [カウンタの停滞](statistics.ja.md#pitfall-stalled-counters-on-fast-dds-36)、`config/statistics.xml` |
| 届いているのに通信が実測されない | `delivered-without-measured-traffic`, `stats-samples-lost` | [statistics のページ](statistics.ja.md) |

## discovery が負荷になっている {#discovery-load}

| ツールの表示 | コード | 行き先 |
|---|---|---|
| participant が多い、または通信の大半が discovery | `discovery-participants-high`, `discovery-traffic-dominant` | [discovery](pitfalls.ja.md#when-discovery-is-the-load) |
| 無線インターフェースでのマルチキャスト discovery | `discovery-multicast-over-wifi` | [discovery](pitfalls.ja.md#when-discovery-is-the-load) |

## 正常な状態と計測された事実 {#normal-and-informational}

| ツールの表示 | コード | 行き先 |
|---|---|---|
| 同じホストで、transport が決まる | `same-host-guid`, `both-shm-locators` | [仕組み](how-it-works.ja.md#decision-rules) |
| transport 上の通信が実測された | `measured-udpv4-traffic`, `measured-udpv6-traffic`, `measured-tcpv4-traffic`, `measured-tcpv6-traffic`, `measured-shm-traffic`, `measured-unknown-traffic` | [仕組み](how-it-works.ja.md) |
| rmw のバッファ付随 topic | `buffer-companion`, `buffer-companion-folded`, `buffer-companion-unmatched` | [仕組み](how-it-works.ja.md#native-buffer-companion-topics) |
| Humble では片側の SHM locator しか見えない | `same-host-locators-hidden`, `local-locators-hidden` | [Fast DDS 2.6](how-it-works.ja.md#fast-dds-26-ros-2-humble) |
| ホストの違いをアドレスだけで判断した (DDS Security) | `host-inferred-from-addresses` | [仕組み](how-it-works.ja.md#hosts-under-dds-security) |
| 型名は違うが型は同じ | `type-names-differ-same-type` | [仕組み](how-it-works.ja.md#decision-rules) |
| what-if の実行 | `whatif-setting` | [コマンドライン](cli.ja.md#whatif-predict-a-setting) |
