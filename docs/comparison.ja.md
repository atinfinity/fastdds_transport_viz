# 他のツールとの違い {#compared-with-other-tools}

> 英語版が正です。この文書は 2026-12-30 時点の英語版に対応しています。

これらのツールはそれぞれ別の問いに答えるもので、併用できます。2026-11-30 に、ros2cli 0.32 (Jazzy) と
0.40 (Lyrical)、rqt_graph 1.5.6 (Jazzy) と 1.8.5 (Lyrical) について確認しました。Fast DDS Monitor
4.2.0 (オープンソースの Community 版。`eprosima/vulcanexus:jazzy-desktop` イメージで、Fast DDS 3.6.2。
Pro 版は調べていません) と ros2_tracing (Jazzy の tracetools 8.2.6、Fast DDS 2.14.7) は、2026-12-19 に
`demo_nodes_cpp` の talker と listener に対して、既定の transport (SHM) と
`FASTDDS_BUILTIN_TRANSPORTS=UDPv4` で実行しました ([検証ログ](verification-log.md#verification-results)、英語)。
この 2 つの「分からないこと」はこの実行によるもので、行のそれ以外はドキュメントによります。ただし
Monitor の `RTPS_SENT` の数が空になる理由は、ソースとその後の実行によります (後述)。

| ツール | 分かること | 分からないこと |
|---|---|---|
| [Fast DDS Monitor](https://dds-monitor.docs.eprosima.com/en/latest/) | Fast DDS の統計 (遅延、スループットなど) の時系列グラフ。ホスト、ユーザー、プロセス、participant、エンドポイント、トピックと、participant が告知する locator (Info パネル) とエンドポイントが告知する locator (データベースのダンプ)。locator ごとのネットワーク遅延。QoS の不一致、デッドライン超過、サンプルの欠落。アラート。locator ごとのパケット数とバイト数 (`RTPS_SENT`) も統計にはありますが、統計バックエンド 2.5.0 がそのサンプルをすべて捨て ([#638](https://github.com/atinfinity/fastdds_transport_viz/issues/638))、リリースビルドではグラフのダイアログにも項目がありません | writer → reader のペアの transport の名前や、それが選ばれた理由。locator は告知されたもので、使われたものではありません。既定の transport では participant と `rt/chatter` の writer / reader はどれも SHM と UDPv4 の両方を並べるため、ペアの transport を読み取れるのは 1 種類だけのとき (たとえば UDPv4 のみ) です。統計なしでの予測 |
| `ros2 doctor` | プラットフォーム、パッケージ、ネットワークインターフェース、RMW。publisher / subscriber の全ペアの QoS 互換性 | locator、transport、共有メモリ、既存のペアの通信量 (`ros2 doctor hello` は、自身のメッセージでホスト間の疎通を確認します) |
| `rqt_graph` | どのノードがどのトピックでつながっているか。エッジのツールチップに QoS。QoS や型が合わないトピックは赤で表示 | 接続が何で運ばれているか、そのレート、遅延、欠落 |
| `ros2 topic hz` / `bw` | コマンド自身が作る subscription が受け取るレートと帯域 | 既存のペアのこと。既存のペアは変わらず (Jazzy で実測)、新しいペアは別の transport を使うことがあります |
| [ros2_tracing](https://github.com/ros2/ros2_tracing) | rclcpp / rcl / rmw の LTTng トレースポイントから、コールバックの実行時間、コールバック間の時間、メッセージの経過時間とサイズ。rclcpp のプロセス内通信も含む | rmw より下の層のこと (locator、メッセージがどの transport で運ばれたか)。`rmw_publisher_init`、`rmw_subscription_init`、`rmw_publish`、`rmw_take` のイベントにあるのはハンドル、GID、メッセージのポインタ、タイムスタンプで、SHM と UDPv4 で同じです。Fast DDS のトレースポイントのプロバイダはありません。ドキュメントによれば、init のイベントを記録するにはノードの起動前にトレースセッションを開始しておく必要があります (未確認) |
| `ros2 transport` (このツール) | ペアごとの transport と、その reason code と対処。`--stats` で実測値 | [後述](#limits-of-this-tool) |

## 他のツールで見えたもの {#what-the-other-tools-showed}

Fast DDS Monitor と ros2_tracing の行のもとになった 2026-12-19 の実行で、`demo_nodes_cpp` の talker と
listener を対象にしています ([検証ログ](verification-log.md#verification-results)、英語)。
イベントの数はそれぞれの実行の長さによって変わります。

### Fast DDS Monitor 4.2.0 {#fast-dds-monitor-420}

Domain View には talker の writer と listener の reader (`rt/chatter`) が表示されます。writer の Info
パネルには QoS はありますが、locator も transport もありません。

![Fast DDS Monitor の Domain View。1 つのホスト、ユーザー、2 つのプロセスの下に rt/chatter の writer (緑) と reader (黄)。writer の Info パネルには alias、guid と QoS (data_sharing は OFF) があり、locator はない](images/comparison-monitor-domain-view.png)

participant の Info パネルには、それが告知する locator が並びます。既定の transport では SHM と UDPv4
の両方があるため、`/chatter` をどちらが運んでいるかは分かりません。

![Fast DDS Monitor の participant の Info パネル。locator は SHM:[_]:26663、SHM:[_]:7001 と 3 つの UDPv4:[127.0.0.1]](images/comparison-monitor-locators-notes.ja.png)

リアルタイムのグラフを追加するダイアログの「Data kind」の一覧は次のとおりで、locator ごとの RTPS
のパケット数やバイト数はありません。

![Fast DDS Monitor の「Display new statistics data」ダイアログ。データの種類は FASTDDS_LATENCY、PUBLICATION_THROUGHPUT、SUBSCRIPTION_THROUGHPUT、RESENT_DATA、HEARTBEAT_COUNT、ACKNACK_COUNT、NACKFRAG_COUNT、GAP_COUNT、DATA_COUNT、PDP_PACKETS、EDP_PACKETS](images/comparison-monitor-data-kinds.png)

Monitor のソース (4.2.0 の `get_data_kinds()`) は、RTPS のパケット数とバイト数の項目を「開発中」として
Debug ビルドでだけ表示します。表示されたとしても空です。Fast DDS はこれらの数を participant ごとに、
participant の GUID を付けて報告します。統計バックエンド 2.5.0 はその GUID を DataWriter として探し、
participant の discovery の通信のために自分で作る同じ GUID の仮の writer を見つけます。これらの数は
participant にしか保存しないため、サンプルを捨てます。バックエンドだけを動かしてこれを確かめ、
participant として探すように変えると数が入りました。
[eProsima/Fast-DDS-statistics-backend#328](https://github.com/eProsima/Fast-DDS-statistics-backend/issues/328) として上流に報告しています ([#638](https://github.com/atinfinity/fastdds_transport_viz/issues/638))。

### ros2_tracing {#ros2_tracing}

LTTng 自身のもの以外のトレースポイントのプロバイダは `ros2` だけです。`rmw_*` のイベントは SHM と UDPv4
で種類が同じで、ハンドル、GID、メッセージのポインタ、タイムスタンプを持ち、locator や transport は
ありません (下ではコンテキストのフィールドと GID の大半を省いています)。

```text
$ lttng list -u            # while the talker and the listener run; providers of the listed events:
lttng_ust_lib  lttng_ust_statedump  lttng_ust_tracef  lttng_ust_tracelog  ros2

$ babeltrace2 <trace> | ...   # rmw events, 8 s each
                          default         FASTDDS_BUILTIN_TRANSPORTS=UDPv4
ros2:rmw_publisher_init         7               7
ros2:rmw_subscription_init      5               5
ros2:rmw_publish               57              96
ros2:rmw_take                  45              82

ros2:rmw_publisher_init: { rmw_publisher_handle = 0x62CEDE718570, gid = [ [0] = 1, [1] = 15, ... ] }
ros2:rmw_subscription_init: { rmw_subscription_handle = 0x62CEDE7460E0, gid = [ [0] = 1, [1] = 15, ... ] }
ros2:rmw_publish: { rmw_publisher_handle = 0x62CEDE718570, message = 0x7FFDF1567650, timestamp = 1797607030620988645 }
ros2:rmw_take: { rmw_subscription_handle = 0x62CEDE7460E0, message = 0x766F7AE37C80, source_timestamp = 0, taken = 0 }
```

## 使い分け {#which-to-use-when}

- どのノードが通信しているか: `rqt_graph`
- インストールとネットワークが正常か、QoS が合っているか: `ros2 doctor` (QoS は `rqt_graph` でも)
- 1 つのトピックのレートを手早く見る: `ros2 topic hz`
- ペアが SHM、UDP、TCP、data-sharing のどれを使うか、その理由と、何を変えればよいか:
  `ros2 transport list -v --advise`、`ros2 transport doctor`、`ros2 transport advise`。
  CI では `ros2 transport check`
- コールバックやノード間で時間がどこにかかっているか: ros2_tracing (ノードより先にトレースを開始する)
- 数時間にわたるグラフとアラート: Fast DDS Monitor

## このツールの限界 {#limits-of-this-tool}

動作環境は Linux、観測対象は Fast DDS だけです。出力はスナップショット (`--watch` では間隔ごと) で、
transport は `--stats` で実測するまではモデルによる予測です。ベンチマークではありません。
[制限事項](limitations.ja.md) を参照してください。
