# MCP サーバー {#mcp-server}

> 英語版が正です。この文書は 2026-12-10 時点の英語版に対応しています。

`ros2 transport mcp` は、[Model Context Protocol](https://modelcontextprotocol.io/) (MCP) に対応したアシスタントへ、
標準入出力を通してこのツールを提供します。アシスタントは、動いているシステムの各ペアがどの transport をなぜ使うか、
何が問題か、何が変わったかを問い合わせ、文書全体の代わりに大きさの限られた構造化された答えを受け取れます。

`fastdds_transport_viz_cli` パッケージに含まれ、他に必要なものはありません。プロトコルのリビジョン 2026-07-28 と、
2025-11-25、2025-06-18 の `initialize` ハンドシェイクに対応しています。

## クライアントの設定 {#configure-a-client}

サーバーはクライアントが起動するので、コマンドラインと同じく **ノードの環境で** 起動する必要があります: 同じドメイン、
RMW、`FASTDDS_*` 環境変数、ネットワーク/IPC 名前空間です ([どこで実行するか](how-it-works.ja.md#run-it-where-the-nodes-run))。
ワークスペースが `~/ws` の場合の、多くのクライアントが使う形式の例です:

```json
{
  "mcpServers": {
    "ros2-transport": {
      "command": "bash",
      "args": ["-c", "source /opt/ros/jazzy/setup.bash && source ~/ws/install/setup.bash && exec ros2 transport mcp"]
    }
  }
}
```

ノードの名前空間のコンテナで、このバージョンを含むイメージ (このリポジトリからビルドしたものなど) を使う場合:
`docker run -i --rm --net host --ipc host <image> ros2 transport mcp`。`-i` が必要で、`-t` を付けると動きません。

## ツール {#the-tools}

| ツール | 実行するもの | 返すもの |
|---|---|---|
| `list_pairs` | `transport_viz --json`、または保存した `document` の読み込み | 要約 (transport ごとのペア数、警告コード、ペアの無いトピック、discovery が完了したか) と、ペアの 1 ページ: ノード、transport、確度、理由コード、警告、実測 |
| `list_hosts` | [`transport_viz_hosts`](multiple-hosts.ja.md) の統合した文書 (保存した `document`) の読み込み | ホストと、統合した行の 1 ページ ([統合した文書](#merged-documents)) |
| `doctor` | `transport_viz doctor --json` (観測、または保存した `document`) | 最も重い重大度、件数、問題の 1 ページ (エラーが先): コード、説明、対処、トピック |
| `explain_code` | `transport_viz --list-codes` | 理由コードの説明と対処 |
| `diff` | 保存した 2 つの文書に対する `transport_viz diff --json --changes-only` | 件数と、追加、変化、削除されたペアの 1 ページ |

`list_pairs` と `doctor` の引数 `topic_regex`、`node_regex`、`all`、`stats`、`domain`、`timeout_s` は
[`list` のオプション](cli.ja.md#options) にあたり、`diff` は最初の 3 つと `key` を取ります。観測が discovery を
待つ時間はコマンドラインと同じで、既定で最大 6 秒 ([cli.ja.md](cli.ja.md#options))、`stats` があると最大 30 秒です。

- **ページ。** `limit` と `offset` で行を選びます。結果は約 20 kB まで (応答には、テキストと構造化された内容として 2 回入ります) なので、
  ページは `limit` より短くなることがあります (`truncated`)。`next_offset` が次のページの始まりで、最後は `null` です。名前は 256 文字で切ります。
- **文書。** `list_pairs` は観測した文書を保存し、そのパスを返します。続きのページは、観測し直さずにそこから読めます。
  2 つの文書を `diff` で比べることもできます。最新の 16 個を保持し、終了時に削除します。`--allow-dir DIR` を付けると、
  指定したディレクトリの文書もクライアントが指定できます。付けなければできません。
- **エラー。** バイナリが失敗したときや引数が合わないときは、結果に `isError` と理由が入ります。`notes` は
  バイナリが標準エラーに書いたもので、discovery が完了していないといった内容です。

使用例: 「`/chatter` はなぜ共有メモリではないのか」 → `list_pairs {"topic_regex": "^/chatter$"}` が `UDPv4` と
理由コード `reader-no-shm-locator` を示す → `explain_code` が対処を返す → ノードを起動し直した後の `list_pairs` と
2 つの文書の `diff` が `UDPv4` → `SHM` を示す。

## 統合した文書 {#merged-documents}

統合した文書 (`transport_viz_hosts --json` をファイルに保存したもの) には、複数のホストの transport が入っています。
これを読むツールは 2 つです。

- `list_hosts` は、ホスト (id、名前、状態、クロックのずれ、そのホストの文書の有無、警告) と、`seen_by` と
  `one-sided`、`views-disagree`、`ambiguous` の印を持つ統合した行の 1 ページを返します。`head_truncated: true` は、
  先頭部分からホストか警告を省いたことを表します (`summary.hosts` と `warnings_total` が全件数です)。
  `truncated: true` の行は、views、`seen_by`、文字列の一部を省いています。
- `list_pairs` に `host` を付けると、その文書のうち 1 つのホストの文書を、上と同じページで読みます。id は
  `list_hosts` のものです。統合した文書には `host` が必要です。`host` が無いか未知の
  id ならエラーがホストの一覧を示し、id が重複しているときや、そのホストに文書が無いとき (状態も示す) もエラーです。

```json
{"name": "list_hosts", "arguments": {"document": "/home/me/merged.json", "limit": 20}}
{"name": "list_pairs", "arguments": {"document": "/home/me/merged.json", "host": "jetson"}}
```

ファイルは `--allow-dir` で指定したディレクトリにある必要があります ([文書](#the-tools))。作り方は
[複数のホスト](multiple-hosts.ja.md) にあります。

## できることとできないこと {#what-it-can-and-cannot-do}

- 観測対象のシステム、その設定、利用者のファイルは変更せず、書き込むファイルは (バイナリの ROS のログも含めて) 自分の
  一時ディレクトリにあります。観測するときは `ros2 transport list` と同じく participant として DDS ドメインに参加し、
  participant の共有メモリを `/dev/shm` に持ちます。
- クライアントの引数は、シェルを通さず、それぞれ 1 つの引数としてバイナリに渡ります。クライアントが指定できる
  ファイルは上記の文書だけで、1 つ 64 MiB までです。
- ノード、トピック、ホストの名前はアシスタントに渡り、アシスタントがコンテキストを送る先にも渡ります。観測対象のシステムにある
  名前は他人が付けた文字列でもありえるので、アシスタントはデータとして扱うべきものです。
- 呼び出しは 1 つずつで、実行中のものは取り消せず、終わるのを待つだけです。観測はタイムアウトの 15 秒後、
  保存した文書を読むものは 60 秒後に終わっていなければ、バイナリを停止します。
- 対象外: `whatif`、`check`、`advise`、`--watch`、HTTP。
