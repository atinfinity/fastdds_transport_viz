# よくある落とし穴 {#common-pitfalls}

> 英語版が正です。この文書は 2026-12-13 時点の英語版に対応しています。

「ROS 2 が動かない」ように見える 8 つの問題を、症状から引けるようにまとめました。各節では、再現手順、
ツールの表示、対処、直ったことの確認方法を示します。ツールがどう判定しているかは
[仕組み](how-it-works.ja.md)、各コードの説明は `ros2 transport codes` を参照してください。理由コードから探すときは
[症状から引く](troubleshooting.ja.md) を参照してください。

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    ROOT["見えている症状"]
    Q1["何も届かない"]
    Q2["大きなメッセージが<br/>遅れる、または届かない"]
    Q3["表や --stats の結果が<br/>期待より少ない、<br/>または期待と違う"]
    Q4["/dev/shm が埋まる"]
    S1["コンテナ"]
    S1B["コンテナ"]
    S2["QoS"]
    S3["ホワイトリスト"]
    S4["パケットを落とす回線"]
    S5["受信バッファ"]
    S6["インスタンスの上限"]
    S7["Data-sharing"]
    S8["残ったファイル"]
    ROOT --> Q1
    ROOT --> Q2
    ROOT --> Q3
    ROOT --> Q4
    Q1 --> S1
    Q1 --> S2
    Q1 --> S3
    Q2 -->|"Wi-Fi 越し"| S4
    Q2 -->|"同じマシンの UDP"| S5
    Q3 -->|"2 つのコンテナが<br/>UDP を使う"| S1B
    Q3 -->|"--stats で一部のペアが<br/>実測されない"| S6
    Q3 -->|"data-sharing のはずが<br/>SHM と表示される"| S7
    Q4 -->|"クラッシュしたノードの<br/>ファイル"| S8
```

| 症状 | 節 |
|---|---|
| 同じマシンの 2 つのコンテナが UDP で通信する、または listener に何も届かない | [コンテナ](#containers-without-a-shared-ipc-namespace) |
| 両方のノードが動いているのに何も届かない | [QoS](#qos-that-does-not-match) |
| Wi-Fi 越しの大きなメッセージが遅れる、または届かない | [パケットを落とす回線](#large-messages-over-a-lossy-link) |
| 同じマシンの UDP でも、大きなメッセージが遅れる、または届かない | [受信バッファ](#a-receive-buffer-that-overflows) |
| プロファイルでインターフェースのホワイトリストを使うノードに何も届かない、または `All whitelist interfaces were filtered out` が出る | [ホワイトリスト](#an-interface-whitelist-entry-that-matches-nothing) |
| `--stats` で一部のペアが実測されない | [インスタンスの上限](#unmeasured-pairs-the-10-instance-limit) |
| data-sharing のはずなのに `SHM` と表示される | [Data-sharing](#data-sharing-expected-shm-shown) |
| クラッシュしたノードのファイルで `/dev/shm` が埋まっていく | [残ったファイル](#stale-files-of-killed-nodes) |

9 つ目の節は [discovery](#when-discovery-is-the-load) についてです。participant の数を数えるコードが 1 つあり、
もう 1 つは、測った通信の大半が discovery であることを知らせます。3 つ目は、このホストのノードが無線インターフェースで
マルチキャストの discovery を使っていることを知らせます。

QoS、受信バッファ、インスタンスの上限、data-sharing、残ったファイルの各節の出力は、2026-11-30 に `ros:jazzy`
コンテナ (Fast DDS 2.14.6、x86_64) で、このリポジトリをビルドして採取したものです。`...` は省略した部分です。
`type-unbounded` ([#251](https://github.com/atinfinity/fastdds_transport_viz/issues/251)) の追加後に採取したのは受信バッファと data-sharing の節だけです。
ほかの節でも、文字列を含む型のペアには、今のツールはこのコードも表示します。
`REASON` のコードは [#281](https://github.com/atinfinity/fastdds_transport_viz/issues/281) 以降の表示順に並べ替えてあり、
[`--wide`](cli.ja.md#the-reason-column) と同じく省略していません。
各節は、このパッケージを source した新しいシェルで、ほかの ROS 2 ノードがいないコンテナで実行してください
(`pkill -f` はコマンドラインが一致するプロセスをすべて止めます)。**コンテナとパケットを落とす回線の 2 節は、
このページのためには再現していません**。複数のコンテナやパケットを落とすネットワークが必要なので、代わりに記録済みの検証を示します。

## IPC 名前空間を共有しないコンテナ {#containers-without-a-shared-ipc-namespace}

**症状:** 同じマシンの 2 つのコンテナのノードが、共有メモリではなく UDP で通信する。または、両方に
`--network host` を付けると、互いに discovery はできるのに何も届かない。

<!-- keep in sync with the text below -->
![同じマシン上の 3 つのコンテナ構成。bridge ネットワークでは、各コンテナが専用のネットワークと /dev/shm を持ち、ペアは UDPv4 になる。--network host だけでは、ネットワークは共有されるが /dev/shm は共有されず、サンプルはすべて失われる。--network host --ipc host ではどちらも共有される。](images/container-namespaces.ja.svg)

Docker は既定でネットワーク名前空間と IPC 名前空間 (`/dev/shm`) の両方を分離します。2 つの場合で見え方が違います。

| コンテナ | transport | コード |
|---|---|---|
| ブリッジネットワーク (既定) | `UDPv4` | `different-host`。3 つ目のコンテナのツールからは `shm-not-visible` も |
| `--network host` で IPC 名前空間は別々 | `NONE`: Fast DDS は SHM を選び、サンプルはすべて失われる | `shm-ipc-namespace-split` (error)。ここでの根拠は `shm-port-collision` |

他の組み合わせ (1 つのコンテナ、`--ipc=host`、`container:` 名前空間、Kubernetes の Pod) は [Docker と Kubernetes の構成](containers.ja.md#docker-and-kubernetes-configurations)にあります。

**理由:** Fast DDS は 3.5 より前、statistics の DataWriter を既定のリソース上限 (10 インスタンス) で作ります
(Jazzy の 2.14。Humble の 2.6 のバイナリには statistics モジュールがありません)。
`RTPS_SENT` は宛先 locator ごとにキーが付くので、10 を超える locator と通信するノード (相手が
数個あれば足ります。相手ごとに metatraffic、ユーザーデータ、SHM の locator があるため) は、
超過分を黙って報告しなくなります。ツールはこれを `!stats-writer-instance-limit-suspected` で
示します。

Fast DDS 3.5 で既定の上限は無制限になりました。Lyrical と Rolling (3.6) では、インスタンス上限の
ためにはプロファイルは不要です (別の理由で必要です。
[落とし穴: Fast DDS 3.6 でカウンターが止まる](statistics.ja.md#pitfall-stalled-counters-on-fast-dds-36)を
参照)。reader 宛ての
トラフィックが無いペアには、代わりに `delivered-without-measured-traffic` か `no-traffic-observed`
が付きます。判定はツールをビルドした Fast DDS で決まるので、Lyrical でビルドしたツールで Jazzy の
ノードを観測するときや、自分のプロファイルで `max_instances` を再び設定したときは、上限に気付けません。

**再現:** リポジトリのチェックアウトから、Docker ホスト上で実行します (スクリプトは先に開発用イメージとワークスペースをビルドします)。

```
scripts/integration_test.sh multi_container       # bridge: services talker, listener
scripts/integration_test.sh hostnet_split_shm     # services talker_hostnet_split, listener_hostnet_split
```

そのあとで 2 つ目を自分で見るには、`docker compose up -d talker_hostnet_split listener_hostnet_split` でノードを起動し、
`docker compose run --rm hostnet ros2 run fastdds_transport_viz transport_viz -v` でツールを実行します。
ノードは `docker compose rm -sf talker_hostnet_split listener_hostnet_split` で削除します。
どちらのシナリオも、このページのためには実行していません。記録済みの実行は、[検証ログ](verification-log.md#verification-results) (英語) の
2026-09-05 (`multi_container`)、2026-09-06 (`shm-not-visible`)、2026-09-13 (`hostnet_split_shm`) の行です。

**ツールの表示:** 次は、リポジトリにコミットされているサンプルに対する `doctor` です。`hostnet_split_shm` シナリオ (Jazzy) の
`--json` 文書で、2026-09-19 に採取されたものです。実行中のノードの観測ではありません。

```
ros2 transport doctor web/sample/shm_split.json
```

```
transport_viz doctor: 1 error, 0 warnings (5 pairs, 3 topics)

