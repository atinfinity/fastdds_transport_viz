# 他のツールとの違い

> 英語版が正です。この文書は 2026-11-30 時点の英語版に対応しています。

これらのツールはそれぞれ別の問いに答えるもので、併用できます。2026-11-30 に、Fast DDS Monitor
4.2.0 (ドキュメントとソースを確認。実行はしていません)、ros2cli 0.32 (Jazzy) と 0.40 (Lyrical)、
rqt_graph 1.5.6 (Jazzy) と 1.8.5 (Lyrical) について確認しました。

| ツール | 分かること | 分からないこと |
|---|---|---|
| [Fast DDS Monitor](https://dds-monitor.docs.eprosima.com/en/latest/) | Fast DDS の統計の時系列グラフ。ホスト、プロセス、エンドポイントとその locator。locator ごとのパケット数とバイト数。QoS の不一致、デッドライン超過、サンプルの欠落。アラート | writer → reader のペアの transport の名前や、それが選ばれた理由 (locator から読み取ることはできます)。統計なしでの予測 |
| `ros2 doctor` | プラットフォーム、パッケージ、ネットワークインターフェース、RMW。publisher / subscriber の全ペアの QoS 互換性 | locator、transport、共有メモリ、通信量 |
| `rqt_graph` | どのノードがどのトピックでつながっているか。エッジのツールチップに QoS | 接続が何で運ばれているか、そのレート、遅延、欠落 |
| `ros2 topic hz` / `bw` | コマンド自身が作る subscription が受け取るレートと帯域 | 既存のペアのこと。既存のペアは変わらず、新しいペアは別の transport を使うことがあります |
| `ros2 transport` (このツール) | ペアごとの transport と、その reason code と対処。`--stats` で実測値 | [後述](#このツールの限界) |

## 使い分け

- どのノードが通信しているか: `rqt_graph`
- インストールとネットワークが正常か、QoS が合っているか: `ros2 doctor`
- 1 つのトピックのレートを手早く見る: `ros2 topic hz`
- ペアが SHM、UDP、TCP、data-sharing のどれを使うか、その理由と、何を変えればよいか:
  `ros2 transport list -v --advise`、`ros2 transport doctor`、`ros2 transport advise`。
  CI では `ros2 transport check`
- 数時間にわたるグラフとアラート: Fast DDS Monitor

## このツールの限界

動作環境は Linux、観測対象は Fast DDS だけです。出力はスナップショット (`--watch` では間隔ごと) で、
transport は `--stats` で実測するまではモデルによる予測です。ベンチマークではありません。
[制限事項](index.ja.md#制限事項) を参照してください。
