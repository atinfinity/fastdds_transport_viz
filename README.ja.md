# fastdds_transport_viz

[English](README.md) | 日本語

> 英語版が正です。この文書は 2026-12-30 時点の英語版に対応しています。

[![CI](https://github.com/atinfinity/fastdds_transport_viz/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/atinfinity/fastdds_transport_viz/actions/workflows/ci.yml)
[![Coverage](https://coveralls.io/repos/github/atinfinity/fastdds_transport_viz/badge.svg?branch=main)](https://coveralls.io/github/atinfinity/fastdds_transport_viz?branch=main)

ドキュメントサイト: <https://atinfinity.github.io/fastdds_transport_viz/ja/>

**ROS 2 の各トピックが Fast DDS のどの transport で通信しているか** — UDPv4、UDPv6、TCP、
共有メモリ (SHM)、zero-copy の data-sharing — を、**その理由とともに**表示します。

共有メモリや data-sharing を使えるのに UDP になっているトピックも動きはしますが、大きなメッセージではコストが高くなります。1 台のホストで測ると (Jazzy、Fast DDS 2.14.7)、UDPv4 は SHM に対して 1 MiB で約 1.3 倍 (中央値レイテンシ 1.34 ms に対して 1.02 ms、1 メッセージあたりの CPU 2114 µs に対して 1669 µs)、1 KiB では差は小さく 288 µs に対して 270 µs でした。差が大きいのは data-sharing との間ですが、data-sharing には bounded (サイズ上限のある) メッセージ型が必要なので、`sensor_msgs/PointCloud2` や `Image` は対象外です。4 MiB では UDPv4 の 5.04 ms に対して data-sharing は 1.96 ms、CPU は 7152 µs に対して 2131 µs でした。想定読者は、Linux 上の Fast DDS で ROS 2 ノードを動かしていて、トピックが期待どおりの transport を使っていることを確認したい人、または CI で検証したい人です ([ベンチマーク結果](docs/verification-log.md#transport-benchmark-results))。

![web viewer のグラフ: 1 台のホスト上の 5 つのノード、transport (data-sharing、SHM、UDPv4) で色分けした矢印、/talker から /listener が SHM である理由](docs/images/web-viewer-graph.jpg)

[web viewer](docs/web-viewer.ja.md): ノードの組と transport ごとに矢印を引き、選んだ矢印には何が正しく何が問題かを表示します (図は detailed 表示。右が詳細ペイン)。

同じペアを、すでに開いているかもしれないツールで見ることもできます。

| [rqt パネル](docs/rqt.ja.md) | [Foxglove パネル](docs/foxglove.ja.md) |
|---|---|
| ![rqt パネル: トピックとノードの組を transport とともに並べた表と、理由コードと選んだコードの対処を表示する Doctor タブ](docs/images/rqt-panel.png) | ![Foxglove デスクトップアプリの Transport Viz パネル (ライブ): 3 つのペアの transport を色つきのピル (DATA_SHARING は橙、UDPv4 は青、SHM は緑) で表示](docs/images/foxglove-panel-live.png) |
| rqt の他のパネルと並べて使う。Doctor タブがある。 | ライブ (`foxglove_bridge` か `transport_viz_web`)、または bag から、Foxglove の他のパネルと並べて使う。 |

- *このトピックは本当に共有メモリか?* writer → reader のペアごとの transport を示します。
- *なぜ違うのか?* すべての判定に [理由コード](docs/glossary.ja.md) が付きます。
- *何を変えればよいか?* 各コードの対処と、それを適用する設定を示します。

同じマシンの talker と listener で、listener は `FASTDDS_BUILTIN_TRANSPORTS` により UDP のままです (①)。
`ros2 transport list /chatter --watch` が原因 (②) と対処法 (③) を示し、別の端末でこの環境変数なしに listener を起動し直すと、
表が自動で更新されてペアは SHM になります (④):

![ros2 transport list /chatter --watch を動かした端末: UDPv4 の listener は原因と対処つきの warning、listener を起動し直すと同じ表が SHM と ok に変わる](docs/images/readme-before-after-notes.ja.gif)

```
$ ros2 run demo_nodes_cpp talker &> /dev/null &
$ FASTDDS_BUILTIN_TRANSPORTS=UDPv4 ros2 run demo_nodes_cpp listener &> /dev/null &
$ ros2 transport list /chatter
TOPIC     PUBS  SUBS  TRANSPORT  VERDICT
/chatter  1     1     UDPv4 x1   warning
  ! /talker@local -> /listener@local: same host, but the reader has no shared
    memory transport (reader-no-shm-locator)
    fix: Enable SHM on the reader's participant: unset
      FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA …
…
$ pkill listener
$ ros2 run demo_nodes_cpp listener &> /dev/null &
$ ros2 transport list /chatter
TOPIC     PUBS  SUBS  TRANSPORT  VERDICT
/chatter  1     1     SHM x1     ok: shared memory
…
```

ほかのノードがない Jazzy での実行結果を短縮したもので、`…` は省略した部分です。詳細は `-v`、問題ごとの報告は
[`doctor`](docs/cli.ja.md#doctor-コードごとの報告) で見られます。用語は
[用語集](docs/glossary.ja.md) に 1 行ずつ。[ほかの出力](docs/cli.ja.md#出力)。

## クイックスタート

Docker で、デモノード 2 つをコンテナの中で動かして試します (1 行ずつ実行):

```
docker run --rm -it ghcr.io/atinfinity/fastdds_transport_viz:jazzy bash
ros2 run demo_nodes_cpp talker &> /dev/null & ros2 run demo_nodes_cpp listener &> /dev/null &
ros2 transport list -v --explain /chatter
```

ペアは `SHM` になり、表の下に理由コードの説明が出ます。自分のノードを見るには、ノードが動いている Linux
ホストで、ノードと同じディストリビューションのタグ (`:humble`、`:jazzy`、`:lyrical`) を使います:

```
docker run --rm --net host --ipc host ghcr.io/atinfinity/fastdds_transport_viz:jazzy \
    ros2 transport list -v
```

ノードに設定している環境変数は `-e` で渡します ([詳細](docs/getting-started.ja.md#docker-prebuilt-image-ghcr))。
イメージは[最新リリース](https://github.com/atinfinity/fastdds_transport_viz/releases)です。その後に入った変更
([CHANGELOG](src/fastdds_transport_viz/CHANGELOG.rst) の Forthcoming にあるもの) には、
[ネイティブ環境でのビルド](docs/getting-started.ja.md#ネイティブ環境-推奨) か
[開発用イメージ](docs/getting-started.ja.md#docker-開発用イメージ) が必要です。

## できること

- **[予測](docs/how-it-works.ja.md#decision-rules)**: discovery データだけで、ペアごとに。観測対象のノードに変更は不要です。
- **[実測](docs/statistics.ja.md)**: `--stats` で、パケットを運んだ transport、遅延、レート、欠落。
- **[対処](docs/cli.ja.md#advise-適用できる設定)**: `--explain`、`--advise`、`doctor` の報告、設定そのものを出す `advise`、設定を変えた結果を予測する [`whatif`](docs/cli.ja.md#whatif-predict-a-setting)。
- **[CI 向け](docs/cli.ja.md#check-期待するトランスポートのポリシー)**: ポリシーと照らす `check`、2 回の実行を比べる `diff`、スキーマ付きの `--json`、`--csv`。
- **[ライブ](docs/web-viewer.ja.md)**: 端末での `--watch`、録画もできる web viewer、Prometheus の `/metrics`、[rqt パネル](docs/rqt.ja.md)、[Foxglove 拡張](docs/foxglove.ja.md)。
- **[アシスタント向け](docs/mcp.ja.md)**: Model Context Protocol サーバー `ros2 transport mcp`。
- **[複数のホスト](docs/multiple-hosts.ja.md)**: 複数のホストの文書を 1 つに統合し、web viewer か JSON で見る。
- **環境**: [共有メモリ](docs/how-it-works.ja.md#環境の共有メモリ)、[カーネルカウンタ](docs/how-it-works.ja.md#kernel-counters-of-the-host)、[discovery の負荷](docs/how-it-works.ja.md#discovery-load)。

| ROS 2 ディストリ | Fast DDS | 備考 |
|---|---|---|
| Humble | 2.6 | 予測のみ (バイナリに statistics モジュールが無い) |
| Jazzy | 2.14 | 予測 + `--stats` による実測 |
| Lyrical | 3.6 | 予測 + `--stats` による実測 |
| Rolling | 3.x (head) | Fast DDS の main を追従。CI では best-effort 扱いで必須チェックではない |

## 自分に向いているか

トピックがどの transport をなぜ使うかを見る、それを変える、CI で確かめるためのツールです。別の RMW や OS、
負荷試験には向きません。`rmw_fastrtps_cpp` は Humble、Jazzy、Lyrical、Rolling の既定の RMW なので、
`RMW_IMPLEMENTATION` で別の RMW を選んでいなければ使えます
([`get_default_rmw_implementation`](https://github.com/ros2/rmw/blob/rolling/rmw_implementation_cmake/cmake/get_default_rmw_implementation.cmake)、2026-12-17 に確認)。他のツールの用途: [使い分け](docs/comparison.ja.md#使い分け)。

### 制限事項

- **Fast DDS の RMW 専用**: `rmw_fastrtps_cpp` と、Lyrical までの `rmw_fastrtps_dynamic_cpp`。
- **Linux 専用。** Docker Desktop からホスト上のノードは観測できません。
- **ノードと同じ場所で実行する必要があります**: 同じドメイン、環境変数、XML プロファイル、ネットワーク/IPC 名前空間。
- **rclcpp のプロセス内通信は見えません**: `use_intra_process_comms(true)` のペアは Fast DDS 自身のプロセス内配送と同じく `intra-process` と表示され、`--stats` でも配送は表示されません。[詳細](docs/limitations.ja.md)。
- **負荷試験ではありません**: 観測は短時間です。[すべての制限事項](docs/limitations.ja.md)。

## ドキュメント

ドキュメントサイト: <https://atinfinity.github.io/fastdds_transport_viz/ja/>

| ページ | 内容 |
|---|---|
| [はじめに](https://atinfinity.github.io/fastdds_transport_viz/ja/getting-started/) | ビルド (ネイティブ / Docker)、最初の実行、最初の確認事項 |
| [症状から引く](https://atinfinity.github.io/fastdds_transport_viz/ja/troubleshooting/) | ツールの表示、理由コードから、対処のある節へ引く |
| [よくある落とし穴](https://atinfinity.github.io/fastdds_transport_viz/ja/pitfalls/) | よくある 8 つの問題の再現、見分け方、対処 |
| [コマンドライン](https://atinfinity.github.io/fastdds_transport_viz/ja/cli/) | 書式、出力、`list` のオプション、終了コード |
| [仕組み](https://atinfinity.github.io/fastdds_transport_viz/ja/how-it-works/) | 判定ルールと理由コード |
| [テストでトランスポートを検証する](https://atinfinity.github.io/fastdds_transport_viz/ja/testing/) | unittest、pytest、`launch_testing` 向けの `assert_transport` と `check` |
| [Web viewer](https://atinfinity.github.io/fastdds_transport_viz/ja/web-viewer/) | グラフ、表、ライブモード、録画 |
| [すべてのページ](https://atinfinity.github.io/fastdds_transport_viz/ja/#all-pages) | data-sharing、実測、他のツールとの違い、開発 |
| [Contributing](CONTRIBUTING.md)、[Security](SECURITY.md) (英語) | 貢献の方法、脆弱性の報告方法 |

実際のスタックでの結果: Nav2 と MoveIt 2 をそれぞれ 1 つのコンテナで動かすと、意図しない UDP のペアは 0 % でした
([Stack results](docs/verification-log.md#stack-results-v1))。予測と実測の比較では、Jazzy で検証できた
participant 対 159 件がすべて一致し、1314 ペアは検証できませんでした (大半は intra-process のペアで、測れる transport 上の通信がありません)
([予測の精度](docs/prediction-accuracy.ja.md))。

## ロードマップ

未対応のものをテーマ別に挙げます。正は
[issue tracker](https://github.com/atinfinity/fastdds_transport_viz/issues) で、全体は
[Roadmap](https://atinfinity.github.io/fastdds_transport_viz/ja/roadmap/) (英語) にあります。

- 配布: rosdistro への bloom リリース ([#50](https://github.com/atinfinity/fastdds_transport_viz/issues/50))。index への登録はレビュー中 ([ros/rosdistro#56210](https://github.com/ros/rosdistro/pull/56210)) で、そのあと release リポジトリ ([#594](https://github.com/atinfinity/fastdds_transport_viz/issues/594)) と最初のリリース ([#595](https://github.com/atinfinity/fastdds_transport_viz/issues/595))。
- upstream への報告: Fast DDS と eProsima へ ([#157](https://github.com/atinfinity/fastdds_transport_viz/issues/157)、[#198](https://github.com/atinfinity/fastdds_transport_viz/issues/198)、[#100](https://github.com/atinfinity/fastdds_transport_viz/issues/100))。
- Rolling: `rmw_fastrtps` が `FASTRTPS_DEFAULT_PROFILES_FILE` を読まなくなった件 ([#329](https://github.com/atinfinity/fastdds_transport_viz/issues/329))。
- DDS Security (SROS2): `--stats` と、未検証の構成 ([#49](https://github.com/atinfinity/fastdds_transport_viz/issues/49))。

## 品質宣言

[REP 2004](https://www.ros.org/reps/rep-2004.html) の Quality Level 3、Linux のみ: [`fastdds_transport_viz`](src/fastdds_transport_viz/QUALITY_DECLARATION.md)、[`fastdds_transport_viz_cli`](src/fastdds_transport_viz_cli/QUALITY_DECLARATION.md)、[`rqt_fastdds_transport_viz`](src/rqt_fastdds_transport_viz/QUALITY_DECLARATION.md) (英語)。

## ライセンス

Apache-2.0