error    shm-ipc-namespace-split  3 pairs on 2 topics
         /chatter, /parameter_events
         fix: Put both nodes in one IPC namespace (ipc: host on both containers, or the same container), or disable SHM and data-sharing on one side (FASTDDS_BUILTIN_TRANSPORTS=UDPv4 on Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+, or an XML transport profile, and data_sharing OFF in its QoS profile).
info     6 codes on 5 pairs (see list -v --explain)
for configuration to apply: transport_viz advise
measurement not enabled (run with --stats)
```

ブリッジの場合はエラーではありません。`different-host` と `shm-not-visible` は情報 (info) です。

**対処:** 両方のコンテナを `--network host --ipc host` (Compose では `network_mode: host` と `ipc: host`) で起動します。
これは隔離を手放す設定で、コンテナはホストのネットワークと `/dev/shm` を、ホスト上のすべてのプロセスと共有します。
IPC 名前空間の分断については、`ros2 transport advise` がこのオプション、Compose のキー、片側の SHM を無効にする代替案を、
それぞれの副作用とともに出します。ツールも同じオプションで実行してください。

**詳細:** [IPC 名前空間の分断](containers.ja.md#split-ipc-namespaces)、
[ノードと同じ場所で実行する](how-it-works.ja.md#run-it-where-the-nodes-run)、
[Multi-container scenarios](development.md#multi-container-scenarios) (英語)

## QoS の不一致 {#qos-that-does-not-match}

**症状:** `ros2 topic info` には publisher も subscription も出るのに、コールバックが一度も呼ばれない。

**再現:** best-effort の publisher と reliable の subscription を起動します。

```
ros2 run fastdds_transport_viz unbounded_pub --best-effort &
ros2 run fastdds_transport_viz unbounded_sub > sub.log 2>&1 &
sleep 4
ros2 transport list -v --topic '^/unbounded$'
ros2 transport doctor
```

**ツールの表示:** transport は無く、その理由が出ます。

```
TOPIC       TYPE                 PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
    WRITER -> READER                              TRANSPORT  LATENCY  HZ  LOSS  REASON
/unbounded  std_msgs/msg/String  1     1     NONE x1    -            -     qos-incompatible-reliability,!qos-incompatible
    /unbounded_pub@local -> /unbounded_sub@local  NONE       -            -     qos-incompatible-reliability,!qos-incompatible
...
```

```
transport_viz doctor: 1 error, 0 warnings (5 pairs, 3 topics)

error    qos-incompatible-reliability  1 pair on 1 topic
         /unbounded
         fix: Offer RELIABLE on the writer or request BEST_EFFORT on the reader: the reliability of the QoS profile passed to create_publisher / create_subscription in ROS 2.
info     5 codes on 4 pairs (see list -v --explain)
for configuration to apply: transport_viz advise
measurement not enabled (run with --stats)
```

rclcpp は、エンドポイントが互いを discovery したときに警告を 1 回出します (`cat sub.log`)。

```
[WARN] [1796024237.876235677] [unbounded_sub]: New publisher discovered on topic '/unbounded', offering incompatible QoS. No messages will be sent to it. Last incompatible policy: RELIABILITY_QOS_POLICY
```

ほかのポリシーにもそれぞれコードがあります: `qos-incompatible-deadline`、`qos-incompatible-durability`、
`qos-incompatible-liveliness`、`qos-incompatible-ownership`、`qos-incompatible-partition`。

**対処:** `ros2 transport advise --topic '^/unbounded$'` が、publisher または subscription で変更する行を rclcpp と rclpy の両方で出します。

```
transport_viz advise: 4 actions, 0 codes without one (target jazzy)

[1] code  qos-incompatible-reliability  (alternative 1 of 2)
    topics: /unbounded
    nodes:  /unbounded_pub (writer)

        // rclcpp, /unbounded_pub: the publisher of /unbounded
        // qos is the rclcpp::QoS passed to create_publisher();
        // a plain depth N there becomes rclcpp::QoS(N)
        qos.reliable();

    apply: Make the publisher offer RELIABLE (a C++ node), then rebuild and restart it.
    note:  A RELIABLE writer repeats lost samples and can block in publish() when its history is full.
...
```

ここでは、フラグなしで publisher を起動し直せば十分です。

**直ったことの確認:** 前後の文書を保存して比べます。

```
ros2 transport list --json > before.json
pkill -f unbounded_pub
ros2 run fastdds_transport_viz unbounded_pub > /dev/null &
sleep 4
ros2 transport list --json > after.json
ros2 transport diff --view detailed before.json after.json
pkill -f unbounded_
```

行は `after.json` のもので、`~` が変化した行です。

```
   TOPIC              TYPE                               PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
   /parameter_events  rcl_interfaces/msg/ParameterEvent  2     2     SHM x4     -            -     same-host-guid,datasharing-disabled-writer,both-shm-locators,intra-process
   /rosout            rcl_interfaces/msg/Log             2     0     -          -            -     no-matching-reader
~  /unbounded         std_msgs/msg/String                1     1     SHM x1     -            -     same-host-guid,datasharing-disabled-writer,both-shm-locators

changes: ~1 changed
...
```

**詳細:** [判定ルール](how-it-works.ja.md#decision-rules)、
[Doctor](how-it-works.ja.md#doctor-a-report-by-code)、
[Advise](how-it-works.ja.md#advise-configuration-to-apply)、
[2 つのスナップショットの比較](cli.ja.md#diff-compare-two-documents)

## パケットを落とす回線での大きなメッセージ {#large-messages-over-a-lossy-link}

**症状:** 小さなメッセージは問題ないのに、画像や点群が遅れる、途切れる、またはまったく届かない。Wi-Fi 越しでよく起きます。

transport の最大メッセージサイズより大きいメッセージは、フラグメントに分けて送られます。フラグメントが 1 つ失われると、
best-effort の reader はメッセージ全体を失い、reliable の reader は再送を待ちます。`maxMessageSize` が MTU より大きいと、
Fast DDS のフラグメントがさらに IP で分けられ、IP フラグメントが 1 つ失われるとデータグラム全体が失われます。
ツールが示すのは、回線での損失と、writer のホストで `--stats` を付けたときは、8 個以上の IP フラグメントで出ていくデータグラム
(`udp-fragmentation-heavy`、info) です。

**再現:** このページのためには再現していないため、出力はありません。2 台のマシンの準備は
[Two physical hosts](development.md#two-physical-hosts) (英語) のとおりです。2 つのコンテナ間でパケットを落とすには、
`tc netem` で 30 % のパケットを落とすシナリオ `scripts/integration_test.sh stats_loss_multi_container` があります。
ノードを `FASTDDS_STATISTICS` (reader 側に `RTPS_LOST_TOPIC` を含める) 付きで起動し、`ros2 transport list -v --stats` を実行します。

**ツールの表示:** `LOSS` 列に、失われたパケットと再送の数が出て、ペアに `rtps-packets-lost` が付きます。損失は 2 つの participant の間で数えるため、
その間のすべてのペアに出ます。記録済みの実行 ([検証ログ](verification-log.md#verification-results)、英語):

- 2026-09-15、`stats_loss_multi_container`: talker のパケットを落とすと、失われたパケットは Jazzy で 38、Lyrical で 36 と 45 で、
  `rtps-packets-lost` が付く。listener のパケットを落としたときは、ペアに損失は出ない。
- 2026-09-06、Wi-Fi 上の 2 台のマシン: 1 Hz で `LOSS` は `0`、`LATENCY` は平均約 46 ms、最大 93 ms (2 台のクロックのずれを含む)。

どちらも小さなメッセージでの実行です。大きなメッセージでの実行の記録はありません。

writer のホストで `--stats` を付けると、データグラムが 8 個以上の IP フラグメントで出ていくペアは `host:` 行に次の形で
加わります (値は例で、記録した実行ではありません):

```
host: ... | UDP datagrams in many IP fragments: 1 pair(s), the most about 64000 B in 44 IP fragments at MTU 1500 | ...
  !udp-fragmentation-heavy: one lost fragment loses the whole datagram
