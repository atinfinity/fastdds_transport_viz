# rqt パネル {#rqt-panel}

> 英語版が正です。この文書は 2026-12-30 時点の英語版に対応しています。

`rqt_fastdds_transport_viz` は [rqt](https://docs.ros.org/en/jazzy/Concepts/Intermediate/About-RQt.html) のプラグインです。
writer -> reader のペア、それぞれの transport と問題を、ノードの実行中に更新しながら、rqt の他のパネルと並べて
表示します。`transport_viz --watch --json` を起動してその出力を表示するので、内容は [コマンドライン](cli.ja.md) と
同じです。グラフ、履歴、録画には [web viewer](web-viewer.ja.md) があります。保存した文書、録画、別のホストの
`transport_viz_web` が観測している内容も表示できます ([他のソース](#other-sources))。

![rqt パネル: トピックとノードの組の表と、理由コードと選んだコードの対処を表示する Doctor タブ](images/rqt-panel-notes.ja.png)

**着目点:** 上の表で色の付いた `/talker -> /listener_udp` の行は、同じホストなのに UDPv4 を使うペアで (①)、理由コード
`reader-no-shm-locator` が付いています。下の Doctor タブではこのコードが選択されていて (②)、右側に原因 (③) と
対処法 (④) が表示されています。

## ビルドと起動 {#build-and-start}

他のパッケージと一緒にビルドされます ([はじめに](getting-started.ja.md#native-recommended))。rqt は `rosdep` が
入れます (desktop のインストールには含まれています)。公開している Docker イメージには入っていません。

```bash
ros2 run rqt_fastdds_transport_viz rqt_fastdds_transport_viz    # 単独のウィンドウ
rqt --force-discover                            # rqt の中: Plugins > Introspection > Fast DDS Transports
```

`--force-discover` は、rqt が新しいプラグインを見つけるために 1 回だけ必要です。コマンドラインと同じく
**ノードの環境で** 起動してください: 同じドメイン、RMW、`FASTDDS_*` 環境変数、ネットワーク/IPC 名前空間です
([どこで実行するか](how-it-works.ja.md#run-it-where-the-nodes-run))。Fast DDS 以外の RMW では、その旨を表示して
観測しません。パネルは複数開けて、それぞれ別のドメインにできます。

## 操作 {#the-controls}

| 操作 | 内容 |
|---|---|
| Source、Open…、Frame | 空欄: このホストのノード。ファイルまたは URL: [他のソース](#other-sources) |
| Domain、Every、Stats、All | `--domain` (`default`: `ROS_DOMAIN_ID`、無ければ 0)、`--interval`、`--stats`、`--all`。このホストのノードを観測するときだけ使います。変更は `Restart to apply` で反映されます |
| Start / Restart、Stop | 観測はパネルと同時に始まります。`Stop` の後も行は灰色で残ります |
| Filter | トピックとノードに対する正規表現。すぐに反映されます |
| Problems only | 問題のある行だけを表示 |

これらは rqt が perspective と一緒に保存します。`Stats` にはノードを `FASTDDS_STATISTICS` 付きで動かす必要があり
([実測 transport](statistics.ja.md))、Humble では実測できません。

## 表示 {#what-it-shows}

トピックごとに 1 行、その下にペアが並びます。予測した transport、その確度、`Stats` では実測した transport
(`-`: 無し) を表示します。サービスとアクションは、それを構成するトピックごとに 1 行で、`All` で表示します。
ノード名の無いエンドポイントは、コマンドラインと同じく GUID とホストで表します。

- **Latency** と **Hz** は `Stats` のときに、[コマンドライン](statistics.ja.md) の `LATENCY` 列、`HZ` 列の元になる値を
  表示します: ペアの平均レイテンシ (コマンドラインの `(max …)` は付きません) と、1 秒あたりに届いたサンプル数
  (`≥`: 少なくともその数) です。実測できなかったものは `-` で、コマンドラインが `HZ` を空欄にするところも `-` です。
  トピックの行は、最も遅いペアのレイテンシです。文書に 1 秒あたりのバイト数はありません。
  ペアを選ぶと、観測中に reader の locator へ送られたパケット数とバイト数 (`sent:`) を表示します。

- **Codes** は問題のコードと、残りのコードの数 `+N` です。トピックの行は、エンドポイントがマッチしない理由の
  コードです。行を選ぶと、すべてのコードを説明と対処つきで表示し、フィルタが
  その行を隠しても残ります。
- **色の付いた行** には問題があります: [`doctor`](cli.ja.md#doctor-a-report-by-code) が warning か error とするコード、
  または transport が `NONE` のペアです。
- **Change** は、新しいもの (`+`)、変わったもの (`~`、前後の transport つき)、無くなったもの (`-`) に、
  更新 3 回の間だけ付く印です。

**Doctor** タブは、最新の文書に対する [`transport_viz doctor --all`](cli.ja.md#doctor-a-report-by-code) の報告です:
コードごとに 1 行で、重大度と、そのコードを持つペアとトピックの数を表示します。warning と error が先頭で、
色が付きます。選んだ行については、説明、対処、トピックを表示します。フィルタに関係なく文書全体に対する
報告で、タブを表示している間だけ作ります。その上の行は、最も重い重大度と件数、または報告が無い理由です:
たとえば `transport_viz doctor` は 120 秒たっても答えなければ終了させ、`NaN` や `Infinity` を含む文書は
渡しません。

1 回に表示するのは最大 5000 行で、省いた行数を表示します。報告も同じです。最下行は、ドメイン、
文書の時刻、件数と、観測が終わった理由です。他のソースでは、先頭にそのソースと状態を表示します。

## 他のソース {#other-sources}

`Source` は文書の取得元です。空欄なら、パネル自身がこのホストのノードを観測します。ファイルか URL
(`http://` または `https://` で始まるもの) を入力して Enter か `Start` を押します。他の操作と同じく、rqt が perspective と一緒に保存します。

- **ファイル**: `transport_viz --json` が出力した文書、または録画です。録画は `transport_viz --watch --json`
  か `transport_viz_web --record` の JSON Lines で、web viewer が[再生](web-viewer.ja.md#recording-and-replaying)するものと
  同じです。`Open…` でファイルを選べます。
    - 録画は最後の文書を表示して開き、`Frame` で他の文書に移れます。**Change** は録画中と同じで、
      そのフレームと直前 2 フレームの印です。
    - 文書でない行は読み飛ばし、その数を表示します (`lines not read`)。
    - ファイルは最大 256 MB です。`Start` で読み直します。
- **URL** (例: `http://robot:8765`): そのアドレスの [`transport_viz_web`](web-viewer.ja.md#live-mode) の文書を、
  `/events` から読みます。このホストからノードを discovery できないロボットのためのものです。ロボット側で
  `transport_viz_web --bind 0.0.0.0` を、観測のオプション (`--stats`、`--interval`、`--domain`) を付けて
  起動してください。パネルの操作はそちらには届きません。`transport_viz_web` に認証はありません。
    - 接続が切れても行は残り、最下行に理由を表示して、`transport_viz_web` が指定する 1 秒後に接続し直します。
      45 秒間何も届かないときも接続し直します。
      新しい接続に `transport_viz_web` がもう一度送る文書は、二重には表示しません。
    - `transport_viz_web` が観測の終了を知らせたとき (例: `transport_viz exited with code 1`) は、その
      ページと同じく、ここでも終了です。最下行に理由が残り、`Start` で接続し直します。
    - イベントのストリーム以外を返すアドレスでは終了します。たとえば `no stream of events: HTTP 404` です。
    - 最下行の URL には、ユーザー名とパスワードを表示しません。

**Doctor** タブはどのソースでも使えます。表示中の文書 (録画では選んだフレームの文書) に対して、このホストの
`transport_viz` が報告を作ります。

## 複数のホスト {#multiple-hosts}

ノードが複数のマシンにあるときは、[`transport_viz_hosts`](multiple-hosts.ja.md) が各ホストの文書を統合して配信します。
パネルはそのうち 1 つのホストを表示します。`Source` に `http://<merge>/hosts/<id>/` (ホストの id は統合した文書にあります) を
入力して `Start` を押すと、`/hosts/<id>/events` を読み、他の URL と同じようにそのホストの文書を表示します。

![統合サーバーの 1 つのホストを表示した rqt パネル](images/rqt-panel-host.png)

- **統合した文書は表示しません。** 統合サーバー自身のアドレスや、`transport_viz_hosts --json` のファイルは統合した文書で、
  パネルは表示しません。見つけたホストの id と、代わりに指定する URL を表示します。
- **status は警告になります。** サーバーがホストを `stale`、`unreachable`、`incompatible` と伝えると、最下行にそのメッセージを
  警告として表示し、行は残ります。最後の文書を保持し、次の文書が来ると警告は消えます。
- **最初のポーリングの前** は、サーバーがまだポーリングしていないホストに 404 を返します。パネルは終了せず、再接続します。

全ホストの統合表示には [web viewer](web-viewer.ja.md#merged-view) を使ってください。
