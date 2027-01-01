# コマンドライン {#command-line}

> 英語版が正です。この文書は 2026-12-13 時点の英語版に対応しています。

`ros2 transport` コマンドの書式、出力、`list` のオプション、終了コードをまとめます。オプションは `--help` でも
表示できます。最初の手順は [はじめに](getting-started.ja.md)、理由コードとその判定は
[仕組み](how-it-works.ja.md) を参照してください。

## 書式 {#synopsis}

**`list`**: ドメインを観測してペアを表示 ([オプション](#options))

```
ros2 transport list [TOPIC ...] [--domain N] [--timeout S] [--quiet S] [--topic REGEX] [--node REGEX]
                    [--problems] [--transport LIST] [--code LIST] [--sort KEY] [--top N]
                    [--all] [--no-fold] [-v] [--explain] [--locators] [--advise] [--stats]
                    [--json | --csv] [--color auto|always|never] [--view simple|detailed]
                    [--wide] [--watch [--interval S] [--publish]]
```

**`diff`**: 2 つの文書の比較 ([`diff`](#diff-compare-two-documents))

```
ros2 transport diff BEFORE.json AFTER.json [--key node|guid] [--changes-only] [--json]
                    [--topic REGEX] [--node REGEX] [--problems] [--transport LIST]
                    [--code LIST] [--sort KEY] [--top N] [--all] [--no-fold] [-v]
                    [--explain] [--locators] [--advise] [--color auto|always|never]
                    [--view simple|detailed] [--wide]
```

**`whatif`**: 設定の予測 ([`whatif`](#whatif-predict-a-setting))

```
ros2 transport whatif DOCUMENT.json --set KEY=VALUE[@topic=REGEX][@node=REGEX][@role=writer|reader]
                      [--set ...] [--changes-only] [--json] [--topic REGEX] [--node REGEX]
                      [--problems] [--transport LIST] [--code LIST] [--sort KEY] [--top N]
                      [--all] [--no-fold] [-v] [--explain] [--locators] [--advise]
                      [--color auto|always|never] [--view simple|detailed] [--wide]
```

**`doctor`**: コードごとの報告 ([`doctor`](#doctor-a-report-by-code))

```
ros2 transport doctor [DOCUMENT.json] [--domain N] [--timeout S] [--quiet S] [--topic REGEX]
                      [--node REGEX] [--all] [--stats] [--json] [--color auto|always|never]
                      [--top N]
```

**`check`**: 期待するトランスポートのポリシー ([`check`](#check-a-policy-of-expected-transports))

```
ros2 transport check --expect POLICY.json [DOCUMENT.json] [--domain N] [--timeout S]
                     [--quiet S] [--topic REGEX] [--node REGEX] [--all] [--stats] [--json]
                     [--color auto|always|never]
```

**`advise`**: 適用できる設定 ([`advise`](#advise-configuration-to-apply))

```
ros2 transport advise [DOCUMENT.json] [--kind xml|env|container|command|code | --json]
                      [--target humble|jazzy|kilted|lyrical|rolling] [--domain N]
                      [--timeout S] [--quiet S] [--topic REGEX] [--node REGEX] [--all]
                      [--stats] [--color auto|always|never]
```

**`codes`**: 理由コードとその説明の一覧 ([理由コード](how-it-works.ja.md#reason-codes)、症状から: [症状から引く](troubleshooting.ja.md))

```
ros2 transport codes
```

**`mcp`**: アシスタント向けのサーバー ([MCP サーバー](mcp.ja.md))

```
ros2 transport mcp [--allow-dir DIR]...
```

**`bag`**: 録画を rosbag2 の bag にする ([`bag`](#bag-a-recording-as-a-rosbag2-bag))

```
ros2 transport bag RECORDING|- -o BAG_DIR [--topic NAME] [--storage ID]
                   [--storage-preset-profile NAME] [--time-offset SECONDS] [--changes-only]
                   [--numeric]
```

**`unbag`**: bag を録画に戻す ([`unbag`](#unbag-a-bag-back-as-a-recording))

```
ros2 transport unbag BAG -o RECORDING|- [--topic NAME]
```

**`graph`**: 文書を Mermaid か DOT にする ([`graph`](#graph-a-document-as-mermaid-or-dot))

```
ros2 transport graph DOCUMENT.json|- [--format mermaid|dot] [--topic REGEX] [--node REGEX]
                     [--max-edges N]
```

`ros2 transport` は薄い ros2cli 拡張 (パッケージ `fastdds_transport_viz_cli`) で、`fastdds_transport_viz` の
`transport_viz` バイナリを実行します。バイナリは
`ros2 run fastdds_transport_viz transport_viz` として直接実行することもでき、オプションは同じで
`--list-codes` が加わります (`ros2 transport diff` は `transport_viz diff`)。`mcp`、`bag`、`unbag`、`graph` は拡張だけにあります。`mcp` は
アシスタント向けのサーバー ([MCP サーバー](mcp.ja.md))、`bag` は[録画の変換](#bag-a-recording-as-a-rosbag2-bag)、
`unbag` は[その逆](#unbag-a-bag-back-as-a-recording)、
`graph` は[文書の図](#graph-a-document-as-mermaid-or-dot)です。

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    DDS["DDS ドメイン"]
    LIST["list"]
    DOC["文書<br/>(--json)"]
    REC["録画<br/>(--watch --json)"]
    BAGDIR["rosbag2 の bag"]
    READ["diff / whatif / graph"]
    DIAG["doctor / check / advise"]
    DDS -->|"観測"| LIST
    LIST -->|"--watch --json"| REC
    REC -->|"bag"| BAGDIR
    BAGDIR -->|"unbag"| REC
    LIST -->|"--json"| DOC
    DOC -->|"読む (観測しない)"| READ
    DOC -->|"渡せば観測しない"| DIAG
    DDS -.->|"文書が無ければ<br/>観測する"| DIAG
```

## 出力 {#what-it-prints}

### simple 表示と detailed 表示 {#simple-and-detailed}

表には 2 つの表示があります。既定は simple 表示で、トピックごとの判定を言葉で示し、その下にペアの問題と対処を示します。

```
$ ros2 transport list
TOPIC              PUBS  SUBS  TRANSPORT         VERDICT
/chatter           1     2     SHM x1, UDPv4 x1  warning: 1 of 2 pairs
  ! /talker@local -> /listener@local: same host, but the reader has no shared
    memory transport (reader-no-shm-locator)
    fix: Enable SHM on the reader's participant: unset
      FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA (Fast DDS
      2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM
      <transport_descriptor> to its XML participant profile.
…
/rosout            3     0     -                 no subscriber

details: -v  (pairs, types, reason codes; --explain says what they mean)
```

| `VERDICT` | 意味 |
|---|---|
| `ok: …` | すべてのペアが通信できる。経路は `shared memory`、`zero-copy (data sharing)`、`inside one process`、`UDP`、`UDP between hosts`、`TCP`、`TCP between hosts` のいずれか。トピックのペアで経路が異なるときは `ok` だけ |
| `ok?` | 同じだが、ペアの確信度が `likely`。理由は `--explain` で分かる。実測 (`--stats`) で確かめられるときは末尾の行に出る |
| `warning` | 警告のあるペアがある。`1 of 2 pairs` はその数 |
| `no communication` | エラーのあるペアがある。そのサンプルは届かない |
| `no subscriber`、`no publisher` | ペアのないトピック。サービスとアクションでは `no server`、`no client`。欠けている側が別の行にあるときは `not matched` |
| `no way back`、`no way to the server` | 順に、サービスやアクションのすべてのペアがサーバ行き、サービスのすべてのペアがクライアント行き |

- 最も悪いペアで決まります。`!` の行は問題と理由コード (括弧内) で、エラーが先です。同じトピックで同じ問題のペアは
  数にまとめ (`(+2 more pairs)`)、`fix:` はそのコードが最初に出たところに 1 回だけ出します。深刻度は
  [`doctor`](#doctor-a-report-by-code) と同じです。
- マシンの問題は表の下に出ます (`! shared memory: …`、`! host: …`、`! statistics: …`)。問題がなければ行はありません。
  `note:` は知っておくとよいことで、問題ではありません。
- `LATENCY` と `LOSS` は、`--stats` で測れたときだけ出ます。型、レート、マシンのカウンタ、問題のないペアは
  detailed 表示にあります。
- 行は端末の幅で、端末でなければ 80 桁で折り返します。端末では、行が収まるように長い `TOPIC` を切り詰めます。
  ほかの列は切り詰めません (`--watch` では行は端末の右端で切れます)。

detailed 表示 (このページの以下の説明) は、すべてのトピックを型、レート、理由コードとともに示します。
`--view detailed` のほか、`-v`、`--explain`、`--locators`、`--advise`、`--group` でも detailed 表示になります。
`TRANSPORT_VIZ_VIEW=detailed` は既定を変えます (`--view` が優先)。`--watch` ではキー `d` で切り替えます。`diff` と
`whatif` にも両方の表示があります。`--json`、`--csv`、`doctor`、`check`、`advise` に表示の区別はなく、影響はありません。
表の文字列を読むスクリプトでは、どちらの表示かを明示してください。detailed 表示は、端末では下に示す短い形、パイプやファイルでは全文の形で出るので、`--wide` も付けてください。

端末の detailed 表示は、transport の状態と問題を 1 行ずつ示します。トピックごと、`-v` ではペアごとに、
transport、latency、rate、loss を出し、理由コードは問題のあるときだけ出します。

```
$ ros2 transport list -v --stats /chatter /bounded
2 topics, 3 pairs: UDPv4 1, SHM 1, DATA_SHARING 1 | 0 errors, 1 warning | 1 host, 5 nodes
UDPv4 █████████████  SHM █████████████  DATA_SHARING █████████████

TOPIC     TYPE                 PUBS  SUBS  TRANSPORT         LATENCY  HZ    LOSS  REASON
/bounded  std_msgs/msg/Int32   1     1     DATA_SHARING x1   143 µs         0
  /bounded_pub -> /bounded_sub             DATA_SHARING      143 µs   10.0  0
/chatter  std_msgs/msg/String  1     2     SHM x1, UDPv4 x1  299 µs         0     reader-no-shm-locator
  /talker -> /listener                     SHM               299 µs   1.0   0
  /talker -> /listener_udp                 UDPv4             266 µs   1.0   0     reader-no-shm-locator

discovery: 7 participants (SIMPLE) in 6 processes on 2 hosts, 42 pairs, 150 endpoints

more: --wide (every reason code, host ids, pids, max latency, measured packets, counters) | --explain (the codes of each pair and what they mean)
```

これは 155 桁の端末での出力です。同じキャプチャを色付きで示します (既定の `--color auto` では、stdout が端末なら色が付きます):

![colored table](images/example-table.svg)

`--wide` はすべてを出します。ペアの行は全文で、ノードごとのホスト ID とプロセス id、最大 latency、実測のパケット、
理由コードがあり、ヘッダは 2 行になり、表の下にマシンのカウンタと `discovery:` の全文が付きます。
パイプやファイルは、このオプションなしで同じ形です。`--explain` は端末の表のまま、すべての行の理由コードと
その意味を足します。

```
$ ros2 transport list -v --stats --wide /chatter /bounded
TOPIC     TYPE                 PUBS  SUBS  TRANSPORT         LATENCY  HZ  LOSS  REASON
    WRITER -> READER                                                  TRANSPORT     LATENCY               HZ    LOSS  MEASURED                     REASON
/bounded  std_msgs/msg/Int32   1     1     DATA_SHARING x1   88.4 µs      0     same-host-guid,datasharing-qos-enabled-both,+2 codes
    /bounded_pub@1fcfbc8e373c(777) -> /bounded_sub@1fcfbc8e373c(780)  DATA_SHARING  88.4 µs (max 969 µs)  10.0  0     measured=SHM 1pkt 124 B
        codes: same-host-guid,datasharing-qos-enabled-both,datasharing-domain-ids-match,datasharing-confirmed-no-data-submessages
/chatter  std_msgs/msg/String  1     2     SHM x1, UDPv4 x1  273 µs       0     reader-no-shm-locator,same-host-guid,datasharing-disabled-writer,+5 codes
    /talker@1fcfbc8e373c(779) -> /listener@1fcfbc8e373c(776)          SHM           273 µs (max 1.09 ms)  1.0   0     measured=SHM 9pkt 1.18 kB
        codes: same-host-guid,datasharing-disabled-writer,type-unbounded,both-shm-locators,measured-shm-traffic
    /talker@1fcfbc8e373c(779) -> /listener_udp@1fcfbc8e373c(778)      UDPv4         132 µs (max 216 µs)   1.0   0     measured=UDPv4 9pkt 1.18 kB  reader-no-shm-locator
        codes: same-host-guid,datasharing-disabled-writer,type-unbounded,common-udpv4-locator,measured-udpv4-traffic

statistics: 464 samples from 5 participant(s)

shared memory: /dev/shm 3.99 MB used of 67.1 MB (63.1 MB free) | Fast DDS 3.90 MB in 6 segment(s), 11 port(s), 1 data-sharing history, 1 data-sharing notification(s)
host: this network namespace over 6.0 s: UDP receive-buffer drops 0 (IPv6 0), send-buffer errors 0 (IPv6 0), failed IP reassemblies 0 (IPv6 0) | net.core.rmem_max 4194304 | sockets of 5 of 5 participant(s) checked
discovery: 5 participants (SIMPLE) in 5 processes on 1 host, 20 pairs, 150 endpoints | metatraffic 4.17 kB/s (multicast 835 B/s), to this tool 1.88 kB/s, other 1.96 kB/s over 6.0 s
```

ヘッダの 2 行目はペアの行のセルの見出しで、どのトピックのペアの行もその下に揃います。rate の
ないペアは `HZ` の下が空白です。ペアの行がない表にこの行はありません。

同じ構成のノードの別の実行結果を [web viewer](web-viewer.ja.md) で開いたところ (テーブルビュー):

![table view](images/web-viewer-table.jpg)

- **予測** は Fast DDS の discovery データ (各エンドポイントが広告する locator (通信先アドレス) と QoS)
  から求めます。観測対象のノードには何も要求しません。
- `--stats` を付けると、Fast DDS の statistics モジュールから **実測** を取り、実際にパケットを
  運んだ transport を表示します。
- すべての判定に理由コードが付きます。`--explain` で説明を表示できます。

### ペアをまとめる (`--group`) {#grouping-the-pairs---group}

writer が 1 つで reader が 30 あるトピックは、`-v` でペアの行が 30 行になり、その大半は transport
も理由コードも同じです。`--group` (`-v` を暗黙に有効化) は、トピックのペアのうち内容が一致するものを
1 行にまとめ、共通の内容を 1 度だけ出します。次は保存した文書に対する予測 (`whatif`) の例です。
予測に実測は無く、行頭には印のための空白が 3 つ増えます。

```
$ ros2 transport whatif sample.json --set datasharing=off --group --wide --topic parameter_events
       WRITER -> READER                                                    TRANSPORT  LATENCY  HZ  LOSS  REASON
   /parameter_events  rcl_interfaces/msg/ParameterEvent  5     5     SHM x16, UDPv4 x9  -            -     ...
       /bounded_sub@6dfc8fe8f981(198) -> /listener_udp@6dfc8fe8f981(200)   UDPv4      -            -     reader-no-shm-locator,same-host-guid,...
       ... (the other 8 UDPv4 pairs, each with a warning)
       4 pairs, 6dfc8fe8f981 -> 6dfc8fe8f981                               SHM        -                  same-host-guid,datasharing-disabled-writer,both-shm-locators,intra-process
         /bounded_sub@6dfc8fe8f981(198) -> /bounded_sub@6dfc8fe8f981(198)  SHM        -            -
         /bounded_pub@6dfc8fe8f981(199) -> /bounded_pub@6dfc8fe8f981(199)  SHM        -            -
         /talker@6dfc8fe8f981(201) -> /talker@6dfc8fe8f981(201)            SHM        -            -
         /listener@6dfc8fe8f981(202) -> /listener@6dfc8fe8f981(202)        SHM        -            -
       12 pairs, 6dfc8fe8f981 -> 6dfc8fe8f981                              SHM        -                  same-host-guid,datasharing-disabled-writer,both-shm-locators
         /bounded_sub@6dfc8fe8f981(198) -> /bounded_pub@6dfc8fe8f981(199)  SHM        -            -
         /bounded_sub@6dfc8fe8f981(198) -> /talker@6dfc8fe8f981(201)       SHM        -            -
         /bounded_sub@6dfc8fe8f981(198) -> /listener@6dfc8fe8f981(202)     SHM        -            -
         /bounded_pub@6dfc8fe8f981(199) -> /bounded_sub@6dfc8fe8f981(198)  SHM        -            -
         /bounded_pub@6dfc8fe8f981(199) -> /talker@6dfc8fe8f981(201)       SHM        -            -
         +7 more
```

- **グループの条件。** サービスやアクションの member (`request`、`reply` など) とその向き
  (`send_goal` の request と reply は別のグループ)、確度を含む
  transport (`SHM` と `SHM?` は別のグループ)、理由コードとその順序、writer のホストと reader の
  ホストが一致すること。2 ペア以上でグループになり、ほかと一致しないペアは通常のペアの行です。
- **問題のあるペアはグループに入りません。** error、warning、`!` 付きコードのあるペアは、
  コード付きの単独の行のままで、トピックの下の先頭に並びます。`--stats` では、実測に注意が必要な
  ペアも同じ扱いです: loss や resend がある、`measured=none` である、writer も reader も statistics を
  出していて同じトピックのほかのペアには rate があるのに rate が無い、のいずれかです。rate は
  reader の participant が出す `HISTORY_LATENCY` から数えるので、`FASTDDS_STATISTICS` なしで
  (またはこのトピックなしで) 起動した reader のペアに rate は無く、そのペアはグループに入ったままです。観測中に
  データが流れないトピックはどのペアにも rate が無く、それだけでは何も分からないので、ペアは
  通常どおりグループになります。サービスやアクションでは、「ほかのペア」は表の同じ行のペアです。
  1 行は 1 つの client と 1 つの server なので、同じサービスの別の client のペアは数えません。
  グループはその後に、最初のペアの順で続きます。
- **グループの行** は、`WRITER -> READER` の下にペア数と 2 つのホスト、transport、`LATENCY` の下に
  ペアの平均 latency の最小と最大、および max の最大 (`199-231 µs (max 268 µs)`。7 ペアのうち 3 ペアにだけ latency があれば
  `199-231 µs (max 268 µs, 3 of 7)`。実測が無ければ `-`)、`REASON` の下に理由コードを出します。
  `HZ`、`LOSS`、`MEASURED` はペアごとの値なので空白です。
- **グループのペア** は、その下に空白 2 つ分だけ字下げして、ペアごとの実測のセルを付け、理由コード
  なしで並びます。先頭の 5 ペアを出し、残りは `+N more` で数えます。5 ペア以下のグループにこの行は
  ありません。`--group-all` はすべてのペアを出します。残りのペアは `--group` なしの `-v` と
  `--json` で見られます。
- **`--locators`。** ペアの locator がすべて同じグループは、その行をグループの行の下に 1 度だけ
  出します。`--stats` では locator ごとのパケット数がペアごとに違うので、比較にもグループの行にも
  パケット数は含めません (`(selected = measured)`)。パケット数は各ペアの `MEASURED` のセルに
  あります。違う場合は、表示する各ペアが自分の行を持ちます。SHM のポートは reader ごとに違うので、SHM の
  グループはペアごとに 1 行になります。
- **`--advise`。** `fix` 行は理由コードに対するものなので、グループの行の下に 1 度だけ出します。
- **`--watch`、`diff`、`whatif`。** 印 (`+`、`~`) の付いたペアは単独の行のままで、問題のあるペアの
  後に並びます。削除されたペア (`-`) は最後のままです。グループの行に印は付かず、印の指すペアが
  `+N more` に隠れることもありません。`--watch` では、印が消えたペアがグループに入ります。
  `--watch` に切り替えのキーは無いので、`--group` を付けて起動します。
- `--json` と `--csv` では無視され、simple 表示では `-v` と同じくエラーになります。

### サマリー行 (`--summary`) {#the-summary-line---summary}

端末では、表の先頭に内容を数えた 1 行と空行が付きます。

```console
$ ros2 transport diff sample.json sample.json --summary
4 topics, 28 pairs: SHM 17, UDPv4 10, DATA_SHARING 1 | 0 errors, 3 warnings | 1 host, 5 nodes

TOPIC
```

- **出る場所。** 既定では標準出力が端末のときだけなので、パイプ、ファイル、スクリプトが受け取る
  テキストは変わりません。`--summary` は端末でなくても出し、`--no-summary` は常に出しません。両方を
  指定した場合は後のものが有効です。`list`、`--watch`、`diff`、`whatif` の表に、どちらの表示でも
  付きます。`--json` と `--csv` はこの 2 つのオプションを無視し、文書にこの行のフィールドは
  ありません。`doctor`、`check`、`advise` ではエラーになります。端末より長い行は ` | ` の位置で
  折り返します。`--watch` では折り返さずに切り詰めます。
- **数える対象** は表に出ているものなので、`--topic`、`--node`、`--all`、`--problems`、
  `--transport`、`--code`、`--changes-only` で変わります。`--sort` と `--top` では変わらず、
  `--top` で隠れた行も数えます。トピックが 1 つも無い表にサマリー行はありません。
  - トピックとペアは `doctor` の 1 行目と同じです。DDS トピックを数えるので、`--all` ではサービスは
    request と reply の 2 トピックです。
  - transport は `TRANSPORT` 列のもので、ペアの多い順、`NONE` は最後です。推定 (`SHM?`) は
    その transport に数えます。
  - エラーと警告は、その深刻度で使われている理由コードの数で、ペアの数ではありません。`doctor` の
    1 行目の 2 つの数と同じです。どちらも無ければ `no errors or warnings` です。
  - ホストはこれらのトピックのエンドポイントの `@host` ラベル、ノードはノード名で数えます。ノード名の
    無いエンドポイントはその participant のノードに数え、ノード名の 1 つも無い participant は 1 ノードです。
- **バー。** 色が有効 (`--color`) なら、2 行目に割合を transport の色で描きます。ペアの 1/40 ごとに
  1 ブロック、transport ごとに最低 1 ブロックです:
  `SHM ████████████████████████  UDPv4 ██████████████  DATA_SHARING █`。
- **`--watch`。** 表と一緒に描き直します。フレーム全体が入らない小さな端末では、この行の下の空行を
  最初に省きます。サマリー行そのものは、表のフッターの後、キーの行と列ヘッダーの前に省きます。

### ペアの行列 (`--matrix`) {#a-matrix-of-the-pairs---matrix}

`--matrix host`、`--matrix node`、`--matrix process` は、表の代わりに誰が誰と通信しているかを
出します。書き込むホスト、ノード、プロセスごとに 1 行、読み込むものごとに 1 列で、セルには
その 2 つの間のペアを transport ごとに数えます。

```console
$ ros2 transport diff sample.json sample.json --matrix node
from \ to      /bounded_sub           /listener  /listener_udp  /bounded_pub  /talker
/talker        SHM 1                  SHM 2      UDPv4 2!       SHM 1         SHM 1
/bounded_pub   SHM 1, DATA_SHARING 1  SHM 1      UDPv4 1!       SHM 1         SHM 1
/bounded_sub   SHM 1                  SHM 1      UDPv4 1!       SHM 1         SHM 1
/listener      SHM 1                  SHM 1      UDPv4 1!       SHM 1         SHM 1
/listener_udp  UDPv4 1!               UDPv4 1!   UDPv4 1!       UDPv4 1!      UDPv4 1!
```

- **セル** にはペアの transport を、サマリー行と同じくペアの多い順、`NONE` は最後に並べます。
  ペアが無ければ `-` です。`!` は、その transport のペアのどれかにエラー (赤) か警告 (黄) がある
  ことを示します。`--problems` が残すペアです。`--stats` では、セルの participant 間で失われた
  パケット (`RTPS_LOST`) を `, 3 lost` と加えます。`RTPS_LOST` は 2 つの participant の間の
  値なので、ノードの行列では 1 つの participant の 2 つのノードのどちらにも同じ損失が出ます。
  行と列はペアの多い順です。
- **軸。** ホストはペアの行の `@host` ラベルです。ノードはサマリー行と同じで、ノード名の無い
  エンドポイントはその participant のノードに数えます。プロセスは Fast DDS の participant の
  GUID プレフィックスの先頭 8 バイト (他のベンダーではプレフィックス全体) で、文書に pid がある
  (`--stats`) なら `host(pid)`、無いか、1 つのホストの 2 つのプロセスが同じ pid のとき (2 つの
  コンテナ) は、プレフィックスのその部分で `host(c7.00.27.5b)` と表示します。
- **大きさ。** ホストはすべて出します。ノードとプロセスは、ペアの多い 12 行と 12 列を出し、残りは
  `+N more` の行と列に数え、そのことをフッターの 1 行で示します。端末では、行列が幅に収まるまで
  ペアの少ない列も `+N more` に入れます。`--wide` では入れません。12 の上限では 1 行または 1 列
  だけをまとめることはありません。`+1 more` がその枠を取るからです。13 番目はそのまま出し、
  まとめるのは `+2 more` からです。端末の幅では 1 列だけをまとめることがあります。`+1 more` は
  たいていの名前より狭いからです。`--matrix-all AXIS` はすべての行と列を出します。
- **数える対象** は表に出るものです。`--topic`、`--node`、`--all`、`--problems`、`--transport`、
  `--code`、`--changes-only` で変わり、`--problems`、`--transport`、`--code` ではフッターに
  `filter:` 行が付きます。`--summary` はその行を先頭に付けます。表がフッターに出す文書全体の
  所見 (`shm-stale-files` など) は行列には出ませんが、サマリー行はそれも数えます。`--sort`、
  `--top`、`--view`、`-v`、`--explain`、`--locators`、`--advise`、`--group` とは併用できず
  (終了コード 2)、`$TRANSPORT_VIZ_VIEW` は使いません。`--json` と `--csv` はこれを無視し、
  `--sort`、`--top` などは無いときと同じに効きます。`doctor`、`check`、`advise` ではエラーに
  なります。
- **`diff`、`whatif`、`--watch`。** `diff` は後の文書の、`whatif` は予測の行列を出し、その下に
  `changes:` 行が付きます。終了コードは変わりません。セルに `+`、`~`、`-` の印はありません。
  `--watch` はキー `q`、`p`、`a`、`/`、`w`、`?` で描き直し、1 行ずつスクロールします。`?` の
  ヘルプにもこれらのキーとスクロールのキーだけが出ます。

### `REASON` 列 {#the-reason-column}

この列のコードは意味の順に並びます。エラー (そのペアは通信できない)、警告、それ以外の `!` 付きのコード
(見ておくべきもの)、残り (その transport を選んだ理由) の順です。深刻度は
[`doctor`](#doctor-a-report-by-code) と同じで、同じペアの
`*-but-delivered` のコードが否定するエラーは数えません。色付きの出力では、`!` の有無によらずエラーは赤、警告は黄で、
`NONE` はペアにエラーがあれば赤です。

端末では、この列は問題だけです。エラー、警告、`!` 付きのコードを全文で出します。`REASON` が空なら問題はありません。
そのほかのコード (その transport を選んだ理由) は出しません。`--explain` で戻り (行に `,+2 codes`、ペアの下に
`codes:` の行、そして凡例)、`--wide`、パイプ、ファイルでも出ます。ペアの下の `locators:` と `fix` の行と、
表の下の問題の行は省略されません。`--json` と `--csv` はすべてのコードを含み、この順には並びません。

端末では、detailed 表のほかの部分も短くなります。

- ホスト ID (`@host`) は、表示中のエンドポイントが 2 ホスト以上にあるときだけ付きます。プロセス id (`(pid)`) は、
  そのままでは 2 つのノードのラベルが同じになるときだけ付きます。
- `MEASURED` 列はありません。実測の transport が予測と違うペアは、`TRANSPORT` の後ろに ` (measured X)` が
  警告の色で付きます。
- `LATENCY` は平均です。最大は `--wide` と `--json` にあります。
- 表の下には、問題があるときのマシンの `!` の行 (`! shared memory: …`、`! host: …`、`! statistics: …`)、
  `discovery:` の行の最初の部分、`--wide` と `--explain` を示す淡色の `more:` の行が出ます。
- 端末より長い行は、表全体で 3 段階で縮めます。型の `/msg/` を `/` にする、トピック、型、ペアのラベルを `…` で切る、
  最後の列を切る、の順です。最後の段階に至るまで、エラーと警告は全文のままです。`--watch` では、端末の幅に
  合わせてフレームごとに段階が変わります。

### 制御文字を含む名前 {#names-with-control-characters}

名前は観測したノードか文書から来るもので、ツールが選ぶものではありません。テキスト出力は、名前に含まれる
制御文字 (C0、DEL、C1)、Unicode の双方向制御文字、行区切りと段落区切り (U+2028、U+2029)、UTF-8 でない
バイトを見える形で表示します。`\n`、`\t`、`\r`、エスケープ文字は `\x1b`、その他のバイトは `\xNN`、文字は
`\u0085` や `\u202e` です。バックスラッシュは 2 つにするので、出力の `\x1b` はエスケープ文字、`\\x1b` は
その 4 文字です。そのため名前で端末に色を付けたり、行を新しく始めたり、行の文字の並びを変えたりはできません。
対象は表、`--watch`、`diff`、`whatif`、`doctor`、`check`、`advise` と、文書やポリシーを引用する stderr
のメッセージです。行の幅はエスケープした名前の幅です。`--json` と `--csv` は名前をそのまま、それぞれの形式の
エスケープで出力し、`--topic` と `--node` はそのままの名前に一致させます。

### できること {#features}

- **discovery データだけで、ペアごとの transport を予測。** writer → reader の各ペアに
  transport (`UDPv4`、`UDPv6`、`TCPv4`/`TCPv6`、`SHM`、`DATA_SHARING`) と機械可読な理由コードを
  付けます。観測対象のノードに変更は不要です。QoS が合わないペア (reliability、durability、
  deadline、liveliness、ownership、partition) は `NONE` と、合わないポリシー名で示します。
- **`--stats` で実測。** Fast DDS の statistics モジュールから、locator ごとに実際に流れた
  パケット数とバイト数、write-to-notification 遅延 (`LATENCY`)、ペアごとに 1 秒あたりに届いた
  サンプル数 (`HZ`)、欠落と再送 (`LOSS`)、ホスト名とプロセス id、zero-copy data-sharing の
  証明を取り、予測と食い違う実測は警告します。
- **複数のフロントエンド。** 色付きの表、`--watch` (変化を強調するライブ表示)、スキーマ付きの
  `--json`、`ros2 transport` コマンド、web viewer (グラフと表、`transport_viz_web` によるライブ更新と
  受信済みフレームのタイムライン、`transport_viz_web --record` で録画したものの同じタイムラインでの
  再生)。`transport_viz_web` は最新の文書を Prometheus メトリクスとして `/metrics` でも提供します。
- **絞り込み。** `--topic` / `--node` の正規表現フィルタ、問題のあるペア・トランスポート・理由コードで
  ペアを選ぶ `--problems` / `--transport` / `--code`、遅い・多い・悪い行を先に並べてそこだけ見る
  `--sort` / `--top`、使われたコードの説明を出す `--explain`、
  そのコードを解消するには何を変えるかを出す `--advise`、全コードを一覧する `ros2 transport codes`。
- **環境の共有メモリ。** `/dev/shm` の容量、そこにある Fast DDS のセグメント・ポート・data-sharing
  履歴、残骸 (stale)、観測対象ノードがそれを共有しているかどうか。
- **ホストのカーネルカウンタ。** 観測中にカーネルが捨てた、または再構成に失敗したデータグラムと、
  証明できる場合は [どのノードのソケットがあふれたか](how-it-works.ja.md#kernel-counters-of-the-host)、
  ツールの環境のプロファイルがカーネルの上限より大きく求めるソケットバッファ
  (`profile requests receive 8388608 > rmem_max 4194304`)、そのインターフェースのホワイトリストのうち
  ここのどのインターフェースにも無いエントリ (`unknown in the profile's interface whitelist:
  10.9.9.9, entry 3 of 3`。名前は位置だけ)、`--stats` なら多くの IP フラグメントで出ていくここの writer の
  データグラム (`UDP datagrams in many IP fragments: 1 pair(s), the most about 64000 B in 44 IP
  fragments at MTU 1500`)。ツールが別ホストをマルチキャストで探していて 1 つも見えず、立ち上がっている
  どのインターフェースにも `MULTICAST` フラグが無いときは `interfaces that carry multicast: 0`。
- **discovery の負荷。** participant、プロセス、ホスト、エンドポイントの数と、`--stats` なら
  [ノードが送った metatraffic の量](how-it-works.ja.md#discovery-load)。

## オプション {#options}

`list` の表示を変えるオプションです。`--domain` と時間の指定、ほかのコマンドの
オプションは `ros2 transport <コマンド> --help` にあります。

時間の指定について: discovery を待つのは最大で `--timeout` 秒 (既定 6、`--stats` では 30) で、これは上限であり、
ほとんどの実行はその前に quiet で止まります。1 回きりの実行は discovery イベントが `--quiet` 秒 (既定 1) 無いと終わり、
発見した participant に endpoint がまだ 1 つも発見されていない間は、さらに最大 2 秒待ちます。
遅いリンクでは endpoint が participant より遅れて届くためです
([#405](https://github.com/atinfinity/fastdds_transport_viz/issues/405))。終わるときにまだ
endpoint の無い participant があれば、`discovery.complete` は `false` になり、stderr にそう出ます。
1 回きりの実行は、discovery の range、static peer、ディストリビューションによらず、少なくとも 3.5 秒観測してから
quiet で止まり、`--quiet` を変えてもこれより短くはなりません。ツールとの最初のやり取りを逃した participant も、
Fast DDS の既定の通知周期である 3 秒以内にもう一度自分を通知するためで、この待ちが無いと、そのノードを見逃したまま
discovery が完了したと報告する実行がありました
([#433](https://github.com/atinfinity/fastdds_transport_viz/issues/433)、
[how-it-works.ja.md](how-it-works.ja.md#run-it-where-the-nodes-run))。
`observation_seconds` と `discovery.min_observation_seconds` (1 回きりの実行では 3.5、`--watch` では 0) で確認できます。
早く止めたいときは 3.5 秒より短い `--timeout` を指定すれば先にそちらで終わります。`--watch` には下限が無く、
最初のフレームをすぐに描きます。ホスト同士がまったく互いを発見しない場合、この待ちは役に立ちません。また、
プロファイルで通知の周期を延ばしたときは、`--quiet` か `--timeout` もそれに合わせて延ばしてください。
`--quiet 0` でも `--timeout` の既定は 6 秒です。

| オプション | 効果 |
|---|---|
| `-v` | 各トピックの下に writer → reader のペアを展開し (セルは各トピックの行と同じ列の下。`--wide` やパイプではヘッダの 2 行目の下: `WRITER -> READER`、`TRANSPORT`、`LATENCY`、`HZ`、`LOSS`、`--stats` のとき `MEASURED`、`REASON`)、ノードのサービスを畳まない (`--all` を参照) |
| `--explain` | 使われている理由コードの凡例を末尾に付ける |
| `--locators` | ツールが選んだ locator と、実際にパケットを運んだ locator をペアごとに 1 行追加する (`-v` を暗黙に有効化。`--json` では無視され、JSON は常に同じ情報を持つ) |
| `--advise` | ペアごとに、対処のある理由コードについて `fix <code>: …` 行を追加し、凡例の各コードの下にも対処を出す (`-v` と `--explain` を暗黙に有効化。`--json` では無視され、JSON は常に `reason_code_remedies` を持つ) |
| `--group` | ペアの行をまとめる: member、transport と confidence、理由コード、ホストが同じトピックのペアを 1 行にし、共通の内容を 1 度だけ出して、先頭の 5 ペアと `+N more` を続ける。問題のあるペアは単独のまま先頭に並び、印のあるペアがその後に続く。[ペアをまとめる](#grouping-the-pairs---group) を参照 (`-v` を暗黙に有効化。`--json` と `--csv` では無視される) |
| `--group-all` | `--group` と同じで、グループのすべてのペアを出す |
| `--summary` | 表の先頭に、トピック、transport ごとのペア、エラーと警告のコード、ホスト、ノードを数えた 1 行を出す ([サマリー行](#the-summary-line---summary))。端末では既定。`--json` と `--csv` では無視 |
| `--no-summary` | サマリー行を出さない (端末でも)。`--summary` と `--no-summary` は後のものが有効 |
| `--matrix AXIS` | 表の代わりに、writer と reader のホスト、ノード、プロセス (`host`、`node`、`process`) の間のペアを transport ごとに数えた行列を出す ([ペアの行列](#a-matrix-of-the-pairs---matrix))。`--sort`、`--top`、`--view`、ペアのオプションとは併用不可。`--json` と `--csv` では無視 |
| `--matrix-all AXIS` | すべての行と列を出す `--matrix` |
| `--stats` | 実測の transport、遅延、欠落も表示する (観測対象ノードに `FASTDDS_STATISTICS` が必要。[実測 transport](statistics.ja.md)) |
| `--json` | 機械可読な出力 (`schema_version: 1`、[JSON スキーマ](json.ja.md#json-schema) 参照)。[web viewer](web-viewer.ja.md) で開ける |
| `--csv` | writer → reader ペアごとに 1 行の CSV (RFC 4180 の引用、改行は LF、先頭に見出し行。JSON で null の値は空セル、リストは `;` で連結)。表計算ソフトや pandas 向け。`--json` とは排他で、`diff` と `whatif` では使えない。`--watch` では見出しを 1 回だけ出し、各フレームが行を追加する (フレームは `observed_at` で区別できる) |
| `--topic REGEX` | 名前が一致するトピックだけ表示する (`list` では、トピック名を位置引数で渡す方法もある。[トピック名](#topic-names) 参照) |
| `--node REGEX` | 完全修飾ノード名が一致するノードが関わるペアだけ表示する (そのノードの未接続エンドポイントも残る) |
| `--problems` | エラーか警告のあるペアだけ表示する (`doctor` と simple ビューが数えるものと同じ)。大きなシステムで「何がおかしいか」への最短の答え |
| `--transport LIST` | トランスポートがカンマ区切りのリストのどれかであるペアだけ表示する: `UDPv4`、`UDPv6`、`TCPv4`、`TCPv6`、`SHM`、`DATA_SHARING`、`NONE` (`TRANSPORT` 列と `check` のポリシーの名前。大文字小文字は問わない)。例: `--transport UDPv4,NONE` |
| `--code LIST` | カンマ区切りの理由コード (`ros2 transport codes` で一覧できる) のどれかを理由か警告に持つペアと、それを持つペアのないトピック (`no-matching-reader`、`no-matching-writer`) だけ表示する。コードでない名前や、`shm-stale-files` のような観測全体についてのコードはエラー (終了コード 2)。[ペアの絞り込み](#filtering-the-pairs) 参照 |
| `--sort KEY` | 行を `name` (既定)、`transport`、`latency`、`hz`、`loss`、`bytes`、`severity` のどれかで並べる。見るべきものが先で、値のない行は最後。[行の並べ替え](#sorting-the-rows) 参照 |
| `--top N` | 表の行を最大 N 行だけ表示し、残りは表の下の 1 行 `+52 more rows (raise --top)` で数える。`--json` と `--csv` では先頭の N トピック |
| `--all` | サービス/アクションと ROS 以外の DDS トピックも含める。サービスとアクションは生の `rq/` / `rr/` トピックではなく、クライアントとサーバの組ごとに 1 行の `SERVICE` / `ACTION` 行として表示する。rclcpp がどのノードにも用意するパラメータと型記述のサービス (`rcl_interfaces/srv/*Parameters*` と `type_description_interfaces/srv/GetTypeDescription`。名前と型の両方で判定) は、呼ぶクライアントがなく 2 つ以上あるとき、ノードごとに 1 行に畳む: `SERVICE /listener/*  - -> /listener`、TYPE は `[7 parameter / type description services]` (simple ビューでは名前の後ろ。Humble では 6)。クライアントのあるサービスは自分の行に残る。2 種類以上の行がある表は、種類ごとに見出しを付けて順に並べ、その中は名前順: `topics:`、`actions:`、`services:`、`non-ROS topics:` (`diff` と `--watch` では、消えたトピック、サービス、アクションに `removed:`)。行のない種類に見出しはなく、1 種類だけの表には見出しがない。`--json`、`--csv`、Web ビューアは変わらない |
| `--no-fold` | `--all` のとき、畳む前と同じく各サービスを 1 行ずつ表示する。`-v` も同じ。`--json`、`--csv`、Web ビューアは畳まない |
| `--watch` | `--interval` 秒ごとに再描画し、追加/変更/削除されたペアを強調する。キー `q p d v e a l f` (`a` はオフ、全部、全部を畳まずに、の順。`--no-fold` の後や `-v` のときは畳まれないので最後の段は飛ばす)、矢印キー・PgUp・PgDn・Home・End でスクロール、`/ w s` ([`--watch` のキー](#keys-of---watch) を参照)、`?` でヘルプ (`--json` 時は `changes` オブジェクト付きの JSON Lines) |
| `--publish` | `--watch` と併用: 各フレームを `--watch --json` の文書として `/transport_viz/document` にも publish する (`ros2 bag record` 用)。[`--watch --publish`](#--watch---publish-the-documents-as-a-topic) を参照 |
| `--color` | transport、エラー、警告の ANSI 色 (`auto` = 端末のときだけ) |
| `--view simple\|detailed` | 表の表示 ([simple 表示と detailed 表示](#simple-and-detailed) を参照)。既定は `$TRANSPORT_VIZ_VIEW`、なければ `simple`。`simple` を `-v`、`--explain`、`--locators`、`--advise`、`--group` と同時に指定するとエラー。`--json` と `--csv` では無視される |
| `--wide` | 端末でも detailed 表をパイプと同じ全文で表示する ([detailed 表示](#simple-and-detailed) と [`REASON` 列](#the-reason-column) を参照)。simple 表示では行を折り返さない。`--watch` では行は端末の右端で切れる |

## トピック名 {#topic-names}

`ros2 transport list` はトピック名を位置引数で受け取ります: `ros2 transport list /chatter /tf`。

- 名前はトピック名全体に一致します。`/chatter` は `/chatter_raw` を表示しません。
- 複数指定でき、どれか 1 つと等しいトピックを表示します。
- 先頭に `/` がない名前には `/` を補います (`chatter` は `/chatter`)。`~` や名前空間の展開はしません。
- 名前は続けて書きます。`list /a /b -v` は使えますが、`/a -v /b` は argparse が "unrecognized arguments" で拒否します。
- 名前と `--topic REGEX` は同時に指定できません (終了コード 2)。
- 名前が指すのはトピックです。サービスとアクションは `--all --topic REGEX` を使います。
- 一致するものがないときは、stderr に 1 行の注記 (`note: no topic matches '...'`) を出します。出力と終了コードは変わりません。`--node` と `--watch` を使うときは、この注記は出ません。
- `--watch` のヘッダには、名前が正規表現 `^/chatter$` の形で表示されます。
- ほかのコマンドと、直接実行する `transport_viz` は `--topic REGEX` だけを受け付けます。

## ペアの絞り込み {#filtering-the-pairs}

`--problems`、`--transport`、`--code` は `--node` と同じくペアを選びます。ペアは指定されたすべての
オプション (`--topic` と `--node` も含む) を満たす必要があり、リストの中はどれか 1 つに当てはまれば
十分です。

```console
$ ros2 transport diff web/sample/diff_before.json web/sample/diff_after.json --problems
   TOPIC     PUBS  SUBS  TRANSPORT  VERDICT
~  /chatter  1     1     UDPv4 x1   warning
     ! /talker@local -> /listener@local: same host, but the reader has no shared
       memory transport (reader-no-shm-locator)
       ...

changes: +2 pairs  -2 pairs  ~1 changed
filter: --problems: 1 of 5 pairs
```

- **トピックは表示されている分だけ。** 残ったペアとそのエンドポイントだけを持つので、`PUBS`、`SUBS`、
  `TRANSPORT`、`LATENCY`、`LOSS` はそのペアだけを数え、残るペアのないトピックには行がありません。
  (このときトピックの損失パケット数は、participant の組ごとの最大値の合計です。Fast DDS は
  エンドポイントの組ではなく participant の組ごとに数えるためです。1 つの participant の 2 つの
  reader がそれぞれ 5 と 7 を持つとき、ここでは 12 ではなく 7 になります。そのため、同じペアの
  フィルタなしの数より小さくなることがあり、大きくなることはありません。) ペアのないトピックには
  トランスポートがないので `--transport` では表示されません。`no-matching-*` のコードは持つので
  `--code` で選べますが、`--problems` にとっては問題ではありません。
- **サービスはフィルタにとって 2 つのトピックです。** request と reply のトピックは別々に判定され、
  `--all` の `SERVICE` / `ACTION` の行はどちらかが残れば表示されます。クライアントのないサービスは
  request のトピックに `no-matching-writer`、reply のトピックに `no-matching-reader` を持つので、
  `--all --code no-matching-reader` は reply の側の半分だけを残します: 行は、畳まれた行
  (`SERVICE /talker/*`) も、フィルタなしと同じに見えますが、`--json` と `--csv` にはその 1 トピック
  だけがあり、`filter:` の行もそれを数えます (`43 of 85 topics without pairs`)。両方の半分を
  残すには 2 つのコードを並べます。
- **表の下に、隠れている数が出ます。** `filter: --problems: 1 of 5 pairs` は、表示されているペアの数と、
  `--topic`、`--node`、`--all` を適用した後のペアの数です。ペアのないトピックがあればその数も
  同じように出ます。フィルタで空になった表にはこの行が出て、`(no endpoints discovered ...)` は
  出ません。`--watch` ではタイトル行にもオプションが出ます。表の下が入りきらない低い端末では、
  この行と `+N more rows` が最後まで残ります。
- **`--json` と `--csv` も同じように絞られます** (`--topic`、`--node`、`--changes-only` と同じ):
  `topics` と、各トピックのペアとエンドポイントです。`endpoints`、`participants` など文書の残りは
  そのままです。
- **どちらのビューでも使えます。** `--problems` は `-v` を意味しません。
- **変化は全体について。** `--watch`、`diff`、`whatif` では、フィルタは比較の後で行を選びます。
  `changes:` の行、JSON の `changes`、`diff` と `whatif` の終了コードはフィルタがないときと同じです
  ([web viewer](web-viewer.ja.md) のフィルタと同じ扱い)。消えたペアは、元の文書 (またはフレーム) で
  フィルタを通っていれば `-` の行を残します。`--watch` でフィルタを通らなくなったペアは、ただ
  消えます。
- **`doctor`、`check`、`advise` では使えません。** `doctor` にはコードごとの問題と独自の `--top` が
  あり、`check` のポリシーには `transport` と `forbid_codes` があります。

## 行の並べ替え {#sorting-the-rows}

`--sort KEY` は表の行を並べ替え、`--top N` はその先頭の N 行だけを残します。`list` (`--watch` でも)、
`diff`、`whatif` で使えます。`--sort` がなければ、これまでどおり名前順です。

```console
$ ros2 transport diff web/sample/sample.json web/sample/sample.json --sort latency --top 2 -v
   TOPIC     TYPE                 PUBS  SUBS  TRANSPORT         LATENCY  HZ  LOSS  REASON
   /chatter  std_msgs/msg/String  1     2     UDPv4 x1, SHM x1  210 µs       0     reader-no-shm-locator,...
   ...
   /bounded  std_msgs/msg/Int32   1     1     DATA_SHARING x1   127 µs       0     same-host-guid,...
   ...

changes: none
+2 more rows (raise --top)
```

| キー | 先に来るもの | 行の値 |
|---|---|---|
| `name` | `/a` が `/b` より先 | 名前。既定 |
| `transport` | `NONE`、次に `UDPv4`、`UDPv6`、`TCPv4`、`TCPv6`、`SHM`、`DATA_SHARING` | ゼロコピーから最も遠いペアのトランスポート。共有メモリの 10 ペアの中に UDP のペアが 1 つあれば、その行は UDP の位置 |
| `latency` | 最も遅いもの | `LATENCY` のセル: 最も遅いペアの平均レイテンシ (`--stats`) |
| `hz` | レートが最も高いもの | 最も速いペアの受信レート (`--stats`) |
| `loss` | 損失が最も多いもの | `LOSS` のセル: 損失パケット数、次に再送サンプル数 (`--stats`) |
| `bytes` | バイト数が最も多いもの | 観測中に writer から reader へ送られたバイト数の、全ペアの合計 (`--stats`) |
| `severity` | エラー、次に警告、次にそれ以外 | `--problems` と `doctor` が数える、ペアの最も重い問題。次に問題のあるペアの数 |

- **`name` 以外のキーは、見るべきものを先に並べます。** 昇順はありません。
- **値のない行は最後で、拒否はしません。** `--stats` なしの `--sort latency` や、`--stats` なしで
  保存した文書では名前順のままです。`--stats` ありでは、何も測れなかったトピックが測れたものの後に
  来ます。ペアのないトピックにはトランスポートがないので `--sort transport` では最後、
  `--sort severity` では「それ以外」です。
- **値が同じ行は名前順のまま**なので、並びは実行のたびに同じです。
- **`--all` では種類ごとにまとまったままです。** `topics:`、`actions:`、`services:`、`non-ROS topics:`
  の見出しと順序はそのままで、行はそれぞれの中で並べ替えられます (`--top` がすべての行を切った種類には、
  行のない種類と同じく見出しがありません)。`SERVICE` / `ACTION` の行の値は、
  その request と reply のトピックを合わせたものです。
- **`--top N` は表全体の行を数えます。** 種類を問わず、表の並びの順です。行の下のペア (`-v`) は
  その行と一緒です。`+52 more rows (raise --top)` の行は `changes:` の行の後、`filter:` の行の前に
  出て、隠れた行がなければ出ません。`--top 0` はどの表示でも表の下の部分だけを出します: 行のない表には
  列の見出しも、下の部分の前の空行もありません。`--top` は `--sort` なしでも使えます
  (名前順の先頭の行)。simple ビューでその後に続く行 (`note: 5 pairs: ...`、
  `?: likely, not certain`) は、`--summary` の行と同じく表全体のものです: 隠れた行のペアも数えます。
- **フィルタの後。** `--topic`、`--node`、`--problems`、`--transport`、`--code` がペアを選び、行は
  残ったペアで並べ替えられ、最後に `--top` が切ります。`--problems --sort severity --top 10` は
  最も悪い 10 トピックです。
- **`--json` と `--csv`**: `topics` が同じキーでトピックごとに並び (サービスはここでは `rq/` と `rr/`
  のトピックで、それぞれ自分の値を持ちます)、`--top N` は先頭の N トピックを残します。切ったことは
  文書のどこにも書かれません。
- **`--watch` は `name`、`transport`、`severity` ではフレームごとに並べ直します。** 値が変われば
  行が動き、タイトル行にオプションが出ます: `[--sort latency --top 5]`。測定値 (`latency`、`hz`、
  `loss`、`bytes`) はフレームごとに変わり、行が跳ね回るので、キーを選んだ (`--sort` か `s` キー)
  直後のフレームとその後 3 フレームごとに並べ、その間は行の位置を保ちます。新しい行はその後に
  付きます。キー (`p`、`d` など) が間隔の途中に出させたフレームは、この 3 フレームに数えません。
  出る行を変えるキー (`a`、`w`、`/`) は、そのフレームで並べ直します。
  `--json` と `--csv` は文書ごとに並べます。
- **変化は全体について** (フィルタと同じ): `changes:` の行、JSON の `changes`、`diff` と `whatif` の
  終了コードは、この 2 つがないときと同じです。消えたものの行 (`-  /old_topic ... (removed)`) は
  表の行ではないので、数えられも切られもしません (`--top` が隠したトピックのものを除く)。
- **`doctor` には独自の `--top` があります** (報告のコードの数)。`--sort` はありません。`check` と
  `advise` はどちらも受け付けません: `transport_viz` は終了コード 3、`ros2 transport check` と
  `advise` はコマンドラインの使い方のエラー (`unrecognized arguments`) で終了コード 2 です。この 2 つは
  オプション名の省略形も受け付けないので、`--top 3` が `--topic 3` と読まれることはありません。

## `--watch` のキー {#keys-of---watch}

端末では `--watch` はキーを受け付けます。一覧は `?` で出ます。表示を変えるキー (`d v e a l f`) と
スクロールのキーのほかに、上のオプションが選ぶものを変えるキーが 3 つあり、タイトル行にオプション
と同じように出ます: `[topic: ^/chatter$]`、`[--problems]`、`[--sort latency]`。

| キー | 動作 |
|---|---|
| `/` | `--topic` の正規表現をキーの行で入力する (使用中のものを編集する)。Enter で適用、Esc で使用中のままにし、Backspace で 1 文字戻す。空の正規表現はすべてのトピックを表示する。正規表現でない文字列で Enter を押すとそう表示し、行は開いたまま。行が入りきらない狭い端末では、入力の末尾とカーソルが見えるままにする: 説明が消え、エラーは入る幅なら `topic regex` の位置に出て、入力の先頭が切られる (`…`)。Esc とキーを続けて押すとその 2 つのキーになる (Alt とキーも同じ。端末は同じバイト列を送るので、入力中でも Alt-q で終了する) |
| `w` | `--problems` のオン・オフ |
| `s` | `--sort` の次のキー: `transport`、`latency`、`hz`、`loss`、`bytes`、`severity`、そして名前順に戻る。測定値は 3 フレームの間並びを保つ ([行の並べ替え](#sorting-the-rows) を参照) |

- **キーはコマンドラインのオプションから始まります。** `/` は指定した `--topic` を編集し、`w` は
  指定した `--problems` をオフにし、`s` は指定した `--sort` の次へ進みます。`--transport`、
  `--code`、`--node`、`--top` は指定したままです。
- **`/` で Enter を押した後のフレームは何とも比べません** (`changes: first frame`)。
  正規表現が隠した、または再び出したトピックは、消えた、新しいとは印されません。`a` が `--all` を
  オン・オフしたときも同じで、それが隠した、出したものは印されません。all から all unfolded への
  切り替えは、ほかのフレームと同じように比べます。
- **キーの行は `? help` の前に `/ topic`、`w problems`、`s sort` を出します** (端末の幅が行全体に
  足りるとき: 簡易表示で 78 桁、詳細表示で 110 桁、`--matrix` で 57 桁、一時停止中は 1 桁多い)。
  それより狭い端末ではこの 3 つのない行になり、`?` で一覧が出ます。
- **`--matrix` は `/` と `w` を受け付けます** (行列が数えるペアを選ぶため)。`s` は受け付けません:
  行列には独自の並びがあります。
- **端末でないとき** (stdout か stdin が端末でない、または `--json`、`--csv`) はキーはありません。

## `--watch --publish`: 文書をトピックにする {#--watch---publish-the-documents-as-a-topic}

`--publish` ([#318](https://github.com/atinfinity/fastdds_transport_viz/issues/318)) を付けると、`--watch` は
各フレームを `/transport_viz/document` に `std_msgs/msg/String` としても publish します。中身は
`--watch --json` がそのフレームで出力する 1 行の文書で、`changes` オブジェクトもあります。`ros2 bag record` は
データと同じ bag に、ほかのメッセージと同じく記録側の時計でトランスポートを記録します:

```
ros2 transport list --watch --stats --publish
ros2 bag record -o run1 -a
```

- **stdout は変わりません**: キーの使える表、`--json`、`--csv` のままです。メッセージは同じオプションで
  `--json` が出力する行なので、絞り込み、`--sort`、`--top`、`--all` は中身にも効きます。
- **表のキーは文書にも効きます。** 文書はフレームごとに出ます。`p` で表を止めると publish も
  止まります (`[PAUSED]` を表示するフレームの文書が 1 つ出た後)。すぐにフレームを描くキー
  (`a`、`w`、`s`、`d`、`v`、`e`、`l`、`f`、`/` の後の Enter) のフレームも、間隔の途中でも
  一時停止中でも publish されます。スクロールのキーと `?` は観測しないので、何も publish しません。
  観測や表示の対象を選ぶキー `a`、`/`、`w`、`s` は、それ以降の文書の中身も変えます。表示だけのキー
  (`d`、`v`、`e`、`l`、`f`) は文書を変えません。
- **このトピックはどの文書にもありません。** writer はツール自身の participant にあり、その
  エンドポイントは結果にもともと入りません。reader (記録側、`ros2 topic echo`) も一緒に除きます。
  除かないと、記録するたびにすべての表に publisher のない `/transport_viz/document` の行が
  増えるためです。それ以外は観測したままです: 記録側の participant と、ほかのトピックの reader は
  普通のノードと同じに出ます。`participants` にあるツール自身の participant (`own: true`) は
  writer が 1 つ増えます。`--publish` のない別の `transport_viz` には、普通のトピックとして見えます。
- **QoS**: reliable、keep last 1、volatile。後から参加した記録側は次の文書から受け取ります。
- **bag の時刻**は記録側が受信した時刻です。同じホストでは文書の `observed_at_ns` の
  7〜37 ms 後でした ([検証ログ](verification-log.md)、英語)。文書には自身の `observed_at_ns` があります。
- **別の名前**: ノードのトピックと同じく、バイナリを直接起動してリマップします:
  `ros2 run fastdds_transport_viz transport_viz --watch --publish --ros-args -r
  /transport_viz/document:=/other`。除かれるのはリマップ後のトピックです。
- **`--watch` がないとエラーです** (終了コード 2。2 が判定を表す `doctor`、`check`、`advise` では 3)。
  1 つだけの文書は、記録側がトピックを見つける前に消えてしまうためです。

メッセージは毎回、文書全体です。`--changes-only` と `--numeric` は
[`ros2 transport bag`](#bag-a-recording-as-a-rosbag2-bag) のもので、こちらは録画を後から、
各 `observed_at_ns` の時刻で bag に書きます。

## 終了コード {#exit-statuses}

| コマンド | 0 | 1 | 2 | 3 |
|---|---|---|---|---|
| `list`、`codes` | 成功 | RMW が `rmw_fastrtps_cpp` でも `rmw_fastrtps_dynamic_cpp` でもない (メッセージに RMW 名が出る。`list` のみ)、または `list` が起動できない (`ROS_SECURITY_STRATEGY=Enforce` で DDS Security の enclave が keystore に無いなど) | 使い方の誤り | |
| `diff` | 変化なし | 変化あり | エラー | |
| `whatif` | 動くペアなし | 動くペアあり | エラー | |
| `doctor` | 何も無いか info だけ | 最悪が警告 | 最悪がエラー | 使い方の誤りや実行時の失敗 |
| `check` | すべてのルールが成り立つ | 違反あり | | 使い方・ポリシー・実行時の失敗 |
| `advise` | 実行できた (対処の有無によらない) | | | 使い方の誤りや実行時の失敗 |
| `bag` | bag を書いた | bag が無い、または録画の一部だけ | | |
| `unbag` | 録画を書いた | 録画が無い、または bag の一部だけ | | |
| `graph` | 図を書いた | 図が無い: 文書でない、ペアが無い、エッジが上限より多い | | |

バイナリが見つからない・起動できないとき、`ros2 transport` は `list`、`codes`、`diff`、`whatif` では 1、ほかでは 3 で
終了します。次の 2 つはこのツールの終了コードではありません: `ros2` の引数解析が拒否するもの
(知らないオプション、`--expect`、`--set` や値の不足、型の違う値、選択肢に無い値) はどのコマンドでも 2、
バイナリの起動時に RMW を読み込めないときは 1 です。詳細は、以下でリンクする [仕組み](how-it-works.ja.md) の各節を参照してください。

Fast DDS 3.x の 3.6.3 より前 (3.2.x では 3.2.6 より前) では、出力が揃ったあと、終了時の参加者の削除が
TypeLookup のスレッドで落ちる (SIGSEGV) ことがあります。そのときツールは表どおりのその回の終了コードで終了し、
stderr に `warning: SIGSEGV at exit after complete output ignored` を出します。参加者はリース期限
(既定で 20 秒) まで他のノードのグラフに残り、`/dev/shm` に共有メモリのファイルがいくつか残ることがあります。
`fastdds shm clean` で消せます。DDS Security を使うグラフで、Humble の `rmw_fastrtps_dynamic_cpp` を使った
ときも同じです ([#649](https://github.com/atinfinity/fastdds_transport_viz/issues/649))。

## `diff`: 2 つの文書の比較 {#diff-compare-two-documents}

`ros2 transport diff BEFORE.json AFTER.json` は保存した 2 つの `--json` 文書を比較します
(プロファイルや環境変数を変えて、もう一度実行して、何が変わったかを見る)。観測はせず、後の
スナップショットを `--watch` と同じ印 (追加 `+`、変更 `~`、削除 `-`) 付きの表で出すか、`--json`
なら後の文書に `changes` オブジェクトを加えて出します。ペアはノード名で対応付けるので
(`--key node`、既定)、ノードの再起動は変化になりません。GUID で対応付ける `--key guid` は
`--watch` と同じ意味です。ノード名を鍵にする理由は [仕組み](how-it-works.ja.md#comparing-two-snapshots) にあります。`--group` は変化の無いペアをまとめます
([ペアをまとめる](#grouping-the-pairs---group))。`--summary` / `--no-summary` は `list` と同じで
([サマリー行](#the-summary-line---summary))、後の文書を数えます。`--matrix` は後の文書を行列で
出します ([ペアの行列](#a-matrix-of-the-pairs---matrix))。web viewer も同じ比較を行い、
結果を強調表示します。

```
ros2 transport list --json > before.json
# XML プロファイル / FASTDDS_BUILTIN_TRANSPORTS / ... を変えてノードを再起動
ros2 transport list --json > after.json
ros2 transport diff before.json after.json
```

後のスナップショットが `--watch` の印の列付きの表として出ます。現れたペアは `+`、transport、
確信度、実測 transport、選ばれた locator、実測 locator、警告のいずれかが変わったペアは `~`、
消えたペアは `-` (以前のラベルを持つ薄い行。トピックごと消えた場合は薄いトピック行) です。
表の後に `changes:` の要約行が続きます。一回きりの実行の表示オプションは比較の前に両方の文書へ
適用されます: `--topic`、`--node`、`--all` (無ければ観測時と同じくサービスと生の DDS トピックは
除外)、`--no-fold`、`-v`、`--explain`、`--locators`、`--advise`、`--color`、`--view`、`--wide`。ペアの行は
[detailed 表示](#simple-and-detailed) のもので、simple 表示ではトピックの行に印が付きます。
`--changes-only` は印か削除されたペアのあるトピックだけを残します。`--problems`、`--transport`、
`--code` は比較の後に適用され、比較の対象ではなく行を選びます
([ペアの絞り込み](#filtering-the-pairs))。`--sort` と `--top` も同じです
([行の並べ替え](#sorting-the-rows))。

**JSON。** `--json` では、後の文書に `--watch --json` の `changes` オブジェクトが加わったものが
出ます: `added_pairs`、`removed_pairs`、`changed_pairs` (各ペアの鍵は `topic`、GUID、
`writer_node` / `reader_node` を持ち、`changed_pairs[].from` は前の文書でのペアの GUID も持つ)
に加えて `key` (`node` か `guid`) と `before` (前の文書の `observed_at` と `domain`)。
`--changes-only` は表と同じように `topics` を刈り込みます。文書はスキーマに適合するので、
`jq .changes` で比較だけを取り出せ、[web viewer](web-viewer.ja.md#comparing-two-documents) はそれを強調表示します
(viewer 自身で 2 つの文書を比較することもできます)。

**終了コード** は `diff(1)` に従います: 変化なしで 0、変化ありで 1、使い方の誤り、読めない
ファイル、別の `schema_version` の文書、不正な文書で 2。2 つの文書のドメインが違う場合は
警告だけです。片方の文書は `-` (標準入力) にでき、`--watch --json` が書いた JSON Lines ファイルは
最後の文書が使われます (stderr にその旨が出ます)。

## `whatif`: 設定の予測 {#whatif-predict-a-setting}

`ros2 transport whatif DOCUMENT.json --set KEY=VALUE` は、ある設定が保存済みの `--json` 文書の何を
変えるかを予測します。観測も変更もしません。文書のエンドポイントに、そのままの状態と設定を当てた
状態とで判定ルールを適用し、動くペアに `diff` と同じ印 (`~`) と理由コード `whatif-setting` を
付けます。`--group` は動かないペアをまとめます。サマリー行 (`--summary`、`--no-summary`) は予測を数え、`--matrix` は予測を行列で出します。
ルールをどう再実行するかは [仕組み](how-it-works.ja.md#what-if-predicting-a-setting)。

```
$ ros2 transport list --json > talker.json
$ ros2 transport whatif talker.json --set 'builtin_transports=UDPv4@node=^/talker$' \
      --topic '^/(chatter|bounded)$' -v
what-if on talker.json (observed 2026-09-22T04:01:17Z, domain 0): predicted, not observed
  builtin_transports=UDPv4@node=^/talker$: 4 endpoints of 1 participant
measurements of the document are left out

   TOPIC     TYPE                 PUBS  SUBS  TRANSPORT            LATENCY  HZ  LOSS  REASON
       WRITER -> READER                                                  TRANSPORT      LATENCY  HZ  LOSS  REASON
   /bounded  std_msgs/msg/Int32   1     1     DATA_SHARING? x1     -            -     same-host-guid,datasharing-qos-enabled-both,datasharing-domain-ids-match,datasharing-unverified-by-traffic
       /bounded_pub@6dfc8fe8f981(199) -> /bounded_sub@6dfc8fe8f981(198)  DATA_SHARING?  -            -     same-host-guid,datasharing-qos-enabled-both,datasharing-domain-ids-match,datasharing-unverified-by-traffic
~  /chatter  std_msgs/msg/String  1     2     UDPv4 x1, UDPv4? x1  -            -     writer-no-shm-locator,reader-no-shm-locator,same-host-guid,datasharing-disabled-writer,common-udpv4-locator,whatif-setting
       /talker@6dfc8fe8f981(201) -> /listener_udp@6dfc8fe8f981(200)      UDPv4          -            -     writer-no-shm-locator,reader-no-shm-locator,same-host-guid,datasharing-disabled-writer,common-udpv4-locator
~      /talker@6dfc8fe8f981(201) -> /listener@6dfc8fe8f981(202)          UDPv4?         -            -     writer-no-shm-locator,same-host-guid,datasharing-disabled-writer,common-udpv4-locator,whatif-setting

changes: ~1 changed
```

(この文書はリポジトリの `web/sample/sample.json` で、名前だけ `list --json` のものに
しています。`shared memory:` の行は省きました。) 最初の数行は、どの文書についての予測か、各設定をいくつのエンドポイントに
当てたかを示します。

**設定。** `--set` は繰り返せます。`--set` はキーと値、その後に `@` で始まるセレクタです:

| 設定 | 選ばれた各エンドポイントの何を変えるか |
|---|---|
| `reliability=RELIABLE\|BEST_EFFORT` | QoS の reliability |
| `durability=VOLATILE\|TRANSIENT_LOCAL\|TRANSIENT\|PERSISTENT` | QoS の durability |
| `datasharing=off` | data-sharing を無効にする |
| `builtin_transports=UDPv4` | participant 全体の SHM locator が無くなり、UDPv4 locator は広告のまま残る (`FASTDDS_BUILTIN_TRANSPORTS=UDPv4` と同じ) |

`@topic=REGEX` と `@node=REGEX` の一致の仕方は `--topic`、`--node` と同じです (名前の分からないノードには一致しません)。
`@role=writer` か `@role=reader` は片側だけを選びます。セレクタが無ければ文書のすべてのエンドポイントが対象です。
transport は participant 単位の設定なので、`builtin_transports` には `@node=` だけを付けられ、選ばれた
participant のすべてのノードが対象になります。2 つの設定が重なるところでは後のものが勝ちます。何も選ばない設定はエラーです。
`@` はセレクタの区切りなので、正規表現の中では `.` と書いてください。native buffer の companion トピック
(`<topic>/_buf_cpu`) は別のトピックなので、`@topic=` の正規表現はそれにも一致する必要があります。

**拒否する設定。** 予測するのは、文書から結果が決まるものだけです。`datasharing=auto` と `on`、ほかの
`builtin_transports` の値、`ipc=`、`discovery_range=`、`move=` は理由を示して拒否します。どれも誰も広告していないこと
(型と履歴が data-sharing を許すか、今は無い transport の locator、誰が誰を発見するか) が必要だからです。
`builtin_transports=UDPv4` は、UDPv4 locator を広告しないエンドポイント (Humble では Fast DDS 2.6 が同一ホストの
ものを [隠します](how-it-works.ja.md#fast-dds-26-ros-2-humble)) や、UDPv6 か TCP の locator を広告するエンドポイントを持つ participant に
対しても拒否します。

**出力。** 表示オプションは `diff` と同じです: `--topic`、`--node`、`--all`、`--no-fold`、`-v`、`--explain`、`--locators`、
`--advise`、`--changes-only`、`--color`、`--view`、`--wide`。`--topic`、`--node`、`--all` が選ぶのは
表示して数えるペアで、設定を当てるエンドポイントではありません。`--json` では、予測した判定を持つ文書に `diff` の `changes` オブジェクト (`key` は `guid`) を加えて
出し、最初の数行は stderr に出ます。スキーマに適合し、
[web viewer](web-viewer.ja.md#comparing-two-documents) は強調表示し、`check` と `doctor` で読めます。設定そのものは文書に
含まれません。予測したシステムにポリシーを照らすには:

```
ros2 transport whatif talker.json --set datasharing=off --json |
    ros2 transport check --expect policy.json -
```

**終了コード**: 動くペアが無ければ 0、あれば 1、使い方の誤り、読めないファイル、別の `schema_version` の文書、
不正な文書、拒否される設定で 2。文書は `-` (標準入力) にでき、`--watch --json` が書いた JSON Lines ファイルは
最後の文書が使われます。

## `doctor`: コードごとの報告 {#doctor-a-report-by-code}

`ros2 transport doctor` は `list` と同じく観測し、表の代わりに短い報告を出します。使われている
理由コード・警告コードをコードごとにまとめ、ペア数とトピック数、対処を添えます。並びはエラー
(そのペアは通信できない) が先、次に警告で、info のコードは数えて 1 行にします。[web viewer](web-viewer.ja.md#problems) の
**Problems** タブは同じコードを同じ重大度で一覧します。どのコードがエラー・警告・info か、問題をどう数えるかは
[仕組み](#doctor-a-report-by-code)。

doctor が受け付けるのは `--domain`、`--timeout`、`--quiet`、`--stats`、`--topic`、`--node`、
`--all`、`--color`、`--json`、`--top` です。`--watch`、`--interval`、`--csv`、`-v`、`--explain`、
`--locators`、`--advise`、`--wide`、`--list-codes` は拒否します。詳細は同じシステムで
`list -v --explain` を実行してください。

**保存した文書。** `transport_viz doctor document.json` は保存した `--json` の文書 (`-` は標準入力。
JSON Lines で複数あれば最後のもの) について報告し、観測は行わないので、Fast DDS の RMW も
要りません。フィルタ、`--all`、`--color`、`--json`、`--top` は有効で、`--domain`、`--timeout`、
`--quiet`、`--stats` は拒否します。重大度は文書が持つものではなく、文書を読むバイナリのものです。
discovery が途中だった文書については、ペアが欠けている可能性があるという警告を標準エラーに出して
報告します。

次の例では `/scan` の best-effort の
publisher が reliable の subscription と出会い、listener が `FASTDDS_BUILTIN_TRANSPORTS=UDPv4` で
動いています:

```
$ ros2 transport doctor
transport_viz doctor: 1 error, 3 warnings (12 pairs, 4 topics)

error    qos-incompatible-reliability  1 pair on 1 topic
         /scan
         fix: Offer RELIABLE on the writer or request BEST_EFFORT on the reader: the reliability of the QoS profile passed to create_publisher / create_subscription in ROS 2.
warning  reader-no-shm-locator         6 pairs on 2 topics
         /chatter, /parameter_events
         fix: Enable SHM on the reader's participant: unset FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM <transport_descriptor> to its XML participant profile.
warning  writer-no-shm-locator         2 pairs on 1 topic
         /parameter_events
         fix: Enable SHM on the writer's participant: unset FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA (Fast DDS 2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM <transport_descriptor> to its XML participant profile.
warning  shm-stale-files               environment
         fix: Run 'fastdds shm clean' to remove the files whose owner is gone.
info     6 codes on 11 pairs (see list -v --explain)
for configuration to apply: transport_viz advise
measurement not enabled (run with --stats)
```

項目は重大度、次にペア数の順に並びます。コードはそれを持つペアごとに 1 回数え、出現した
トピックを挙げます (3 つまで、残りは `+N more`)。ペアの無いコードはトピック数を数えるか
(相手のいないトピックの `no-matching-*`)、`environment` と出します (このホストの共有メモリやカーネルカウンタについての
文書全体の警告: `shm-stale-files`、`shm-nearly-full`、`udp-receive-buffer-overflow`、
`socket-buffer-too-small`、`interface-whitelist-unknown`)。`udp-receive-buffer-overflow` には、ソケットごとにノード、データグラム数、ポート、期間の行が付きます
(`/large_array_sub lost at least 977 datagram(s) on UDPv4 port 7411 (over 6.0 s)`)。`--top N` (既定 10) はエラーと警告を最大 N 件表示し、残りは
件数だけ出します。info のコードは 1 行にまとめ、そのいずれかを持つペアの数を添えます。
`--stats` が無いときは、計測からしか出ない警告もあるので、最後の行で何も計測していないことを
伝えます。

**JSON。** `doctor --json` は `--json` のスナップショットではなく、独自の文書を出します:

```json
{
  "doctor_version": 1,
  "pairs": 12,
  "problems": [
    {
      "code": "qos-incompatible-reliability",
      "description": "The writer offers BEST_EFFORT while the reader requests RELIABLE; Fast DDS does not match them.",
      "pairs": 1,
      "remedy": "Offer RELIABLE on the writer or request BEST_EFFORT on the reader: the reliability of the QoS profile passed to create_publisher / create_subscription in ROS 2.",
      "severity": "error",
      "topics": [
        "/scan"
      ]
    },
    ...
  ],
  "stats": false,
  "topics": 4,
  "worst": "error"
}
```

`worst` は `error`、`warning`、`info`、`none` のいずれかです。`problems` は使われている
すべてのコードを、info も含め `--top` に関係なく、テキストの報告と同じ順で並べます。対処の
無いコードの `remedy` は null です。`udp-receive-buffer-overflow` の項目だけは、`overflows`
(スナップショットの `host` オブジェクトと同じ `guid_prefix`、`nodes`、`kind`、`port`、`drops` のリスト) と
`window_s` も持ちます。

`doctor --json` は各コードの重大度を持ち、`--json` のスナップショットは自身に現れる全コードの
重大度を `reason_code_severities` (`reason_code_descriptions` と同じキー) に持ちます。
`--list-codes` は持ちません。

**終了コード**: コードが無いか info だけで 0、最悪が警告で 1、エラーで 2、使い方の誤りや
実行時の失敗 (別の RMW、例外、読めない文書、中断、書き出せない出力) で 3 です。2 つの場合は独自の値になります:
`ros2` の引数解析が拒否するオプションや値を付けた `ros2 transport doctor` は 2、
バイナリの起動時に読み込めない RMW はツールが動く前に rcl が 1 で終了します。

## `check`: 期待するトランスポートのポリシー {#check-a-policy-of-expected-transports}

`ros2 transport check --expect POLICY.json` はポリシーファイルを観測結果に、またはその後に
渡した保存済みの `--json` 文書に照らし (このときは何も観測しません)、違反を 1 行ずつ出します。
各ルールは `topic` と `node` の正規表現 (どちらか一方でも可) でペアを選び、選んだすべてのペアに
ついて許す `transport`、`forbid_codes`、`max_latency_us`、`max_loss` (この 2 つは `--stats`
が必要) を確かめるか、トランスポートを持つペアの数の下限 `min_pairs` (`NONE` のペアは数えません)
を確かめます。どのペアも選ばないルールは失敗です。ポリシーファイルとルールの評価の仕方は
[仕組み](how-it-works.ja.md#check-a-policy-of-expected-transports)。CI や launch
テストからシステムのトランスポートを確かめられます。Python のテストからは
[テストでトランスポートを検証する](testing.ja.md) を参照してください。

check は `doctor` と同じく観測し、`--domain`、`--timeout`、`--quiet`、`--stats`、`--topic`、
`--node`、`--all`、`--color`、`--json` を受け付けます。表示のオプションはルールより先に効くので、
ルールが見るのは同じオプションの `list` が表示するものだけです (サービスとネイティブバッファの
付随トピックには `--all` が必要です)。オプションの後に保存済みの `--json` 文書を渡すと
(`-` は標準入力。JSON Lines のファイルは最後の文書)、何も観測せずその文書を調べます。`diff` が
2 つの文書を読むのと同じです。このとき `--domain`、`--timeout`、`--quiet`、`--stats` は
拒否します。どちらの場合も `--watch`、`--interval`、`--csv`、`-v`、`--explain`、`--locators`、
`--advise`、`--wide`、`--list-codes` は拒否します。

```
$ ros2 transport check --expect policy.json web/sample/sample.json
transport_viz check: 4 violations (4 rules, 28 pairs)

rule 1 (topic ^/chatter$) /chatter /talker -> /listener_udp: transport expected one of SHM, DATA_SHARING, got UDPv4
rule 2 (topic ^/bounded$) /bounded /bounded_pub -> /bounded_sub: max-latency expected <= 100 us, got 126.6 us
rule 3 (topic .*) /rosout: forbidden-code expected not no-matching-reader, got no-matching-reader
rule 4 (node ^/controller_server$): no-match expected at least one pair, got no pair
```

各行はルール (`rules` 内の 1 から数えた位置とセレクタ)、あればトピックとペア、違反の種類
(`transport`、`forbidden-code`、`max-latency`、`max-loss`、`min-pairs`、`no-match`、
`not-measured`)、ルールが期待したものと実際の値を示します。違反が無ければ最初の行が
`no violations` と言います。

観測の終わりに (保存済みの文書ではその観測の終わりに) ディスカバリがまだ進行中だったときは、
表と同じく stderr に警告を出し、JSON の `discovery_complete` が false になります。判定は見えた
ペアについてのもののままです。

**JSON。** `check --json` は独自の文書を出します:

```json
{
  "check_version": 1,
  "discovery_complete": true,
  "domain_id": 0,
  "ok": false,
  "pairs": 28,
  "rules_total": 4,
  "violations": [
    {
      "actual": "UDPv4",
      "expected": "one of SHM, DATA_SHARING",
      "kind": "transport",
      "reader_guid": "01.0f.40.ec.c8.00.2e.e8.00.00.00.00|00.00.14.04",
      "reader_node": "/listener_udp",
      "rule": 1,
      "topic": "/chatter",
      "writer_guid": "01.0f.40.ec.c9.00.ca.c1.00.00.00.00|00.00.14.03",
      "writer_node": "/talker"
    },
    ...
  ]
}
```

`no-match` と `min-pairs` では `topic` が null です。それらと、ペアの無いトピックの禁止された
unmatched の理由では、ペアの 4 つのフィールドが null です。`expected` と `actual` は上の行の
テキストです。`discovery_complete` はスナップショットの `discovery.complete` で、それの無い文書
では null です。`discovery.complete` が false になるのは、ノードが `ros_discovery_info` で
announce した endpoint が発見されなかったとき (`discovery.announced_not_discovered`) と、
生きている participant の endpoint が 1 つも発見されなかったとき
(`discovery.participants_without_endpoints`、
[#405](https://github.com/atinfinity/fastdds_transport_viz/issues/405)) です。遅いリンクでは
participant が endpoint より先に届くので、実行の quiet での停止はそれを最大 2 秒待ちます。
ツール自身の participant、Discovery Server、別のインスタンスの observer は endpoint を持たない
ものなので数えません。このような実行でも `discovery.stopped_on` は `quiet` です。

**終了コード**: すべてのルールが成り立てば 0、違反があれば 1、使い方の誤り、ポリシーの誤り、
読めない文書、実行時の失敗 (別の RMW、例外、書き込めない出力) で 3 です。SIGINT や SIGTERM で
中断された観測には判定が無く、これも 3 です。0 から 232 の範囲外のドメインと 2 つ目の
`--expect` も 3 です。doctor と同じく、`ros2` の引数解析が拒否するもの
(`--expect` の不足も) は 2 で終了し、バイナリの起動時に読み込めない RMW では
ツールが動く前に rcl が 1 で終了します。

**launch テストで。** check は終了コードを持つプロセスなので、パッケージは launch テストで
ノードと check を起動し、その終了コードを確かめることで自身のトランスポートを確かめられます:

```python
import unittest

import launch
import launch_ros.actions
import launch_testing.actions
import launch_testing.asserts
import pytest

@pytest.mark.launch_test
def generate_test_description():
    check = launch.actions.ExecuteProcess(
        cmd=['ros2', 'run', 'fastdds_transport_viz', 'transport_viz', 'check',
             '--expect', '/path/to/policy.json', '--timeout', '10'],
        output='screen')
    return launch.LaunchDescription([
        launch_ros.actions.Node(package='demo_nodes_cpp', executable='talker'),
        launch_ros.actions.Node(package='demo_nodes_cpp', executable='listener'),
        launch.actions.TimerAction(period=3.0, actions=[check]),
        launch_testing.actions.ReadyToTest(),
    ]), {'check': check}

class TestCheck(unittest.TestCase):

    def test_check_ends(self, proc_info, check):
        proc_info.assertWaitForShutdown(process=check, timeout=60)

@launch_testing.post_shutdown_test()
class TestCheckExit(unittest.TestCase):

    def test_exit_status(self, proc_info, check):
        launch_testing.asserts.assertExitCodes(proc_info, process=check)
```

遅延は discovery に先行させるため、`--timeout` は観測の上限です。レイテンシや損失のルールには
check の `--stats` (と長めの `--timeout`) と、ノードの `FASTDDS_STATISTICS` も必要です
([統計](statistics.ja.md))。

## `advise`: 適用できる設定 {#advise-configuration-to-apply}

`ros2 transport advise` は対処を適用できる設定として出します。観測結果 (または後に渡した保存済みの `--json`
文書。`-` は標準入力) に対する XML プロファイル、環境変数の行、コンテナのオプション、コマンド、QoS の行を、対象の
ノードと、ほかに何が変わるかの注意とともに示します。カーネルが切り詰める、またはあふれるソケット
バッファには値の入った `sysctl` の行 (root が必要で、ホスト全体の設定) を、`--stats` を付ければ多数の
IP フラグメントになるデータグラムの writer には `fastdds.max_message_size` のプロファイルを出します。`--kind xml` はそのファイルだけを出すので、
リダイレクトできます。ツール自身は何も変更せず、正常な状態には何も出さず、条件を確かめてから
適用するものにはその条件を付けます。確かめること、出さないものは
[仕組み](how-it-works.ja.md#advise-configuration-to-apply)。

advise は `--domain`、`--timeout`、`--quiet`、`--stats`、`--topic`、`--node`、`--all`、`--color`、
`--json`、`--kind`、`--target` を取ります。`--json` と `--kind` は排他で、最初の 4 つは文書とともには
使えません。`--watch`、`--interval`、`--csv`、`-v`、`--explain`、`--locators`、`--advise`、
`--wide`、`--list-codes` は受け付けません。`list` の `--advise` は別のもので、表に対処を文章で加えます。

`--target` はツールではなく、観測対象のノードの ROS 2 ディストリビューションです。プロファイルの
変数は Humble と Jazzy では `FASTRTPS_DEFAULT_PROFILES_FILE`、Kilted 以降では
`FASTDDS_DEFAULT_PROFILES_FILE` で、Humble のバイナリには statistics モジュールがありません。
既定は `ROS_DISTRO`、無ければツールをビルドしたディストリビューションです。

`--kind KIND` は 1 種類の内容だけを、ファイルやシェル向けに出します。推奨以外の選択肢と、条件の要る
`unset` はコメントアウトされ、トピックやノードはコメントになります。`code` は 1 つの出力に C++ と
Python が混ざり、それぞれ言語名のコメントが付きます。読むためのもので、パイプ向けではありません。

```
$ ros2 transport advise --node '^/listener_udp$' --topic '^/chatter$' --kind xml > shm.xml
```

その種類の項目が無ければ stdout は空で、stderr にその旨が出ます。ノードがすでに持つプロファイル
ファイルとの統合はしません。要素を手で書き写してください。transport を指定するプロファイル (SHM の
もの) は `FASTDDS_BUILTIN_TRANSPORTS` や別のプロファイルが選んだ transport を置き換えます。メッセージの
大きさのプロファイルは transport を指定しません。`ROS_AUTOMATIC_DISCOVERY_RANGE` の効果は残ります。
Humble の `ROS_LOCALHOST_ONLY=1` は自身の transport を加えるので、127.0.0.1 だけで待ち受けていた
ノードがすべてのインタフェースで待ち受けるようになります。

```
$ ros2 transport advise --target jazzy --topic '^/chatter$' --node '^/listener_udp$' web/sample/sample.json
transport_viz advise: 4 actions, 0 codes without one (target jazzy)

[1] env  reader-no-shm-locator  (alternative 1 of 2)
    topics: /chatter
    nodes:  /listener_udp (reader)

        # Only when these nodes and those they talk to on the machine share /dev/shm ("stat -c %d:%i /dev/shm" prints the same where each of them runs):
        # unset FASTDDS_BUILTIN_TRANSPORTS

    apply: When the condition holds, run the last line without its # where the nodes start (and drop the variable from the launch file, service or container that sets it), then restart them.
    note:  Helps only when the variable turned SHM off; use the profile when an XML file or the program did. Conditional: only when ...

[2] xml  reader-no-shm-locator  (alternative 2 of 2)
    ...
[3] env  reader-no-shm-locator  (alternative 2 of 2)
    topics: /chatter
    nodes:  /listener_udp (reader)

        # Only when these nodes and those they talk to on the machine share /dev/shm ...
        ftv_profiles="$(realpath -e -- "<FILE>")" && export FASTRTPS_DEFAULT_PROFILES_FILE="$ftv_profiles"
    ...
[4] command  shm-stale-files

        fastdds shm clean
    ...
```

| 種類 | 内容 | 対象 |
|---|---|---|
| `xml` | Fast DDS のプロファイルファイル。対になる `env` の `<FILE>` として保存する | `*-no-shm-locator` (participant プロファイルの SHM と UDPv4)、`udp-fragmentation-heavy` (participant のプロパティ `fastdds.max_message_size`) |
| `env` | ノードを起動する場所で実行するシェルの行 | 上のファイルを読ませる行、`unset FASTDDS_BUILTIN_TRANSPORTS` (コメントアウトして出す。下記参照)、IPC 名前空間の分断に対する `FASTDDS_BUILTIN_TRANSPORTS=UDPv4`、`FASTDDS_STATISTICS` (`stats-not-enabled-on-writer`)、同梱の `statistics.xml` (`stats-writer-instance-limit-suspected`) |
| `container` | `docker run` のオプション、または compose のサービスのキー | `shm-ipc-namespace-split`、`host-id-match-but-ip-differs` (`ipc: host`)、`shm-nearly-full` (`shm_size`) |
| `command` | 一度だけ実行するコマンド | `shm-stale-files`、`shm-nearly-full` (`fastdds shm clean`)、`socket-buffer-too-small`、`udp-receive-buffer-overflow` (`sysctl -w net.core.rmem_max=...`) |
| `code` | QoS ポリシーを変える rclcpp と rclpy の行 | `qos-incompatible-reliability`、`qos-incompatible-durability` |

対処はあるが設定として出せないエラーや警告のコードは、その対処とともに `no action` に並びます。
出すのを控えたコードも、その理由とともにここに並びます。対処そのものを控えたとき (SHM を戻すなど) は
対処を示しません。

**選択肢。** `alternative 1 of 2` の付いた項目は同じ問題の別の解決策です。1 つの番号 (1 が推奨) を
選び、その番号の項目をすべて適用します (上の例の 2 はファイルとそれを読ませる行です。`code` の 1 つの
番号は、同じ変更を 2 つの言語で示したものです)。

**JSON。** `advise --json` は独自の文書を出します
([schema/transport_viz_advise.schema.json](https://github.com/atinfinity/fastdds_transport_viz/blob/main/schema/transport_viz_advise.schema.json)):

```json
{
  "actions": [
    {
      "alternative_group": "no-shm",
      "apply": "When the condition holds, run the last line without its # where ...",
      "caveat": "Helps only when the variable turned SHM off; ...",
      "codes": ["reader-no-shm-locator"],
      "content": "# Only when these nodes ...:\n# unset FASTDDS_BUILTIN_TRANSPORTS\n",
      "kind": "env",
      "option": 1,
      "placeholders": [],
      "scope": {"nodes": ["/listener_udp"], "side": "reader", "topics": ["/chatter"]}
    },
    ...
  ],
  "advise_version": 1,
  "prose": [
    {
      "code": "reader-no-shm-locator",
      "remedy": null,
      "topics": ["/imu"],
      "withheld": "the node uses UDPv6 or TCP, so its transports were chosen: ..."
    }
  ],
  "target": "jazzy"
}
```

`scope.side` は `writer`、`reader`、`both`、`either` (各ペアの片側だけで足りる)、環境に対する項目では
null です。`alternative_group` と `option` は単独の項目では null です。`placeholders` は `content` の
中で置き換えるもの (`<FILE>`、`<SIZE>`) です。設定として出すことのないコードの `withheld` と、
対処そのものを控えたときの `remedy` は null です。`udp-receive-buffer-overflow` の項目
(コマンドを控えたときは `prose` の項目) は、`doctor --json` と同じ `overflows` と `window_s` も持ち、
テキストでは `lost:` の後に同じ行が出ます。その `scope.nodes` は、コマンドがホストに対するもので
あっても、データグラムを失ったノードです (名前のわからないものは `participant <guid prefix>`)。
`socket-buffer-too-small` だけの項目では空です。

**終了コード**: 項目の有無によらず実行できれば 0 (判定を返すのは `doctor` です)、使い方の誤り、
読めない文書、実行時の失敗で 3。SIGINT や SIGTERM で中断された観測は何も出さずに 3 で終わります。
まだ見ていないものによっては、項目が有害になりうるためです。doctor と同じく、`ros2` の引数解析が
拒否するものは 2、バイナリの起動時にロードできない RMW は 1 です。discovery が途中の場合は stderr に警告が出ます。

## `bag`: 録画を rosbag2 の bag にする {#bag-a-recording-as-a-rosbag2-bag}

`ros2 transport bag RECORDING -o BAG_DIR` は、`--watch --json` の録画
([録画と再生](web-viewer.ja.md#recording-and-replaying)) を rosbag2 の bag に書きます。トランスポートをデータと並べて
再生できます。`-` は標準入力を、終わりか Ctrl-C まで読みます:

```
ros2 transport list --watch --json | ros2 transport bag - -o run1_transport
```

bag のトピックは 1 つで、`std_msgs/msg/String` の `/transport_viz/document` (`--topic`) です。1 メッセージが
録画した 1 文書で、時刻はその `observed_at_ns` (ナノ秒の `observed_at`) です。このキーより前の版の
録画 ([#319](https://github.com/atinfinity/fastdds_transport_viz/issues/319)) では `observed_at` の秒単位の時刻になります。
観測も publish もせず、録画は viewer で再生できるまま
残ります。文書でない行は飛ばして数え、書いた bag は読み直して確かめます。データを記録している間に
同じ bag に文書を入れるには [`--watch --publish`](#--watch---publish-the-documents-as-a-topic) を使います。

| オプション | |
|---|---|
| `-o`, `--output BAG_DIR` | bag のディレクトリ。既にあってはいけない |
| `--topic NAME` | トピックの完全な名前 (既定 `/transport_viz/document`) |
| `--storage ID` | `mcap` か `sqlite3`。既定は rosbag2 の既定で、Humble は `sqlite3`、Jazzy 以降は `mcap`。Humble の `mcap` には `ros-humble-rosbag2-storage-mcap` が必要 |
| `--storage-preset-profile NAME` | ストレージのプリセット。`mcap` の `zstd_fast` なら圧縮する |
| `--time-offset SECONDS` | すべての時刻に足す秒数。別の時計の bag に合わせる |
| `--changes-only` | 直前に書いた文書とペアが異なる文書だけを書く |
| `--numeric` | グラフにできる数値も、文書のトピックと同じ名前空間のトピックに書く |

`--changes-only` ([#316](https://github.com/atinfinity/fastdds_transport_viz/issues/316)) は、長い実行でも
bag を小さく保ちます。最初の文書は必ず書き、その後はペアが追加・削除・変化した文書だけを書きます。
ペアの変化は `--watch` が `~` を付けるものと同じで、トランスポート、確度、計測したトランスポート、
ロケータ、警告のいずれかが異なる場合です。ペアのカウンタやレート (`bytes`、`packets`、
`delivered_per_s`、レイテンシ) は文書ごとに異なるので数えません。理由コード、ペアのないエンドポイント、
文書のほかの部分も数えません。書かなかった文書の数は標準エラーに出ます。書いた文書は
その時点のレートを含む完全な文書ですが、その間のレートは bag に残りません。比べるのは文書にある
ペアです。フィルタや `--top` を付けて記録したものでは、表示に入ったペアや表示から出たペアは変化で、
隠れたペアの変化は数えません。

`--numeric` ([#316](https://github.com/atinfinity/fastdds_transport_viz/issues/316)) は、数値のトピックを
加えます。テキストではなく数値をグラフにするツール (PlotJuggler、Foxglove、`rqt_plot`) のためのものです。
付けなければ bag はこれまでと同じです。トピックは文書のトピックと同じ名前空間に置きます。既定では
`/transport_viz/...`、`--topic /a/b` なら `/a/...` です:

| トピック | 型 | |
|---|---|---|
| `pairs/total` | `std_msgs/msg/UInt32` | 文書にあるペアの数 |
| `pairs/shm`、`pairs/data_sharing`、`pairs/udpv4`、`pairs/udpv6`、`pairs/tcpv4`、`pairs/tcpv6`、`pairs/none` | `std_msgs/msg/UInt32` | `transport` がその値であるペアの数。無ければ 0 |
| `warnings` | `std_msgs/msg/UInt32` | `warnings` にコードが 1 つ以上あるペアの数 |
| `delivered_per_s` | `std_msgs/msg/Float64` | `measured.delivered_per_s` があるペアの合計 (1 秒あたりのサンプル数) |
| `bytes` | `std_msgs/msg/Float64` | `measured` 列のバイト数の合計 |

どの文書も、その文書の時刻で各トピックに 1 メッセージを書きます。`--changes-only` が書かなかった
文書の分も書くので、文書が少なくても数値は途切れません。`delivered_per_s` と `bytes` は
[統計](statistics.ja.md) (`--stats`) のある文書の分だけです。`bytes` はレートではありません (文書に
レートはありません)。ペアを観測している間に数えた値で、ペアが消えたときや戻った直後は下がります。
Fast DDS は participant とロケータごとに数えるので、writer の participant が 1 つのロケータへ送った
バイト数は、それを共有するペアがいくつあっても 1 回だけ足します。プロトコル自身の通信や、フィルタで
外したトピックの通信もこの値に入ります。数えるのは `--changes-only` の比較と同じく、文書にあるペア
です。文書のトピックがこれらの名前のどれかと同じになる指定は受け付けません。

`rosbag2_py` が必要です。`ros-base` と desktop にはあり、公開している Docker イメージにはありません
(`apt install ros-$ROS_DISTRO-rosbag2-py ros-$ROS_DISTRO-rosbag2-storage-default-plugins`)。
再生の方法は [bag と並べる](web-viewer.ja.md#next-to-a-bag) にあります。bag の文書を録画に戻すのは
[`unbag`](#unbag-a-bag-back-as-a-recording) です。

## `unbag`: bag を録画に戻す {#unbag-a-bag-back-as-a-recording}

`ros2 transport unbag BAG -o RECORDING` は `bag` の逆です
([#317](https://github.com/atinfinity/fastdds_transport_viz/issues/317))。bag だけを受け取った人のための
もので、`/transport_viz/document` (`--topic`) の文書を JSON Lines として書きます。これは viewer が
[再生](web-viewer.ja.md#recording-and-replaying)する録画です。`-o -` は標準出力に書きます:

```
ros2 transport unbag run1_transport -o rec.jsonl
ros2 transport unbag run1_transport -o - | tail -n 1 > last.json    # 最後の文書
```

`BAG` は bag のディレクトリか、その中のファイル (`.mcap`、`.db3`) です。`ros2 transport bag` の bag でも、
rosbag2 のほかのツールの bag でも構いません。データとまとめた bag や、`ros2 bag record` がこの
トピックを記録した bag も読めます。1 行は 1 メッセージのテキストそのままで、順序は bag の中の時刻の
順です。時刻そのものは書きません。文書がそれぞれ自分の `observed_at` を持つからです。そのため
`bag` の `--time-offset` は録画に残りません。`--changes-only` なしで書いた bag からの録画には、元の録画の
文書がすべてあります。元の録画のすべての行が bag に入る時刻の文書で、前の文書より古い文書が無く、
文書の前後に空白や復帰文字 (CRLF の改行) のある行が無く、最後の行が改行で終わっていれば、元の録画と
1 バイトも違いません。`bag` は文書でない行を書かず、`--time-offset` を足した時刻が 1970 年より前か
2262 年 4 月 11 日より後になる文書も書かずに、その数を標準エラーに出します。また各行の前後の空白と
復帰文字を取り除き、前の文書より古い文書をその時刻の位置に置きます。ほかのトピックは読みません。
`--numeric` のトピックもそうです。文書でないメッセージは飛ばして標準エラーに数を出し、複数行の文書は
1 行にして書きます。

圧縮した bag (`ros2 bag record --compression-mode message` または `file`) も、`metadata.yaml` があれば
読めます。ファイル単位で圧縮した bag では、rosbag2 が展開したファイルを bag のディレクトリに残します。

| オプション | |
|---|---|
| `-o`, `--output RECORDING` | 書くファイル。既にあってはいけない。`-` は標準出力 |
| `--topic NAME` | 文書のトピック (既定 `/transport_viz/document`) |

そのトピックが無い bag は受け付けず、bag にある `std_msgs/msg/String` のトピックを示します。別の型の
トピックも受け付けません。文書が 1 つも無ければファイルは作りません。`bag` と同じく `rosbag2_py` が
必要です。

## `graph`: 文書を Mermaid か DOT にする {#graph-a-document-as-mermaid-or-dot}

`ros2 transport graph DOCUMENT.json` は、保存した `--json` の文書のグラフを、issue や設計文書、レビューで
図になるテキストとして書きます。形式は GitHub や多くのドキュメントサイトが描画する
[Mermaid](https://mermaid.js.org/) か、大きなグラフや SVG・PDF 向けの [Graphviz](https://graphviz.org/) の
DOT です。観測はせず、`transport_viz` も実行しません。`-` は文書を標準入力から読みます。

```bash
ros2 transport list --json > now.json
ros2 transport graph now.json --topic '^/(chatter|bounded)$'      # Mermaid
ros2 transport graph now.json --format dot | dot -Tsvg -o now.svg
ros2 transport list --json | ros2 transport graph -
```

1 つ目のコマンドは、`web/sample/sample_all.json` に対して次を書きます。

```mermaid
flowchart LR
    subgraph h0["6dfc8fe8f981"]
        n0["/bounded_pub"]
        n1["/bounded_sub"]
        n2["/listener"]
        n3["/listener_udp"]
        n4["/talker"]
    end
    n0 -->|"DATA_SHARING, 1 topic"| n1
    n4 -->|"SHM, 1 topic"| n2
    n4 -->|"UDPv4, 1 topic"| n3
    linkStyle 0 stroke:#ff7f0e
    linkStyle 1 stroke:#2ca02c
    linkStyle 2 stroke:#2681c4
```

`--format dot` では次のとおりです。

```dot
digraph transport {
    rankdir=LR;
    node [shape=box, style=rounded];
    subgraph cluster_h0 {
        label="6dfc8fe8f981";
        n0 [label="/bounded_pub"];
        n1 [label="/bounded_sub"];
        n2 [label="/listener"];
        n3 [label="/listener_udp"];
        n4 [label="/talker"];
    }
    n0 -> n1 [label="DATA_SHARING, 1 topic", color="#ff7f0e"];
    n4 -> n2 [label="SHM, 1 topic", color="#2ca02c"];
    n4 -> n3 [label="UDPv4, 1 topic", color="#2681c4"];
}
```

- **ノード**はホストごとの箱に入ります。ノード名の無いエンドポイントは、同じ participant のノードのものとし、
  それも無ければ `participant <GUID プレフィックス>` として描きます ([Web ビューア](web-viewer.ja.md) と同じ)。
  描くのはペアのあるノードだけです。箱はホストだけです。プロセスがどの IPC 名前空間にあるかは文書に無いので、
  名前空間の分断はその警告として現れます。
- **エッジ**は、書き手のノード・読み手のノード・トランスポートの組ごとに 1 本です。ラベルはトランスポートと、
  まとめたトピックの数 (`topics` の要素の数。サービスは DDS トピックごとに数えます) で、色は Web ビューアが
  そのトランスポートに付ける色です。`SHM?` は `likely` のペアを含みます。親トピックに畳み込まれた
  ネイティブバッファの付随トピック (`<topic>/_buf_cpu`) は数えません。
- ペアに**警告**があると、エッジは破線になり、`! コード, ...` の行が加わってラベルが赤になります。コードの意味は
  `ros2 transport codes` で分かります。

| オプション | 意味 |
|---|---|
| `--format mermaid\|dot` | 形式。既定は `mermaid` |
| `--topic REGEX` | 名前が一致するトピックのペアだけ |
| `--node REGEX` | 書き手か読み手が、名前の一致するノードのものであるペアだけ |
| `--max-edges N` | エッジがこれより多いグラフは書かない。`0` は上限なし。既定は `mermaid` で 200、`dot` は上限なし |

`--topic` と `--node` は Python の正規表現で、描かれるとおりの名前 (制御文字は見える形) の中を探します。
それ以外に何がグラフに入るかは、文書を作る側 (たとえば `--all`) で決まります。

Mermaid は大きなグラフを拒否します (既定で 500 エッジまたは 50,000 文字)。`--max-edges` を超えると何も書かず、
メッセージが対処を示します: `--topic` か `--node`、`--format dot`、または上限を上げる。`--max-edges` が数えるのは
エッジだけです。名前がとても長いと、50,000 文字を超えるテキストを Mermaid が拒否することがあります。そのときも
`--topic`、`--node`、`--format dot` が使えます。

Web ビューアのグラフとは次の 3 点が違います。

- ノードはホストと名前の組で区別します。同じ名前が 2 つのホストにあれば 2 つのノードです (ビューアでは 1 つ)。
- `likely` のペアはエッジに `?` を付けるだけで、ビューアのように別のエッジにはなりません。
- `--topic` と `--node` は見える形にした名前に一致させます。ビューアのフィルターは元の名前に一致させます。

名前はネットワークや他人の文書から来ます。名前は引用符で囲んだラベルの中にだけ書き、制御文字は
[テキスト出力](#names-with-control-characters)と同じ見える形にし、その形式が構文として読みうる文字はエスケープします
(Mermaid では `#34;` の形)。識別子を名前から作ることはありません。

## `transport_viz_hosts`: 複数ホストの文書を 1 つにする {#transport_viz_hosts-the-documents-of-several-hosts-as-one}

`transport_viz_hosts` は、各ホストの `transport_viz_web` に `/latest.json` を問い合わせ、結合した文書を 1 つ出力します
([#556](https://github.com/atinfinity/fastdds_transport_viz/issues/556)、
[#539](https://github.com/atinfinity/fastdds_transport_viz/issues/539) の一部)。`ros2 transport` のコマンドではなく、
独立した実行ファイルです。各ホストで `transport_viz_web` を動かしておきます
([web viewer](server.ja.md#agent-and-clock-header))。このツール自身は観測せず、読むだけです。

```bash
ros2 run fastdds_transport_viz transport_viz_hosts \
    --agent http://192.0.2.10:8765 --agent http://192.0.2.20:8765 --json
```

| オプション | 意味 |
|---|---|
| `--agent URL` | エージェント 1 つの `http://HOST[:PORT]` (ポート省略時は 80)。ホストの数だけ繰り返す。1 つ以上が必須で、`http` だけ受け付ける。同じ URL (末尾の `/` を除く) の重複はエラー |
| `--json` | 結合した文書を 1 度出力して終了する。付けないと動き続け、結合結果を HTTP で[配信](#transport_viz_hosts-serving)する |
| `--bind ADDR` / `--port N` / `--poll SEC` | 配信モードのみ。待ち受けアドレス (既定 `127.0.0.1`)、ポート (既定 8766、0 なら空きポート)、1 つのエージェントへの GET の間隔の秒数 (既定 1) |
| `--samples N` | 時計の推定に使うエージェントごとの GET の回数。既定 16 (1 以上)。最初のリクエストから `--timeout` を過ぎたらそこまでのサンプルを残して打ち切る |
| `--timeout SEC` | 1 回のリクエストのソケットタイムアウト兼、エージェント 1 台あたりのサンプル取得の時間枠。既定 5 (正の値)。普通に応答するエージェントなら 1 台あたり最大でおよそ 2 倍。タイムアウトはソケット操作ごとにかかるので、ごく少しずつ送ってくるエージェントではこれより長くなることがある |

エージェントへは並列に、それぞれ 1 本の接続で問い合わせます。往復時間が最小だった応答からそのホストの時計のずれを求め、
最後の応答の本文をそのホストの文書として使います。

出力は `merged_schema_version: 1` の JSON 文書 1 つです (スキーマは `schema/transport_viz_hosts.schema.json`)。
主なキーは次のとおりです。

- `hosts`: `--agent` 1 つにつき 1 件で、オプションの順に並びます。`id`、エージェントが名乗る `name`、
  `state` (`connected`、`unreachable`、`incompatible`。後ろの 2 つは `error` 付き)、`clock` の推定
  (エージェントが時刻ヘッダーを返さないときは無い)、エージェント自身の `document` を持ちます。
- `participants`: DDS の participant ごとに `owner` と `ownership` を持ちます。`ownership` は `assigned`
  (1 つのエージェントが所有)、`ambiguous` (複数のエージェントが主張)、`unclaimed` (誰も主張しない) のどれかで、
  ほかに `claimed_by` と `seen_by` があります。
- `pairs`: 全エージェントのペアを `(domain, writer GUID, reader GUID)` で結合したもの。各エージェントの `views`、
  両端を所有するエージェントを示す `authority` (無ければ null)、`flags` (`views-disagree`、`one-sided`、`ambiguous`) を持ちます。
- `warnings`: 全体に関わる問題 (`host-id-collision` など)。

participant の所有者の決め方、ペアでどの見方を採るか、多数決にしない理由といったルールは
[マルチホスト設計](multi-host-design.md#merging-pairs) にあります (設計ページは英語です)。

エージェントへは認証も暗号化も無い平文の HTTP で接続します。各 `transport_viz_web` は既定の `--bind 127.0.0.1` のままにし、
SSH トンネル越しに接続してください。ループバックでない `--bind` については
[web viewer のページ](server.ja.md#agent-and-clock-header) でも同じ注意をしています。

```bash
ssh -N -L 8765:127.0.0.1:8765 user@192.0.2.10 &
ssh -N -L 8766:127.0.0.1:8765 user@192.0.2.20 &
ros2 run fastdds_transport_viz transport_viz_hosts \
    --agent http://127.0.0.1:8765 --agent http://127.0.0.1:8766 --json
```

使えないホストがあっても、ほかのホストは止まりません。そのホストは `state` 付きで `hosts` に残り、標準エラーに
`warning: ...` の行が出ます。同じ名前を名乗るエージェントがあるときも同様です。

| 終了コード | 意味 |
|---|---|
| 0 | 1 つ以上のエージェントが文書を返した (`state` が `connected` または `incompatible`) |
| 1 | どのエージェントも応答しなかった |
| 2 | 引数の誤り (`--agent` が無い、`http://HOST[:PORT]` でない URL、`--samples` が 1 未満、`--timeout` または `--poll` が正でない、`--port` が 0〜65535 の範囲外、同じ `--agent` の重複) |

### 配信モード {#transport_viz_hosts-serving}

`--json` を付けないと、`transport_viz_hosts` は動き続け、`--bind`:`--port` (既定 `127.0.0.1:8766`) で結合結果を HTTP で配信します。
エージェントごとに 1 つのスレッドが `--poll` 秒ごとに `/latest.json` を取得し、時計の推定をポーリングをまたいで保ちます。
このとき `--samples` は、推定が見る直近の GET の数です。

| ルート | 応答 |
|---|---|
| `/merged.json` | 結合した文書。最初の結合ができるまでは 503 |
| `/merged/events` | Server-Sent Events。`observed_at_ns` 以外が変わったときだけ結合した文書を送る |
| `/hosts/<id>/latest.json` | 1 つのエージェントの文書をそのまま返す。不明な `id` は 404、そのエージェントがまだ文書を持たないときは 503 |
| `/hosts/<id>/events` | Server-Sent Events。1 つのエージェントの同じ文書を、接続時と、そのエージェントの文書が変わったときだけ送る。不明な `id` は 404。エージェントが `stale` または `unreachable` になると `status` イベント `{"state", "message"}` を 1 回送り、ストリームは閉じない(新しい購読者には最初に送る)。復旧すると `document` イベントが再び流れる。`ended` はサーバー停止を表す。サーバー起動後、そのエージェントの最初の poll が成功するまでこのルートは 404 なので、クライアントは再試行する |
| `/` | web viewer が見つかる場合 (ソースツリー隣の `web/` かインストールした `share/<pkg>/web`) は `/index.html?live=merged` へ 302。見つからない場合は説明文付きの 404 |
| viewer の静的ファイル (`/index.html`、`/merged.js` など) | viewer が見つかる場合は読み取り専用で配信する。インストールが除外するもの (`serve.py`、`README.md`、`test/`、`*.d.ts`) は 404 |
| それ以外 (`/latest.json`、`/events`、`/metrics` を含む) | 404 |

ホストの `state` は、`incompatible` のほかに、`connected` (文書が更新され続けている。文書の間隔の
3 倍以内の GET 失敗では `connected` のまま)、`stale` (GET は成功しているが、文書の間隔の 3 倍を超えて文書が
進まない。結合には使われる)、`unreachable` (まだ文書が無い、文書が少なく間隔が分からない間に直近の GET が失敗した、または GET の失敗が文書の間隔の 3 倍を超えて続いた。文書は捨てる)
のどれかです。サーバーに認証も暗号化も無いため、
ループバックでない `--bind` を指定すると標準エラーに警告が出ます。既定のままにするか、SSH トンネルを使ってください。
