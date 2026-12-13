# 複数のホスト {#multiple-hosts}

> 英語版が正です。この文書は 2026-12-13 時点の英語版に対応しています。

`ros2 transport list` が観測するのは 1 台のホストです。discovery で届いた participant は見えますが、
報告する共有メモリやカーネルカウンタは、動かしているマシンのものです。ノードが複数のマシンにあるときは、
各マシンで `transport_viz_web` を動かし、`transport_viz_hosts` で文書を 1 つにします。このページは手順の順序です。
オプションは[コマンドラインのリファレンス](cli.ja.md#transport_viz_hosts-the-documents-of-several-hosts-as-one)に、
統合の理由は [Multi-host design](multi-host-design.md) (英語) にあります。

相手のマシンのノードがそもそも見えないときは、discovery の問題で、このページの対象ではありません。
[1 台では動くのに、ホストをまたぐと動かない](troubleshooting.ja.md#works-on-one-host-not-across)と [Two physical hosts](development.md#two-physical-hosts) (英語) を参照してください。

## 見えるもの {#what-you-see}

統合した文書には、ホストごとの項目 (状態とクロックのずれ)、participant ごとにそれを持つホスト、
そのペアを見たホストの見え方を並べたペアごとの項目があります。2 つの端点が 1 つのホストのものであるペアは、
そのホストが `authority` になります。1 つのホストだけが見たペアは `one-sided`、ホスト間で見え方が違うペアは
`views-disagree` の印が付きます。キーと印は[リファレンス](cli.ja.md#transport_viz_hosts-the-documents-of-several-hosts-as-one)にあります。

## 1. 各ホストでエージェントを動かす {#agents}

各ホストで `transport_viz_web` ([エージェント](server.ja.md#agent-and-clock-header)) を、
`transport_viz` に渡すのと同じオプションで起動します。

```bash
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1
```

既定では `127.0.0.1:8765` で待ち受け、統合が読む `/latest.json` を返します。

## 2. エージェントに届くようにする {#reach}

`transport_viz_hosts` は、認証も暗号化もない素の HTTP でエージェントを読みます。
エージェントは既定の `--bind 127.0.0.1` のままにして、SSH トンネルで届けます。

```bash
ssh -N -L 8765:127.0.0.1:8765 user@192.0.2.10 &
ssh -N -L 8766:127.0.0.1:8765 user@192.0.2.20 &
```

## 3. 統合する {#merge}

1 回だけ、ファイルへ (`--agent` はホストごとに 1 つ。同じ URL を 2 回書くとエラー)。

```bash
ros2 run fastdds_transport_viz transport_viz_hosts \
    --agent http://127.0.0.1:8765 --agent http://127.0.0.1:8766 --json > merged.json
```

動かし続けると、統合結果と web viewer を配信します (既定は `127.0.0.1:8766`。上のトンネルがそのポートを
使っているので `--port` で変えます)。

```bash
ros2 run fastdds_transport_viz transport_viz_hosts \
    --agent http://127.0.0.1:8765 --agent http://127.0.0.1:8766 --port 8780
```

使えないホストがあっても他のホストは止まりません。そのホストは `state` 付きで `hosts` に残り、
stderr に `warning:` の行が出ます。終了コードは、1 つ以上のエージェントが答えれば 0、1 つも答えなければ 1 です。

## 4. 見る {#view}

`http://127.0.0.1:8780/?live=merged` (指定したポート) を開きます。保存した `merged.json` は
[web viewer](web-viewer.ja.md#merged-view) で他のファイルと同じように開けます。viewer には、ホストごとのチップ
(状態とクロックのずれ)、ペアごとに 1 行の表 (Seen by、Flags)、選んだ行について各ホストの見え方を並べたパネルが
出ます。ホストのチップを押すと、そのホストだけの文書を表示します。

## 5. 他のツール {#other-tools}

同じ統合サーバーと保存した文書は、他のツールでも開けます。

| 場所 | 指定するもの | 表示 |
|---|---|---|
| [web viewer](web-viewer.ja.md#merged-view) | `http://<merge>/?live=merged` | 全ホスト: チップ、ペアごとの行、見え方の並置 |
| [rqt パネル](rqt.ja.md#multiple-hosts)、[Foxglove パネル](foxglove.ja.md#multiple-hosts) | Source (rqt) または Server URL (Foxglove) に `http://<merge>/hosts/<id>/` | 1 つのホストを、そのホストの文書として表示。統合した文書はホストの id を示して拒否 |
| [MCP サーバー](mcp.ja.md#merged-documents) | 保存した `merged.json` に `list_hosts` と、`host` を付けた `list_pairs` | 統合結果のホストと行、または 1 つのホスト |

![2 つのホストの統合表示をライブで開いた web viewer](images/web-viewer-merged-live.jpg)

![統合結果の 1 つのホストを表示した rqt パネル](images/rqt-panel-host.png)

## 制限 {#limits}

- エージェントへは認証のない素の HTTP で届くので、トンネルを使います (手順 2)。配信モードでは、
  `--bind` がループバックでないと stderr に警告が出ます。
- ホストのクロックのずれは、エージェントの時刻ヘッダからの推定です。ヘッダのないホストにはずれがありません。
  ホストをまたぐ `LATENCY` にはクロックのずれが含まれます ([制限事項](limitations.ja.md))。
- `stale` のホストは統合に含まれ、`unreachable` や `incompatible` のホストは文書がありません。
- `host_id` の衝突は警告 `host-id-collision` で報告されます。
- `transport_viz_hosts` はエージェントを読むだけで、自分では何も観測しません。
