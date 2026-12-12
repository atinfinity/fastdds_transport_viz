# Web viewer

> 英語版が正です。この文書は 2026-12-12 時点の英語版に対応しています。

`web/index.html` は `transport_viz --json` の文書をグラフとして描画します。ホストが列、ROS ノードが
箱 (文書が証明する範囲で、プロセスと IPC namespace の中に入れ子)、writer → reader の各ペアが transport ごとに色分けされた矢印です。静的ページ (素の HTML/JS と
同梱の d3) なので、ビルドもサーバーも不要で、`file://` からオフラインで動きます。(`model.js` が文書の
モデルと書式、`verdicts.js` が simple 表示の文言、`scene.js` がレイアウトと矢印の形状、`replay.js` が録画の読み込みとそのタイムライン、
`app.js` が描画を受け持ちます。)

![graph view](images/web-viewer-graph.jpg)

## 開き方 {#open-it}

```
transport_viz --json --stats > snapshot.json
open web/index.html            # macOS。あるいはファイルをダブルクリック
```

文書の読み込み方は 3 通りです。

- **Open…** ボタン (ファイル選択)
- ページ上のどこかにファイルをドラッグ & ドロップ
- `index.html?src=<URL>` で文書を取得 (ページを HTTP で配信しているときだけ。例えば `web/` で
  `python3 -m http.server`。ブラウザは `file://` からの `fetch` を禁止しています)