```

大きさはペアのデータグラムの平均 (小さすぎて見逃すことがあります)、MTU は reader への経路のもの、フラグメント数は Linux が送る数です。
info なので `doctor` の終了コードは変えません。2 台のホスト間の記録済みの実行で、これが出たものはまだありません。

**対処:** `rtps-packets-lost` の対処のとおりです。回線 (Wi-Fi、MTU、スイッチ) を確認し、ソケットバッファ
(transport descriptor の `<sendBufferSize>` / `<receiveBufferSize>`、`net.core.rmem_max`) を大きくし、失ってはいけないサンプルには
`RELIABLE` を使います。フラグメントの再送要求 (nackfrag) の数は、JSON の `measured.reliability` にあります。
`udp-fragmentation-heavy` には、writer の participant のプロパティ `fastdds.max_message_size` を MTU から 28 バイト (IPv6 では 48) 引いた値以下にして
IP ではなく Fast DDS にフラグメント化させるか、経路全体で 1 つの大きな MTU を使います。
`ros2 transport advise --stats --kind xml` は、行の MTU に合わせた数値でそのプロファイルを出します。
必要なのは writer のノードだけです。このプロパティは participant が送る大きさを制限します。transport
descriptor の `<maxMessageSize>` は受信バッファの大きさも決めるので、そのノードは自分宛てのそれより
大きなデータグラムをすべて失います ([advise](how-it-works.ja.md#advise-configuration-to-apply))。

**詳細:** [RTPS_LOST](statistics.ja.md#rtps_lost)、
[ホストのカーネルカウンタ](how-it-works.ja.md#kernel-counters-of-the-host)、
[LATENCY 列、HZ 列、LOSS 列](how-it-works.ja.md#the-latency-hz-and-loss-columns)

## あふれる受信バッファ {#a-receive-buffer-that-overflows}

**症状:** UDP で、同じマシンの中でも、画像や点群が途切れる、遅れる、届かない。回線は問題ない。

大きなメッセージはデータグラムのまとまりです。受信プロセスの読み出しが追い付かないと、ソケットのバッファが一杯になり、
残りはカーネルが捨てます。捨てた場所では、どの DDS の statistics も数えません。

**再現:** 4 秒間読み出しを止める subscriber は、長すぎるコールバックの代わりです (どれだけ失われるかはホストのバッファサイズ次第です)。

```
export FASTDDS_BUILTIN_TRANSPORTS=UDPv4
P=$(ros2 pkg prefix fastdds_transport_viz)/lib/fastdds_transport_viz
ros2 run demo_nodes_cpp listener > /dev/null 2>&1 &
$P/large_array_pub --size-kb 1000 --period-ms 50 > /dev/null 2>&1 &
$P/large_array_sub > /dev/null 2>&1 &
SUB=$!
sleep 3
(sleep 3; kill -STOP $SUB; sleep 4; kill -CONT $SUB) &
ros2 transport list --view detailed --timeout 6 --quiet 0
```

**ツールの表示:** 捨てられた数と、ソケットの持ち主です。`doctor` も報告し、終了コードは 1 です。

```
TOPIC              TYPE                               PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
...
/large_array       std_msgs/msg/UInt8MultiArray       1     1     UDPv4 x1   -            -     writer-no-shm-locator,reader-no-shm-locator,same-host-guid,datasharing-disabled-writer,type-unbounded,common-udpv4-locator
...
host: this network namespace over 6.0 s: UDP receive-buffer drops 1059 (IPv6 0), send-buffer errors 0 (IPv6 0), failed IP reassemblies 0 (IPv6 0) | net.core.rmem_max 4194304 | sockets of 3 of 3 participant(s) checked
  !udp-receive-buffer-overflow: /large_array_sub lost at least 1044 datagram(s) on UDPv4 port 7411
```

`doctor` も同じものを名指しします。同じコマンドでの実行では、コードの下に
`/large_array_sub lost at least 973 datagram(s) on UDPv4 port 7413 (over 6.0 s)` と出ました。

この負荷では、何も止めなくても少数の破棄は普通に起きます。`kill -STOP` をしない 16 回の実行のうち 11 回で、subscriber が
1 から 24 データグラムで名指しされ、ツールを動かしていない期間にも名前空間は同じように破棄します
([検証ログ](verification-log.md#verification-results)、英語)。データグラムは失われているので、これも warning です。数を見てください。
1 行目は名前空間の全ソケットを、2 行目よりわずかに長い時間で数えるので、
違うことがあります (ここでは 1059 と 1044)。

**対処:** コードの対処のとおりです。ソケットのバッファ (UDP の transport descriptor の `<receiveBufferSize>`) を大きくし、ホストの
`net.core.rmem_max` も同じ以上にします。バッファが吸収するのはまとまりだけです。平均して遅すぎるプロセスには、短いコールバックか
少ないデータが必要です。どちらもこのページのためには試していません。`ros2 transport advise` は、
いまソケットが持てる最大のバッファの 2 倍 (MiB 単位に切り上げ) で `sysctl -w net.core.rmem_max=...` の
行を出します。ホスト全体の設定で、root が必要です。

**直ったことの確認:** このページのためには試していません。ソケットが調べられたまま (`3 of 3 participant(s)`)、数が減るはずです。
このような負荷では、少数のデータグラムと警告が残ることがあります。

カーネルは `net.core.rmem_max` を超える要求をエラーにせず切り詰めるので、ホストが許すより大きな値を求める
プロファイルも最大値しか得られません。それがツールの環境のプロファイルなら、host の行がそう述べ、`doctor` は
`socket-buffer-too-small` を報告して 1 で終了します:

```
host: ... | net.core.rmem_max 4194304 | profile requests receive 8388608 > rmem_max 4194304 | sockets of 3 of 3 participant(s) checked
  !socket-buffer-too-small: the kernel caps the request, the sockets get less
```

上限を要求まで上げる (`sysctl -w net.core.rmem_max=8388608`、`/etc/sysctl.d` のファイルに残す) か、
プロファイルの値を下げます。`ros2 transport advise` はプロファイルの値でその行を出します。ホストの
すべてのプログラムの上限が変わり、root が必要です。ツールが読むのは自分の起動時のプロファイルだけです。ノードと同じ
プロファイルファイル (Humble と Jazzy (Fast DDS 2.x) では `FASTRTPS_DEFAULT_PROFILES_FILE`、Lyrical 以降
(Fast DDS 3.x) では `FASTDDS_DEFAULT_PROFILES_FILE`) でツールを起動してください。カーネルは切り詰めた値を管理用に 2 倍にするので、
`ss -m` には 2 倍の値 (`rmem_max` が 4194304 なら `rb8388608`) が出ます。

**詳細:** [ホストのカーネルカウンタ](how-it-works.ja.md#kernel-counters-of-the-host)

## どれにも一致しないインターフェースのホワイトリストのエントリ {#an-interface-whitelist-entry-that-matches-nothing}

**症状:** ノードのプロファイルが UDP transport を一部のインターフェースに限っていて (`<interfaceWhiteList>`)、
ノードに何も届かない、または届くべきものより少ない。エントリが 1 つも残らないと Fast DDS は
`[TRANSPORT Error] All whitelist interfaces were filtered out` をログに出します。一部のエントリが
省かれるだけならログは出ません。

Fast DDS は participant の作成時に、ホストの動作中で transport のファミリのアドレスを持つ
インターフェースであるエントリだけを残します: 書き間違い、別のマシンのアドレス、IPv6 アドレスの別の書き方、
UDPv4 transport のホワイトリストにある IPv6 アドレス、まだ立ち上がっていない、またはアドレスの無い
インターフェースは省かれます。Fast DDS 2.14 以降では transport の `<interfaces>`/`<allowlist>` が
`<interfaceWhiteList>` に代わり、そのとき `<interfaceWhiteList>` は無視されます。**Humble の
Fast DDS 2.6 はアドレスしか比べない** ので、`lo` や `eth0` のような名前はそこでは一致しません。
Fast DDS 2.13 以降 (Jazzy、Lyrical) は名前も受け付けます。`demo_nodes_cpp` の talker と listener の
唯一の transport のホワイトリストを 1 つのエントリにして測りました: `127.0.0.1` は 3 つのディストリビューション
すべてで届き、`lo` は Jazzy と Lyrical で届いて Humble では届かず、どのインターフェースにも無いアドレスは
どれでも届きませんでした ([検証ログ](verification-log.md#verification-results)、英語)。

**ツールの表示:** ノードのプロファイルファイルで起動すると、ツールは各エントリを自分のネットワーク名前空間の
インターフェースと照らし合わせます。Humble で `127.0.0.1`、`10.9.9.9`、`lo` の場合:

```
host: ... | net.core.rmem_max 4194304 | unknown in the profile's interface whitelist: 10.9.9.9, entry 3 of 3 | sockets of 0 of 0 participant(s) checked
  !interface-whitelist-unknown: no interface here has the entry, Fast DDS leaves it out
