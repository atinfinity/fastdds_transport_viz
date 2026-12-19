# fastdds_transport_viz

> 英語版が正です。この文書は 2026-12-19 時点の英語版に対応しています。

**ROS 2 の各トピックが Fast DDS のどの transport で通信しているか** — UDPv4、UDPv6、TCP、
共有メモリ (SHM)、zero-copy の data-sharing — を、**その理由とともに**表示します。

共有メモリや data-sharing を使えるのに UDP になっているトピックも動きはしますが、大きなメッセージではコストが高くなります。1 台のホストで測ると (Jazzy、Fast DDS 2.14.7)、UDPv4 は SHM に対して 1 MiB で約 1.3 倍 (中央値レイテンシ 1.34 ms に対して 1.02 ms、1 メッセージあたりの CPU 2114 µs に対して 1669 µs)、1 KiB では差は小さく 288 µs に対して 270 µs でした。差が大きいのは data-sharing との間ですが、data-sharing には bounded (サイズ上限のある) メッセージ型が必要なので、`sensor_msgs/PointCloud2` や `Image` は対象外です。4 MiB では UDPv4 の 5.04 ms に対して data-sharing は 1.96 ms、CPU は 7152 µs に対して 2131 µs でした。想定読者は、Linux 上の Fast DDS で ROS 2 ノードを動かしていて、トピックが期待どおりの transport を使っていることを確認したい人、または CI で検証したい人です ([ベンチマーク結果](verification-log.md#transport-benchmark-results))。

![web viewer のグラフ: 1 台のホスト上の 5 つのノード、transport (data-sharing、SHM、UDPv4) で色分けした矢印、/talker から /listener が SHM である理由](images/web-viewer-graph.jpg)

[web viewer](web-viewer.ja.md): ノードの組と transport ごとに矢印を引き、選んだ矢印には何が正しく何が問題かを表示します (図は detailed 表示。右が詳細ペイン)。
用語は [用語集](glossary.ja.md) に 1 行ずつまとめています。

同じペアを、すでに開いているかもしれないツールで見ることもできます。

| [rqt パネル](rqt.ja.md) | [Foxglove パネル](foxglove.ja.md) |
|---|---|
| ![rqt パネル: トピックとノードの組を transport とともに並べた表と、理由コードと選んだコードの対処を表示する Doctor タブ](images/rqt-panel.png) | ![Foxglove デスクトップアプリの Transport Viz パネル (ライブ): 3 つのペアの transport を色つきのピル (DATA_SHARING は橙、UDPv4 は青、SHM は緑) で表示](images/foxglove-panel-live.png) |
| rqt の他のパネルと並べて使う。Doctor タブがある。 | ライブ (`foxglove_bridge` か `transport_viz_web`)、または bag から、Foxglove の他のパネルと並べて使う。 |

## 目的から探す {#what-do-you-want-to-do}

- **試してみる。** [はじめに](getting-started.ja.md):
  [ビルド済みイメージ](getting-started.ja.md#docker-prebuilt-image-ghcr) またはビルド、デモノード 2 つ、
  最初の表。
- **トピックが SHM にならない。** [どの場合に当たるか](pitfalls.ja.md) を症状から対処まで。何を変えれば
  よいかは `--advise` と [`advise`](cli.ja.md#advise-configuration-to-apply) が示し、設定を変えた結果は
  [`whatif`](cli.ja.md#whatif-predict-a-setting) が予測します。
  zero-copy なら [data-sharing](data-sharing.ja.md)。
- **CI で使う。** [`check`](cli.ja.md#check-a-policy-of-expected-transports) で期待する transport の
  ポリシーを確かめ、[`diff`](cli.ja.md#diff-compare-two-documents) で 2 回の実行を比較します。
  どちらも [終了コード](cli.ja.md#exit-statuses) で結果が分かります。テストの中では
  [テストでトランスポートを検証する](testing.ja.md) のヘルパーを使います。
- **ブラウザで見る。** [Web viewer](web-viewer.ja.md): グラフ、表、Problems タブ、ライブモード、録画。
- **他のツールと並べて見る。** rqt なら [rqt パネル](rqt.ja.md)、Foxglove なら
  [Foxglove 拡張](foxglove.ja.md) (ライブまたは bag から)。
- **1 つのトピックを見る。** `ros2 transport list /chatter` (名前は完全一致。[詳細](cli.ja.md#topic-names))。
- **判定の仕方を知る。** [仕組み](how-it-works.ja.md): 判定ルールと理由コード。予測ではなく
  [実測](statistics.ja.md) するには。
- **自分に向いているか確かめる。** Linux 上の Fast DDS のノードには向いています。`rmw_fastrtps_cpp` は
  Humble、Jazzy、Lyrical、Rolling の既定の RMW なので、`RMW_IMPLEMENTATION` で別の RMW を選んで
  いなければ当てはまります ([`get_default_rmw_implementation`](https://github.com/ros2/rmw/blob/rolling/rmw_implementation_cmake/cmake/get_default_rmw_implementation.cmake)、2026-12-17 に確認)。別の RMW や OS
  ([制限事項](limitations.ja.md))、負荷試験には向きません。他のツールの用途:
  [使い分け](comparison.ja.md#which-to-use-when)。
- **複数のマシンにあるノード。** [複数のホスト](multiple-hosts.ja.md): ホストごとにエージェント、
  [`transport_viz_hosts`](cli.ja.md#transport_viz_hosts-the-documents-of-several-hosts-as-one) で文書を統合し、統合ビューで見る。

## すべてのページ {#all-pages}

- [はじめに](getting-started.ja.md) — ビルド (ネイティブ / Docker)、最初の実行、`--stats`、watch モード、web viewer、最初の確認事項
- [コマンドライン](cli.ja.md) — 書式、出力、`list` のオプション、終了コード
- [症状から引く](troubleshooting.ja.md) — ツールの表示、理由コードから、対処のある節へ引く
- [よくある落とし穴](pitfalls.ja.md) — よくある 8 つの問題の再現、見分け方、対処
- [他のツールとの違い](comparison.ja.md) — Fast DDS Monitor、`ros2 doctor`、`rqt_graph`、`ros2 topic hz` / `bw` との比較と使い分け
- [仕組み](how-it-works.ja.md) — 判定ルール、理由コード、ホストとアドレス、実行場所、watch モード
- [実測 transport (`--stats`)](statistics.ja.md) — statistics トピック、有効化、10 インスタンスの落とし穴
- [テストでトランスポートを検証する](testing.ja.md) — `fastdds_transport_viz_cli.testing`: unittest、pytest、`launch_testing` から transport やポリシーを検証する
- [予測の精度](prediction-accuracy.ja.md) — 予測が実測とどのくらい一致したか: Jazzy で検証できた participant 対 159 件中 159 件、およびこの数字の限界
- [Data-sharing (zero-copy)](data-sharing.ja.md) — ROS 2 トピックが既定で `SHM` になる理由と data-sharing の有効化
- [複数のホスト](multiple-hosts.ja.md) — 複数マシンのノードを 1 つの画面に: ホストごとのエージェント、`transport_viz_hosts`、統合ビュー
- [Web viewer](web-viewer.ja.md) — `--json` 出力のグラフ表示とトピックごとにまとめた表、ライブモード (`transport_viz_web`) とその履歴、録画と再生 (`--record`)、Prometheus の `/metrics`、JSON スキーマ
- [rqt パネル](rqt.ja.md) — ペアとその transport、問題を、rqt の他のパネルと並べて表示
- [Foxglove 拡張](foxglove.ja.md) — `/transport_viz/document` の文書のペアの表を、ライブまたは bag から Foxglove のパネルに表示
- [MCP サーバー](mcp.ja.md) — `ros2 transport mcp`: ペア、問題とその対処をアシスタントへ
- [用語集](glossary.ja.md) — 9 つの用語を 1 行ずつ
- [制限事項](limitations.ja.md) — 対象外のこと、検証済みの環境
- [Architecture](architecture.md) (英語) — コンポーネント、1 回の実行の流れ、データモデル、Fast DDS 2.14/3.x の互換層、拡張ポイント
- [開発環境とシナリオ](development.md) (英語) — Docker 環境、パッケージ構成、検証ノード、マルチコンテナのシナリオ
- [テストと CI](tests-and-ci.md) (英語) — テスト、継続的インテグレーション、品質宣言
- [規模の検証とベンチマーク](verification.md) (英語) — 規模の検証の手順、オーバーヘッドの測定、transport のベンチマーク
- [リリース手順](release.md) (英語)
- [ロードマップ](roadmap.md) (英語)
- [変更履歴](changelog.md) (英語) — 各パッケージの CHANGELOG.rst と Releases ページ
- [検証ログ](verification-log.md) (英語) — 日付つきの規模の検証結果と検証の記録

## プロジェクト {#project}

ソースと Issue: [github.com/atinfinity/fastdds_transport_viz](https://github.com/atinfinity/fastdds_transport_viz)
(Apache-2.0)。品質宣言 (REP 2004、Level 3、英語):
[`fastdds_transport_viz`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/fastdds_transport_viz/QUALITY_DECLARATION.md)、
[`fastdds_transport_viz_cli`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/fastdds_transport_viz_cli/QUALITY_DECLARATION.md)、
[`rqt_fastdds_transport_viz`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/rqt_fastdds_transport_viz/QUALITY_DECLARATION.md)。脆弱性の報告:
[SECURITY.md](https://github.com/atinfinity/fastdds_transport_viz/blob/main/SECURITY.md)。
