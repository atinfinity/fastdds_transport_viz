# 他のツールとの違い {#compared-with-other-tools}

> 英語版が正です。この文書は 2026-12-19 時点の英語版に対応しています。

これらのツールはそれぞれ別の問いに答えるもので、併用できます。2026-11-30 に、ros2cli 0.32 (Jazzy) と
0.40 (Lyrical)、rqt_graph 1.5.6 (Jazzy) と 1.8.5 (Lyrical) について確認しました。Fast DDS Monitor
4.2.0 (オープンソースの Community 版。`eprosima/vulcanexus:jazzy-desktop` イメージで、Fast DDS 3.6.2。
Pro 版は調べていません) と ros2_tracing (Jazzy の tracetools 8.2.6、Fast DDS 2.14.7) は、2026-12-19 に
`demo_nodes_cpp` の talker と listener に対して、既定の transport (SHM) と
`FASTDDS_BUILTIN_TRANSPORTS=UDPv4` で実行しました ([検証ログ](verification-log.md#verification-results)、英語)。
この 2 つの「分からないこと」はこの実行によるもので、行のそれ以外はドキュメントによります。

| ツール | 分かること | 分からないこと |
|---|---|---|
| [Fast DDS Monitor](https://dds-monitor.docs.eprosima.com/en/latest/) | Fast DDS の統計 (遅延、スループットなど) の時系列グラフ。ホスト、ユーザー、プロセス、participant、エンドポイント、トピックと、participant が告知する locator (Info パネル) とエンドポイントが告知する locator (データベースのダンプ)。locator ごとのネットワーク遅延。QoS の不一致、デッドライン超過、サンプルの欠落。アラート。locator ごとのパケット数とバイト数 (`RTPS_SENT`) も統計にはありますが、今回の実行では空のままで、グラフのダイアログにも項目がありません | writer → reader のペアの transport の名前や、それが選ばれた理由。locator は告知されたもので、使われたものではありません。既定の transport では participant と `rt/chatter` の writer / reader はどれも SHM と UDPv4 の両方を並べるため、ペアの transport を読み取れるのは 1 種類だけのとき (たとえば UDPv4 のみ) です。統計なしでの予測 |
| `ros2 doctor` | プラットフォーム、パッケージ、ネットワークインターフェース、RMW。publisher / subscriber の全ペアの QoS 互換性 | locator、transport、共有メモリ、既存のペアの通信量 (`ros2 doctor hello` は、自身のメッセージでホスト間の疎通を確認します) |
| `rqt_graph` | どのノードがどのトピックでつながっているか。エッジのツールチップに QoS。QoS や型が合わないトピックは赤で表示 | 接続が何で運ばれているか、そのレート、遅延、欠落 |
| `ros2 topic hz` / `bw` | コマンド自身が作る subscription が受け取るレートと帯域 | 既存のペアのこと。既存のペアは変わらず (Jazzy で実測)、新しいペアは別の transport を使うことがあります |
| [ros2_tracing](https://github.com/ros2/ros2_tracing) | rclcpp / rcl / rmw の LTTng トレースポイントから、コールバックの実行時間、コールバック間の時間、メッセージの経過時間とサイズ。rclcpp のプロセス内通信も含む | rmw より下の層のこと (locator、メッセージがどの transport で運ばれたか)。`rmw_publisher_init`、`rmw_subscription_init`、`rmw_publish`、`rmw_take` のイベントにあるのはハンドル、GID、メッセージのポインタ、タイムスタンプで、SHM と UDPv4 で同じです。Fast DDS のトレースポイントのプロバイダはありません。ドキュメントによれば、init のイベントを記録するにはノードの起動前にトレースセッションを開始しておく必要があります (未確認) |
| `ros2 transport` (このツール) | ペアごとの transport と、その reason code と対処。`--stats` で実測値 | [後述](#limits-of-this-tool) |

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