```

unknown なアドレスはそのまま出し、名前は位置だけで出します (`entry 3 of 3` が `lo`)。ツールは
インターフェース名を出さないからです。Jazzy と Lyrical では同じプロファイルで `10.9.9.9` だけが出ます。
`doctor` はこのコードを `environment` として報告して 1 で終了します。保存した `--json` の文書でも同じです。

**対処:** エントリをこのホストのインターフェースのアドレス (`ip -brief address`) に直す (Fast DDS 2.13 以降では
名前も可)、またはインターフェースが立ち上がってからノードを起動します。ツールが読むのは自分の起動時の
プロファイルだけで、プロファイルもインターフェースも起動時に 1 回だけ読みます。ノードと同じホスト、同じネットワーク名前空間で、ノードの
プロファイルファイル (Humble と Jazzy (Fast DDS 2.x) では `FASTRTPS_DEFAULT_PROFILES_FILE`、Lyrical 以降
(Fast DDS 3.x) では `FASTDDS_DEFAULT_PROFILES_FILE`) を指定してツールを起動してください。

**詳細:** [ホストのカーネルカウンタ](how-it-works.ja.md#kernel-counters-of-the-host)

## 実測されないペア: 10 インスタンスの上限 {#unmeasured-pairs-the-10-instance-limit}

**症状:** ノードは `FASTDDS_STATISTICS` 付きで動いていてメッセージも届くのに、reader の多い writer のペアが `--stats` で
`measured=none` になる。Fast DDS 3.5 より前では、statistics の writer が報告する宛先は最大 10 個です。該当するのは Jazzy です
(Humble には statistics モジュールがありません)。3.5 以降でビルドしたツール (Lyrical、Rolling) は、観測対象が上限のある Jazzy の
ノードであっても、この警告を出しません。

**再現:** (Jazzy) talker 1 つと listener 12 個を起動します。

```
export FASTDDS_STATISTICS="RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;HISTORY_LATENCY_TOPIC;PHYSICAL_DATA_TOPIC;DATA_COUNT_TOPIC;RESENT_DATAS_TOPIC;HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;NACKFRAG_COUNT_TOPIC;GAP_COUNT_TOPIC"
for i in $(seq 12); do ros2 run demo_nodes_cpp listener --ros-args -r __node:=listener_$i > /dev/null 2>&1 & done
ros2 run demo_nodes_cpp talker > /dev/null 2>&1 &
sleep 8
ros2 transport list -v --stats --topic '^/chatter$'
ros2 transport doctor --stats --topic '^/chatter$'
```

**ツールの表示:**

```
TOPIC     TYPE                 PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
    WRITER -> READER                                             TRANSPORT  LATENCY  HZ  LOSS  MEASURED       REASON
/chatter  std_msgs/msg/String  1     12    SHM x12    -            0     !stats-writer-instance-limit-suspected,same-host-guid,datasharing-disabled-writer,both-shm-locators
    /talker@b25325af2d2e(162) -> /listener_7@b25325af2d2e(70)    SHM        -            0     measured=none  !stats-writer-instance-limit-suspected,same-host-guid,datasharing-disabled-writer,both-shm-locators
    /talker@b25325af2d2e(162) -> /listener_4@b25325af2d2e(71)    SHM        -            0     measured=none  !stats-writer-instance-limit-suspected,same-host-guid,datasharing-disabled-writer,both-shm-locators
...
```

この実行では 12 ペアすべてがこうなりました。数は実行ごとに変わり、同じ構成の別の実行では 1〜2 ペアが実測されました。`LATENCY` も空です。同じ環境変数で
listener が 2 つのときは、どちらのペアも実測され、遅延も出ました。

このコードは情報 (info) なので、`doctor` には出ません。

```
transport_viz doctor: no errors or warnings (12 pairs, 1 topic)

info     4 codes on 12 pairs (see list -v --explain)
```

**対処:** 同梱の `statistics.xml` プロファイルを観測対象のノードに使います。`ros2 transport advise --stats --topic '^/chatter$'` の出力:

```
transport_viz advise: 1 action, 0 codes without one (target jazzy)

[1] env  stats-writer-instance-limit-suspected
    topics: /chatter
    nodes:  /talker (writer)

        ftv_profiles="$(realpath -e -- "$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/statistics.xml")" && export FASTRTPS_DEFAULT_PROFILES_FILE="$ftv_profiles"

    apply: Run it where the nodes start, with this package sourced there, and restart them.
    note:  Profiles for the statistics writers only, needed below Fast DDS 3.5. Fast DDS reads one profiles file per process: merge by hand when the node has one already.
```

**直ったことの確認:** listener にも、自身の statistics のためにプロファイルを使います。

```
ros2 transport list --stats --json --topic '^/chatter$' > before.json
pkill -f demo_nodes_cpp
# Humble と Jazzy (Fast DDS 2.x):
export FASTRTPS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix --share fastdds_transport_viz)/config/statistics.xml
# Lyrical 以降 (Fast DDS 3.x):
export FASTDDS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix --share fastdds_transport_viz)/config/statistics.xml
for i in $(seq 12); do ros2 run demo_nodes_cpp listener --ros-args -r __node:=listener_$i > /dev/null 2>&1 & done
ros2 run demo_nodes_cpp talker > /dev/null 2>&1 &
sleep 8
ros2 transport list --stats --json --topic '^/chatter$' > after.json
ros2 transport diff -v before.json after.json
pkill -f demo_nodes_cpp
```

すべてのペアが実測され、警告は消えています。

```
   TOPIC     TYPE                 PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
       WRITER -> READER                                             TRANSPORT  LATENCY              HZ   LOSS  MEASURED                    REASON
~  /chatter  std_msgs/msg/String  1     12    SHM x12    266 µs       0     same-host-guid,datasharing-disabled-writer,both-shm-locators,measured-shm-traffic
~      /talker@b25325af2d2e(541) -> /listener_6@b25325af2d2e(533)   SHM        224 µs (max 375 µs)  1.0  0     measured=SHM 12pkt 1.55 kB  same-host-guid,datasharing-disabled-writer,both-shm-locators,measured-shm-traffic
~      /talker@b25325af2d2e(541) -> /listener_11@b25325af2d2e(542)  SHM        184 µs (max 287 µs)  1.0  0     measured=SHM 11pkt 1.43 kB  same-host-guid,datasharing-disabled-writer,both-shm-locators,measured-shm-traffic
...