同じ 3 通りで録画 (複数の文書を並べた JSON Lines ファイル、`.jsonl`。
[録画と再生](#recording-and-replaying) 参照) も開けます。

`?src=`、`?sample=`、`?live=` のどれも付けずに開くと、ページは空の状態です。短い説明と **Open…**、
**Load sample**、ファイルをドロップする案内が出ます。読み込めない `?src=` は、理由をグラフの上の
枠に出します (HTTP のステータス、「JSON として不正」、`file://` のときだけブラウザが `fetch` を
禁止していること)。

サンプルは `web/sample/sample.json` で、talker/listener ノードと、statistics を有効にした bounded
検証ノードの実際のキャプチャです。`index.html?sample=1`、または **Load sample** (空の状態、
または別の文書を開いた後は **⋯** メニュー) で表示します。ヘッダーの先頭に **SAMPLE** チップが付き、
次の文書を開くと消えます。

文書を開いたとき、グラフがグラフ領域より広い (または高い) と、全体が見えるように一度だけ縮小して
表示します (100 % より大きくはしません)。収まるグラフはそのまま表示します。その後の表示位置は
利用者のものです。ホイールで拡大縮小、ドラッグで移動でき、フィルタ、ライブ更新、矢印の表示/非表示で
動くことはありません。60 % より縮小すると、矢印のラベル、トランスポートのピル、junction 名は隠れます
(選択中またはホバー中の矢印と junction は表示されたままです)。
## simple 表示と detailed 表示 {#simple-and-detailed}

[CLI の表](cli.ja.md#simple-and-detailed)と同じく、表示は 2 つあります。どちらも同じペアを出しますが、
既定の simple 表示は 1 つのペアについて示す情報を絞ります
([#299](https://github.com/atinfinity/fastdds_transport_viz/issues/299))。

| | simple | detailed |
|---|---|---|
| 詳細ペイン | ペアごとに言葉での判定、問題とその対処、遅延と損失。測定グリッドと理由は常に表示。endpoint の詳細と決定パスは Detailed のみ (**Show everything** ボタンで切り替え) | 理由コードを含むすべて |
| 矢印 | 判定を示すツールチップ (ペアが 1 つなら最初の問題も) | ツールチップなし |
| **Table** タブ | トピック、publisher、subscription、transport、(測れていれば) 遅延と損失、判定 | すべての列 |
| ツールバー | トピックのフィルタと "hide ROS internal topics"。ほかのフィルタと操作、箱の凡例は **More** の中 (既定値でないものは常に表示) | すべてのフィルタと操作 |
| ヘッダ | 共有メモリ、ホスト、discovery の行 (**SHM / Fast DDS** チップの中) は、警告があるときだけ | すべての行 |

ヘッダの **Simple** / **Detailed** で切り替えます。選択はブラウザが記憶し、アドレスにも入ります。
`?view=simple` と `?view=detailed` は記憶された選択より優先されます。
以降の節とほかのページの説明は detailed 表示のものです。ペアやエンドポイントのカードについての説明
(endpoint の host と GUID、決定パスなど) は、detailed 表示にだけ出ます。

## ページの構成 {#the-page}

- **ヘッダ。** タブ、文書の名前、2 つのチップ。**SHM / Fast DDS** は共有メモリ (`/dev/shm`)、ホスト、
  discovery (Fast DDS) の行を開きます。どれかに警告があると琥珀色になります。
  **Simple** / **Detailed** はセグメント式の切り替えです。**Open…** と **Compare…** でファイルを選び、
  **⋯** メニューに **Load sample** と **Save recording** があります。
- **transport チップ。** ツールバーには transport ごとのチップがあり、そのペア数が付きます。色の凡例と
  フィルタを兼ね、クリックでその transport を隠す/出す (隠したチップは薄くなります)。
- **凡例。** グラフの左下のオーバーレイに、文書にある箱と線幅の意味が出ます。
- **矢印のラベル。** トピックは控えめな文字で、transport はその色のピルで示します。確信度が `likely` なら transport の後に `?` が付きます。
- **選択。** 矢印やペアの行 (とゴースト) を選ぶと、グラフのそれ以外が減光します。選んだものとその両端のノードはそのままです。トピックの junction の点を選ぶと、そのトピックの全ペア (表の行も) が選ばれ、スポークと端点以外が減光します。ノードを選んでも減光しません。
- **詳細ペイン。** 右側。上にタイトル (ペア、ノード、問題) と閉じる **×** ボタンがあります。ペアでは
  **verdict カード** (バッジと verdict の下に、そのペアがその verdict になった理由を 1 文で示します。説明の行の代わりです)、警告の対処を示す **How to fix**、6 つのセルの **Measured** グリッド (測れていないものは
  ダッシュ)、**Why** (理由と警告ごとの折りたたみ行。1 行のタイトルとコードで、開くと説明と `tip`。
  `tip` は、警告がまだ挙げていないコードの対処です)、書き手と読み手の **Endpoints** が並びます。
  左端のバーをドラッグすると幅を変えられます (320 px からウィンドウの 60 % まで。矢印キーでも。幅はブラウザが記憶します)。
- **ダークモード。** ブラウザの `prefers-color-scheme` に従います。専用の切り替えはありません。

## グラフの読み方 {#reading-the-graph}

| 要素 | 意味 |
|---|---|
| 列 | ホスト (`local`、`host:<id>`、または statistics から得たホスト名) |
| 箱 | ROS ノード。赤い `+N unmatched` は相手のいないトピック |
| ノードを囲む細い枠 | ノードが複数あるプロセス ([#254](https://github.com/atinfinity/fastdds_transport_viz/issues/254)、[#442](https://github.com/atinfinity/fastdds_transport_viz/issues/442))。GUID prefix から判定します。ラベルは statistics があれば `pid <n>`、なければ prefix の `process <バイト>` で、枠の上に 1 回だけ出し、中のノードに pid の行はありません。ノードが 1 つのプロセスに枠はなく、pid か `process <バイト>` はノードの 2 行目に出ます。複数のプロセスにまたがるノードはどの枠にも入らず、名前の下に `<n> processes` と出ます。凡例の「process」は、そのような枠がグラフにあるときだけ出ます |
| 行列 `pid 72 · 43 node pairs (4 warnings)` `matrix \| lines` | ノードが 2 個以上あるプロセスの枠にはすべて `matrix \| lines` の切り替えが付きます ([#516](https://github.com/atinfinity/fastdds_transport_viz/issues/516))。ノードが 8 個を超え、そのノード同士を結ぶ矢印が 30 本を超えるプロセスは、既定で行列として描きます ([#510](https://github.com/atinfinity/fastdds_transport_viz/issues/510))。それ以外のプロセスは矢印で開き、`matrix` で行列に切り替えられます (ラベルは `<label> · N node pairs` になり、ラベルが収まるように行列の幅を広げます。`lines` の枠では長いプロセス名を `…` で切り、全文はマウスを載せると出ます)。行列ではノード名が行 (writer) と列 (reader) になり、セルは writer → reader のノードの組で、中にトピック数を出します。色は transport の色 (複数の transport なら灰色)、ペアに warning があれば赤い縁、diff では `+` / `-` / `~` の印が付きます。セルにマウスを載せると 2 つのノード名とトピックが出ます。セルをクリックすると右のパネルにそのペアの一覧が出ます。行名・列名をクリックするとそのノードを選び、その行と列を強調して、外向きの矢印を個別に描きます。行は、プロセス内で通信する相手のノード数の多い順、同数なら名前順です。枠のラベルの `lines` をクリックすると矢印で描き (下記)、`matrix` で戻ります。どちらのモードを選んだかは、ページを開いている間、プロセスごとに保たれます。`?inside=lines` を付けると密なプロセスを矢印で開きます。それ以外のプロセスは常に矢印で開きます。ほかのプロセスとの間の束ねた矢印は、どちらのモードでも同じです |
| 枠のラベル `pid 72 · 211 arrows inside hidden (20 warnings) · show` (`lines`) | `lines` モードでは、ノードが 8 個を超え、そのノード同士を結ぶ矢印が 30 本を超えるプロセスは、内部の矢印を描きません。ほかのプロセスへの矢印を読みやすくするためです ([#499](https://github.com/atinfinity/fastdds_transport_viz/issues/499))。ラベルは隠した矢印の数と、そのうちの warning の数を示します (1 件なら `1 warning`、0 件なら括弧は出ません)。クリックすると描き (`211 arrows inside (20 warnings) · hide`)、もう一度クリックすると隠します。プロセス内のノードを選ぶとそのノードの矢印だけを描いて残りを薄くし、Table の行を選んだときも同じです 外のノードと畳んだプロセスを結ぶ矢印は、ノード・向き・トランスポートごとに 1 本へ束ね、枠の辺につないで、トピック名 (複数ならその数) と届くノード数を示します (`/clock → 20 nodes · SHM`)。クリックするとその pair の一覧が出ます。プロセス内のノードを選ぶと、そのノードの矢印だけ個別に描きます。プロセス内の矢印は線だけで、ラベルは付けません (詳細は右のパネル)。その矢印を単独で選んだときはラベルが付きます。内部を表示した状態 (`?inside=show`) ではすべて個別に描くため、重なることがあります。 |
| `/bt_navigator_navi…poses_rclcpp_node` | 箱に収まらない長いノード名は、先頭と末尾を残して中ほどを省略します。全名は箱にマウスを載せると表示されます。箱の幅は変わりません |
| 枠 `the tool's IPC namespace` | ツールと同じ IPC namespace にいると証明できたノード ([後述](#ipc-namespaces-and-processes)) |
| 矢印 | 2 ノード間の同じ transport・同じ確信度の writer → reader ペアを束ねたもの。ラベル (transport の色のピル) はペアが 1 つなら `<topic> · <TRANSPORT>` (確信度が `likely` なら transport の後に `?`)、N 個のペアを束ねたものなら `<N> topics · <TRANSPORT>`。線が減るトピックは [ジャンクション](images/web-viewer-junction.jpg) で描くため、この矢印は引きません |
| ジャンクション | トピック名を 1 回だけ添えた小さな点 ([例](images/web-viewer-junction.jpg))。トピックのノード箱が 3 つ以上 (writer と reader の合計) あり、ペアごとに 1 本の矢印を引くより線が減るときに使います。たとえば publisher 2 × subscriber 3 なら 矢印 6 本が スポーク 5 本になります (`web/sample/junction.json`)。正確には、スポーク (ノード・役割・transport ごとに 1 本) の数が 矢印の数より少ないトピックだけです。publisher または subscriber が 1 つのトピック、2 × 2 のトピック、transport が混在して スポークが増えるトピックは、従来どおりペアごとの矢印です。スポークはノードと点を結び、transport のピルが付き、矢じりは reader 側にだけ付きます。点をクリックするとトピックの全ペアを選択し (詳細ペインに一覧)、いずれかのペアに warning があれば 点とそのスポークに赤いハローが付きます。畳まれた密プロセス frame の内側とマトリクスでは使いません |
| 丸い箱 | Discovery Server (`SERVER` / `BACKUP` の participant。アナウンスされた名前、なければ `Discovery Server`、下に最初の locator)。そのホストの列に出ます ([#86](https://github.com/atinfinity/fastdds_transport_viz/issues/86)) |
| `CLIENT` タグ | participant が `CLIENT` / `SUPER_CLIENT` とアナウンスしたノード。文書がどのサーバーか判定できた場合はラベルのない灰色の点線がサーバーへ伸びます ([how-it-works.ja.md](how-it-works.ja.md#run-it-where-the-nodes-run) 参照)。transport の凡例の外で、束ねられません |
| 色 | UDPv4 青 · UDPv6 水色 · TCP 紫 · SHM 緑 · DATA_SHARING 橙 · NONE 灰 (ツールバーの transport チップと、グラフ左下の凡例) |
| 破線 | 確信度 `likely` |
| 琥珀色の縁 | 警告が 1 つ以上ある (例: `measured-transport-mismatch`)。そのペアの `!` バッジは琥珀色の三角形で、行列のセルの枠とジャンクションの縁も琥珀色 |
| 赤い縁 | エラー (通信できない) のペアが 1 つ以上ある。`!` バッジは赤い四角のまま、セルの枠とジャンクションの縁も赤。凡例には "warning" (琥珀色) と "error" (赤) が出ます |
| `✕ IPC split` | SHM か data-sharing を使うはずが異なる IPC namespace にいるペア (`shm-ipc-namespace-split`) を含む矢印。ツールの namespace の枠をまたぐペアは枠にも件数が出て、件数をクリックするとその問題が選択されます |

![行列で描いた密なプロセス](images/dense-matrix.jpg)

![行列のセルを選択したところ](images/dense-matrix-node.jpg)

`?inside=` で、密なプロセス (ノードが 8 個を超え、そのノード同士を結ぶ矢印が 30 本を超えるもの) をページを開いたときにどう描くかを決めます。それ以外のプロセスは値によらず矢印で開きます。

| 値 | 動作 |
|---|---|
| `matrix` (既定) | 行列で描く |
| `lines` | 内部の矢印を隠す ([#499](https://github.com/atinfinity/fastdds_transport_viz/issues/499) の表示) |
| `show` | `lines` で内部の矢印もすべて描く (`index.html?src=nav2.json&inside=show`) |

`pid 72 · 43 node pairs` の例と画像は、Nav2 ではなく密なプロセスのテスト用データ (`web/test/dense_fixture.js`) のものです。`lines` の行の `pid 72 · 211 arrows` の例は、`/bond` を表示していた #509 より前のフィルタで見た Nav2 のキャプチャです。矢印の大半は `/bond` です。今の既定のフィルタでは、このプロセスの内部の矢印は 30 本で、普通に描かれます。

矢印をクリックすると詳細ペインにそのペアの一覧が出ます。transport、確信度、実測トラフィック、
理由コードとその説明・対処 (文書の `reason_code_descriptions` / `reason_code_remedies` から)、locator、QoS
(reliability、durability、data-sharing、設定されていれば deadline、liveliness、ownership、
partition)、`data-sharing` 行 (writer の履歴のサイズと、エンドポイントの data-sharing セグメントが
ツールの `/dev/shm` にあるか、[#163](https://github.com/atinfinity/fastdds_transport_viz/issues/163))、そして文書に `participants` があればエンドポイントごとの
`shm` 行 (その participant のツールの IPC 名前空間からの SHM 可視性と、アナウンスされた SHM
ポートのロック状態、[#125](https://github.com/atinfinity/fastdds_transport_viz/issues/125))、エンドポイントが ROS 2 の type hash をアナウンスしていれば
その先頭 8 文字を出す `type hash` 行 (マウスを乗せると全体が出ます、[#85](https://github.com/atinfinity/fastdds_transport_viz/issues/85)) です。`unbounded` 行には、
[型が data-sharing を使えない原因](data-sharing.ja.md#which-types-can-use-it)のメンバーが、ツールにわかる場合に出ます
([#251](https://github.com/atinfinity/fastdds_transport_viz/issues/251))。ノードをクリックするとプロセス、IPC namespace、publisher、subscription、
相手のいないトピックが出ます。さらに、アナウンスした discovery プロトコル、participant の prefix、
metatraffic locator、エンドポイント数、測れていれば送った metatraffic が出ます
([discovery の負荷](how-it-works.ja.md#discovery-load) を参照。以前のバージョンの文書では、クライアントにだけ、最後の 2 つを除いて
出ます)。クライアントならそのサーバーが、サーバーならそれに紐づくクライアントの一覧も出ます。

ヘッダの 1 行目にはドメイン、観測時刻、件数が出て、最後に statistics の要約が付きます。文書が
持っているサンプル数と、ツールが取り逃したぶんがあれば `N lost` です。その損失で実測まで失われた
ときは `!stats-samples-lost` の印が続きます (印にマウスを乗せると説明と対処が出ます)。この印が
あるときは、実際には通信していてもペアが `(unmeasured, delivered)` と表示されることがあります。印は文書の
`stats.warnings` に従うので、印の無い `N lost` は害の無かった損失です ([statistics.ja.md](statistics.ja.md#large-systems) 参照)。

ヘッダの 2 行目は `transport_viz` が動いた環境の共有メモリの要約です (文書の `shm`
オブジェクト。[how-it-works.ja.md](how-it-works.ja.md#shared-memory-of-the-environment) 参照): `/dev/shm` の容量、
Fast DDS が置いているもの、stale なファイル、`shm-*` の警告。3 行目は文書の `host` オブジェクト、
つまり文書を作ったマシンの [カーネルカウンタ](how-it-works.ja.md#kernel-counters-of-the-host) と、
データグラムを失ったノードです (無い文書には行自体がありません)。最後の行には、通常の discovery でなかった
場合のツール自身の参加の仕方 (`observed as SUPER_CLIENT of UDPv4 …` や Easy Mode のアドレス) と、文書にあれば
[discovery の負荷](how-it-works.ja.md#discovery-load) が出ます。その後ろに警告が付くことがあります。
`SIMPLE` の participant が 40 以上あるときの `!discovery-participants-high`、文書を作ったホストの `SIMPLE` の
participant が無線インターフェースにバインドされているときの `!discovery-multicast-over-wifi` (info)、測った
metatraffic がノードの送ったそれ以外のすべてより多く、かつ 10 kB/s 以上のときの `!discovery-traffic-dominant`
(info) です。説明と対処はそれぞれのツールチップに出て、**Problems** タブには環境についてのコードとして、1 つ目は
warning、あとの 2 つは info で載ります。

**Table** タブは CLI の `--verbose` と同じ形です: トピックごとの見出し行の下にペア行が並びます。
見出し行にはドキュメントのトピック集計 (`topics[]`) が出ます: writer / reader の数、ペアが使う
トランスポート、最も遅いペアの遅延、欠落 (RTPS_LOST はトピックごとに 1 回だけ数え、再送は合計)、
unmatched の理由です。ペア行を足し合わせることはないので、フィルタでペアを隠しても見出しの数字は
変わりません。`Hz` はペアごとにしかないので見出しでは空欄です。見出しをクリックするとそのトピックの
ペアを畳んだり開いたりできます。ツールバーのボタン (Table タブでだけ表示) で一括にでき、表示は
開いているトピックが 1 つでもあれば **Collapse all**、すべて畳まれていれば **Expand all** です。
列見出しをクリックするとトピックは集計値で、トピック内のペアは各自の値でソートされます
(数値は数値として、値のないものは最後)。statistics があればペア行に観測中に運ばれたパケット数と
バイト数、遅延、1 秒あたりに届いたサンプル数 (`Hz`、ホバーで窓の長さ)、欠落も出ます。長いセルは … で切れ、ホバーで全文が出ます。
窓が狭いと表は横にスクロールします。

`--all` で取得したサービスとアクションは、グループ全体で 1 つの見出し行になります。
`SERVICE` / `ACTION` のバッジが付き、`rq/` / `rr/` トピックではなくサービス名・アクション名で
表示され、その下にメンバーのペア行が並びます
([#84](https://github.com/atinfinity/fastdds_transport_viz/issues/84))。writer / reader の
セルは向きごとのメンバーペア数 (完全なサービスは `1`/`1`、完全なアクションは `3`/`5`)、型は
メンバーの型から末尾を取り除いたものです。サービスなら `_Request` / `_Response` を取り除いた
サービスの型、アクションなら `_SendGoal_Request`、`_GetResult_Response`、`_FeedbackMessage` などを
取り除いたアクションの型 (`example_interfaces/action/Fibonacci`) です。試すための capture として
`sample/services.json` があります (`index.html?src=sample/services.json`)。グラフは変えて
いません。エッジは矢印であり矢印には向きがあるので、メンバーごとのままです。

![table view](images/web-viewer-table.jpg)

フィルタ (トピックの正規表現、ノードの正規表現、transport のチェックボックス、`/parameter_events`、
`/rosout`、`/bond` (lifecycle のハートビート。管理ノード間の全結合になる) と、すべての endpoint が親トピックに畳み込まれた (`buffer_parent_guid`) native buffer の
コンパニオントピックを隠す「hide ROS internal topics」) はグラフ、表、矢印のパネルに適用されます (ノードの
パネルはそのノードの全トピックを常に表示)。ノードの
フィルタは `--node` と同じ意味論です。writer か reader が一致するノードに属するペアを残し、グラフ
には一致したノード (強調表示。表示中のペアが無くても残る) と残ったペアの相手ノードを描き、それ以外
は隠します。不正な正規表現は赤枠で表示され、何も絞り込みません。
正規表現の欄への入力は、打鍵が 100 ms 止まった時点、または Enter か欄からフォーカスが外れた時点で
適用されます。

### IPC namespace とプロセス {#ipc-namespaces-and-processes}

同じ IPC namespace のノードは SHM を使え、異なる namespace のノードは使えません。ビューアが
描くのは文書が証明することだけです
([#254](https://github.com/atinfinity/fastdds_transport_viz/issues/254))。

- 枠 `the tool's IPC namespace` には、ツールが自分の namespace で待ち受けていると確認した
  participant (`shm_visibility` が `visible`、またはツール自身の participant) のノードが入ります。
- `other IPC namespaces` は枠のない見出しです。ツールの namespace にはいないノード
  (`not-visible`) ですが、どれとどれが同じ namespace かは文書からは分かりません。
- `IPC namespace not known` は残りのノードです (`unprobed`、例えば SHM locator がないもの)。
  別ホストの participant は調べられません。どのノードについても分からない列に見出しは出ません。
- プロセスは pid ではなく GUID prefix から判定します。2 つのコンテナが同じ pid を持つことが
  あるためです。他ベンダの prefix からはプロセスが分からないので、プロセスの枠は付きません。ある
  participant について分かったことは、別の participant と矛盾しない限り、プロセス全体に
  当てはめます。

`shm-ipc-namespace-split-but-*` の警告もあるペアは split と表示しません。

### 矢印の太さ: bytes/s {#arrow-width-bytess}

ツールバーの **width: bytes/s**、またはアドレスの `&width=bytes` で、矢印をその上で実測した RTPS の
bytes/s の太さで描きます ([#255](https://github.com/atinfinity/fastdds_transport_viz/issues/255))。既定ではオフで、
[statistics](statistics.ja.md) の無い文書では選べません。目盛りは対数で、どの文書でも同じです。
1 kB/s までは 1.5 px、10 kB/s で 3 px、1 MB/s で 6 px、100 MB/s 以上は 9 px です。
このうち 3 つが凡例に出ます。矢印をクリックすると詳細ペインに数値が出ます。

数値の意味:

- writer のプロセス (participant) が reader の locator へ送ったバイト数 (`measured` 列と同じもの) を
  `observation_seconds` で割った、観測全体の平均です。ライブモードでは「since the watch started」、
  つまり watch の開始からの平均なので、一時的な通信の影響はゆっくり薄れるだけで消えません。録画では
  表示中のフレームの、比較では表示中の文書の値です。
- 矢印自身の transport のぶんだけです。2 プロセス間のパケットが別の transport を通っていた場合、
  矢印に太さは付かず、パネルがその transport を示します。
- トピックの通信量ではありません。Fast DDS は participant と locator ごとに数えるので、同じ
  2 プロセス間の矢印とペアはすべて同じカウンタを共有し、そこには他のトピックやプロトコル自身の通信
  (heartbeat、ACK) も入ります。束ねた矢印では locator ごとに 1 回だけ数え、ペアごとには数えません。
  同じ 2 プロセスのノード間の 2 本の矢印には、同じ通信が 2 回現れます。太さを足し合わせることはできません。
- マルチキャストの locator は、グループの reader それぞれの矢印で数えます (パネルに出ます)。
  束ねた矢印 (frame edge) も同じです。1 つの束の中では 1 回、別の束ではまた全量を数えます。
  wire 上では 1 回しか送られないので、太さの合計が wire 上の通信量を超えることがあります。
- 下限値です。最初の statistics サンプルが届く前に送られたぶんは入りません。

実測の無い矢印は通常の太さのまま薄く描き、0 とは表示しません。プロセスが statistics を publish して
いない writer、DATA_SHARING (RTPS のデータを送らない) と NONE、1 プロセス内のエンドポイント、消えたペア、
不正なカウンタ、そしてパケットが 1 つも数えられていないリンクです。無通信のリンクとカウンタを失った
リンクは[区別できません](statistics.ja.md) (`measured` 列の `(idle)` も両者を区別しません)。どれかはパネルに出ます。束ねたペアの一部だけ実測
された場合は、実測の無いペアの数がパネルに出ます。`measured.locators` より前の文書には全 transport の合計
しか無いので、矢印自身の transport だけが含まれる場合に限って使います。この合計では locator を区別できないので、
複数の reader が共有するマルチキャストの locator は 1 本の矢印で 2 回以上数えられることがあり、
パネルもそれを示せません。

このモードの間、選択した矢印は太さを保ったまま青い輪郭が付き、矢じりは同じ大きさになり、赤・緑・橙の縁は
太さの外側に付きます。

## Problems タブ {#problems}

**Problems** タブは、文書の理由コードと警告コードを `transport_viz doctor` と同じくコードごとに
まとめて一覧します。重大度、コードと説明、出現したペアとトピックの数、対処です。タブのピルは
表示中のエラーと警告のコードの数を `E · W` (例 `2 · 3`、0 の側は省略) で示し、エラーのコードが
あれば赤、警告だけなら黄です。同じ数は header の problems summary にも出て、クリックすると
Problems タブが開きます。Problems タブの表示中、統合ビュー、数えるものがないときは隠れます。
**error**、**warning**、**info** のチェックボックスで行を
選びます。info (正常な状態と観測の限界) は、最初はオフです。

行をクリックすると (またはフォーカスして Enter か Space。↑ と ↓ で行を移動)、そのペアを選択します。
ペアはグラフと表の両方で強調表示され、詳細ペインには説明、対処、最初の 100 ペアが出ます。ペアを
クリックするとそのカードが開きます。`transport_viz` が動いた環境についての警告
(`shm-stale-files`、`stats-samples-lost` など) には `environment` のバッジが付きます。ペアは無く、
何も選択しません。

重大度と、各ペアで数えるコードは文書のもの (`reason_code_severities` と各ペアの
`problem_codes`) で、viewer は独自の表を持ちません。フィルタが無く、内部トピックを表示していれば、
件数は文書を書いた版の `transport_viz doctor --all` と同じで、テストは両者を同じ報告と照合します。
それ以外では件数は表示中のもので、表の上の行がそう伝えます。

- トピック、ノード、transport のフィルタはペアに適用されます。ペアの無いトピック (`no-matching-*`)
  にはトピックと内部トピックのフィルタだけが、環境にはどれも適用されません。
- `--all` の無い `doctor` は ROS トピックでないものを除きますが、viewer にそのフィルタはありません。

これらのフィールドができる前の文書には重大度がありません。その場合、タブは数字を出さず、生の理由と
警告を **Found as** の `reason` / `warning` として並べ、件数が `doctor` (別のコードが説明する
コードを除く) と異なる可能性があると伝えます。

現れたコードには `+` が付き、無くなったコードは `-` の行として残ります。ライブモードでは 3 フレームの
間 (再起動したサーバの最初のフレームは何とも比較しません)、2 つの文書の比較では比較している間ずっと
です。before なしで開いた `diff --json` の文書と、変化を持つ録画やライブ履歴のフレームでは、代わりに各行に追加 (`+`) と変化 (`~`) のペア数が出ます。印は、フィルタに関係なく文書全体を比べたもの
です。録画やライブ履歴をたどっている間は描かれません。片方の文書だけが重大度を持つときも描かれず、
これは表の上の行が伝えます。

## 判定パス {#decision-path}

選択したペア (表の行、または選択した Problems のペア) のカードは、
[判定ルール](how-it-works.ja.md#decision-rules) がどのようにその transport に至ったかを示します。ツールが
問う順に並んだ問い、このペアの答えとその根拠のコード、ほかの答え、そして最後に予測された transport です。
**what the endpoints announce** を開くと、その問いについて文書が持つ両端の情報が出ます。経路が通らない
問いは *not asked on this path* として並びます。

コードが無いことで決まる答えもあり、その場合は *no code says otherwise* と出ます。型や QoS のコードが
無いペアには、ツールが見つけられる不一致がありません。`shm-ipc-namespace-split` の無いペアには、ツールから
見える分断がありません。ペアのコードから答えが分からないときは、経路はそこで *cannot be told from this
document* となって止まり、transport は出ません。その先の問いは *not reached or not known* として並びます。

経路は予測です。統計 (`--stats`) があると、その下に 2 つ目のリスト **Measured** が破線のレール
(問わない問いは点線) で続きます。ルールの `measured` の表
([#309](https://github.com/atinfinity/fastdds_transport_viz/issues/309)) の問いを、統計がペアを判定する
順に、同じ形で並べたものです。ここで **what was announced and measured** を開くと、文書が持つ両端の情報と、
統計がそのペアについて実測したものが出ます。最後には、実測が予測をどうしたかが出ます。
*confirmed: X*、*replaced by X*、*prediction kept: X* のいずれかで、X は文書にあるペアの transport です。
実測が予測を置き換えず (保つ、確かめる、または分からない問いで止まる)、予測の経路が別の transport で
終わる場合は、その下の行がそう伝えます。
続く **Other codes** には、どちらの経路も扱わないコードが並びます。統計の無い文書では、リストの代わりに
*Not measured* と出ます。`measured` の表が無い版の、統計のある文書では、実測されたものと、ルールが出さない
コードが経路の下に続きます。実測が transport を変えた場合は、文書の transport (*the document reports …*)
がその行に出ます。

問いは文書のもの (`decision_rules`、
[#257](https://github.com/atinfinity/fastdds_transport_viz/issues/257)) で、viewer は独自の表を持ちません。
コードがまだ無かった版については、コードが無いことから何も言えません。そのためツールは、同じルールによる判定と
一緒にしか問いを書きません。以前の版の文書と、それらから `diff` が作る文書には問いが無く、カードはそう伝えて、
ほかのカードと同じようにコードを並べます。

## 2 つの文書の比較 {#comparing-two-documents}

viewer は `transport_viz diff` の比較 ([how-it-works.ja.md](how-it-works.ja.md#comparing-two-snapshots)
参照) をブラウザ内で行います。方法は 3 つ:

- **Compare with…** で 2 つ目の文書を読み込むと、表示中の文書 (before) とそれ (after) を比較し、
  after の文書を表示します。**Open…** は従来どおり文書を置き換え、比較も終わります。
- `index.html?src=before.json&diff=after.json` は両方を取得します (`?src=` と同じく HTTP で配信
  している場合)。`&key=guid` で GUID キーになります。
- `changes` オブジェクトを既に持つ文書、つまり `transport_viz diff --json` や `transport_viz whatif --json`
  (ある設定で動くペア) の出力、`--watch --json` のフレームは、そのまま強調表示されます。

ヘッダには before の文書 (`vs 2026-09-13T09:00:00Z by node key`)、ツールバーには CLI と同じ
`changes:` の要約、印の付いたペアとそのノードだけを残す **changes only**、そしてここで比較した場合は
**key** (既定の `node` か `guid`。それぞれが何を乗り越えるかは
[how-it-works.ja.md](how-it-works.ja.md#comparing-two-snapshots)) が出ます。比較そのものは
`web/model.js` の `diffDocuments()` で、C++ の関数の移植です。同じ fixture (`web/sample/diff_before.json`、
`diff_after.json`、`diff.json`) に対してバイナリの出力と一致することをテストしているので、両者は
食い違いません。

| 要素 | 意味 |
|---|---|
| `+` 緑 | ペアが現れた (表の行、矢印のハロとラベル) |
| `~` 橙 | transport、確信度、実測 transport、選ばれた locator、実測 locator、警告のいずれかが変わった。表には `before → after` の transport、ペアのカードには変わった項目が出る |
| `-` 灰、点線、斜体 | ペアが消えた。表の末尾に以前の transport 付きの薄い行 (before の文書がある場合)、両端のノードがまだあれば点線の矢印 |

ライブモードでは、どの印も変化から 3 フレーム残ってから消えます (CLI の `--watch` と同じ)。
最新のフレームで追加または変化した行とエッジは短く強調され (ghost は対象外)、エラーと警告の数が
増えると Problems のピルが 1 回点滅します。繰り返しも、レイアウトの移動もありません。OS の
reduced motion 設定では強調も点滅もしません。

## ライブモード {#live-mode}

`transport_viz_web` (`web/serve.py` からインストール。Python 標準ライブラリのみ) は
`transport_viz --watch --json` をサブプロセスとして実行し、viewer と、新しい文書ごとの
Server-Sent Events ストリームを配信します。

<!-- keep in sync with the text below -->
```mermaid
sequenceDiagram
    participant B as ブラウザ
    participant W as transport_viz_web
    participant T as transport_viz --watch --json
    W->>T: サブプロセスとして実行
    B->>W: GET / (index.html?live=1 へリダイレクト)
    B->>W: /events に接続
    W-->>B: 最新の文書をすぐ送る
    loop 新しい文書ごと
        T-->>W: 文書 (1 行)
        W-->>B: /events で文書を送る
    end
    B->>W: GET /latest.json
    W-->>B: 最新の文書
```

```
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1
# transport_viz_web: listening on http://127.0.0.1:8765/  (serving .../share/fastdds_transport_viz/web)
```

表示された URL を開きます。`/` は `index.html?live=1` にリダイレクトされ、`/events` に接続して
文書ごとに再描画します。選択状態、フィルタ、ズームは保たれます (レイアウトは決定的なので位置が
跳びません)。ヘッダにはライブ状態と最終更新時刻が出ます。受信したフレームはページに残ります
([ライブ履歴](#live-history))。`/latest.json` は常に最新の文書を返します (`?src=/latest.json` で使えます。両方あるときは
`?live=1` が優先)。

接続が切れたとき (サーバーの停止、ネットワークの切断、ラップトップのスリープなど) は、
直前の文書を表示したままヘッダが「live: connection lost, reconnecting…」になり、ブラウザは
1 秒ごとに再接続を試みます (ストリームが `retry: 1000` で指定します。ブラウザ既定は 3 秒)。
サーバーは新しい接続ごとに最新の文書を送るので、再びサーバーが待ち受けていれば次の
`--interval` を待たずにこの表示は消えます。

### ライブ履歴 {#live-history}

viewer は受信したフレームをすべて保持します
([#218](https://github.com/atinfinity/fastdds_transport_viz/issues/218))。1 分前に UDPv4 に
切り替わったペアもあとから見られます。2 フレーム目からは[再生のタイムライン](#recording-and-replaying)が
ツールバーの下に出て最新フレームに追従し、選択したペアのカードのチャートは保持中のフレーム
全体を描き、フレームごとに伸びます。

- タイムライン上の移動 (`◀` / `▶`、スライダー、`◀ change` / `change ▶`、チャートのクリック) は
  そのフレームで止まります。フレームは届き続けてタイムラインに加わりますが、画面はそのままで、
  ヘッダは `live: viewing #k of N (newest …)` になります。**Pause** も表示中のフレームで同じように
  止まります。
- `live ▶|`、End キー、**Resume** で最新フレームに戻り、再び追従します。
- 最新フレームの変化は CLI と同じく 3 フレームの間マークされます。過去のフレームは再生と同じく
  そのフレーム自身の `changes` だけを表示します。
- **Save recording** は保持中のフレームを `transport_viz-<最初の observed_at>.jsonl` として
  ダウンロードします。`--record` と同じ JSON Lines なので、あとで開いたり人に渡したりできます。
  フレームはページが読んだ値ではなく届いたままの文字列で保存されるので、`observed_at_ns` の桁は
  失われません。
- **match by** を変えると保持中のフレームを別のキーで読み直します。その間に届いたフレームは
  後ろに追加されます。

履歴はページの中にあります。各フレームのテキストを Blob として持ち、表示するときに解析し直します。
ページを開いた時点から始まり、閉じるか再読み込みすると消えます。それより前の時間や、ブラウザを
開いていない間のためには、サーバーを [`--record`](#recording-and-replaying) 付きで動かしてください。
`?history=<MB>` で上限を決めます (既定 512。`0` で履歴を持たず、その場合 **Pause** は
**Resume** まで最新フレームの反映を止めます)。`/` は `index.html?live=1` にリダイレクトされ
クエリは捨てられるので、パラメータはそのアドレスに付けてください:
`http://127.0.0.1:8765/index.html?live=1&history=1024`。上限を超えると最も古い 1 割のフレームをまとめて
捨て、タイムラインに `history: 512 MB, oldest dropped` と出ます。表示中の過去フレームが捨てられた
ときは、一時停止のまま最も古い保持フレームに移り、`the frame on screen was dropped` と出ます。
2400 ペアの `medium` 文書を `--interval 1` で流すと (ストリーム上で 1 フレーム約 5.7 MB)、既定の
上限で 90 フレーム (1 分半) を保持します。1 フレームにかかる時間は追従中 17 ms、一時停止中 12 ms、
最も古い 9 フレームの破棄はそれを引き起こしたフレームと合わせて 14 ms でした。JavaScript ヒープは
38-49 MB のままで (フレームのテキストはヒープではなくブラウザの Blob ストアにあります)、**match by**
による 90 フレームの読み直しは 0.8 秒でした ([verification-log.md](verification-log.md#scale-results))。
もっと遡りたいときは上限を上げ、小さなマシンでは下げてください。

`document` イベントにはそれぞれ `id:` (サーバーのストリーム内での番号) が付きます。サーバーは
クライアントに最新の文書だけを送るので、遅れたブラウザ (忙しいタブ、遅い回線) は一部を受け取り
ません。タイムラインはその数を示します (`3 frames skipped by the stream`)。再接続で送り直される
文書はすでに持っている id なので二重には追加しません。id が小さくなったらサーバーが再起動した
ということで、履歴はそのまま続き、タイムラインに `stream restarted` が加わります。
`transport_viz` が終了しても保持中のフレームは残り、スクラブできます。

![live mode](images/web-viewer-live.jpg)

サーバー自身のオプション以外の引数はすべて `transport_viz` に転送されます (`--` そのものも
転送され、バイナリに拒否されます)。

| オプション | 意味 |
|---|---|
| `--bind ADDR` | 待ち受けアドレス。既定 `127.0.0.1`。別のマシンから見るなら `0.0.0.0` (例: ノート PC からロボットを見る) |
| `--port N` | 既定 `8765`。`0` で空きポートを選ぶ |
| `--transport-viz PATH` | 実行するバイナリ (既定: スクリプトの隣、次に `$PATH`) |
| `--verbose` | リクエストと受信した文書をログに出す |
| `--record FILE` | `transport_viz` が出力する行 (1 行に 1 文書) をすべて `FILE` にも書き、[再生](#recording-and-replaying)に使えるようにする (`FILE` は上書き。書けないときは `transport_viz` を起動する前に終了する) |
| `--allow-origin ORIGIN` | `ORIGIN` のページが別オリジンから `/latest.json` と `/events` を読めるようにする。例: `https://app.foxglove.dev`、`http://localhost:8080`。繰り返し指定できる。[別オリジンのページ](#pages-of-another-origin)を参照 |
| `--agent-name NAME` | 全文書の[`agent` オブジェクト](#agent-and-clock-header)の `name`。既定はホスト名。空の名前は拒否される |
| それ以外 | 転送: `--stats`、`--interval S`、`--domain N`、`--all`、`--topic REGEX`、`--timeout S` |

`transport_viz` が終了するとサーバーは `status` イベントを送り (「live: transport_viz exited …」と
表示) 停止します。終了コードは `transport_viz` が失敗していれば 1、そうでなければ 0 です。
`transport_viz_web` を止めると (Ctrl-C、またはこのプロセス自身への SIGTERM か SIGHUP)、起動した
`transport_viz` も一緒に止まり、サーバーは 0 で終了します。Docker 環境では `docker compose run --rm --service-ports dev` が
ポート 8765 を公開するので、コンテナ内の `transport_viz_web --bind 0.0.0.0` にホストのブラウザから
届きます。

### agent オブジェクトと時刻ヘッダ {#agent-and-clock-header}

複数ホストを読む収集側 (#539) のために、サーバーは 2 つ付け足します。`/latest.json` と `/events` の
全文書のルートに `agent` オブジェクトがあり、`name` (ホスト名、または `--agent-name`) と `boot_id`
(`transport_viz_web` を起動するたびに新しいランダム値。同じ実行の文書では同じ) を持ちます。すでに
`agent` がある文書は上書きされます。`--record` のファイルは `transport_viz` が書いたままです。
`/latest.json` は 200 でも 503 でも `X-Transport-Viz-Time-Ns: <このホストの time.time_ns()>` を返します
(ヘッダを送る直前の値)。他のパスにはありません。

`--bind` がループバックアドレス (`127.0.0.1`、`localhost`) でないと、サーバーは起動時に警告を
1 行 stderr に出します (起動はします)。認証がないためです。

### 別オリジンのページ {#pages-of-another-origin}

ブラウザはページに自分のオリジンの応答しか読ませません。`--allow-origin ORIGIN` を付けると、`ORIGIN` の
ページ ([Foxglove 拡張](foxglove.ja.md)の[ライブソース](foxglove.ja.md#live-from-transport_viz_web)のための Foxglove アプリなど) も
`/latest.json` と `/events` ストリームを読めます
(CORS、[#313](https://github.com/atinfinity/fastdds_transport_viz/issues/313)):

```bash
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1 \
  --allow-origin https://app.foxglove.dev --allow-origin http://localhost:8080
```

- オリジンは `http://HOST[:PORT]` か `https://HOST[:PORT]` で、ブラウザが `Origin` ヘッダーに書く形です: パスも末尾の
  スラッシュも付けません。オリジンごとにオプションを 1 回指定します。一致は完全一致で、`*` も
  オリジンでない値も起動時に拒否されます。
- 値は比較の前に、ブラウザが送る形に書き直されます: スキームとホストは小文字、既定のポート (80、443) は
  省き、ASCII 以外の文字を含むホスト名は punycode (`xn--`)、IPv6 アドレスは圧縮形です。`*` と `null` は
  拒否され、10 進数 4 つでない IPv4 アドレス (`127.1`)、ほかのスキーム、ホストの `%` や制御文字、
  IPv6 アドレス以外を囲む角括弧も拒否されます。`ß`、`ς`、ZWJ、ZWNJ を含むホストは Python とブラウザで
  符号化が違うので拒否されます。`xn--` の形で渡してください。
- `Origin` が一覧にあるリクエストには、それが `Access-Control-Allow-Origin` で返ります。この 2 つの
  パスはオリジンによらず `Vary: Origin` を付けて答えるので、キャッシュが応答を取り違えません。また
  再接続する `EventSource` のプリフライトに、この 2 つのパスへの `OPTIONS` が答えます。credentials の
  ヘッダーは送りません。viewer 自身、そのファイル、`/metrics` は同一オリジンのままです。
- オプションがなければ、サーバーは CORS ヘッダーを一切送りません。
- **信頼するオリジンだけを並べてください。** サーバーには認証がなく、サーバーに届くブラウザで開いた、
  一覧にあるオリジンのどのページも、サーバーが出すものを読めます。
- `https` のページは別ホストの `http` のサーバーを読めません (混在コンテンツ)。サーバーが何を許しても
  同じです。`localhost` や `127.0.0.1` のサーバーはブラウザが例外にしています。

`transport_viz --watch --json` 自体は 1 行に 1 つのコンパクトな文書 (JSON Lines) を出力するので、
他のプログラムからも同じストリームを読めます。その文書の `changes` オブジェクトは
`transport_viz diff --json before.json after.json` が出すものと同じです
([how-it-works.ja.md](how-it-works.ja.md#comparing-two-snapshots) 参照)。viewer は
どちらの場合もそれを強調表示します ([2 つの文書の比較](#comparing-two-documents))。

### Prometheus メトリクス {#prometheus-metrics}

`transport_viz_web` は `/metrics` も提供します。最新の文書を Prometheus のテキスト形式にしたもので、
スクレイプされた時点で組み立てます (起動時の行に URL が出ます:
`transport_viz_web: metrics: http://127.0.0.1:8765/metrics`)。Prometheus のスクレイプジョブを
向ければ、ロボットの他の指標と並べて Grafana で transport をグラフにできます:

```yaml
scrape_configs:
  - job_name: transport_viz
    static_configs:
      - targets: ['robot1:8765']   # transport_viz_web --bind 0.0.0.0
```

名前はすべて `transport_viz_` で始まります。ペアの系列はラベル `topic`、`writer_node`、
`reader_node`、`writer_host`、`reader_host`、`writer_guid`、`reader_guid` を持ちます
(同じノード間の 2 つのペアは GUID で区別されます):

| 系列 | 値 |
|---|---|
| `pair_transport{transport}` | 1。ペアの予測 transport |
| `pair_warning{code}` | ペアの警告コードごとに 1 |
| `pair_measured_transport{transport}` | パケットを運んだ transport ごとに 1 (`--stats`) |
| `pair_packets`、`pair_bytes` | 観測中に reader へ送られた RTPS パケット数 / バイト数 (`--stats`) |
| `pair_delivered_per_second` | `measured.delivered_per_s` (`--stats`) |
| `pair_latency_seconds{stat}` | `stat` = `mean`、`min`、`max`、`last` (`--stats`) |
| `pair_lost_packets`、`pair_resent_datas` | `measured.reliability` (`--stats`) |
| `shm_total_bytes`、`shm_used_bytes`、`shm_free_bytes`、`shm_fastdds_bytes`、`shm_segments`、`shm_ports`、`shm_stale_segments`、`shm_stale_ports` | `shm` オブジェクト。ラベル `host` はツール自身のホスト |
| `info{domain,schema_version}` | 1 |
| `up` | `transport_viz` の実行中は 1、終了後は 0 |
| `documents_total` | 受け取った文書の数 (counter) |
| `last_document_timestamp_seconds` | 最新の文書の `observed_at` |
| `stats_enabled` | `--stats` のとき 1 |

ペアの値はすべて最新の文書の gauge です。文書で null の値には系列がなく (実測のないペアは
`pair_transport` と `pair_warning` だけ)、文書から消えたペアは次のスクレイプで `/metrics`
からも消えます。スループットの系列はありません: `throughput_bytes_per_s` は常に null です
([statistics.ja.md](statistics.ja.md) 参照)。最初の文書が届く前は `up` と `documents_total`
だけを返します。ラベルの値は文書の値そのままなので、1 つの Prometheus に複数のロボットを
集めるときは Prometheus が付ける `instance` ラベルで区別します。大きなシステムでは応答も
大きくなります。medium スケール (`--stats` 付きで 2400 ペア) で約 24 000 系列、7.5 MB、
組み立てに約 50 ms です。スクレイプ間隔は `--interval` 以上にし、一部のトピックだけで足りるなら
`transport_viz_web --topic REGEX` で絞ってください。

## 統合ビュー {#merged-view}

複数ホストでは、`transport_viz_hosts` (ホストごとに `transport_viz_web` の agent を 1 つ、
[Multi-host design](multi-host-design.md)) が、統合した文書と並べて viewer を配信します。

```
ros2 run fastdds_transport_viz transport_viz_hosts --agent http://pc:8765 --agent http://jetson:8765
# http://127.0.0.1:8766/?live=merged を開く
```

`?live=merged` は `/merged/events` を追います。`transport_viz_hosts --json` で保存した統合文書も、
ほかのファイルと同じように `?src=`、ドラッグ&ドロップ、Open… で開けます。viewer は
`merged_schema_version` で統合文書と見分けます。viewer が見つからない (web ファイルの無い
インストール) ときは `/` が 404 で、`/merged.json` は使えます。

![統合ビュー](images/web-viewer-merged.jpg)

- **帯。** ヘッダの下にホストごとのチップが 1 つ並びます。ホスト id、状態 (`connected`、
  `stale`、`unreachable`、`incompatible`)、集約側との時計のずれの推定値 (例: `+1.2 ms ± 0.4 ms`)
  です。時刻ヘッダを送らないホストにはずれが出ません。`stale` のホストは統合に残ります。
  `unreachable` と `incompatible` は文書が無いので、チップは押せません。統合の警告
  (`host_id` の衝突) は `⚠` のチップで続きます。1 ホストを `stale` にした同じ文書:
  ![stale のホスト](images/web-viewer-merged-stale.jpg)
- **Merged 表。** Merged タブはペアごとに 1 行で、列は Topic、Writer、Writer owner、Reader、
  Reader owner、Transport、Seen by (そのペアを見たホスト)、Flags (`views-disagree`、
  `one-sided`、`ambiguous`) です。flag のある行は warning として強調します。端点が解決できた
  ところはノード名を出し、GUID はツールチップにあります。
- **行を選ぶ** とサイドパネルが開きます。各ホストが見たもの (transport、確信度、problem code。
  authority に印) が横並びになり、その下に writer 側と reader 側の端点 (owner、ownership、
  `claimed_by`) が出ます。同じ行をもう一度クリックするか × で解除します。

  ![選んだ行](images/web-viewer-merged-panel.jpg)

  1 つのホストしか見ていないペアは `one-sided` で、view は 1 つです。

  ![one-sided のペア](images/web-viewer-merged-onesided.jpg)

- **ホストのチップ** をクリックすると、そのホスト自身の文書を、単独で開いたときと同じ
  Graph、Table、Problems で見られます。チップは押された状態のままで、ヘッダには Merged タブが
  残ります。同じチップか Merged タブをクリックすると表に戻ります。

## 録画と再生 {#recording-and-replaying}

一時的な問題 (ノードの再起動中に 10 秒だけ UDPv4 に落ちるペアなど) は、誰かが viewer を開く前に
消えてしまいます。ライブのストリームを録画しておき、あとで再生できます
([#82](https://github.com/atinfinity/fastdds_transport_viz/issues/82))。すでにライブモードで
開いていた viewer は自分でフレームを持っていて、保存もできます ([ライブ履歴](#live-history))。

```
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1 --record rec.jsonl
# サーバーなしなら:
ros2 run fastdds_transport_viz transport_viz --watch --json --stats --interval 1 > rec.jsonl
```

どちらも同じファイルを書きます。1 行に 1 つの `transport_viz --json` 文書 (*フレーム*) で、
各行は届いた時点で書き出して flush するので、Ctrl-C やクラッシュで途切れた録画も最後の完全な
行まで再生できます。形式は既存スキーマの JSON Lines で、文書に新しいものは何も加えません。

ファイルは普通の文書と同じく **Open…**、ドラッグ & ドロップ、`index.html?src=rec.jsonl`
で開きます。`&frame=N` (1 始まり) を付けるとフレーム N から開きます。viewer は名前ではなく中身で
判断します。文書が 2 つ以上あるファイルは録画、1 つだけのファイルはその文書として表示します。
文書でない行 (リダイレクトに紛れた `[ros2run]` のメッセージ、末尾で切れた行) は読み飛ばし、
タイムラインに件数を出します (`2 lines skipped (not a document)`)。

ツールバーの下にタイムラインが出ます。

| 操作 | 動作 |
|---|---|
| スライダー | フレームを選ぶ。すべての `observed_at` が解釈でき、逆戻りしていなければその時刻の位置に、そうでなければ等間隔に並ぶ |
| スライダー上の目盛り | `changes` に追加・削除・変化したペアがあるフレーム |
| `◀` / `▶`、または ← / → キー | 前 / 次のフレーム |
| `◀ change` / `change ▶` | 目盛りのある前 / 次のフレーム |
| `i / N` と時刻 | 表示中のフレームとその `observed_at`。ページタイトルの末尾は `#i` になり、`?src=` で開いたページはアドレスに `&frame=i` を保つ |
| match by | フレーム間でペアを追う方法。`transport_viz diff` の `--key` と同じで、`node` (既定) はノードが新しい GUID で再起動しても同じペアとして追い、`guid` は別のペアとして始める |

各フレームはライブのフレームと同じように表示します。そのフレーム自身の `changes` が追加・削除・
変化させたペアに印が付き (フレームは直前のフレームとの差分を持っています)、フィルタ、選択、
ズームはそのまま、選択は次のフレームでも同じペアを (矢印なら writer と reader のノードを) 追います。
選択中のペアがそのフレームにないときは "not in this frame" と表示します。

選択したペアのカードには録画全体のチャートが付き、表示中のフレームに縦線が引かれます。チャートを
クリックすると、その位置にいちばん近いフレームに移ります。

- 帯: transport ごとに色分けし、ペアがないところは空白;
- `delivered/s`: 各フレームのペアの `delivered_per_s`;
- latency: 各フレーム自身の区間の平均 (文書は観測全体の平均を持つので、2 つのフレームの差から出す);
- lost packets: 区間ごとの損失。累積の `lost_packets` の差。

後ろ 3 つには `--stats` が必要で、`--stats` なしの録画は帯だけになります。矢印のカードには、
その矢印に束ねたすべてのペアの帯が付きます。

再生中の **Compare with…** は再生を終え、表示中のフレーム (`rec #k`) と選んだファイルを
比較します。単一の文書を期待するところ (**Compare with…** の after 文書、`?diff=`、比較のために
取得する `?src=`) では、録画は最後の文書として扱います。

ファイルは 8 MB ずつ読み、全体を保持しません。viewer が持つのは各フレームのバイト範囲と、
ペアとフレームごとのいくつかの数値だけです。最初のフレーム (または `&frame=` のフレーム) は
読み終えた時点で表示し、タイムラインの横に "loading x / y MB" を出します。フレームは表示する
ときにもう一度パースします。2400 ペアの `medium` スケール文書 60 フレーム (1 フレーム 5.5 MB、
332 MB) の録画では、最初のフレームが 0.6-0.8 秒で出て、1.4-1.6 秒で読み終わり、フレームの移動は
33 ms、JavaScript ヒープは約 45 MB でした ([verification-log.md](verification-log.md#scale-results))。
この規模で `--interval 1` なら 1 時間で約 20 GB になります。丸 1 日ではなく、問題の前後数分を
録画するか `--interval` を大きくしてください。

### bag と並べる {#next-to-a-bag}

[`ros2 transport bag`](cli.ja.md#bag-a-recording-as-a-rosbag2-bag) は録画を rosbag2 の bag にします。
「12:03:07 に遅延が増えた」と「12:03:06 にトランスポートが UDPv4 に変わった」が 1 つの時間軸に並びます。
別々の端末で両方を同時に記録し、あとで変換します:

```
ros2 bag record -o run1 -a
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1 --record rec.jsonl
ros2 transport bag rec.jsonl -o run1_transport
```

- **1 つの bag にする** (すべてのディストリビューション): `ros2 bag convert -i run1 -i run1_transport -o merge.yaml`
  の後に `ros2 bag play merged`。`merge.yaml` は次のとおりです:

  ```yaml
  output_bags:
  - uri: merged
    storage_id: sqlite3   # Jazzy 以降: mcap
    all: true             # Jazzy 以降: all_topics: true
  ```

- **2 つの bag を同時に再生する** (Jazzy 以降): `ros2 bag play -i run1 -i run1_transport`。
- **テキストで見る**: bag を再生する前に `ros2 topic echo --full-length --field data /transport_viz/document std_msgs/msg/String`
  を始めると、文書を表示します。

メッセージの時刻は文書の `observed_at_ns`、観測が終わった時刻のナノ秒単位の値です。このキーより
前の版の録画 ([#319](https://github.com/atinfinity/fastdds_transport_viz/issues/319)) では `observed_at` の秒単位の時刻で、
最大 1 秒早くなります。実測値 (`--stats`) はその前の `observation_seconds` のものです。rosbag2 はデータに、記録するホストの時計で
時刻を付けます。それがツールと別のホストなら、その時計がツールの時計より進んでいる秒数を
`--time-offset` で指定してください。`ros2 bag record --use-sim-time` の bag では、シミュレーションが
実時間で進む間だけ揃います。`ros2 bag info` で 2 つの bag の開始時刻が分かります。

bag だけを受け取った人は、[`ros2 transport unbag`](cli.ja.md#unbag-a-bag-back-as-a-recording) で録画に
戻して viewer で開けます。まとめた bag からでも戻せます:

```
ros2 transport unbag merged -o rec.jsonl
```

**データを記録しながら同じ bag に入れる** ([#318](https://github.com/atinfinity/fastdds_transport_viz/issues/318)):
`--publish` を付けると、ツール自身が文書を `/transport_viz/document` に publish します。1 つの
`ros2 bag record` がデータと同じ時計で記録するので、変換もマージも要りません。`transport_viz_web` は
このオプションをそのまま渡します:

```
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1 --publish
ros2 bag record -o run1 -a
```

メッセージの時刻は記録側が受信した時刻になり、このトピックはどの文書にも入りません。
[`--watch --publish`](cli.ja.md#--watch---publish-the-documents-as-a-topic) を参照してください。

## 大きな文書 {#large-documents}

スケール検証の文書を Apple M3 上のヘッドレス Chrome で開き、
[#136](https://github.com/atinfinity/fastdds_transport_viz/issues/136) の後に測りました (詳細は
[verification-log.md](verification-log.md#scale-results))。

| 文書 | 初回描画 | トピックのフィルタ / ノードのフィルタ / その解除 | 選択 / 選択解除 |
|---|---|---|---|
| `medium`: 矢印 378 本、2400 ペア、9.1 MB | 33 ms | 133 / 133 / 133 ms | 33 / 34 ms |
| `large`: 矢印 1467 本、5600 ペア、16.8 MB | 53 ms | 120 / 123 / 146 ms | 35 / 33 ms |

フィルタの時間には、最後の打鍵から正規表現のフィルタが適用されるまでの 100 ms の待ちが含まれる
ので、処理そのものはその時間から 100 ms を引いたものです。フィルタを変えると表示中の矢印を描き
直します。絞り込みは軽く、`large` でフィルタを解除すると待ちの後に 46 ms かかります。クリックは
選択した矢印、ノード、行の見た目を変えて詳細ペインを埋めるだけで何も描き直さないので、文書が
大きくなってもほとんど重くなりません。選択の時間のうち 33 ms は、60 Hz での 2 フレーム分という
測定の下限です。

**width: bytes/s** のコストは、別のホスト (Intel Core i7-9800X、ヘッドレス Chromium 158) で、同じ規模に
作った合成の文書 (矢印 1467 本、5868 ペア) で測ったので、比べられるのは次の時間どうしだけです
([#255](https://github.com/atinfinity/fastdds_transport_viz/issues/255))。オフ / オンを 2 回ずつで、初回描画
292、336 / 310、305 ms、フィルタの解除 262、257 / 276、277 ms、選択 98、99 / 119、109 ms でした。

## JSON スキーマ {#json-schema}

`schema/transport_viz.schema.json` (JSON Schema 2020-12) が viewer の依存する契約です。必須キーと
列挙値を列挙し、未知のキーは許容するので、ツールは `schema_version` を上げずにフィールドを追加
できます。互換性の無い変更では番号を上げます。サンプル文書とライブの `--json` 出力は `colcon test`
でスキーマ検証されます (`test_json_schema` と `test_json_schema_live.py`、`python3-jsonschema` 使用)。

`observed_at_ns` ([#319](https://github.com/atinfinity/fastdds_transport_viz/issues/319)) は `observed_at` の時刻を Unix
エポック (UTC) からのナノ秒で表したもので、`observed_at` はその秒の部分です。それより前の版の文書には
ありません。値は 2^53 を超えるので、double にして読むもの (JavaScript や 1.7 より前の jq) では最大
128 ns 丸められます (2043 年まで)。viewer はこの値を使いません。
