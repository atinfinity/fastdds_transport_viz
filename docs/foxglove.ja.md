# Foxglove 拡張 {#foxglove-extension}

> 英語版が正です。この文書は 2026-12-13 時点の英語版に対応しています。

Foxglove 拡張は [Foxglove](https://foxglove.dev) にパネル **Transport Viz** を 1 つ追加します。fastdds_transport_viz の
writer -> reader のペア、それぞれの transport と警告を、Foxglove の他のパネルと並べ、そのタイムライン上に表示します
([#313](https://github.com/atinfinity/fastdds_transport_viz/issues/313))。ツールが `/transport_viz/document` に
publish する文書を、foxglove_bridge 経由のライブまたは bag から、あるいは
[`transport_viz_web` から直接](#live-from-transport_viz_web) 読みます。文書の読み方は web viewer と同じなので、
内容は [web viewer](web-viewer.ja.md) の表と同じです。グラフ、履歴、問題の一覧には web viewer があり、rqt と並べるには
[rqt パネル](rqt.ja.md) があります。

## 表示 {#what-it-shows}

![Foxglove の web アプリで transport_viz_web からライブで読んだ Transport Viz パネル。3 ペアのうち DATA_SHARING と SHM のペアは判定が ok、UDPv4 のペアは reader に共有メモリの transport がないという警告](images/foxglove-panel-live.png)

Foxglove の現在時刻における、トピックの最新の文書を表示します。ライブでは最も新しい文書、bag の再生中はその時点の
文書なので、transport がデータと一緒に動きます。1 ペア 1 行です:

| 列 | |
|---|---|
| Topic | ペアのトピック |
| Writer → reader | 2 つのノード。ツールチップにそれぞれのホスト |
| Transport | 予測した transport。[`list`](cli.ja.md#what-it-prints) の `TRANSPORT` 列と同じ。[web viewer](web-viewer.ja.md) の表と同じ色の pill で表示し、`likely` のペアは点線の枠と `?` が付く |
| Confidence | `certain` か `likely` ([理由コード](how-it-works.ja.md#reason-codes)) |
| Measured | パケットを運んだ transport ([`--stats`](statistics.ja.md) のとき) |
| Verdict | ペアの判定。レベル (ok、likely、warning、error) で色分け |
| Warnings | 警告の理由コード。ツールチップに、文章つきの指摘 |

表の上のバーには、トピック (ライブソースではサーバーとそのストリームの状態)、ペアの数 (隠した内部トピックのペアの数)、
文書を観測した時刻を表示します。文書でない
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

## transport_viz_web からライブで {#live-from-transport_viz_web}

パネルは [`transport_viz_web`](web-viewer.ja.md#live-mode) の `/events` ストリームから、トピックも
foxglove_bridge も使わずに文書を直接読むこともできます。**Source** を **Live (transport_viz_web)** に、
**Server URL** をサーバーにします。既定はサーバー自身の既定と同じ `http://localhost:8765` です。ストリームは
パネルの接続時に最新の文書を、その後は新しい文書を毎回、文書全体で送るので、表は最も新しい文書を表示します。
Foxglove のタイムライン、再生、シークでは動きません。

web アプリから読むには、サーバーが web アプリにストリームを読ませる必要があります。`--allow-origin` にアプリの
オリジンを付けて起動します ([別オリジンのページ](server.ja.md#pages-of-another-origin)):

```
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1 --allow-origin https://app.foxglove.dev
```

- **どのオリジンか。** web アプリ `https://app.foxglove.dev` はそのオリジンを送ります。macOS のデスクトップ
  アプリは、`--allow-origin` なしで起動したサーバーのストリームを読めます。デスクトップアプリのオリジンは
  Foxglove が文書化していないので、別の OS のデスクトップアプリでストリームを読めないときは、パネルがオリジンを
  示します。状態の末尾が
  `Is transport_viz_web running, with --allow-origin ORIGIN?` になり、`ORIGIN` はパネルが動いているページの
  オリジンです。その値を指定してください。状態にオリジンが出ないときは、アプリのオリジンが不透明 (`null`) で、
  どのサーバーも許可できません (`--allow-origin` は `null` を拒否します)。そのときはトピックを使ってください。
  `transport_viz_web` は `--verbose` でもリクエストの `Origin` をログに出さないので、読むのはパネルです。
- **https と http。** `https://app.foxglove.dev` のページは、別ホストの `http://` サーバーを読めません。
  サーバーが何を許可しても、ブラウザが混在コンテンツとしてブロックします。`localhost` と `127.0.0.1` の
  サーバーはブラウザの例外なので、web アプリは同じコンピュータのサーバー、またはそこへ転送したサーバー
  (`ssh -L 8765:localhost:8765 HOST` で、URL は `http://localhost:8765`) を読めます。別ホストのサーバーには、
  デスクトップアプリを使うか、foxglove_bridge 経由のトピックを使ってください。
- **ローカルネットワークへのアクセス。** Chrome は、web アプリが初めて `localhost` に接続するとき、
  `app.foxglove.dev` にローカルネットワーク上のデバイスへのアクセスを許可するかを尋ねます。許可するまで
  バーは `connecting to URL` のままで、許可すると表が埋まります。ブロックしたときは、Chrome のサイト設定
  (アドレスバー左のアイコン) で許可し直してください。他のブラウザも同じように尋ねることがあります。
- **URL** は `http://` か `https://` だけで、ユーザー名、クエリ、フラグメントは付けられません。パスは残ります
  (`http://HOST/viz` は `http://HOST/viz/events` を読みます)。それ以外の値は拒否され、パネルは接続せずに
  その理由を表示します。

ストリームの状態はバーに出ます:

| 状態 | |
|---|---|
| `connecting to URL` | パネルがストリームを開き、サーバー、またはブラウザが[ローカルネットワークへのアクセス](#live-from-transport_viz_web)を許可するのを待っています |
| `live` | ストリームが開いています。表はその最新の文書です |
| `not connected to URL, retrying` | ストリームがまだ開いていません。URL で何も待ち受けていないときなどです。ブラウザが数秒ごとに試し続けます |
| `connection lost, reconnecting` | 開いていたストリームが切れました。サーバーの指定どおり、ブラウザが 1 秒後に開き直します |
| `cannot read URL; retrying in 5 s` | ブラウザが諦めました。サーバーがオリジンを許可していないときです。パネルが 5 秒ごとにストリームを開き直します |
| `the stream ended: …` | `transport_viz` が終了し、サーバーが止まりました。接続し直すにはソースか URL を変えてください |

## 複数のホスト {#multiple-hosts}

ノードが複数のマシンにあるときは、[`transport_viz_hosts`](multiple-hosts.ja.md) が各ホストの文書を統合して配信します。
**Source** を **Live (transport_viz_web)** に、**Server URL** を `http://<merge>/hosts/<id>/` (ホストの id は統合した文書にあります) に
すると、パネルはそのホストを表示します。`/hosts/<id>/events` を読み、表はそのホストの文書です。
[https と http](#live-from-transport_viz_web) の注意と `--allow-origin` は、他のサーバーと同じです。

- **統合した文書は表示しません。** 統合サーバー自身のアドレスは統合した文書で、パネルは表示しません。
  ホストの id と、代わりに指定する URL を表示します。
- **status は警告になります。** サーバーがホストを `stale`、`unreachable`、`incompatible` と伝えると、バーに status つきで
  そのメッセージを表示します。表は最後の文書を保持し、次の文書が来るまで最新ではないと表示します。
- ホストの URL への **404** (サーバーがまだそのホストをポーリングしていないとき) は、再接続します。

全ホストの統合表示には [web viewer](web-viewer.ja.md#merged-view) を使ってください。

## インストール {#install}

2.3.0 の次のものからは、各 [リリース](https://github.com/atinfinity/fastdds_transport_viz/releases) に拡張が
`atinfinity.fastdds-transport-viz-foxglove-X.Y.Z.foxe` として添付されます。Foxglove にはアカウントが必要で、無料プランで足ります
([Getting started](https://docs.foxglove.dev/docs/getting-started))。その後:

1. **拡張をインストールする。** `.foxe` をダウンロードし、デスクトップアプリでも web アプリでも Foxglove の
   ウィンドウにドラッグします ([Extensions](https://docs.foxglove.dev/docs/extensions))。
2. **データソースを開く。** パネルはレイアウトに置きます。レイアウトが表示されていなければ、bag や
   サンプルなどのデータソースを開きます。[ライブソース](#live-from-transport_viz_web)ではデータソースは何でもよく、
   パネルはそれを読みません。
3. **パネルを追加する。** 上部バーのパネル追加ボタンを押し、**Transport Viz** を検索して追加します。
4. **設定する。** パネルのタイトルバーの設定ボタンを押すと、サイドバーに[設定](#settings)が出ます。
   トピックの文書を読むなら **Source** は **Topic** のまま、サーバーから読むなら **Source** を
   **Live (transport_viz_web)** にして **Server URL** を設定します。

ソースからビルドするには、Node.js 22.18 以降で `foxglove/` の中で: `npm ci && npm run package` が `.foxe` を
書き、`npm run local-install` がビルドをこのユーザーの Foxglove デスクトップアプリにインストールします
([foxglove/README.md](https://github.com/atinfinity/fastdds_transport_viz/blob/main/foxglove/README.md))。

## 設定 {#settings}

パネルの設定は Foxglove の設定サイドバーにあり、レイアウトに保存されます:

- **Source**: 既定の **Topic** は、データソースのトピックを Foxglove のタイムライン上で読みます。
  **Live (transport_viz_web)** はサーバーの `/events` ストリームを読みます
  ([transport_viz_web からライブで](#live-from-transport_viz_web))。
- **Server URL**: ライブソースのときだけ。`transport_viz_web` のサーバーで、既定は `http://localhost:8765`。
- **Topic**: 文書のトピック。既定は `/transport_viz/document`。データソースの `String` のトピックから選べるので、
  リマップした文書のトピック (`--ros-args -r /transport_viz/document:=/other`) や、`ros2 transport bag --topic`
  で書いたトピックにも使えます。ライブソースでは使いません。
- **Hide internal topics**: 既定で有効。`/parameter_events`、`/rosout`、`/bond` (lifecycle のハートビート)、まとめられたバッファの付随トピック
  (そのカウンタは親トピックのペアに含まれています) のペアを、web viewer と同じように隠します。同じ切り替えが表の
  上のバーにもあります。

## 制限 {#limits}

- **ライブソースはタイムライン上にありません。** ストリームの最新の文書だけを表示します。再生もシークもできず、
  データと一緒に記録もされません。それらが必要なら文書をトピックに publish してください。web アプリからは
  このコンピュータのサーバーにしか届きません ([https と http](#live-from-transport_viz_web))。
- **表だけです。** グラフ、Problems タブ、履歴はありません。それらは web viewer にあります。
- **文書全体です。** 1 メッセージが文書全体で、数千ペアでは数 MB になります ([制限事項](limitations.ja.md))。
  長い実行では `ros2 transport bag --changes-only` の bag を使ってください。