changes: ~12 changed
...
```

**詳細:** プロファイルとディストリごとの行は[落とし穴: 10 インスタンスの上限](statistics.ja.md#pitfall-the-10-instance-limit)

## data-sharing のはずが SHM になる {#data-sharing-expected-shm-shown}

**症状:** writer と reader が同じホストにあり zero-copy 配送を期待しているのに、表には `SHM` と出る。

**再現:** bounded な型 (`/bounded` の `std_msgs/Int32`) と unbounded な型 (`/unbounded` の `std_msgs/String`) を使います。

```
ros2 run fastdds_transport_viz bounded_pub > /dev/null 2>&1 &
ros2 run fastdds_transport_viz bounded_sub > /dev/null 2>&1 &
ros2 run fastdds_transport_viz unbounded_pub > /dev/null 2>&1 &
ros2 run fastdds_transport_viz unbounded_sub > /dev/null 2>&1 &
sleep 4
ros2 transport list -v --topic '^/(un)?bounded$'
ros2 transport doctor --topic '^/(un)?bounded$'
```

**ツールの表示:** どちらも `SHM` で、`datasharing-disabled-writer` が付きます。`/unbounded` には
`type-unbounded` も付きます (Jazzy 以降)。その型では data-sharing を使えません。

```
TOPIC       TYPE                 PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
    WRITER -> READER                              TRANSPORT  LATENCY  HZ  LOSS  REASON
/bounded    std_msgs/msg/Int32   1     1     SHM x1     -            -     same-host-guid,datasharing-disabled-writer,both-shm-locators
    /bounded_pub@local -> /bounded_sub@local      SHM        -            -     same-host-guid,datasharing-disabled-writer,both-shm-locators
/unbounded  std_msgs/msg/String  1     1     SHM x1     -            -     same-host-guid,datasharing-disabled-writer,type-unbounded,both-shm-locators
    /unbounded_pub@local -> /unbounded_sub@local  SHM        -            -     same-host-guid,datasharing-disabled-writer,type-unbounded,both-shm-locators
...
```

メッセージは届いているので、`doctor` が報告するものはありません。

```
transport_viz doctor: no errors or warnings (2 pairs, 2 topics)

info     4 codes on 2 pairs (see list -v --explain)
measurement not enabled (run with --stats)
```

**対処:** `rmw_fastrtps_cpp` は、XML プロファイルで有効にし、**かつ** `RMW_FASTRTPS_USE_QOS_FROM_XML=1` を設定しない限り、data-sharing `OFF` を
広告します。プロファイルだけでは、どちらのトピックも `SHM` のままです。`datasharing-disabled-writer` の対処にある設定は、同梱の
`datasharing_auto.xml` に入っています。`ros2 transport advise` は、仕様として data-sharing のプロファイルを出しません。

**直ったことの確認:**

```
ros2 transport list --json --topic '^/(un)?bounded$' > before.json
pkill -f bounded_
# Humble と Jazzy (Fast DDS 2.x):
export FASTRTPS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix --share fastdds_transport_viz)/config/datasharing_auto.xml
# Lyrical 以降 (Fast DDS 3.x):
export FASTDDS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix --share fastdds_transport_viz)/config/datasharing_auto.xml
export RMW_FASTRTPS_USE_QOS_FROM_XML=1
ros2 run fastdds_transport_viz bounded_pub > /dev/null 2>&1 &
ros2 run fastdds_transport_viz bounded_sub > /dev/null 2>&1 &
ros2 run fastdds_transport_viz unbounded_pub > /dev/null 2>&1 &
ros2 run fastdds_transport_viz unbounded_sub > /dev/null 2>&1 &
sleep 4
ros2 transport list --json --topic '^/(un)?bounded$' > after.json
ros2 transport diff --view detailed before.json after.json
pkill -f bounded_
```

```
   TOPIC       TYPE                 PUBS  SUBS  TRANSPORT         LATENCY  HZ  LOSS  REASON
~  /bounded    std_msgs/msg/Int32   1     1     DATA_SHARING? x1  -            -     same-host-guid,datasharing-qos-enabled-both,datasharing-domain-ids-match,datasharing-unverified-by-traffic
   /unbounded  std_msgs/msg/String  1     1     SHM x1            -            -     same-host-guid,datasharing-disabled-writer,type-unbounded,both-shm-locators

changes: ~1 changed
...
```

`/unbounded` は `SHM` のままです。`String` のように文字列や上限の無いシーケンスを含む型では、Fast DDS が `AUTO` を `OFF` に解決するためです。
文字列に上限を付けても変わりません。原因のメンバー (`data: string`) は JSON と web viewer に出ます。
`?` は確信度 `likely` を表し、`--stats` で確認できます。

**詳細:** [ROS 2 ノードが広告するもの](data-sharing.ja.md#what-ros-2-nodes-announce)、
[どの型で使えるか](data-sharing.ja.md#which-types-can-use-it)、
[確信度](data-sharing.ja.md#confidence)

## 強制終了したノードの残したファイル {#stale-files-of-killed-nodes}

**症状:** ノードがクラッシュしたり強制終了されたりするたびに `/dev/shm` の使用量が増え、最後には新しい participant が起動できなくなる (`shm-nearly-full`)。

**再現:** 後始末できないように talker を強制終了してから、talker と listener を起動します。

```
ros2 run demo_nodes_cpp talker > /dev/null 2>&1 &
sleep 4
pkill -9 -f demo_nodes_cpp/talker
ros2 run demo_nodes_cpp talker > /dev/null 2>&1 &
ros2 run demo_nodes_cpp listener > /dev/null 2>&1 &
sleep 4
ros2 transport list --view detailed
ros2 transport doctor
```

**ツールの表示:** ペアに問題はありません。その下の共有メモリの行に警告が付きます (ノードが 1 つも動いていないときにも出ます)。

```
TOPIC              TYPE                               PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
/chatter           std_msgs/msg/String                1     1     SHM x1     -            -     same-host-guid,datasharing-disabled-writer,both-shm-locators
...

shared memory: /dev/shm 3.17 MB used of 67.1 MB (63.9 MB free) | Fast DDS 3.11 MB in 5 segment(s) (1 stale), 7 port(s), 0 data-sharing histories
  !shm-stale-files: 1 file(s) without a living owner, run 'fastdds shm clean'
```

```
transport_viz doctor: 0 errors, 1 warning (5 pairs, 3 topics)

warning  shm-stale-files  environment
         fix: Run 'fastdds shm clean' to remove the files whose owner is gone.
info     5 codes on 5 pairs (see list -v --explain)
for configuration to apply: transport_viz advise
measurement not enabled (run with --stats)
```

**対処:** ノードと同じ環境 (ホストまたはコンテナ) で、同じユーザーとして `fastdds shm clean` を実行します。使用中のファイルは削除しないので、
ノードは動かしたままで構いません。

```
shm.clean:
4 ports in use
2 segments in use
0 zombie ports cleaned
1 zombie segments cleaned
```

**直ったことの確認:** 共有メモリの行をもう一度見ます。

```
fastdds shm clean
ros2 transport list --view detailed
pkill -f demo_nodes_cpp
```

```
...
shared memory: /dev/shm 4.83 MB used of 67.1 MB (62.3 MB free) | Fast DDS 2.56 MB in 4 segment(s), 7 port(s), 0 data-sharing histories
```

ここでは `ros2 transport diff` は役に立ちません。diff はペアを比べるもので、残ったファイルはどのペアにも属さないためです。
削除の前後の文書に対しては `changes: none` になります。

**詳細:** [環境の共有メモリ](how-it-works.ja.md#shared-memory-of-the-environment)

## discovery が負荷になるとき {#when-discovery-is-the-load}

`discovery:` の行 ([discovery の負荷](how-it-works.ja.md#discovery-load)) に、
participant の数と、`--stats` ならそれらが送る metatraffic の量が出ます。それがネットワークにとって多すぎるかは、
自分で判断してください。`participant_pairs` は `SIMPLE` の participant 数の 2 乗で増え、どの participant も
自分のエンドポイントをほかのすべての participant に知らせます。

数についてのコードが 1 つあります。`discovery-participants-high` (warning) は、`SIMPLE` の participant が
ツール自身のものを除いて 40 以上あるときに付き、`doctor` は終了ステータス 1 で報告します。次は、Jazzy のコンテナで
ノード 1 つの `scale_load` プロセス 40 個 (トピック 20 個) を動かしたときの出力です (2026-12-03、Fast DDS 2.14.6):

```
discovery: 40 participants (SIMPLE) in 40 processes on 1 host, 1560 pairs, 820 endpoints
  !discovery-participants-high: 40 or more SIMPLE participants, each discovers every other one
