# Foxglove 拡張

> 英語版が正です。この文書は 2026-12-05 時点の英語版に対応しています。

Foxglove 拡張は [Foxglove](https://foxglove.dev) にパネル **Transport Viz** を 1 つ追加します。fastdds_transport_viz の
writer -> reader のペア、それぞれの transport と警告を、Foxglove の他のパネルと並べ、そのタイムライン上に表示します
([#313](https://github.com/atinfinity/fastdds_transport_viz/issues/313))。ツールが `/transport_viz/document` に
publish する文書を、foxglove_bridge 経由のライブまたは bag から読みます。文書の読み方は web viewer と同じなので、
内容は [web viewer](web-viewer.ja.md) の表と同じです。グラフ、履歴、問題の一覧には web viewer があり、rqt と並べるには
[rqt パネル](rqt.ja.md) があります。

## 表示 {#what-it-shows}

Foxglove の現在時刻における、トピックの最新の文書を表示します。ライブでは最も新しい文書、bag の再生中はその時点の
文書なので、transport がデータと一緒に動きます。1 ペア 1 行です:

| 列 | |
|---|---|
| Topic | ペアのトピック |
| Writer → reader | 2 つのノード。ツールチップにそれぞれのホスト |
| Transport | 予測した transport。[`list`](cli.ja.md#出力) の `TRANSPORT` 列と同じ |
| Confidence | `certain` か `likely` ([理由コード](how-it-works.ja.md#理由コード)) |
| Measured | パケットを運んだ transport ([`--stats`](statistics.ja.md) のとき) |
| Verdict | ペアの判定。レベル (ok、likely、warning、error) で色分け |
| Warnings | 警告の理由コード。ツールチップに、文章つきの指摘 |

表の上のバーには、トピック、ペアの数 (隠した内部トピックのペアの数)、文書を観測した時刻を表示します。文書でない
メッセージには表の代わりにその理由を、まだメッセージのないトピックにはそのことを表示します。

## 文書を publish する {#publish-the-documents}

パネルが読むのは `/transport_viz/document` の `std_msgs/msg/String` のメッセージで、1 メッセージが
`--watch --json` の文書 1 つです。書くツールは 2 つあります:

- **ライブで、またはデータの bag に:** [`--watch --publish`](cli.ja.md#--watch---publish-the-documents-as-a-topic)
  は `--watch` の各フレームをこのトピックに publish します。`transport_viz_web` も `--publish` を渡します
  ([bag と並べる](web-viewer.ja.md#next-to-a-bag)):

  ```
  ros2 transport list --watch --stats --publish
  ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1 --publish
  ```

  Foxglove からは、ノードと同じ場所で起動した [foxglove_bridge](https://docs.foxglove.dev/docs/visualization/ros-foxglove-bridge)
  を通して、他のトピックと同じように見えます。`ros2 bag record` ではデータの bag に入り、Foxglove はそれを
  ファイルとして開けます。
- **録画から、後で:** [`ros2 transport bag`](cli.ja.md#bag-a-recording-as-a-rosbag2-bag) は `--watch --json` の
  録画 (`transport_viz_web --record rec.jsonl`) を、同じトピックの bag に、各文書の時刻で書きます。`--changes-only`
  を付けると、ペアが変わった文書だけを残すので、長い実行でも bag が小さく保てます。`--storage mcap` は Foxglove
  自身の形式である MCAP で書きます。

  ```
  ros2 transport bag rec.jsonl -o run1_transport --changes-only --storage mcap
  ```

## インストール {#install}

2.3.0 の次のものからは、各 [リリース](https://github.com/atinfinity/fastdds_transport_viz/releases) に拡張が
`atinfinity.fastdds-transport-viz-foxglove-X.Y.Z.foxe` として添付されます。ダウンロードして、Foxglove で:

- `.foxe` ファイルを Foxglove のウィンドウにドラッグする、または
- 拡張機能 (Extensions) の設定を開き、ローカルの拡張としてインストールする。

その後、パネルの一覧から **Transport Viz** をレイアウトに追加します。

ソースからビルドするには、Node.js 22.18 以降で `foxglove/` の中で: `npm ci && npm run package` が `.foxe` を
書き、`npm run local-install` がビルドをこのユーザーの Foxglove デスクトップアプリにインストールします
([foxglove/README.md](https://github.com/atinfinity/fastdds_transport_viz/blob/main/foxglove/README.md))。

## 設定 {#settings}

パネルの設定は Foxglove の設定サイドバーにあり、レイアウトに保存されます:

- **Topic**: 文書のトピック。既定は `/transport_viz/document`。データソースの `String` のトピックから選べるので、
  リマップした文書のトピック (`--ros-args -r /transport_viz/document:=/other`) や、`ros2 transport bag --topic`
  で書いたトピックにも使えます。
- **Hide internal topics**: 既定で有効。`/parameter_events`、`/rosout`、まとめられたバッファの付随トピック
  (そのカウンタは親トピックのペアに含まれています) のペアを、web viewer と同じように隠します。同じ切り替えが表の
  上のバーにもあります。

## 制限 {#limits}

- **文書だけで、`transport_viz_web` のライブストリームは読みません。** パネルが読むのはトピックで、
  `transport_viz_web` の `/events` ストリームには接続しません。パネルにそのソースを加えることは予定しています
  ([#313](https://github.com/atinfinity/fastdds_transport_viz/issues/313))。そのソースには、
  アプリがストリームを読めるように、Foxglove アプリのオリジンを付けた `transport_viz_web --allow-origin`
  が必要になります ([別オリジンのページ](web-viewer.ja.md#pages-of-another-origin))。
- **表だけです。** グラフ、Problems タブ、履歴はありません。それらは web viewer にあります。
- **文書全体です。** 1 メッセージが文書全体で、数千ペアでは数 MB になります ([制限事項](limitations.ja.md))。
  長い実行では `ros2 transport bag --changes-only` の bag を使ってください。
