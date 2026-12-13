# transport_viz_web サーバー {#transport_viz_web-server}

> 英語版が正です。この文書は 2026-12-13 時点の英語版に対応しています。

`transport_viz_web` (`web/serve.py` からインストール。Python 標準ライブラリのみ) は `transport_viz --watch --json` をサブプロセスとして実行し、viewer と、新しい文書ごとの Server-Sent Events ストリームを配信します。起動は `ros2 run fastdds_transport_viz transport_viz_web` です。ブラウザでの使い方は[ライブモード](web-viewer.ja.md#live-mode)、複数ホストの文書を 1 つにするサーバーは [transport_viz_hosts](cli.ja.md#transport_viz_hosts-the-documents-of-several-hosts-as-one) を見てください。

## エンドポイント {#endpoints}

| パス | 内容 |
|---|---|
| `/` | `index.html?live=1` へリダイレクトする ([ライブモード](web-viewer.ja.md#live-mode)) |
| `/events` | 新しい文書ごとの Server-Sent Events ストリーム ([ライブモード](web-viewer.ja.md#live-mode)、[別オリジンのページ](#pages-of-another-origin)) |
| `/latest.json` | 最新の文書。`X-Transport-Viz-Time-Ns` ヘッダ付き ([agent オブジェクトと時刻ヘッダ](#agent-and-clock-header)) |
| `/metrics` | Prometheus のテキスト形式 ([Prometheus メトリクス](#prometheus-metrics)) |

## オプション {#options}

サーバー自身のオプション以外の引数はすべて `transport_viz` に転送されます (`--` そのものも
転送され、バイナリに拒否されます)。

| オプション | 意味 |
|---|---|
| `--bind ADDR` | 待ち受けアドレス。既定 `127.0.0.1`。別のマシンから見るなら `0.0.0.0` (例: ノート PC からロボットを見る) |
| `--port N` | 既定 `8765`。`0` で空きポートを選ぶ |
| `--transport-viz PATH` | 実行するバイナリ (既定: スクリプトの隣、次に `$PATH`) |
| `--verbose` | リクエストと受信した文書をログに出す |
| `--record FILE` | `transport_viz` が出力する行 (1 行に 1 文書) をすべて `FILE` にも書き、[再生](web-viewer.ja.md#recording-and-replaying)に使えるようにする (`FILE` は上書き。書けないときは `transport_viz` を起動する前に終了する) |
| `--allow-origin ORIGIN` | `ORIGIN` のページが別オリジンから `/latest.json` と `/events` を読めるようにする。例: `https://app.foxglove.dev`、`http://localhost:8080`。繰り返し指定できる。[別オリジンのページ](#pages-of-another-origin)を参照 |
| `--agent-name NAME` | 全文書の[`agent` オブジェクト](#agent-and-clock-header)の `name`。既定はホスト名。空の名前は拒否される |
| それ以外 | 転送: `--stats`、`--interval S`、`--domain N`、`--all`、`--topic REGEX`、`--timeout S` |

## 終了とシグナル {#exit-and-signals}

`transport_viz` が終了するとサーバーは `status` イベントを送り (「live: transport_viz exited …」と
表示) 停止します。終了コードは `transport_viz` が失敗していれば 1、そうでなければ 0 です。
`transport_viz_web` を止めると (Ctrl-C、またはこのプロセス自身への SIGTERM か SIGHUP)、起動した
`transport_viz` も一緒に止まり、サーバーは 0 で終了します。Docker 環境では `docker compose run --rm --service-ports dev` が
ポート 8765 を公開するので、コンテナ内の `transport_viz_web --bind 0.0.0.0` にホストのブラウザから
届きます。

## agent オブジェクトと時刻ヘッダ {#agent-and-clock-header}

複数ホストを読む収集側 (#539) のために、サーバーは 2 つ付け足します。`/latest.json` と `/events` の
全文書のルートに `agent` オブジェクトがあり、`name` (ホスト名、または `--agent-name`) と `boot_id`
(`transport_viz_web` を起動するたびに新しいランダム値。同じ実行の文書では同じ) を持ちます。すでに
`agent` がある文書は上書きされます。`--record` のファイルは `transport_viz` が書いたままです。
`/latest.json` は 200 でも 503 でも `X-Transport-Viz-Time-Ns: <このホストの time.time_ns()>` を返します
(ヘッダを送る直前の値)。他のパスにはありません。

`--bind` がループバックアドレス (`127.0.0.1`、`localhost`) でないと、サーバーは起動時に警告を
1 行 stderr に出します (起動はします)。認証がないためです。

## 別オリジンのページ {#pages-of-another-origin}

ブラウザはページに自分のオリジンの応答しか読ませません。`--allow-origin ORIGIN` を付けると、`ORIGIN` の
ページ ([Foxglove 拡張](foxglove.ja.md)の[ライブソース](foxglove.ja.md#live-from-transport_viz_web)のための Foxglove の web アプリなど) も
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

## Prometheus メトリクス {#prometheus-metrics}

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