```

```
$ transport_viz doctor
transport_viz doctor: 0 errors, 1 warning (1640 pairs, 22 topics)

warning  discovery-participants-high  environment
         fix: Have fewer participants (the nodes of one process share one: a component container, or a launch file that composes them), or use a Discovery Server, whose clients exchange discovery data with the server and not with each other: ROS_DISCOVERY_SERVER=<ip>:<port> on every node, or ROS2_EASY_MODE=<ip> on Kilted and later.
```

39 プロセスではこの行は出ず、`doctor` は 0 で終わります。40 は、[規模の検証](development.md#scale-verification) で、
測ったすべてのディストリビューションで発見がツールの当時の既定の待ち時間 3 秒 (現在は 6 秒) に達した最小の規模です。20 では、測った 2 つのうち Lyrical が達し、Jazzy は
達しませんでした ([数の由来](how-it-works.ja.md#discovery-load))。下の表の
最初の 2 行を検討する価値があるという兆候であり、何かがおかしいという証明ではありません。

通信量についてのコードがもう 1 つあります。`discovery-traffic-dominant` (info) は `--stats` のときだけ付きます。
ノードが送った metatraffic がそれ以外のすべての合計より多く (行の **metatraffic** と **other** の比較で、
ツール宛てに送った分はどちらにも入れません)、かつ 10 kB/s 以上のときです。`doctor` の終了ステータスは
変えません。次は、Jazzy のコンテナ (2026-12-03、Fast DDS 2.14.6) で、`RTPS_SENT` を有効にして同梱の
`statistics.xml` を使い、ノード 1 つの `scale_load` プロセス 12 個 (トピック 20 個、20 秒に 1 回 publish する
`--rate 0.05`) を起動した 1 秒後の出力です:

```
discovery: 12 participants (SIMPLE) in 12 processes on 1 host, 132 pairs, 300 endpoints | metatraffic 26.6 kB/s (multicast 1.44 kB/s), to this tool 14.1 kB/s, other 5.28 kB/s over 8.0 s
  !discovery-traffic-dominant: more metatraffic than everything else the nodes sent, 10 kB/s or more
```

これらの実行と Lyrical (3.6.2) での実行の結果は次のとおりです。どの数値も 8 秒の観測 1 回のものです
(Jazzy のデモの行はその直前の実行のものです。Lyrical での 12 プロセスの実行が見たペアは 40 で、Jazzy の
184 に対して discovery が終わる前に測っています)。

| システム | Jazzy | Lyrical |
|---|---|---|
| デモの talker と listener、起動の 15 秒後 | metatraffic 657 B/s、other 261 B/s: コードなし | 736 B/s、214 B/s: コードなし |
| `--rate 0.05` の 12 プロセス、起動の 1 秒後 | 26.6 kB/s、5.28 kB/s: コードあり | 21.6 kB/s、987 B/s: コードあり |
| 同じシステム、1 分以上あと | 42.6 kB/s、8.42 kB/s と 38.9 kB/s、6.46 kB/s: コードあり | 19.9 kB/s、3.33 kB/s と 25.6 kB/s、2.11 kB/s: コードあり |
| 既定の `--rate 10` の 12 プロセス、起動の 20 秒後 | 37.6 kB/s、67.7 kB/s と 33.7 kB/s、67.6 kB/s: コードなし | 27.0 kB/s、49.1 kB/s と 29.7 kB/s、48.4 kB/s: コードなし |

- **デモの 2 ノードでコードが付かないのは下限があるからです。** metatraffic はそれ以外のすべてより多いものの、量は
  わずかです。10 kB/s は選んだ値であって、測って決めた限界値ではありません。ここと下の表にあるデモの 2 ノードの
  どの数値 (最大は 7.76 kB/s) よりも上に置いています
  ([何を比べるか、何が言えないか](how-it-works.ja.md#discovery-load))
- ノードがほとんど何も送らないシステムでは、**待ってもコードは消えませんでした。** 起動の 1 秒後にも、1 分以上あとにも
  付いていました。12 プロセスの metatraffic はデータを流したとき (`--rate 10`) も同じくらいで、そのときコードは
  付きません。つまり、このコードが示すのは通信の内訳であって、何かが壊れているということではありません。info なのは
  そのためで、もともと送るデータが少ないシステムでは付いたままになります。起動直後の 1 回の実行が起動時の
  discovery をどれだけ見るかは、これらの実行では区別して測っていません
- 行に `at least` が付くときは、コードは付きません。Jazzy でデモのノードをもう一度観測したときがそうでした
  (`metatraffic at least 842 B/s`)
- ツール自身も測っているものに加わっています。観測のたびにシステムに参加するからです。これらはループバックの
  インターフェースしか無いコンテナでの 1 回ずつの実行で、ベンチマークではありません

**シンプル表示と `doctor`** では note と info のコードの 1 つとして出て、終了ステータスは 0 です。次は、コードを
info にしたビルドで、同じ 12 プロセス (`--rate 0.05`) を Jazzy でもう一度動かしたときの出力です
(metatraffic 23.5 kB/s、other 11.7 kB/s):

```
note: discovery: discovery is most of what the nodes send
  (discovery-traffic-dominant)
```

```
$ transport_viz doctor --stats
transport_viz doctor: no errors or warnings (184 pairs, 22 topics)

info     9 codes on 184 pairs (see list -v --explain)
```

表の実行の時点ではコードはまだ warning で、表に「コードあり」とあるところでは `doctor` は 1 で終了しました。

3 つ目のコードは、アナウンスがどこへ出ていくかについてです。`discovery-multicast-over-wifi` (info、`--stats` の
有無によらない) は、このホストの `SIMPLE` の participant の discovery 用のソケットが、このホストの無線インターフェースに
バインドされているか、無線インターフェースがある状態ですべてのアドレスにバインドされていて、かつツール以外のプロセスが
discovery のマルチキャストポートで待ち受けているときに付きます。このとき、既定の設定の participant のアナウンスは、
ノードがすべてこのホストにあっても、マルチキャストで Wi-Fi に出ていきます。Wi-Fi ではマルチキャストは低いレートで再送なしに送られることが多く、転送しないアクセスポイントも
あるので、ホスト間の discovery が遅くなったり不完全になったりすることがあります。`-v` の行は次の形になります
(記録していません。コードが付いた実行は下にあります):

```
discovery: 2 participants (SIMPLE) in 2 processes on 1 host, 2 pairs, 58 endpoints
  !discovery-multicast-over-wifi: SIMPLE participants of this host use multicast discovery on a Wi-Fi interface
