# 予測の精度 {#prediction-accuracy}
> 英語版が正です。この文書は 2026-12-13 時点の英語版に対応しています。
discovery から予測した transport が、実際にデータを運んだ transport とどのくらい一致するか
([#500](https://github.com/atinfinity/fastdds_transport_viz/issues/500))。ツールを `--stats` 付きで
1 回実行し、その 1 つの文書から予測を復元して、文書内の実測 (`measured.transports`、
[実測 transport](statistics.ja.md) を参照) と突き合わせます。12 構成のうち実行した 11 構成 (`easy_mode_tcp` はスキップ) を Jazzy で動かした結果、
**検証できた participant 対 159 件はすべて一致しました (159 / 159)**。この数字が何を表し、
何を表さないかを、表のあとに書きます。

## 結果 {#result}

2026-12-10、ROS 2 Jazzy、Fast DDS 2.14.x、x86_64 のホスト 1 台 (各構成のコンテナはこのホストを共有)。
構成は `docs/data/accuracy/` の文書で、数値は `scripts/accuracy_report.py --baseline` の出力です。

| 構成 | participant 対: match / mismatch / unverifiable | ペア: match / mismatch / unverifiable |
|---|---|---|
| `stats_multi_container` (UDPv4、ブリッジのコンテナ) | 2 / 0 / 2 | 3 / 0 / 2 |
| `stats_loss_multi_container_listener`、`_talker` (UDPv4、`tc netem` で損失) | 各 1 / 0 / 1 | 各 2 / 0 / 1 |
| `rate_stats_10`、`_100`、`_1000` (SHM、プロセス内、data-sharing) | 各 20 / 0 / 5 | 各 22 / 0 / 6 |
| `hostnet_shm` (SHM、ホストネットワーク) | 2 / 0 / 2 | 3 / 0 / 2 |
| `hostnet_split_stats` (SHM、IPC 名前空間を分離) | 0 / 0 / 2 | 0 / 0 / 2 |
| `large_data_tcp` (`LARGE_DATA`、TCPv4) | 2 / 0 / 2 | 3 / 0 / 2 |
| `whitelist` (インターフェースのホワイトリスト、UDPv4) | 1 / 0 / 1 | 2 / 0 / 1 |
| `udpv6_multi_container` (UDPv6) | 2 / 0 / 2 | 3 / 0 / 2 |
| `scale_split` (10 プロセス x 100 トピックを 2 コンテナに分割) | 70 / 0 / 30 | 378 / 0 / 122 |
| `nav2_tb3` (Nav2 + TurtleBot3、Gazebo ヘッドレス、1 コンテナ) | 6 / 0 / 6 | 83 / 0 / 1112 |
| `moveit_panda` (MoveIt 2 Panda デモ、1 コンテナ) | 12 / 0 / 4 | 104 / 0 / 49 |
| **合計** | **159 / 0 / 68** | **649 / 0 / 1314** |

- **一致率: participant 対で 159 / 159 = 100 %、ペアで 649 / 649 = 100 %。** 分母は検証できた
  ペアのみで、unverifiable は含みません。
- **10 構成** に、検証可能な participant 対が 1 件以上あります。`hostnet_split_stats` は 0 件です。
  名前空間をまたぐペアは `NONE` (一致し得ないので設計上除外) で、残りはプロセス内のペアでした。
  `easy_mode_tcp` は実行していません (Easy Mode は Kilted 以降が必要)。
- **mismatch は 0 件。** 不一致の一覧は空なので、1 行ずつ説明するものがありません。
  `measured-locator-mismatch` (transport の種類は合っていて locator だけ違う。match として数え、別列に出す)
  も 0 件でした。
- **復元は正しい。** `--baseline` で、`--stats` の文書から復元した予測が、`--stats` なしの実行の
  transport と、全文書の 1547 キー (トピック、writer ノード、reader ノード) で一致しました。差分は 0 件です。
- 一致は `SHM` だけではありません。649 ペアの予測は `SHM` 371、`UDPv4` 269、`UDPv6` 3、`TCPv4` 3、
  `DATA_SHARING` 3 でした。

## 数え方 {#how-it-is-counted}

`scripts/accuracy_report.py` は `--json --stats` の文書を読み、予測の transport が `NONE` でない
すべてのペアを分類します。

- **match:** 予測が `measured.transports` に含まれる、または `datasharing-confirmed-*`。予測はペアの
  `transport` ですが、警告 `datasharing-not-used` のあるペアは `DATA_SHARING` を予測していたものとして扱います
  (実測の判定がこの 1 つの場合だけ `transport` を上書きするので、レポートが元に戻します)。
- **mismatch:** `measured-transport-mismatch`、`datasharing-not-used`、または実測の transport が予測を含まない。
- **unverifiable:** 比較するものがない。[下記](#what-unverifiable-means)。
予測が `NONE` のペアは除外するため、`NONE` の予測が外れたケース (例: `shm-ipc-namespace-split-but-delivered`、欠落すると予測したのにデータが届いた) は、このレポートでは測れません。

見出しの単位は **participant 対** です。statistics は participant ごとに記録される
([粒度](statistics.ja.md#granularity)) ため、ある writer の participant とある reader の participant の間のペア
(`rosout`、`parameter_events` など) は、複数ではなく 1 回の観測です。participant 対は、対内のペアに
mismatch が 1 つでもあれば mismatch、なければ match が 1 つでもあれば match、それ以外は unverifiable です。
ペア単位の率も並べて出しますが、`/rosout` などを何度も数えるので件数が大きくなるだけです。

## unverifiable の意味 {#what-unverifiable-means}

unverifiable は、実測では判定できないペアです。隠れた失敗でも成功でもなく、率の外にあります。
1314 ペア (participant 対では 68) が該当します。

| 理由 | ペア数 | 比較できない理由 |
|---|---|---|
| `intra-process` | 1107 | writer と reader が同じプロセスにあり、transport にサンプルを出さないので、パケットカウンタが動きません ([プロセス内のペア](statistics.ja.md#intra-process-pairs))。大半は `nav2_tb3` (1017) で、21 個の composed ノードが 1 つの participant を共有しています。 |
| `stats-writer-instance-limit-suspected` | 151 (`scale_split` 112、`nav2_tb3` 39) | Fast DDS 2.14 は statistics の writer ごとに 10 インスタンスまでで、それより多くの locator と通信するノードは超過分を報告しなくなります。そのため通信が見えないことが何も証明しません ([10 インスタンスの上限](pitfalls.ja.md#unmeasured-pairs-the-10-instance-limit))。 |
| `no-traffic-observed` | 56 (`nav2_tb3`) | 観測の間にパケットも配信も見えませんでした。トピックごとの分析はしていません。 |

participant 対は、対内に検証可能なペアが 1 つもなければ unverifiable です。

## この数字が表さないこと {#what-the-number-does-not-say}

100 % は結果であって証明ではありません。次の限界を踏まえて読んでください。

- **participant 粒度。** 実測は participant 対に属し、トピックには属しません。同じ 2 つの participant の間で
  2 つのトピックが別の transport を使っていても、カウンタは 1 つで両方を覆うため、外れた予測が他方に
  隠れる可能性があります。見出しの単位は、繰り返しのペアで率が水増しされないよう選んだものですが、
  同時に独立した観測が 649 ではなく 159 であることも意味します。
- **unverifiable は検証済みではない。** 1314 ペア (全体の約 3 分の 2、Nav2 のほぼすべて) は確かめられていません。
  この率は、残りのペアについてのみ言えることです。
- **ホスト 1 台。** すべて x86_64 の 1 台で実行し、2 台目のホストの代わりに Docker のブリッジネットワークを
  使っています。物理的に別の 2 台はこの実行に含まれません。Wi-Fi で行った
  [以前の検証](verification-log.md#verification-results) (英語) が、個別にそこを確かめています。
- **Jazzy のみ。** Fast DDS 2.14.x です。Kilted、Lyrical、Rolling (Fast DDS 3.x)、Humble
  (statistics モジュールなし)、Easy Mode は対象外です。
- **構成は私たちが選んだ。** ツールが予測するために作られた transport と状況に、Nav2、MoveIt 2、1000 トピックの
  負荷を加えたものです。ROS 2 のシステムから無作為に選んだ標本ではなく、想定していない構成は含まれません。
- **予測と実測は同じツールから出ている。** 実測は Fast DDS の statistics モジュールの報告で、それが誤っていれば
  比較も誤ります。

## 再現手順 {#reproduce}

Docker ホストで実行します (CI では実行しません)。`--no-build` を付けない限りワークスペースをビルドします。

```
scripts/accuracy_collect.sh -o docs/data/accuracy          # 全構成。-l で一覧
python3 scripts/accuracy_report.py --baseline docs/data/accuracy/*.viz.json.gz
```

`accuracy_collect.sh` は各構成を `--stats` 付きとなしで 1 回ずつ実行し、`<name>.viz.json.gz` と
`<name>.nostats.viz.json.gz` を書きます。compose のプロジェクト名は `ftv-v2` で、他のプロジェクトには触れません。
`accuracy_report.py` は ROS 不要で、上の表を Markdown で出力します。`--csv FILE` で CSV も書き、
`--baseline` は各文書の隣にある `--stats` なしの実行と比較します。終了コードは、0、文書が読めない・baseline に差分が
あれば 1、使い方の誤りは 2。ロジックは CI で実行する `python3 scripts/test_accuracy_report.py` が検証し、
データの再採取は CI では行いません。
