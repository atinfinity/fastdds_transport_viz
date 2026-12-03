# rqt パネル

> 英語版が正です。この文書は 2026-12-03 時点の英語版に対応しています。

`rqt_transport_viz` は [rqt](https://docs.ros.org/en/jazzy/Concepts/Intermediate/About-RQt.html) のプラグインです。
writer -> reader のペア、それぞれの transport と問題を、ノードの実行中に更新しながら、rqt の他のパネルと並べて
表示します。`transport_viz --watch --json` を起動してその出力を表示するので、内容は [コマンドライン](cli.ja.md) と
同じです。グラフ、履歴、録画には [web viewer](web-viewer.ja.md) があります。

![Doctor タブを開いた rqt パネル](images/rqt-panel.png)

## ビルドと起動 {#build-and-start}

他のパッケージと一緒にビルドされます ([はじめに](getting-started.ja.md#ネイティブ環境-推奨))。rqt は `rosdep` が
入れます (desktop のインストールには含まれています)。公開している Docker イメージには入っていません。

```bash
ros2 run rqt_transport_viz rqt_transport_viz    # 単独のウィンドウ
rqt --force-discover                            # rqt の中: Plugins > Introspection > Fast DDS Transports
```

`--force-discover` は、rqt が新しいプラグインを見つけるために 1 回だけ必要です。コマンドラインと同じく
**ノードの環境で** 起動してください: 同じドメイン、RMW、`FASTDDS_*` 環境変数、ネットワーク/IPC 名前空間です
([どこで実行するか](how-it-works.ja.md#ノードと同じ場所で実行する))。Fast DDS 以外の RMW では、その旨を表示して
観測しません。パネルは複数開けて、それぞれ別のドメインにできます。

## 操作 {#the-controls}

| 操作 | 内容 |
|---|---|
| Domain、Every、Stats、All | `--domain` (`default`: `ROS_DOMAIN_ID`、無ければ 0)、`--interval`、`--stats`、`--all`。変更は `Restart to apply` で反映されます |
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
- **色の付いた行** には問題があります: [`doctor`](cli.ja.md#doctor-コードごとの報告) が warning か error とするコード、
  または transport が `NONE` のペアです。
- **Change** は、新しいもの (`+`)、変わったもの (`~`、前後の transport つき)、無くなったもの (`-`) に、
  更新 3 回の間だけ付く印です。

**Doctor** タブは、最新の文書に対する [`transport_viz doctor --all`](cli.ja.md#doctor-コードごとの報告) の報告です:
コードごとに 1 行で、重大度と、そのコードを持つペアとトピックの数を表示します。warning と error が先頭で、
色が付きます。選んだ行については、説明、対処、トピックを表示します。フィルタに関係なく文書全体に対する
報告で、タブを表示している間だけ作ります。その上の行は、最も重い重大度と件数、または報告が無い理由です:
たとえば `transport_viz doctor` は 120 秒たっても答えなければ終了させ、`NaN` や `Infinity` を含む文書は
渡しません。

1 回に表示するのは最大 5000 行で、省いた行数を表示します。報告も同じです。最下行は、ドメイン、文書の時刻、件数と、観測が
終わった理由です。