```

兆候であって証明ではありません。無線リンクでは何も測っておらず、discovery が動いているなら直すものはありません。
付くのはツールと同じホスト、同じネットワーク名前空間の participant だけで、インターフェースが何であるかをカーネルが
示さないときは付きません ([条件](how-it-works.ja.md#discovery-load))。このルールはフィクスチャでテストしており、
実機での実行 1 回でコードが付きました (2026-12-04、いずれも 1 回ずつの実行)。Wi-Fi のインターフェースが立ち上がっている
開発ホストで、Jazzy のイメージ (Fast DDS 2.14.6) を `docker run --rm --init --network host` で起動し、ほかに
participant のいない `ROS_DOMAIN_ID=57` でデモの talker と listener を動かし、4 秒後にツールを
実行したものです。

| 設定 | 見えたもの | コード | `doctor` | 21650 (7400 + 250 x 57) のソケット |
|---|---|---|---|---|
| 既定 | 2 つのノード、`SIMPLE`、discovery ポートは 21660 と 21662 | `warnings` `["discovery-multicast-over-wifi"]` | `no errors or warnings (5 pairs, 3 topics)`、`info 6 codes`、終了ステータス 0 | `0.0.0.0` にバインド |
| `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` | 0 ペア | `[]` | 終了ステータス 0 | なし |
| `ROS_LOCALHOST_ONLY=1` | 0 ペア | `[]` | 終了ステータス 0 | なし |
| `config/unicast_discovery.xml` | 0 ペア | `[]` | 終了ステータス 0 | なし |

1 行目のシンプル表示:

```
note: discovery: nodes here use multicast discovery on a Wi-Fi interface
```

**下の 3 行ではツールにペアが 1 つも見えていません。** そのため、そこでコードが付いていないことは、その設定でコードが
消えることの証拠にはなりません。確認できたのは 21650 のソケットが無いことだけです。その後の
実行で次のことが分かりました (Lyrical、Fast DDS 3.6.2。特に書かない限り実際の Wi-Fi での実行です。[検証ログ](verification-log.md#verification-results) の #387 の 2026-12-04 から 2026-12-08 の行。回数を書いていないものは 1 回ずつの実行で、無線リンクでは何も測っていません):

- **Wi-Fi だけのホスト。** `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST`、`ROS_STATIC_PEERS` と `LOCALHOST` の
  組み合わせ、Discovery Server、`config/unicast_discovery.xml` のいずれでも、ツールにペアが見えたうえでコードが
  消えました。Discovery Server ではノードが `SIMPLE` でもなくなるので、コードが消えた理由がソケットが無いこと
  なのか、`SIMPLE` でないことなのかは分かっていません。
- **同じ Wi-Fi ネットワークの 2 台のホスト。** 既定の設定と `ROS_STATIC_PEERS` だけの設定では、2 台のノードが
  互いを見つけている状態でコードが付きました。Discovery Server では付きませんでした。`ROS_STATIC_PEERS` と
  `LOCALHOST` の組み合わせ、および `unicast_discovery.xml` では、どちらのホストにもマルチキャストポートのソケットが
  無く、コードも付きませんでしたが、当時のビルドではツールにペアが見えたのは 12 回中 1 回だけでした
  ([#397](https://github.com/atinfinity/fastdds_transport_viz/issues/397))。これらの設定では、コードが
  付いていないことは、ツールがリンクを見て正しく判定したことの証拠にはなりません。
  [#404](https://github.com/atinfinity/fastdds_transport_viz/pull/404) の修正の後は、両方のホストを書いたプロファイルでは 6 回中 6 回、
  `--quiet 5` を付けた `LOCALHOST` の 2 つの設定ではそれぞれ 3 回中 3 回ペアが見えました (既定の `--quiet` では、相手のホストだけで 6 回中 4 回、両方のホストで 3 回中 1 回)。相手のホストだけを書いた
  プロファイルでは、まだ 1 回も見えていません (#397 の 2026-12-05 の行。コードは記録していません)。
- **設定が混在するホスト** (talker は `unicast_discovery.xml`、listener は既定の設定)。13 回の実行すべてで、
  ペアは 0 のままコードが付きました。記録した 8 回では、ツールには talker が一度も見えなかったので、あるプロセスのソケットが別の
  プロセスについての報告につながるかどうかは、この実行からは分かりません。下の 2026-12-05 の実行で、つながることが分かりました。
- **ポートの変更** (Humble、Jazzy、Lyrical を `lo` だけのコンテナで。2026-12-08 には Jazzy と Lyrical を
  Wi-Fi が立ち上がっているホストで)。このルールはポート 7400 + 250 x domain を見ていたので、プロファイルで
  `portBase` や `domainIDGain` を変えた participant は別のポートで待ち受け、コードが付きませんでした。
  いまはツール自身のマルチキャストポートを読みます。talker とツールに同じプロファイルを使うと、2026-12-08 に
  Wi-Fi でコードが付きました (Jazzy と Lyrical、それぞれ 2 回中 2 回)。
  変更前のビルド (2abe7c7) では付きませんでした (Jazzy 2 回中 2 回、Lyrical 1 回中 1 回)。
- **待ち受けているソケットの持ち主と、設定が混在するホスト** (Jazzy、Fast DDS 2.14.6、各ケース 3 回)。
  `LOCALHOST` や `unicast_discovery.xml` の participant も含めて、どの participant もユニキャストの discovery
  ポートを `0.0.0.0` にバインドします。マルチキャストポートにソケットを持つのは既定の設定の participant だけです。
  そのため既定の participant の隣では `LOCALHOST` の participant も条件を満たします。コードはホストに 1 行で、
  そのような実行ではすべて付きました。`LOCALHOST` のノードだけ、またはピアを指定した `unicast_discovery.xml` の
  ノードだけのときに、別のプロセスのただの UDP ソケットをマルチキャストポートに置くと、**どの participant もそこで
  待ち受けていないのに 6 回中 6 回コードが付きました**。誤った報告です。既定の設定のツールには、既定の talker の
  隣の `LOCALHOST` の listener が見えませんでした (3 回中 3 回)。`ROS_STATIC_PEERS` の無い
  `unicast_discovery.xml` は、同じホストのほかの participant をまったく見つけませんでした。
- **インターフェースが複数あるホスト** (既定の設定は Jazzy と Lyrical、ホワイトリストは Jazzy だけ。開発ホストで Wi-Fi のインターフェースと Docker の
  ブリッジが立ち上がっていて、有線のインターフェースはこの実行の間ダウンしていました)。既定の設定では participant は
  両方のインターフェースのアドレスを知らせ、コードが付きました (6 回中 6 回)。ブリッジだけを残すインターフェースの
  ホワイトリストではコードは消え (3 回中 3 回。participant はもう Wi-Fi に無く、別のホストのノードも見つけませんでした)、Wi-Fi のインターフェースだけを残すものでは付いたままでした (3 回中 3 回)。
  ホワイトリストを使う participant は、マルチキャストポートを自分のアドレスと `239.255.0.1` の 2 つにバインドします。
  ルールが待ち受けとして見るのは 2 つ目のソケットです。
- **有線と Wi-Fi が両方立ち上がっているホスト** (2026-12-08。既定の設定は Jazzy と Lyrical、ホワイトリストは
  Jazzy だけ。開発ホストで有線と Wi-Fi のインターフェースが別々のサブネットで立ち上がっていて、もう 1 台のホストは
  Wi-Fi のサブネットだけにいます)。既定の設定では participant はソケットを `0.0.0.0` にバインドし、両方の
  インターフェースのアドレスを知らせ、もう 1 台のホストと `UDPv4` でつながり、コードが付きました (6 回中 6 回)。
  有線のインターフェースだけを残すホワイトリストではコードは消えました (3 回中 3 回)。
  ソケットは有線のアドレスと `239.255.0.1` にあり、participant は有線のアドレスだけを知らせ、そのネットワークに
  いないもう 1 台のホストのノードとは互いを見つけられませんでした。
- **IPv6** (Jazzy。両方のホストのすべての participant で UDPv6 だけ)。2 台のホストのノードは互いを見つけられず
  (3 回中 3 回)、コードも付きませんでした。当時のルールは `/proc/net/udp` しか読まなかったので、IPv6 だけを使う
  participant は報告されませんでした。その Wi-Fi ネットワークでは IPv6 のユニキャストは通り、マルチキャストは
  通りませんでした。両方のホストの IPv6 アドレスを `initialPeersList` に入れると (Lyrical、3 回中 3 回)
  ノードはつながり、ツールはペアを `UDPv6` と判定しましたが、`/proc/net/udp6` でマルチキャストポートの
  ソケットが `::` に bind されていても、コードは付きませんでした。その後、ルールは `/proc/net/udp6` も読み、
  UDPv6 のロケータを知らせる `SIMPLE` の participant にも同じ条件を当てるようになりました
  ([#387](https://github.com/atinfinity/fastdds_transport_viz/issues/387))。同じ 2 台のホストとプロファイルで、
  この変更のビルドではコードが付きました (Lyrical、3 回中 3 回)。

2026-12-08 には、Docker の既定のブリッジに置いた talker が別の host id になり、コードが付かないことも確かめました
([#387](https://github.com/atinfinity/fastdds_transport_viz/issues/387))。別のネットワーク名前空間の participant がツールと同じ host id に
なるのは、その名前空間に同じ IPv4 アドレスがあるときだけです。Fast DDS は host id をそのアドレスから作るからです
(ソースで読んだもので、試してはいません)。次の段落の見落としは 2026-12-07 に 2 台のホストの間で、
キャプチャなしで確かめました (Lyrical、1 回)。talker と listener に `unicast_discovery.xml` と両方のホストのピアを設定すると、
どちらもマルチキャストポートで待ち受けず、コードは付かず、listener は talker を受信しました。一方、もう 1 台のホストで
Wi-Fi インターフェースでグループに参加したソケットは、30 秒で 2 つのノードそれぞれから 14 個のアナウンスを受け取りました。
Wi-Fi が立ち上がっているホストでは、ツールをそのホストのネットワークで動かすと、既定の設定のシステムすべてにこのコードが付きます。discovery が動いているなら
何も変わりません。

下の表では、最後の行がすべてのノードが 1 台のホストにあるときの対処
(Humble では `ROS_LOCALHOST_ONLY=1`) で、Discovery Server と Easy Mode がホスト間の対処です。
`ROS_STATIC_PEERS` を設定しても range が既定のままならコードは残り、マルチキャストのアナウンスも残ります。
`config/unicast_discovery.xml` を加えるとコードは消えますが、アナウンスはグループ宛てに送られ続けます (下の測定の
最後の行)。このコードが見ているのはマルチキャストポートで誰が待ち受けているかで、誰が送っているかではないからです。
マルチキャストなしで相手のホストを指定する ROS 2 の方法は `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` と
`ROS_STATIC_PEERS` の組み合わせです。上の Wi-Fi での実行では、この組み合わせでマルチキャストポートのソケットも
コードも無くなりました。下の測定には含まれていません。

もともと送るデータが少ないシステムなら、直すものはありません。データがもっと流れているはずなら、届いていないものを
探してください。discovery を減らすためにできることは、下の表のとおりです。表の下の測定は、変えたあとに
もう一度測るべき理由を示しています。Discovery Server で無くなるのはマルチキャストとペアであって、バイト数が
減るとは限りません。

| 対処 | 使えるディストリビューション | 設定 |
|---|---|---|
| participant を減らす: ノードを 1 つのプロセスにまとめる (composition)。1 プロセスのノードは 1 つの participant を共有する | すべて | `component_container` と `ros2 component load`、または launch ファイル |
| Discovery Server: クライアントは、マルチキャストで全員とではなく、サーバーと discovery データをやり取りする | すべて | ノードに `ROS_DISCOVERY_SERVER=<ip>:<port>`。サーバーは Humble と Jazzy では `fastdds discovery -i 0 -l <ip> -p <port>`、Lyrical では `fastdds discovery -l <ip> -p <port>` |
| Easy Mode: ホストごとの Discovery Server を Fast DDS が起動する | Fast DDS 3.2 以降 (Kilted、Lyrical、Rolling) | `ROS2_EASY_MODE=<ip>`。ホスト間のユーザーデータも TCP になる ([仕組み](how-it-works.ja.md#run-it-where-the-nodes-run)) |
| 相手を指定する (マルチキャストが届かないネットワーク) | Jazzy 以降 | `ROS_STATIC_PEERS=<相手のホスト>;<自分のホスト>` と `config/unicast_discovery.xml` (両方が要る理由は [2 台の物理ホスト](development.md#two-physical-hosts))。マルチキャストのアナウンスは止まらない (下を参照) |
| | Humble (この変数は無い) | `initialPeersList` と、`config/unicast_discovery.xml` のロケータのリストを書いた XML プロファイル |
| ネットワークに discovery を流さない (すべてのノードが 1 台のホストにあるとき) | Jazzy 以降 | `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` |

相手を指定する 2 行と Discovery Server は、`multicast-unavailable` (info) の対処でもあります。ツールが別ホストを
マルチキャストで探していて 1 つも見えず、このホストの立ち上がっているインターフェース (ループバックを除く) の
どれにも `MULTICAST` フラグが無いときに出ます。ネットワークがトンネルや VPN のインターフェースだけのホストなどです。
そのとき `host:` 行は次の形になります (記録した実行ではありません):

```
host: ... | interfaces that carry multicast: 0 | ...
  !multicast-unavailable: SIMPLE discovery finds other hosts by multicast
```

これは兆候で、証明ではありません (見えないものは
[ホストのカーネルカウンタ](how-it-works.ja.md#kernel-counters-of-the-host) にあります)。同じホストのノードどうしは
見つけ合えます。インターフェースが実際にはマルチキャストを運ぶなら、`ip link set <interface> multicast on` で
フラグを立てます。

ツールもノードと同じ設定で実行してください。それぞれを、1 台のマシンで demo の talker と listener で
実行しました (`RTPS_SENT` を有効にし、同梱の `statistics.xml` は使わず)。2 つの数字は 10 秒の観測 2 回分で、1 回目は
ノードの起動から数秒後、2 回目はその直後です。何がどこへ移るかを示す数字で、ベンチマークではありません。実行ごとに変わり、
Lyrical の Discovery Server では 10 倍以上違いました。ツール自身も測る対象に参加しています。`ROS_STATIC_PEERS` は自分のホストのアドレスです。

| ノード | metatraffic、Jazzy (2.14.6) | metatraffic、Lyrical (3.6.2) |
|---|---|---|
| 既定: participant 2、pairs 2 | 644、608 B/s (うちマルチキャスト 304、304) | 1.01 kB/s、418 B/s (うちマルチキャスト 313、209) |
| 両方を 1 つのコンテナに compose: participant 1、pairs 0 | 152、152 B/s (すべてマルチキャスト) | 157、313 B/s (すべてマルチキャスト) |
| Discovery Server: クライアント 2、サーバー 1、pairs 0 | 2.35、1.96 kB/s、マルチキャスト 0 | 490 B/s、7.76 kB/s、マルチキャスト 0 |
| Easy Mode: クライアント 2、サーバー 1、pairs 0 | - | 246、393 B/s 以上 (サーバーは報告しない)、マルチキャスト 0 |
| `LOCALHOST`: participant 2、pairs 2 | 633、912 B/s 以上、マルチキャスト 0、other 978 B/s、1.52 kB/s | 899、935 B/s 以上、マルチキャスト 0、other 9.13、19.8 kB/s |
| `ROS_STATIC_PEERS` と `unicast_discovery.xml`、範囲はそのまま: participant 2、pairs 2 | 857 B/s、1.22 kB/s 以上、マルチキャストは 203、304 のまま | 977 B/s、1.27 kB/s、マルチキャストは 209、313 のまま |

Humble でも Discovery Server、composition、initial peers で participant と pairs の数は同じでした。量は測れません
(statistics モジュールが無い)。

- **サーバーにするだけで metatraffic が小さくなるわけではありません。** 2 ノードでは、Jazzy ではどちらの観測でも、Lyrical では 2 回のうち 1 回で、むしろ増えました。無くなるのは
  マルチキャストと pairs です。
- **相手を指定してもマルチキャストは残ります。** 最後の行では、範囲が既定のままなので、相手のユニキャストの
  ポートに加えて `239.255.0.1:7400` へのアナウンスが続いています。
- **`LOCALHOST` には 1 台のマシンの中でのコストがあります。** ノードは、待ち受けがあってもなくても一連の
  ループバックのポートに自分をアナウンスします。Lyrical では 7410 から 7472 までの偶数の 32 ポートでした。誰も
  アナウンスしていないポートは **other** に入るので、先頭の数字ではなく行の合計を比べてください。(`statistics.xml` を使わない Jazzy のノードの
  報告は最大 [10 個の locator](#unmeasured-pairs-the-10-instance-limit) なので、「以上」の数字は実際より少ないことがあります。)

**詳細:** [ノードと同じ場所で実行する](how-it-works.ja.md#run-it-where-the-nodes-run)、
[2 台の物理ホスト](development.md#two-physical-hosts)
