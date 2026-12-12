# 仕組み {#how-it-works}

> 英語版が正です。この文書は 2026-12-11 時点の英語版に対応しています。

このツールは Fast DDS 2.6 (ROS 2 Humble)、2.14 (Jazzy)、3.x (Lyrical、Rolling) に対してビルドできます。
API の差分は `include/fastdds_transport_viz/fastdds_compat.hpp` に閉じ込めてあり、以下の判定ルールは
どれでも同じです。Fast DDS 自身の判断がバージョンで異なるところ (規則 0、
[Fast DDS 2.6](#fast-dds-26-ros-2-humble)) は本文でそう書いています。

`ros2 topic info -v` では transport は分かりません。rmw 層は locator (通信先アドレス) の情報を
公開しないためです。そこで `transport_viz` は自前の Fast DDS `DomainParticipant` を作り、
エンドポイントの discovery を観測します。discovery にはリモートの各 writer / reader が
**広告している locator** (`UDPv4`、`SHM` など) と QoS が含まれます。その情報に、Fast DDS が
writer → reader の各ペアをマッチさせ transport を選ぶときのルールを適用します。

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    NODES["ROS 2 ノード<br/>writer と reader"]
    EP["エンドポイントの discovery<br/>広告された locator と QoS"]
    TOOL["transport_viz<br/>自前の DomainParticipant"]
    RULES["判定ルール<br/>writer → reader の各ペアを<br/>マッチさせ transport を選ぶ"]
    OUT["表 / --json"]
    STAT["統計トピック<br/>(--stats)"]
    NODES --> EP
    EP --> TOOL
    TOOL --> RULES
    RULES --> OUT
    STAT -.->|"測定: confirmed / replaced / unchanged"| RULES
```

## 判定ルール {#decision-rules}

ルールの順序は `--json` の文書にも `decision_rules` として入っています。問いと、各答えを示すコードです。
Web ビューアは、ここからペアの[判定パス](web-viewer.ja.md#decision-path)を描きます
([#257](https://github.com/atinfinity/fastdds_transport_viz/issues/257))。その `measured` の表は
[統計](statistics.ja.md)がペアを判定する順序で、予測した transport を `confirmed`、`replaced`、
`unchanged` のいずれかで終えます([#309](https://github.com/atinfinity/fastdds_transport_viz/issues/309))。

<!-- keep in sync with the text below -->
```mermaid
flowchart TD
    R0{"0. 同じ型か?<br/>両方が広告していれば TypeInformation、<br/>なければ型名"}
    N0["NONE<br/>type-information-mismatch<br/>type-name-mismatch"]
    R1{"1. QoS は合うか?"}
    N1["NONE<br/>qos-incompatible-…"]
    R2{"2. 同じホストか?<br/>GUID prefix の<br/>先頭 4 バイト"}
    R3{"3. 両方 data-sharing で、<br/>ドメイン id が交差するか、<br/>片方が広告なしか?"}
    R3X{"別々の<br/>/dev/shm と判明したか?"}
    R4{"4. 両方が SHM locator を<br/>広告しているか?"}
    R4X{"別々の IPC 名前空間と<br/>判明したか?"}
    SPLIT["NONE<br/>shm-ipc-namespace-split"]
    DS["DATA_SHARING"]
    SHM["SHM"]
    R5{"5. reader の network<br/>locator の種類で<br/>writer も話せる<br/>ものがあるか?"}
    NET["UDPv4 / UDPv6 /<br/>TCPv4 / TCPv6"]
    N6["6. NONE<br/>共通のものがない"]
    R0 -->|"いいえ"| N0
    R0 -->|"はい"| R1
    R1 -->|"いいえ"| N1
    R1 -->|"はい"| R2
    R2 -->|"いいえ"| R5
    R2 -->|"はい"| R3
    R3 -->|"はい"| R3X
    R3 -->|"いいえ"| R4
    R3X -->|"はい"| SPLIT
    R3X -->|"いいえ"| DS
    R4 -->|"はい"| R4X
    R4 -->|"いいえ"| R5
    R4X -->|"はい"| SPLIT
    R4X -->|"いいえ"| SHM
    R5 -->|"はい"| NET
    R5 -->|"いいえ"| N6
```

0. **Fast DDS は 2 つを同じ型とみなすか?** 判定の仕方は 2 通りあります
   ([#213](https://github.com/atinfinity/fastdds_transport_viz/issues/213))。
   - **両方の**エンドポイントが XTypes の `TypeInformation` を広告する場合 - Lyrical 以降の
     すべての ROS 2 エンドポイントと、TypeObject を持つ Fast DDS 3.x のピア - Fast DDS 3.x は
     それだけを比べます。complete の型識別子が一致するか、minimal の型識別子が一致すれば同じ型
     です。minimal の識別子は型名とアノテーションを含みませんが、メンバーの名前・型・順序と
     extensibility は含みます。そのため型名 (自身の名前、または入れ子の型の名前) だけが違う
     定義同士はマッチし、ペアには理由 `type-names-differ-same-type` が付きます。
     `fastdds.type_propagation=minimal_bandwidth` で作ったピアは minimal の識別子しか広告
     しません。どちらの識別子も一致しなければペアは `NONE` になり、理由
     `type-information-mismatch` (型名も違う場合は `type-name-mismatch`) が付きます。
   - それ以外では Fast DDS は **型名** だけでマッチさせるので、型名が違うエンドポイント同士は
     互いに見えません。ペアは `NONE` になり、理由 `type-name-mismatch` が付きます。

   問題は 2 つの「あいだ」にあるので、エンドポイントもペアも表示されます。加えて、型名が同じで
   **ROS 2 の type hash** (REP-2011) が違う場合はメッセージ定義そのものが違うので、ペアに警告
   `type-hash-mismatch` が付き、ROS 2 の言葉で直し方を示します。Fast DDS 3.x ではこのペアは
   上の `TypeInformation` のルールでも `NONE` になります (計測したすべてのケースで 2 つの hash は
   そろって違っていました)。Fast DDS 2.x は `rmw_fastrtps` 上で `TypeInformation` を広告しない
   ので ([#193](https://github.com/atinfinity/fastdds_transport_viz/issues/193))、そこではペアは
   以下のルールどおりの transport を保ちます。2.x はペアをマッチさせてその transport でサンプルを
   配送し、rmw が subscription のコールバック手前で捨てます。いずれにせよ subscription には
   何も届きません
   ([#85](https://github.com/atinfinity/fastdds_transport_viz/issues/85)、
   [#206](https://github.com/atinfinity/fastdds_transport_viz/issues/206))。

   `TypeInformation` をまったく広告しないエンドポイント - Fast DDS 2.x のすべてのエンドポイント、
   TypeObject を登録しないか `fastdds.type_propagation=disabled` で動く 3.x アプリケーション、
   そして Fast DDS 3.x が `TypeInformation` を無視する他ベンダーのピア - は型名だけでマッチし、
   ツールもその定義を検証できません。定義が違うと、reader の `take()` は payload 次第でサンプルを
   捨てるか、欠けたメンバーをデフォルト値で埋めます。ログも lost/rejected のカウントも残りません。
   statistics はデシリアライズより前に記録されるので、`--stats` でもそのペアは配送済みに見えます
   ([#210](https://github.com/atinfinity/fastdds_transport_viz/issues/210))。
1. **そもそも QoS が合うか?** Fast DDS は request/offer のポリシーが合う writer と reader しか
   マッチさせません: reliability (BEST_EFFORT の writer は RELIABLE の reader に提供できない)、
   durability (writer は reader の要求以上を提供する必要がある: VOLATILE < TRANSIENT_LOCAL <
   TRANSIENT < PERSISTENT)、deadline (writer の周期が reader の周期を超えてはならない)、
   liveliness (種類と lease duration)、ownership (両方 SHARED か両方 EXCLUSIVE)、partition
   (共通の名前。パターン可)。合わなければペアは `NONE` になり、理由 `qos-incompatible-<policy>` と
   警告 `qos-incompatible` が付きます。transport に関係なくデータは流れません。ROS 2 側では
   publisher / subscription の incompatible QoS イベントとして報告される状況です。
2. **同じホストか?** Fast DDS は、2 つの participant の GUID プレフィックス先頭 4 バイトが等しい
   とき同じホスト上にあるとみなします。この文書ではこの 4 バイトを *host id* と呼びます。
3. 同じホストで、両エンドポイントが data-sharing (zero-copy) を広告し、domain id に共通部分がある
   か少なくとも片方が domain id を広告していない → `DATA_SHARING` (確信度 `likely`。
   [data-sharing.ja.md](data-sharing.ja.md) を参照)。広告された domain id が交わらない場合は次へ。
   2 つが別々の `/dev/shm` を使っていると分かる場合は、代わりに `NONE` になります
   ([IPC 名前空間の分断](#split-ipc-namespaces) を参照)。
4. 同じホストで、両方が SHM locator を広告している → `SHM`。このとき Fast DDS はその participant
   間のユーザーデータに共有メモリだけを使います。discovery は引き続き UDP で行われます。
   2 つの participant が別々の IPC 名前空間で待ち受けていると分かる場合は、代わりに `NONE` に
   なります ([IPC 名前空間の分断](#split-ipc-namespaces) を参照)。
5. それ以外は、reader が広告するネットワーク locator のうち writer も話せる最初の種類
   → `UDPv4` / `UDPv6` / `TCPv4` / `TCPv6`。
6. 共通の locator が無い → `NONE`。

publisher だけ、または subscription だけのトピックは `-` と理由 `no-matching-reader` /
`no-matching-writer` で表示されます。

`--topic REGEX` は名前が一致するトピックを残します。`--node REGEX` は writer か reader が
完全修飾ノード名 (`/ns/name`) の一致するノードに属するペアを、そのノードの未接続エンドポイントと
ともに残します。残ったペアの相手側は一致しなくても表示されます。2 つのフィルタは AND です。
不正な正規表現は起動時に拒否されます (終了コード 2)。

`--problems`、`--transport LIST`、`--code LIST` も同じようにペアを残します: エラーか警告のあるペア、
リストのトランスポートのペア、リストの理由コードを持つペアです。これらも AND で、トピックは
表示されているペアだけを数えます。[ペアの絞り込み](cli.ja.md#filtering-the-pairs) 参照。

`--sort KEY` は残った行を並べ替え、`--top N` は先頭の N 行を残します。キーは行の最も遠い
トランスポート、最も遅いペア、最も高いレート、損失、バイト数、最も重い問題で、値のない行は最後、
値が同じ行は名前順です。[行の並べ替え](cli.ja.md#sorting-the-rows) 参照。

### ROS 2 の type hash {#the-ros-2-type-hash}

rmw はメッセージ定義のハッシュ (REP-2011) を、エンドポイントの USER_DATA に
`typehash=RIHS01_<64 桁の 16 進>;` という形で広告します。`transport_viz` はこれを discovery
データから読み取ってペアの両側を比較し、JSON の `type_hash` と web ビューアのエンドポイント
パネルに表示します。広告するのは ROS 2 Jazzy 以降の rmw だけで、ROS 2 Humble のエンドポイントや
ROS 2 ノードでない participant は広告しないため、型名だけで比較されます。したがって Humble では、
同じメッセージパッケージの違うバージョンでビルドされた 2 つのノードは健全に見えます。表に出るのは
ワイヤ上の transport で、それでも subscription には何も届きません。

このハッシュからは、インストールされたどの型の記述がその型を定義しているかもわかり、型が
data-sharing を使えない型かどうかを判定できます (`type-unbounded`、[#251](https://github.com/atinfinity/fastdds_transport_viz/issues/251))。
[どの型で使えるか](data-sharing.ja.md#which-types-can-use-it) を参照してください。

### プロセス内配送 (intra-process) {#intra-process-delivery}

*同じプロセス*の writer と reader は、サンプルを transport に載せることがありません。Fast DDS が
domain participant factory の中で直接受け渡すからです (`intraprocess_delivery`。既定は `FULL` で、
`rmw_fastrtps` はこれを変更しません)。これは data-sharing よりも優先されます。
`ReaderLocator::start` がローカル reader に対して data-sharing フラグを落とすため、writer は共有
ヒストリを埋めるものの、セグメント経由で reader に通知することはありません。

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    subgraph PROC["先頭 8 バイトが同じ = 同一プロセス"]
        subgraph HOST["先頭 4 バイト = ホスト id (規則 2)"]
            B01["[0-1]<br/>ベンダ ID 01.0f"]
            B23["[2-3]<br/>ホストから導いた値"]
        end
        B45["[4-5]<br/>pid の下位バイト"]
        B67["[6-7]<br/>std::random_device の値<br/>(プロセスごとに 1 回)"]
    end
    B811["[8-11]<br/>participant id"]
    B01 --> B23
    B23 --> B45
    B45 --> B67
    B67 --> B811
```

ツールはこのペアを GUID prefix だけから判定します。eProsima の prefix は `[0-1]` がベンダ ID
`01.0f`、`[2-3]` がホストから導かれる値 (ベンダ ID と合わせて規則 2 の 4 バイトの host id)、
`[4-5]` が pid の下位バイト、`[6-7]` がプロセス起動時に
`std::random_device` が 1 度返す値、`[8-11]` が participant id なので、先頭 8 バイトが一致するのは
同一プロセスのときだけです。これは `RTPSDomainImpl::should_intraprocess_between()` が比較している
ものそのものです。ペアは locator から予測される transport (別プロセスなら使ったはずのもの。通常は
`SHM`) をそのまま保ち、理由コード `intra-process` を持ちます。これはどの実行でも、どの
ディストリビューションでも同じです。`--stats` 付きで配送の証拠があれば `measured=` のセルは `none(delivered)` や
`(unmeasured, delivered)` ではなく `none(intra-process)` (観測前にその transport でパケットが
流れていれば `<transport> (intra-process)`) と表示します。パケットが取りこぼされたのではなく、
そもそも 1 つも送られていないからです。配送の証拠が無ければ `none` と表示します。両側が data-sharing QoS のペアでは、`datasharing-unverified-by-traffic` の代わりに
`intra-process` が付き、`DATA_COUNT` が 0 でも `certain` には上がりません。ここでの `DATA_COUNT`
0 は何も意味しないからです。

予測より計測が優先されます。実際にパケットが計測されたペア (独自の `<prefix>`、プロセス内配送を
無効にしたビルドなど) では理由コードが外れ、計測どおりに報告されます。`--stats` への影響は
[プロセス内のペア](statistics.ja.md#intra-process-pairs) を参照してください。

#### rclcpp のプロセス内通信 (intra-process communication) {#rclcpp-intra-process-communication}

ツールの "intra-process" は上で説明した Fast DDS のものです。writer と reader の GUID prefix の
先頭 8 バイトが一致するペアを指します。同名の rclcpp の機能
(`NodeOptions::use_intra_process_comms(true)`) とは別物で、こちらは publisher から subscription への
メッセージを rclcpp の内部で受け渡し、そのペアについて DDS を通りません。ツールはこれを検出も区別も
しません。discovery データにその印が無いからです。
それでも rclcpp は publisher と subscription の DDS エンドポイントを作り、それらは discovery されるので、
ペアは表に出ます。表示は次のとおりです。Jazzy だけで測定したものです (1 つの component container (1 プロセス) に `talker` と
`listener`、[検証ログ](verification-log.md) (英語))。

- **`--stats` なし:** Fast DDS のプロセス内配送と同じです。`TRANSPORT` 列は locator からの予測
  (`SHM x1`)、判定は `ok: inside one process`、ペアの理由コードは `intra-process` です。rclcpp の
  プロセス内通信を切っても、同じプロセスのペアは同じに見えます。
- **`--stats` あり:** ペアは配送済みとは表示されません。`MEASURED` と `delivered` はトラフィックの無い
  ペアと同じ表示 (`delivered: false`、`transports` なし、警告 `no-traffic-observed`) で、
  プロセス内通信の有無で変わりません。メッセージが届いたかどうかは分かりません。
- **別プロセスの subscription もある場合:** 同じプロセスのペアは上のままで、別プロセスとのペアは
  通常どおり計測され配送済みになります (`SHM`、`delivered`、`LATENCY`)。このとき topic の行は
  `SHM x2` となり、判定に `inside one process` は付きません。

他のディストリビューションは検証していません。

## LATENCY 列、HZ 列、LOSS 列 {#the-latency-hz-and-loss-columns}

`HZ` はペアの reader に 1 秒あたりに届いたサンプル数で、ツールが statistics の `HISTORY_LATENCY`
(届いたサンプル 1 つにつき 1 サンプル、どの配送経路でも) を観測全体、`--watch` では直近 5 秒で
数えて求めます。`≥120` は reader 側の participant の statistics が途中で一部失われ、値が下限で
あることを示します。ペア行だけにあります。[#137](https://github.com/atinfinity/fastdds_transport_viz/issues/137) で外した `RATE` 列
(`PUBLICATION_THROUGHPUT` を元にしていましたが、これは書き込みごとの payload/間隔であってレートでは
ありません) の代わりで、publish レートではなく届いたレートです。詳しくは
[statistics.ja.md](statistics.ja.md#the-hz-column-delivered-samples-per-second)
([#143](https://github.com/atinfinity/fastdds_transport_viz/issues/143)) を参照してください。

`--stats` を付けると、`LATENCY` は statistics の `HISTORY_LATENCY` で、writer の `write()` から
reader への通知までの時間をペアごとに観測期間の平均と最大で示します (`420 µs (max 1.30 ms)`)。
トピック行には最も遅いペアの平均が出ます。2 台のホストのクロックで測るのでマシン間ではその
ずれが含まれ (平均が負なら `latency-clock-skew-suspected` を警告)、同一ホストでは正確です。
`LOSS` は観測期間中のペアの信頼性カウンタの合計です。`lost` は reader の participant が writer の
participant から reader の unicast locator 宛てのパケットを取りこぼしたと報告した数 (`RTPS_LOST`、
シーケンス番号の欠落で participant の組ごと。[statistics.ja.md](statistics.ja.md#rtps_lost) を参照。
警告 `rtps-packets-lost`。reader の participant が publish していなければ `- lost`)、
`resent` は writer が再送した DATA の数 (`RESENT_DATAS`)。どちらも 0 なら `0` です。heartbeat、
gap、acknack、nackfrag は JSON の `measured.reliability` と web viewer のペアカードに出ます。
statistics が無ければ `LATENCY` と `LOSS` は `-`、`HZ` は空欄です。`--stats` 付きでは、ペア行の
`measured=` は観測中に transport が実際に運んだ量 (`SHM 148pkt 7.63 MB`。観測前にしか流れて
いなければ `SHM (idle)`、その間に配送が証明されていれば、欠けているのはパケットではなく statistics の
サンプルなので `SHM (unmeasured, delivered)`) です。`n/a` は writer の participant が statistics を
publish していないこと、`none` はその `RTPS_SENT` が reader の locator 宛てのパケットを一度も報告せず
配送も証明されていないこと、`none(delivered)` はそのようなパケット無しに配送が証明されたこと、
`none(intra-process)` は [プロセス内配送](#intra-process-delivery) の場合を表します。
`--stats` 無しではこのセル自体がありません。

## 理由コード {#reason-codes}

すべての判定には機械可読な理由コード (`same-host-guid`、`reader-no-shm-locator` など) が付き、
必要に応じて `!` で始まる警告も付きます。`--explain` は現在の出力で使われているコードの凡例を
末尾に付け、`transport_viz --list-codes` は全コードを表示します。見えている症状からコードを探すには [症状から引く](troubleshooting.ja.md) を使います。transport の後ろの `?` は
確信度が `certain` ではなく `likely` であることを意味します。

コードは「何が起きたか」を示し、`--advise` は「何を変えるか」を加えます。すべてのコードには
対処 (環境変数名・XML 要素名・QoS ポリシー名を挙げる 1 文。例: `reader-no-shm-locator` →
`FASTDDS_BUILTIN_TRANSPORTS` を外すか reader のプロファイルに SHM transport descriptor を足す、
`shm-stale-files` → `fastdds shm clean`) があるか、正常な状態 (`same-host-guid`)・実測の事実
(`measured-shm-traffic`)・バグ報告の依頼 (`measured-transport-mismatch`) を表すコードには
対処がありません。対処は目標の transport に依存しません。ツールは意図する transport を知らないので、
各文はそのコードが何を妨げているかを名指しし、選ぶのは読み手です。`--advise` はペアごとに
対処のあるコードについて `fix <code>: …` 行を出し (QoS の対処が最も役立つ `NONE` のペアにも)、
凡例の各コードの下にも対処を出します。`--list-codes` / `ros2 transport codes` は各説明の後に、
`--json` は `reason_code_remedies` (`reason_code_descriptions` と同じキー、対処なしは `null`) に、
web viewer は説明の下に表示します。説明文自体には対処を含めないので、それぞれ 1 回だけ現れます。

`whatif-setting` は [`whatif`](#what-if-predicting-a-setting) の出力にだけ現れます。観測していない設定に対する
予測の判定であることを示します。

### native buffer のコンパニオントピック {#native-buffer-companion-topics}

Lyrical 以降の `rmw_fastrtps_cpp` は、上限の無い `uint8[]` フィールドを持つ型
(`std_msgs/msg/UInt8MultiArray`、`sensor_msgs/msg/Image` など) の writer と reader のそれぞれに、同じ
participant 内で `<topic>/_buf_cpu` 上のコンパニオンを作ります ("native buffers")。トピックのすべての
subscription が native buffer に対応していると、サンプルはコンパニオンだけを通るので、親のペア単体では
DATA サブメッセージもハートビートも配送も見えません。ツールは各コンパニオンを親 (同じ participant、
同じ種別、同じ型、`/_buf_cpu` を除いたトピック名。候補が複数ある場合は、rmw が親の直後に割り当てる
entity key で見分ける) に結び付け、コンパニオンの statistics カウンタを親のペアに加算します。対象は
配送サンプル数、DATA サブメッセージ、再送、ハートビート、GAP、ACKNACK、NACKFRAG、遅延です。
`RTPS_SENT` と `RTPS_LOST` は participant 単位なので、もともと両方を含みます。親のペアには
`buffer-companion-folded` が付き、判定ルールは変わりません。コンパニオンのトピックは
`buffer-companion` 付きで自身の値を保ち、そのすべての endpoint が結び付いていれば `--all` の無い出力
からは除かれます。結び付けられないコンパニオンは `buffer-companion-unmatched` 付きで表示されたままです。
JSON では結び付いたコンパニオンの endpoint が `buffer_parent_guid` に親を示します。
`rmw_fastrtps_dynamic_cpp` はコンパニオンを作らず、Humble と Jazzy ではどの RMW も作りません
([#119](https://github.com/atinfinity/fastdds_transport_viz/issues/119))。

判定ロジックは `src/fastdds_transport_viz/src/decision.cpp` に DDS 依存の無い純粋関数として
実装され、`test/test_decision.cpp` でテストされています。

## サービスとアクション {#services-and-actions}

`rmw_fastrtps` は ROS 名を 3 種類の DDS 名のいずれかに変換します。トピックは
`rt/<topic>`、サービスは `rq/<service>Request` と `rr/<service>Reply` です。つまり 1 つの
サービスは 2 つの DDS トピックであり、しかも両方が同じ ROS 名に戻るため、これまでの
`--all` は同じ文字列の行を 2 つ並べていました。アクションは `rcl_action` が
`<action>/_action/` の下に 5 つのメンバー (`send_goal`、`cancel_goal`、`get_result` の 3
サービスと `feedback`、`status` の 2 トピック) を作るので、DDS トピック 8 個、
エンドポイント 16 個になります。

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    SVC["サービス"]
    RQ["rq/…Request"]
    RR["rr/…Reply"]
    SVCT["DDS トピック 2 個"]
    ACT["アクション<br/>…/_action/ の下の 5 メンバー"]
    SG["send_goal, cancel_goal,<br/>get_result<br/>(3 サービス)"]
    FB["feedback<br/>(トピック)"]
    ST["status<br/>(トピック)"]
    ACTT["DDS トピック 8 個<br/>エンドポイント 16 個"]
    ROW["--all<br/>グループごと・クライアントと<br/>サーバの組ごとに 1 行"]
    SVC --> RQ
    SVC --> RR
    RQ --> SVCT
    RR --> SVCT
    ACT --> SG
    ACT --> FB
    ACT --> ST
    SG --> ACTT
    FB --> ACTT
    ST --> ACTT
    SVCT --> ROW
    ACTT --> ROW
```

`--all` はこれらをグループごと・クライアントとサーバの組ごとに 1 行へまとめます
([#84](https://github.com/atinfinity/fastdds_transport_viz/issues/84))。次は detailed 表示
(`--view detailed`) です。

```
TOPIC                                                    TYPE                               PUBS  SUBS  TRANSPORT
actions:
ACTION /fibonacci  /ftv_act_client -> /ftv_act_server    example_interfaces/action/Fibonacci  3   5     SHM -> SHM

services:
SERVICE /add_two_ints  /caller -> /add_two_ints_server   example_interfaces/srv/AddTwoInts  1     1     SHM -> SHM
```

2 種類以上の行があるとき、テキストの表は種類ごとに見出しを付けて順に並べ、その中は名前順です
([#286](https://github.com/atinfinity/fastdds_transport_viz/issues/286)): `topics:`、
`actions:`、`services:`、`non-ROS topics:`。行のない種類に見出しはなく、1 種類だけの表
(既定の表示や、フィルタで残ったもの) には見出しがないので、これまでと同じ出力です。`diff` と
`--watch` では、消えたトピック、サービス、アクションの行は最後の `removed:` の下に残ります。見出しは表の本体の 1 行で、
`--watch` では行と一緒にスクロールし、マークは付きません。`--json`、`--csv`、Web ビューアの
並びは変わりません。

左右は要求と応答ではなく **データが流れる向き** です。`PUBS` はサーバへ向かうメンバーの
ペア数、`SUBS` は戻ってくるメンバーのペア数で、これがアクションを 1 行に収められる理由です
(`feedback` と `status` は 3 つの応答と同じくクライアント側へ戻ります)。完全なサービスは
`1`/`1`、完全なアクションは `3`/`5` と読めるので、欠けているグループはひと目で分かります。
行のキーはノードではなく **participant** です。サービスのエンドポイントは
`ros_discovery_info` に現れずノード名を持たないため、名前が分からない側は participant
プレフィックスを表示します。1 つのサービスを呼ぶクライアントごとに行が分かれ、ペアを持たない
エンドポイントにも片側だけの行 (`- -> /talker`、`0`/`0`) が出るので、誰も呼んでいない
パラメータサービスも消えずに残ります。`TYPE` はメンバーの型から `_Request` / `_Response`
を取り除いたもので、アクションの型は `send_goal`、`get_result`、`feedback` だけから決めます
(`cancel_goal` と `status` はどのアクションでも共通の `action_msgs` 型だからです)。
トランスポート、レイテンシ、ロス、理由コードはトピックのペアと同じようにメンバー分を
集約し、`-v` では各ペアがどのメンバーのものかを表示します。

`ACTION` と判定するのは **名前と型の両方** が一致したときだけです。アクション名は最後の
`/_action/` より前のすべて、接尾辞は 5 つのメンバーのいずれか、そして存在するメンバーが
すべて `rcl_action` が付けるはずの型 (`<pkg>::action::dds_::<Action>_SendGoal_*`、
`action_msgs::srv::dds_::CancelGoal_*`、`action_msgs::msg::dds_::GoalStatusArray_` など) を
広告していて、少なくとも 1 つが `::action::` 型であり、`::action::` 型のメンバーがすべて
同じアクション型を名乗ることが条件です。`/_action/` は
予約されていません。`/fibonacci2/_action/send_goal` という普通のサービスを作れますし、
`feedback` / `status` という普通のトピックの組には `ros2 action list` 自身がだまされます。
そのため型の検査に落ちたグループはアクションを名乗らず、`SERVICE` または普通のトピックに
戻ります。`<node>/_service_event` はグループに入れません。これは既定表示に現れる `rt/`
トピックであり、グループに畳むと既定表示の行が消えてしまうためです。

`--json` では `topics[]` の各要素が `kind` (`topic`、`service`、`action`、`other`)、
`group` (所属する ROS 名。普通のトピックは `""`)、`direction` (`to_server`、`to_client`、
`""`) を持ちます。生の `rq/` / `rr/` トピックは文書に残るので、行がまとまるのは表だけで
JSON は何も失いません。これらのキーが無い時代の文書は読み込み時に DDS 名から再分類するため、
`diff` でも同じようにグループ化されます。

## ノード名とツール自身の痕跡 {#node-names-and-the-tools-own-footprint}

ROS のノード名は rclcpp のグラフ API (エンドポイント GID → ノード) で解決するため、ツールは
隠しノード `_transport_viz_<pid>` を登録します。ツール自身のエンドポイントは出力から除外されます。
discovery の観測は別の生の Fast DDS participant で行い、rmw 自身の discovery リスナには触れません。

グラフ API は `ros_discovery_info` を読みます。各ノードの rmw はここにノード名とエンドポイント GID を
publish します。rclcpp の participant は SHM を広告するため、ツールと同じ host id で別の IPC 名前空間に
いるノードはこのサンプルを自分の `/dev/shm` に書き込み、rclcpp は rmw の
`_NODE_NAMESPACE_UNKNOWN_/_NODE_NAME_UNKNOWN_` を返します。そこで生の participant も
`ros_discovery_info` を自分で読みます。その reader は統計の reader と同じく、participant の SHM 以外の
unicast locator (UDP、`LARGE_DATA` では TCP) だけを広告します。Humble ではこの reader は SHM
トランスポートを持たない専用の participant に置きます。Fast DDS 2.6 は、SHM を持つ participant が受け取る
discovery データから同一ホストのエンドポイントの SHM 以外の locator を取り除くため、ノードの writer は
生の participant 上の reader に SHM でしか送れないからです。この名前でグラフ API が名前を返さない
エンドポイントを補い、両方で分かる場合はグラフ API の名前を使います。ノードかツールに SHM 以外の
トランスポートが無い場合 (`FASTDDS_BUILTIN_TRANSPORTS=SHM`) や、ノードのサンプルを復号できない場合
(別の ROS ディストリビューションのノード。GID は Humble で 24 バイト、Jazzy 以降で 16 バイト) は、
名前は読めません。そのようなエンドポイントのノード名は生の DDS エンドポイントと同じく空になり、表は
GUID で表示し、`--node` には一致せず、`diff` は GUID で対応付け、web viewer は participant を表示します。
以前のバージョンが書いた JSON の不明ノード名も空として読みます ([#112](https://github.com/atinfinity/fastdds_transport_viz/issues/112))。

<a id="run-it-where-the-nodes-run"></a>

## ノードと同じ場所で実行する {#run-it-where-the-nodes-run}

ツールは Fast DDS が読む環境をそのまま読み、自分のプロセス内の写し以外は変更しません
(`FASTDDS_STATISTICS` を外し、`ROS_DISCOVERY_SERVER` があれば `ROS_SUPER_CLIENT` を設定します。
下記参照)。観測したいノードと同じシェル環境で
実行してください。`FASTDDS_BUILTIN_TRANSPORTS`、`FASTDDS_DEFAULT_PROFILES_FILE` /
`FASTRTPS_DEFAULT_PROFILES_FILE` (観測用
participant もノードと同様に既定の participant プロファイルをここから取ります。Fast DDS 3.x では、
ノードと同じく、古い `FASTRTPS_` の名前はインストールされた rmw_fastrtps_cpp が 9.6.3 より古いときだけ
読み、それ以外ではそれを無視すると警告します。
[ros2/rmw_fastrtps#986](https://github.com/ros2/rmw_fastrtps/pull/986) 参照)、
`ROS_DISCOVERY_SERVER`、`ROS2_EASY_MODE`、`ROS_AUTOMATIC_DISCOVERY_RANGE`、`ROS_STATIC_PEERS` を揃え、ネットワークと
IPC の名前空間も同じにします (コンテナなら `network_mode` / `ipc`)。Jazzy 以降では、観測用 participant にも
range と static peer を、`rmw_fastrtps` がノードの participant に与えるのと同じ方法でプロファイルの上に適用します。
range が `SUBNET` (または未設定) と `LOCALHOST` のときは peer を initial peer に加え、`LOCALHOST` のときは
discovery をユニキャストだけにし、宛先はループバックと static peer です。`OFF` は例外です。ノードは自分以外の
participant を受け入れなくなりますが、観測用 participant はプロファイルのままにします。`SUBNET` で static peer を
指定した場合、`maxInitialPeersRange` はノードと同じく Fast DDS の既定値 4 のままです (`rmw_fastrtps` が 32 に
するのは `LOCALHOST` のときだけです)。`ROS_STATIC_PEERS` の peer にはポートがなく、そのアドレスの participant ID
0〜3 を指します。マルチキャストで discovery できない環境では、ID がそれより大きい participant は自分から送った
相手にしか見つけてもらえません。そのためノードの多いホストでは、最後に起動して participant を 2 つ持つツールが、
peer 側の ID の大きいノードに届かず、相手からも届かないことがあります。その場合はプロファイルの initial peer に
peer をポート付きで書くか、プロファイルで UDP トランスポートの `maxInitialPeersRange` を大きくします。後者は
`useBuiltinTransports` を false にして自前の UDPv4 トランスポートを宣言することになるので、SHM トランスポートも
併せて宣言しないと SHM が使えなくなります。ツールからノードが見えない
環境では `ros2 topic list` でも見えません。マルチキャストの通らないネットワーク上のホストについては
[development.md](development.md#two-physical-hosts) (英語) を参照してください。

<!-- keep in sync with the text below -->
```mermaid
sequenceDiagram
    participant N as ノードの participant
    participant T as transport_viz
    Note over N: 最初の 0.5 秒に 6 回、その後は 3 秒ごとに自分を広告する
    N-->>T: 新しい participant にはすぐ応答する
    Note over N,T: この最初のやりとりを取りこぼすことがある
    N->>T: 次の広告は 3 秒以内 (位相は分からない)
    Note over T: 最低でも 3 秒 + 余裕 0.5 秒 = 3.5 秒は観測する
```

1 回きりの実行は、discovery の range、static peer、ディストリビューション (Humble を含む) によらず、少なくとも
3.5 秒観測してから quiet で止まります。`--timeout` の既定の 6 秒はこれより長くしてあります
([#405](https://github.com/atinfinity/fastdds_transport_viz/issues/405)、
[#433](https://github.com/atinfinity/fastdds_transport_viz/issues/433))。
このとき JSON の `discovery.min_observation_seconds` は 3.5 で、下限の無い `--watch` では 0 です。
participant は新しい participant にすぐ応答するので、通常はすべてが 1 秒足らずで発見されます。しかし、
この最初のやり取りを逃すことがあります。`LOCALHOST` と別ホストの static peer を使った実行で、リモートのノードは
見えてもローカルのノードが見えないまま、約 1.2 秒で quiet で止まることがあり、static peer の無い `LOCALHOST` でも、
90 回中 2 回で同じようにローカルのノードを見逃しました。既定の設定の 1 ホストでも、Jazzy では 100 回中 2 回で
ツールと同じホストのノードを見逃し、約 1.15 秒で止まったうえで discovery が完了したと報告しました。Lyrical では
100 回中 0 回でした。Fast DDS は participant を最初の 0.5 秒で 6 回通知し、その後は 3 秒ごとに通知します (2.6、
2.14、3.6 で同じ既定値で、`rmw_fastrtps` も変えません)。そのため、ツールとの最初のやり取りを逃した participant も
3 秒以内に次の通知を送りますが、その位相は実行からはわかりません。1 周期まるごと待たないと拾えないので、3 秒に
余裕の 0.5 秒を足した値にしています。早く止めたいときは 3.5 秒より短い `--timeout` を指定してください。`--quiet` を
長くしても待ちが長くなるだけです。プロファイルで通知の周期を延ばしたときは、`--quiet` か `--timeout` も延ばして
ください。ホスト同士がまったく互いを発見しない場合、この下限は役に立ちません。届かないものは長く観測しても
見つかりません。

transport ごとの注意点 (いずれも launch テストかマルチコンテナのシナリオで確認済み。
[verification-log.md](verification-log.md#verification-results) を参照):

- `FASTDDS_BUILTIN_TRANSPORTS=LARGE_DATA` は SHM と並んで TCPv4 を広告します。同一ホストでは
  SHM が選ばれ (`both-shm-locators`)、ホスト間では `TCPv4` (`common-tcpv4-locator`) になり、
  `--stats` は TCP のトラフィックを測定します。`--stats` を使うときはツールも `LARGE_DATA` で
  起動してください。statistics のサンプルが TCP で流れるためです。
- `UDPv6` / `DEFAULTv6` には IPv6 アドレスを持つインターフェースが必要です (Docker の既定ブリッジには
  ありません)。discovery を聞くにはツールも UDPv6 を話す必要があります。
- `ROS_DISCOVERY_SERVER`: 通常のクライアントは自分に関係するエンドポイントしか教えてもらえない
  ため (Fast DDS 2.14 と 3.2。Lyrical と Rolling の 3.6 は全部中継します)、この変数が設定されているとツールは
  自分を `SUPER_CLIENT` にします (stderr にその旨を出します)。`ROS_SUPER_CLIENT` を明示していれば
  それを尊重します。サーバーは Jazzy では `fastdds discovery -i 0 -l <ip> -p <port>`、
  Lyrical / Rolling では `fastdds discovery -l <ip> -p <port>` です。
  サーバー自身はエンドポイントを持たない participant なので表には行がありませんが、`--json` の
  `participants` と web viewer には現れます
  ([#86](https://github.com/atinfinity/fastdds_transport_viz/issues/86))。各 participant は
  アナウンスした `PARTICIPANT_TYPE` をそのまま (`SIMPLE`、`CLIENT`、`SUPER_CLIENT`、`SERVER`、
  `BACKUP`、アナウンスがなければ `""`)、名前、ベンダー、metatraffic unicast locator を報告し、
  `discovery{}` にはツール自身の参加の仕方 (`observer_protocol`、パース済みの
  `discovery_servers`、`discovery_server_env`、`easy_mode`) が入ります。`-v` はフッタに
  1 行、見つけたサーバーとそれぞれが受け持つ participant 数を出します。クライアントが
  どのサーバーを使うかは通信上に *出ません* (Fast DDS がクライアントのサーバー一覧を
  participant データに載せるのは 3.2 以降のオプトイン `fastdds.serialize_optional_qos`
  だけで、ROS 2 ノードでは決して載りません) ので、`discovery_server` は確実な場合にだけ
  推定します (`BACKUP` もサーバーとして数えます)。Easy Mode ではクライアントのサーバーは
  自ホストにただ 1 つの `DiscoveryServerAuto` で、それ以外の推定はしません。Easy Mode でなければ、
  見つけたサーバーがちょうど 1 つならすべてのクライアントはそのクライアントです。それ以外は
  `null` です。誰も到達できないサーバーは報告できません (そのクライアントは中継されません)。
  Fast DDS 3.6 (Lyrical、Rolling) は通常の `CLIENT` を `SUPER_CLIENT` としてアナウンスします。
  旧来の `fastdds discovery -i N` サーバーは固定 prefix `44.53.<N>.5f.45.50.52.4f.53.49.4d.41`
  を持つため、その `host_id` は実在のホストではなく、viewer では独自のホスト列に出ます。
- `ROS2_EASY_MODE=<ip>` (Fast DDS 3.2 以降: Kilted、Lyrical、Rolling) を設定すると、Fast DDS は
  ホストとドメインごとに Discovery Server を 1 つ自動起動し (ポートは 7400 + 250 × ドメイン + 2、
  `fastdds discovery list` で確認できます。CLI は起動済みのサーバーを `ss` で探すので `iproute2` が
  必要です)、すべての participant を `P2P` builtin transport に
  切り替えます。ユーザーデータは SHM と TCPv4、discovery はローカルサーバーへの UDPv4 ユニキャストで、
  マルチキャストは一切使いません。判定は `LARGE_DATA` と同じで、同一ホストでは `SHM`、ホスト間では
  `TCPv4` (`common-tcpv4-locator`)、`--stats` は TCP のトラフィックを測定します。ツールもノードと
  同じ値の `ROS2_EASY_MODE` で起動してください (stderr にその旨を出します)。設定していない
  participant からはノードが見えません。実行するのはノードが動いているホスト、特にマスターの
  ホストが適しています。Fast DDS 3 はエンドポイントの型を解決してからでないとツールに渡さず、
  その型を使うノードのないホストではサーバー同士の中継を通じても解決されないため、そのような
  ホストからはツールも `ros2 topic list` もノードは見えてもトピックが 1 つも見えません。自動起動した
  サーバー (`DiscoveryServerAuto`) はエンドポイントを持たない participant なので、`--all` を
  付けても表には行がありませんが、`participants`、`-v` のフッタ、web viewer には現れ、その
  ホストの全ノードがそれに紐づきます ([#86](https://github.com/atinfinity/fastdds_transport_viz/issues/86))。
  `--stats` では、それを起動したノードに `FASTDDS_STATISTICS` が設定されていれば statistics の
  participant としても現れます。Fast DDS が participant ごとに実行する `fastdds discovery` CLI は
  stdout に出力しますが、ツールはそれを stderr に回して `--json` を壊さないようにしています。
  既定で stdout に出る Fast DDS 自身のログも、Easy Mode に関係なく stderr に回します
  (プロファイルファイルの `<log>` 要素で `StdoutConsumer` を指定した場合を除く)。
- `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` はそのまま動きます (ノードはループバックの locator だけ
  を広告します)。`OFF` はすべての participant を自分自身に閉じ込めるので何も観測できません。
  その場合ツールは警告を出します。
- 大きなサンプル (2 MB の `UInt8MultiArray`) も SHM のまま流れます。Fast DDS が transport の
  最大メッセージ長に分割します。

## Fast DDS 2.6 (ROS 2 Humble)

Humble の Fast DDS 2.6 では 3 点が異なります。

- **statistics が無い。** Humble のバイナリは statistics モジュール無しでビルドされています
  (`config.h` で `FASTDDS_STATISTICS` が無効)。`FASTDDS_STATISTICS` を設定しても観測対象ノードは
  statistics を出せません。`--stats` は警告を出し、すべてのペアが `stats-not-enabled-on-writer` に
  なり、`LATENCY`、`HZ`、`measured=` は空のままです。モジュールを有効にしてビルドした Fast DDS
  なら、ツールの 2.6 対応で動きます。
- **同一ホストの locator がフィルタされる。** 2.10 より前の Fast DDS は、同一ホストの participant に
  ついて SHM locator しかツールに広告しません。相手に SHM locator が無い (UDP のみの participant)
  場合、共通の locator 種別が見えないので、ツールは `UDPv4?` と理由 `same-host-locators-hidden`
  を出します。双方とも組み込みの UDPv4 transport を持っており、Fast DDS は実際に UDPv4 に
  フォールバックします。相手が別ホストにいる場合も、ツールのホストにあるエンドポイントには
  同じフィルタがかかり、その側は SHM locator しか見えません。相手が UDP locator を広告していれば、
  組み込みの transport は UDPv4 と SHM なので、ツールは `NONE` と `no-common-transport` ではなく、
  `UDPv4?` と理由 `different-host`、`local-locators-hidden` を出します。相手が UDPv6 だけを広告する
  ときは `UDPv6?` と `remote-udpv6-only` を出しますが、これはこちら側にも UDPv6 が設定されていると
  仮定しています。対象はツールのホストにあるエンドポイントだけです。別ホストのエンドポイントで SHM
  しか見えないものは本当に network locator を持たないので、ペアは `NONE` のままです。
- `ROS_AUTOMATIC_DISCOVERY_RANGE` / `ROS_STATIC_PEERS` (ROS 2 Iron 以降) はありません。
  `FASTDDS_BUILTIN_TRANSPORTS` (Fast DDS 2.6.7+、2.10.3+、2.11.3+、2.12.2+、2.13+) があるのは新しい Humble の
  バイナリだけです。XML プロファイルならどのバイナリでも transport を設定できます
  (`test/launch/udpv4_only.xml` が UDPv4 のみの participant の例)。

## ホストとアドレス {#hosts-and-addresses}

`--stats` 無しでは、ホストは `local` (ツールと同じホスト id) か `host:<4 バイトの 16 進>` で表示
されます。`--stats` 付きでは statistics の `PHYSICAL_DATA` トピックからホスト名とプロセス id を
取ります。このときテーブルは各エンドポイントを `node@host(pid)` と表示し、`--json` にはエンド
ポイントごとの `host_name` (`<ホスト名>:<数値のホスト id>` の形式) と `process`、および participant
ごとの host / user / process を並べた `stats.physical` が入ります。Fast DDS (少なくとも 2.14.6 と
3.6.2) はホスト id を、動いているインターフェースの IPv4 アドレスの 16 ビットのハッシュとして作るので、
自分のネットワーク名前空間を持つコンテナは、ふつうは自分のホスト id になります。2 つの participant の
ホスト id が同じなのに共通の IP アドレスを広告していないとき (16 ビットのハッシュの衝突、またはホスト id の
元になる IPv4 アドレスとは別のアドレスを広告している participant。たとえば、それぞれが自分のインターフェースのホワイトリストを使うときや、
片方が UDPv6 だけの transport を使うとき) は、警告 `host-id-match-but-ip-differs` がそれを示します。
同じホストの participant でも、インターフェースのホワイトリストに共通のインターフェースがなければ、
initial peers を設定してもお互いを発見しません。3.6.2 の既定の transport では discovery のロケーターは UDP だけで
(SHM はデータ用のロケーターにだけあります)、それぞれの広告は、マルチキャストでも initial peer 宛てでも、
おそらく相手に届かないからです。2 つはマッチせず、どちらの向きにもデータは流れません (#477、#482。コンテナ内の `lo` と
`eth0`、およびホストの 2 つの実インターフェースで、Fast DDS 2.14.6 と 3.6.2 で確認。発見しないことは
3.6.2 で確認)。両方のホワイトリストに共通のインターフェースを入れてください。ただし、この警告だけでは
データが流れていないとは言えません。ホワイトリストのない participant と `eth0` だけに制限した participant は
お互いを発見して SHM でデータをやり取りしますが、同じ警告が出ます (#482)。Fast DDS は、ツールと同じホストにある
ホワイトリストのない participant のアドレスを、`lo` だけに制限した participant と同じく `127.0.0.1` だけと
ツールに伝えるので、ツールには 2 つを区別できないからです。既定の transport ですべてのインターフェースから
受信するツールにはどちらの場合も両方が見え、ツールは 2 つを SHM の組にします。統計 (`--stats` と、ノード側の `FASTDDS_STATISTICS`) を使うと、
通信できる組には `measured-shm-traffic` が、通信できない組には `no-traffic-observed` が付きます (#482。
2.14.6 と 3.6.2 の両方で確認)。統計がなければ、データが流れているかどうかはノード自身でしか分かりません。

アドレスそのものはテーブルの列にはありません (テーブルは transport の種別と理由コードを示します)
が、`--locators` を付けると verbose のテーブルのペア行の下に 1 行追加され、ツールが選んだ locator と、
`--stats` があれば実際にパケットを運んだ locator が表示されます。

```
$ ros2 transport list -v --locators --stats --topic '^/(chatter|bounded)$'
    WRITER -> READER                                                TRANSPORT     LATENCY               HZ    LOSS  MEASURED                              REASON
    /bounded_pub@4ab5e6fc4fc4(53) -> /bounded_sub@4ab5e6fc4fc4(54)  DATA_SHARING  167 µs (max 258 µs)   10.0  0     measured=SHM (unmeasured, delivered)  ...
        locators: selected DATA_SHARING (no locator) | measured SHM port 7419 (0 pkt)
    /talker@4ab5e6fc4fc4(55) -> /listener_udp@4ab5e6fc4fc4(51)      UDPv4         521 µs (max 1.27 ms)  1.0   0     measured=UDPv4 7pkt 924 B             ...
        locators: UDPv4 127.0.0.1:7411 (selected = measured, 7 pkt)
    /talker@4ab5e6fc4fc4(55) -> /listener@4ab5e6fc4fc4(52)          SHM           529 µs (max 974 µs)   1.0   0     measured=SHM 7pkt 924 B               ...
        locators: SHM port 7415 (selected = measured, 7 pkt)
```

`selected` の語は、実測側が隣に並ぶときだけ現れます。SHM locator はアドレスではなく writer が
書き込む `/dev/shm` のポートを名乗るので、テーブルの下に出る共有メモリの行が数えている
`fastrtps_port<N>` と対応づけられます。マルチキャストアドレスには `(multicast)` が付きます。
zero-copy data-sharing には locator がそもそもありません。Fast DDS 2.10 より前では予測が使う
locator がツールに届かないので、`UDPv4 (hidden by Fast DDS < 2.10)` と表示されます。
選ばれた locator にパケットが 1 つも流れなかった場合 (reader が広告した別の locator、典型的には
マルチホームのホストの別インターフェースを通った場合) は、`!measured-locator-mismatch` が付きます。

`--group` では、グループのペアの locator がすべて同じなら、グループの行の下に `locators:` 行を 1 行だけ
出します。この行に、ペアごとに違うパケット数は含めません。
違う場合は、表示する各ペアが自分の行を持ちます。

`--locators` は `-v` を暗黙に有効化し、`--json` では無視されます。JSON は同じ情報を常に
`pairs[].locator` と `pairs[].measured.locators[]` に持っているためです。各エンドポイントが広告した
locator も、`--stats` 無しの discovery だけで `--json` に出ています。

```
ros2 transport list --json | jq '.topics[].writers[] | {node, unicast_locators}'
```

```json
{
  "node": "/bounded_pub",
  "unicast_locators": [
    { "kind": "SHM",   "address": "",          "port": 8169 },
    { "kind": "UDPv4", "address": "127.0.0.1", "port": 8169 }
  ]
}
```

`unicast_locators` と `multicast_locators` は公開スキーマ
(`schema/transport_viz.schema.json`) の一部です。ただし次の 3 点は読み取れません。

- これは participant が**広告した** locator、つまり受信を受け付けるアドレスであって、パケットの
  実際の送信元ではありません。NAT 越しや bridge ネットワーク上のコンテナでは、ツールを実行して
  いる場所から到達できないアドレスを広告することがあります。
- SHM locator の `address` は空です。`port` は Fast DDS の共有メモリポート (`/dev/shm` の
  `fastrtps_port<N>`) であり、ネットワークポートではありません。
- Fast DDS 2.10 より前では、ツールのホストにあるエンドポイントについて SHM locator しかツールに届きません。
  [Fast DDS 2.6](#fast-dds-26-ros-2-humble) を参照してください。

`--stats` 付きなら、実際にパケットを運んだ locator も報告されます。`stats.traffic[]` に
`dst_locator` (`RTPS_SENT`、送信側 participant がキー)、`stats.lost[]` にも `dst_locator`
(`RTPS_LOST`、報告した受信側 participant と送信側 participant がキー) があり、いずれも `kind` / `address` / `port` を持ちます。
Fast DDS は同一ホストの participant の locator を `127.0.0.1` / `::1` として報告する一方、リモート
の writer の `RTPS_SENT` は実際のアドレスを名乗るので、ツールはトラフィックを reader に対応づける
ときに両方の表記を突き合わせます。

## 環境の共有メモリ {#shared-memory-of-the-environment}

SHM の判定は環境の共有メモリに依存するので、毎回の出力の末尾に、ツールが動いている環境の
共有メモリについて 1 行を出します:

```
shared memory: /dev/shm 396 MB used of 16.7 GB (16.3 GB free) | Fast DDS 63.4 MB in 114 segment(s) (110 stale), 14 port(s) (7 stale), 6 data-sharing histories (6 unmatched)
  !shm-stale-files: 117 file(s) without a living owner, run 'fastdds shm clean'
```

<!-- keep in sync with the text below -->
```mermaid
flowchart TD
    ROOT["/dev/shm"]
    SEG["セグメント<br/>participant ごとに 1 つ"]
    PORT["ポートのリングバッファ<br/>SHM locator ごとに 1 つ"]
    LOCK["_el ロックファイル"]
    STALE["stale<br/>ロックファイルはあるが誰も保持していない"]
    CLEAN["shm-stale-files<br/>fastdds shm clean が消す"]
    HIST["data-sharing ヒストリ<br/>zero-copy の writer ごとに 1 つ<br/>(ロックなし)"]
    WR["writer 側に報告<br/>(発見済みの writer)"]
    UNM["unmatched として数える<br/>(別ドメインか終了した writer)"]
    NOTIF["通知セグメント<br/>data-sharing の reader ごとに 1 つ"]
    NC["別に数える<br/>(発見済みの reader)"]
    ROOT --> SEG
    ROOT --> PORT
    ROOT --> HIST
    ROOT --> NOTIF
    SEG --> LOCK
    PORT --> LOCK
    LOCK -->|"持ち主が死んだ"| STALE
    STALE --> CLEAN
    HIST --> WR
    HIST --> UNM
    NOTIF --> NC
```

- **容量** は `statvfs("/dev/shm")` の値です: tmpfs の合計、使用中、空きバイト数。Docker は
  `--shm-size` や `--ipc=host` を指定しない限りコンテナに 64 MB しか与えません。Fast DDS は
  participant ごとに 1 つのセグメント (既定 512 KB、large data ではより大きい) を必要とし、
  ディレクトリが一杯だと作成に失敗します。
- **Fast DDS のファイル** は `fastrtps_*` (Fast DDS 3.x では `fastdds_*`) と `fast_datasharing_*`
  のエントリです: participant
  ごとの *セグメント* (`fastrtps_<hex>`)、SHM locator ごとの *ポート* のリングバッファ
  (`fastrtps_port<N>`)、zero-copy 配送を使う writer ごとの *data-sharing 履歴*。サイズは
  (小さな `sem.fastrtps_*` の mutex ファイルも含めて) 合計して表示します。
- **stale** なファイルは、`_el` ロックファイルが存在するのに誰も保持していないセグメントと
  ポートです (`fastdds shm clean` と同じ `flock` による判定)。所有プロセスが後始末せずに
  死んだもので、`/dev/shm` を消費し続けます。警告 `shm-stale-files` が `fastdds shm clean` を
  勧めます。これがまさにそれらを削除します。観測対象ノードがどれもこの IPC 名前空間にいない場合
  (下の可視性を参照) は、ここにあるものはノードのものではあり得ないので stale の数は報告しません。
  data-sharing 履歴にはロックがありません。発見済みの writer に属するものは writer 側に
  報告し (JSON の `datasharing_history_bytes`、web viewer のエンドポイント詳細)、残りは
  *unmatched* (別ドメイン、または終了した writer) として数えます。
  data-sharing の reader も同じ形の *通知* セグメント (`fast_datasharing_<reader の GUID>`) を
  持ちます。発見済みの reader のものは別に数えます (`datasharing_notifications`。あるときだけ表示)。
- **可視性**: ツールと同じ IPC 名前空間にいるノードは、自分の SHM ポートファイル
  (`fastrtps_port<N>_el`) のロックを保持しています。観測対象ノードのホスト id が違う、その
  ポートがここで保持されていない、またはツール自身のポート番号と同じ (別のネットワーク名前空間で
  同じ participant id) 場合、ノードは別の `/dev/shm` を使っており、警告 `shm-not-visible` が
  それを示します。この場合の数値はツールの環境のもので、ノードの環境のものではなく、ノードと
  このプロセスの間で SHM は使えません。ツール自身のポートは、プロセス内の全 participant
  (`DomainParticipantFactory::lookup_participants()`) のポートと、プロセスが開いたまま保持している
  ポートロック (`/proc/self/fd` と `/proc/self/fdinfo` の `lock:` 行) なので、ツール自身のロックを
  ノードのものと取り違えません。ロックを取らずに開いているだけのロックファイルは数えません:
  Fast DDS は書き込み先のポートがゾンビかどうかを確かめるため、そのロックファイルを一瞬開きます。
  その瞬間に読んだノードのポートは、ツール自身のものに見えてしまいます
  ([#416](https://github.com/atinfinity/fastdds_transport_viz/issues/416))。ロックファイルが
  無いポートでも、この `/dev/shm` の別のプロセスが削除済みのそのファイルのロックを保持していれば
  (`/proc/<pid>/fd` の `… (deleted)` リンクで、`lock:` 行があるもの)、保持されているとみなします:
  Fast DDS はロックを解放した直後にロックファイルを名前で削除するため、別の participant が同じ
  ポートで取ったばかりのロックを消してしまうことがあります。そのノードはここで受信を続け、
  ツール自身の participant が同じ番号を取ることもあります
  ([#461](https://github.com/atinfinity/fastdds_transport_viz/issues/461))。fd を読めない
  プロセス (root で動かしていなければ別のユーザーのもの) は調べません。送信側は
  書き込み先のポートをロックしないため、ホスト id がツールと同じで IPC 名前空間だけが別
  (`ipc: host` の無い `network_mode: host`) のノードも検出されます。
  そのようなノード同士でも Fast DDS は SHM を選びます (ホスト id が同じ) が、ポートは別々の
  `/dev/shm` にあるためメッセージはすべて失われます。ツールが見分けられる場合、ペアは `NONE` と
  `shm-ipc-namespace-split` になります ([IPC 名前空間の分断](#split-ipc-namespaces) を参照)。
- `shm-nearly-full` は使用率 90 % 以上、空きが 16 MiB 未満、または空きがツールの環境のプロファイルの
  SHM セグメント (`segment_size`) 1 つ分より少ないときに警告します
  ([ホストのカーネルカウンタ](#kernel-counters-of-the-host) 参照)。

`/dev/shm` が無い環境 (macOS) では行自体を省きます。JSON では同じデータが `shm` オブジェクト
になり (`missing_ports` はここで生きたプロセスが保持していないアナウンス済みポート - ロック
ファイルが無い、ロックが空いている (stale)、読めない - またはツール自身のポート番号、`unknown_ports` は
そのうちロックが空いているか調べられなかったポートで、participant を `not-visible` ではなく
`unprobed` にします)、`--watch` ではフレームごとに更新されます。

可視性の判定の根拠は participant ごとに文書の `participants` 配列に出ます
([#125](https://github.com/atinfinity/fastdds_transport_viz/issues/125))。発見した participant
1 つにつき 1 要素で、`guid_prefix`、`host_id`、`host`、`host_name`、`own` (ツール自身のプロセスの
participant)、`discovery_protocol`、`name`、`vendor`、`metatraffic_locators` (unicast)、
`metatraffic_multicast_locators`、`endpoints`、`discovery_traffic`
([discovery の負荷](#discovery-load) を参照)、`discovery_server`
([ノードと同じ場所で実行する](#run-it-where-the-nodes-run) の `ROS_DISCOVERY_SERVER` を参照)、
`shm_visibility` (`visible`、`not-visible`、`unprobed`)、そして `shm_ports` に
ツールのホスト上でアナウンスされた SHM ポートと、ツールの IPC 名前空間から調べたロックの状態
(`held`、`own`、`absent` = ロックファイルが無い、`stale` = 誰も持っていないロック、`unknown` =
読めない、`unprobed` = `/dev/shm` が無いか別ホスト)、`announced_by` (その番号をアナウンスする
participant の数)、`proof` (そのポートの held なロックが根拠になるか。
[IPC 名前空間の分断](#split-ipc-namespaces) 参照) を持ちます。participant を 1 つでも発見すれば
どのプラットフォームでも出ます。web viewer はエンドポイントパネルの `shm` 行に同じ内容を出します。

### IPC 名前空間の分断 {#split-ipc-namespaces}

<!-- keep in sync with the text below -->
![network_mode: host の 2 つのコンテナ。ipc: host がないと、それぞれが専用の /dev/shm を持ち、writer は待ち受ける reader のいないポートファイルに書き込み、reader には何も届かず、ツールが判別できればこのペアを NONE と報告する。ipc: host があると /dev/shm は 1 つを共有し、このペアは SHM になる。](images/ipc-namespaces.ja.svg)

Fast DDS はホスト id が同じなら共有メモリで相手の participant に届くとみなします。
`network_mode: host` のコンテナはホスト id を共有しますが、`ipc: host` (または共通の
`ipc: service:…` / `ipc: container:…`) が無いコンテナはそれぞれ自分の `/dev/shm` を持ちます。
すると writer は誰も待ち受けていないポートファイルに書き込み、listener には何も届きません。どちらの
側にもエラーは出ません。次のいずれかが成り立つとき、ツールはそのペアを `NONE`、`certain`、警告
`shm-ipc-namespace-split` と報告します:

- `shm-port-collision`: writer と reader の participant が同じ SHM ポート番号を広告している。
  1 つのポートで待ち受けられるのは IPC 名前空間ごとに 1 つの participant だけなので、番号が
  等しいのは名前空間が 2 つある証拠です。コンテナにノードが 1 つずつの構成では典型的に起こります:
  名前空間ごとに同じ番号からポートを割り当てるためです (Jazzy 以降では `ros_discovery_info` の
  reader のポートで、最初のノードは 7000)。ツールの IPC 名前空間には依存しませんが、ツールは
  自分と同じホストの participant の SHM ポートだけを集めるので、ノードと同じホスト id (ホスト
  ネットワーク) で動かす必要があります。
- `shm-reader-port-not-visible` / `shm-writer-port-not-visible`: ツールの IPC 名前空間から見て、
  片方の participant の SHM ポートはすべて保持されていて、そのうち 1 つは他の participant が広告
  しておらず、`ros_discovery_info` の reader 以外のエンドポイントが広告している。もう片方のポートは
  ここにロックファイルが無いか、ツール自身のポートである。ツールがどちらかの側と同じ IPC 名前空間に
  いる必要があります。ロックが空いているだけ (直前に終了したノードが残したもの) では判定しません。
  次の 2 種類の保持されたポートは根拠にも反証にもならず、判定をその participant の他のポートに
  委ねます: 他の participant も同じ番号を広告しているポート (IPC 名前空間が複数あると、どちらの
  ロックか分からない) と、`ros_discovery_info` の reader の 7000 番台のポート (その番号は名前空間内の
  どの Fast DDS participant も、ドメインに関係なく取り得る)
  ([#118](https://github.com/atinfinity/fastdds_transport_viz/issues/118))。Humble では participant の
  SHM ポートは 1 つだけで、IPC 名前空間ごとに番号が振られます: もう一方の名前空間の別のノードが
  片側と同じ番号を取り、両側どうしの番号は衝突しない場合、どちらの判定も働かずペアは `SHM` の
  ままです。

data-sharing のエンドポイント (規則 3) も同じように失敗します。Fast DDS は QoS だけでそれらを
組み合わせますが、reader は自分の `/dev/shm` で writer の history を開けずに writer を拒否し、writer は
その reader に transport 経由で何も送らないため、サンプルは届きません。このペアは、両側が SHM を
広告していれば上記の証拠で、SHM transport が無くても存在する data-sharing のセグメントでも、
`NONE`、`certain`、`shm-ipc-namespace-split` になります:

- `datasharing-reader-segment-not-visible` / `datasharing-writer-segment-not-visible`: writer の
  history (`fast_datasharing_<writer guid>`) がツールの `/dev/shm` にあり、reader の通知セグメント
  (`fast_datasharing_<reader guid>`) が無い、またはその逆。ツールがどちらかの側と同じ IPC 名前空間に
  いる必要があります ([#110](https://github.com/atinfinity/fastdds_transport_viz/issues/110))。
  ツールが見たものは各エンドポイントの JSON の `datasharing_segment_visibility` (`visible`、
  `not-visible`、別ホスト・QoS に data-sharing が無い・`/dev/shm` が無い場合は `unprobed`) と
  web viewer のエンドポイントパネルに出ます ([#163](https://github.com/atinfinity/fastdds_transport_viz/issues/163))。

このように報告されたペアには `--advise` が対処を示します: 両方のノードを 1 つの IPC 名前空間に
入れる (`ipc: host`) か、片側の SHM を無効にして UDPv4 が選ばれるようにし、data-sharing のペアでは
data-sharing も無効にします (QoS プロファイルで `data_sharing` を OFF)。

どちらも分からない場合 (たとえばツールが 3 つ目の IPC 名前空間にいて、両側のポート番号が違う
場合) はペアは `SHM` (または `DATA_SHARING`) のままで、手がかりは共有メモリ行の `shm-not-visible`
だけです。両側のノード名は
表示されます: ツールは UDP でノード名を読みます (上の「ノード名とツール自身の痕跡」、[#112](https://github.com/atinfinity/fastdds_transport_viz/issues/112))。

`--stats` 付きでは、このペアで writer の SHM トラフィックが計測されても想定どおり (writer は自分の
`/dev/shm` のポートファイルに書き込むため。data-sharing の writer もハートビートは送る) なので、ペアは
`NONE` のままです。配送が証明された場合に
限り、分断の判定と矛盾するため `shm-ipc-namespace-split-but-delivered` が付きます。両端が SHM を
広告するペアで観測中に SHM 以外のパケットが流れた場合も矛盾です (Fast DDS は同一ホストの両者の
トラフィックを SHM だけで送ります)。この場合は `shm-ipc-namespace-split-but-non-shm-traffic` が
付きます ([#111](https://github.com/atinfinity/fastdds_transport_viz/issues/111))。どちらの警告も判定は
変えず、報告を求めるものです。片側が SHM を持たない data-sharing のペアには付きません。statistics は
participant 単位で、2 つのノードの他のエンドポイントは正当に UDP で通信するためです。statistics 自体は
IPC 名前空間をまたいでも失われません。ツールの statistics reader は participant の UDP (または TCP) の
locator だけを広告し SHM の locator を広告しないので、同一ホストの writer はツールがどこにいても
statistics をネットワークスタック経由で送ります ([#106](https://github.com/atinfinity/fastdds_transport_viz/issues/106))。

## Docker と Kubernetes の構成 {#docker-and-kubernetes-configurations}

2 つのコンテナにどの[規則](#reason-codes)が当てはまるかは、次の 2 つだけで決まります。ネットワーク名前空間を共有するか (共有すると、Fast DDS が IPv4 インターフェースから作るホスト id が同じになります。[ホストとアドレス](#hosts-and-addresses) 参照)、そして `/dev/shm` を共有するか ([IPC 名前空間の分断](#split-ipc-namespaces) 参照) です。ノードがネットワーク名前空間を共有する行 (D1、D4-D7) ではツールをその中で実行し、共有しない D2 と D3 では、ブリッジネットワーク上の独立したコンテナで実行しています (D3 では `--ipc host` 付き)。Docker の行は `demo_nodes_cpp` の `talker` と `listener` で測定したもので、2026-12-11 の行は x86_64、Fast DDS 2.14.7 (Jazzy イメージ)、`ROS_DOMAIN_ID=77` です。Docker の行はすべて[検証ログ](verification-log.md#verification-results)にあります。

| # | 構成 | ネットワーク名前空間 | `/dev/shm` | Transport | コード | 根拠 |
|---|---|---|---|---|---|---|
| D1 | 1 つのコンテナに両方のノード | 共有 | 共有 | `SHM` | `same-host-guid` | 2026-12-11 測定 |
| D2 | 2 つのコンテナ、既定 (ブリッジネットワーク、IPC 名前空間は別々) | 別 | 別 | `UDPv4` | `different-host` | 2026-09-05 測定 (`multi_container`) |
| D3 | ブリッジネットワークの 2 つのコンテナ、両方に `--ipc=host` | 別 | 共有 | `UDPv4`、注記として `shm-not-visible` | (理由コードは記録していません) | 2026-12-11 測定 |
| D4 | 両方に `--network=host`、IPC 名前空間は別々 | 共有 | 別 | `NONE`、サンプルはすべて失われる | `shm-ipc-namespace-split` | 2026-09-13 測定 (`hostnet_split_shm`) |
| D5 | 両方に `--network=host --ipc=host` | 共有 | 共有 | `SHM` | `same-host-guid` | 2026-09-05 測定 (`hostnet_shm`) |
| D6 | 2 つ目のコンテナに `--network=container:A --ipc=container:A` | 共有 | 共有 | `SHM` | `same-host-guid` | 2026-12-11 測定 |
| D7 | 2 つ目のコンテナに `--network=container:A` のみ | 共有 | 別 | `NONE`、listener は何も出力しない | `shm-ipc-namespace-split` (`shm-port-collision` と `shm-reader-port-not-visible` を伴う)、注記として `shm-not-visible` | 2026-12-11 測定 |

D3 は、`/dev/shm` を共有しても共有メモリにならないことを示します。ネットワーク名前空間が別なので ホスト id が違い、Fast DDS は SHM を選ばず、ペアは UDP で通信します。D3 の注記 `shm-not-visible` も同じ違いから出ます。ツールは独自のネットワーク名前空間にいて host id がノードと違うため、可視性の規則はノードの `/dev/shm` を、ツールから見えるものと同じとはみなしません。D7 は D4 と同じ分断を、ホスト id を別の方法で共有して起こしたものです。

Kubernetes の行は**予測であり、測定ではありません**。クラスタでは何も実行していません。各行は対応する Docker の行と同じとみなしたもので、コンテナランタイムについての一般的な知識に基づく次の前提を置いていて、ここでは確認していません。(a) 1 つの Pod のコンテナは 1 つのネットワーク名前空間と 1 つの IPC 名前空間を共有し、containerd と CRI-O は Pod sandbox の `/dev/shm` を各コンテナに mount する。(b) `hostIPC: true` はコンテナにノードの `/dev/shm` を使わせる。(c) 2 つの Pod が互いを発見できるかどうかは CNI に依存し、確認していません (表は、互いを発見した後の話です)。(d) 別のノードの Pod は 2 台のホストと同じで、対象外です。

| # | 構成 (同一ノード) | 予測 | 対応 |
|---|---|---|---|
| K1 | 1 つの Pod の 2 つのコンテナ | `SHM` | D6 |
| K2 | 2 つの Pod、既定 | `UDPv4` | D2 |
| K3 | 2 つの Pod、両方に `hostIPC: true` のみ | `UDPv4` | D3 |
| K4 | 2 つの Pod、両方に `hostNetwork: true` のみ | `NONE` | D4 |
| K5 | 2 つの Pod、両方に `hostNetwork: true` と `hostIPC: true` | `SHM` | D5 |

## ホストのカーネルカウンタ {#kernel-counters-of-the-host}

共有メモリの行の次に、カーネルのネットワークカウンタについて 1 行を出します ([#252](https://github.com/atinfinity/fastdds_transport_viz/issues/252))。
カーネルが Fast DDS に渡す前に捨てたデータグラムは、どの DDS の statistics にも現れないためです。

```
host: this network namespace over 6.0 s: UDP receive-buffer drops 977 (IPv6 0), send-buffer errors 0 (IPv6 0), failed IP reassemblies 0 (IPv6 0) | net.core.rmem_max 4194304 | sockets of 3 of 3 participant(s) checked
  !udp-receive-buffer-overflow: /large_array_sub lost at least 977 datagram(s) on UDPv4 port 7411
```

- **数えるもの** は、行に書かれた時間の間の `/proc/net/snmp` と `/proc/net/snmp6` の変化です:
  受信バッファでの破棄 (`RcvbufErrors`)、送信バッファのエラー (`SndbufErrors`)、IP の再構成の失敗
  (`ReasmFails`)。これらは **ツールが動いているネットワーク名前空間の、全プログラムの** カウンタで、
  ホストについての事実であり、DDS についての指摘ではありません。`n/a` は不明 (読めない、または
  カウンタが減った) で、0 ではありません。IPv6 が無ければそのカウンタは省き、
  `host-counters-unreadable` があるときは、不明なものもすべて書きます。`net.core.rmem_max` は要求された受信バッファの上限です。
  ソケットの実際のバッファサイズはツールにはわかりません。プロファイルがカーネルの許すより大きなバッファを
  求めているときは、その後に `profile requests receive 8388608 > rmem_max 4194304` が続きます
  (下の `socket-buffer-too-small`)。プロファイルのインターフェースのホワイトリストに、ここのどの
  インターフェースにも無いエントリがあるときは `unknown in the profile's interface whitelist:
  10.9.9.9, entry 3 of 3` が続きます (下の `interface-whitelist-unknown`)。`--stats` を付けると、
  ここの writer が、カーネルが 8 個以上の IP フラグメントに分けるデータグラムを送っているときに
  `UDP datagrams in many IP fragments: 1 pair(s), the most about 64000 B in 44 IP fragments at
  MTU 1500` が続きます (下の `udp-fragmentation-heavy`)。ツールが別ホストをマルチキャストで探していて
  1 つも見えず、立ち上がっているどのインターフェースにもフラグが無いときは `interfaces that carry
  multicast: 0` が続きます (下の `multicast-unavailable`)。
- **期間** は、1 回だけの実行 (`list`、`doctor`、`check`、`advise`、`--observe`) では観測全体、
  `--watch` (JSON Lines も同じなので、記録と web viewer のライブ配信も) では直近 10 秒か少し長い時間
  です。最初のフレームではより短く、`--interval` がそれより長ければ前のフレームからの時間です。
- **`udp-receive-buffer-overflow`** (warning) は、ノードを名指しする唯一の指摘です。カーネルは破棄を
  ソケットごとに数えます (`/proc/net/udp`、`/proc/net/udp6`)。ツールがそれを participant に帰すのは、
  証明できるときだけです: ホスト id がツールと同じ、announce されている (エンドポイントと discovery の)
  UDP unicast アドレスがすべてこの名前空間のアドレス、名前空間にループバック以外のアドレスがある、
  そのポートを announce する participant が 1 つだけ、ここでそのポートを持つソケットが 1 つだけで
  期間の両端で同じもの、かつツール自身のものではない。ソケットは別の理由 (チェックサムの誤り) でも
  破棄するので、名前空間で別の理由で破棄された全データグラムを引きます。そのため "at least" です。
  ノードはその participant のもので、ソケットを共有します。`--topic` と `--node` はこの行を絞りません。
- **checked** の participant は、announce した UDP unicast ポートすべてがこの条件を満たすものです。
  警告が無ければ、それらのソケットは何も破棄していません。残りは *unchecked* で、何も言えません。
  UDP アドレスを announce していない participant (SHM だけかもしれません)、2.10 より前の Fast DDS で SHM を
  持つ participant (同じホストではエンドポイントの UDP ポートが隠されます。UDP だけの participant は見えます)、自分のネットワーク名前空間を持つ別コンテナのもの、期間中に
  開始・終了したもの、破棄が受信バッファのあふれと証明できないものです。ホスト id が同じコンテナで、
  ポートがループバックアドレスだけで announce されているものは、ポート番号でしか、この名前空間の
  ノードと区別できません。ノードの名前空間でツールを実行してください。
- **見えないもの**: マルチキャストのソケット (ポート 7400 + 250 x ドメインは全 participant が共有)、
  TCP、別のホスト id の participant (そちらで実行してください)。ツールの開始前から停止していたり、
  忙しすぎて discovery に応答できなかったりするプロセスは、発見されません。
- **`socket-buffer-too-small`** (warning): ツールの環境の既定の participant プロファイル
  (Humble と Jazzy (Fast DDS 2.x) では `FASTRTPS_DEFAULT_PROFILES_FILE`、Lyrical 以降 (Fast DDS 3.x)
  では `FASTDDS_DEFAULT_PROFILES_FILE` で、古い名前も rmw_fastrtps_cpp が 9.6.3 より古いあいだは読みます。
  Jazzy の 2.14 は `FASTDDS_` の名前を無視します) を Fast DDS で読むと、
  カーネルの許すより大きな UDP ソケットバッファを求めています: UDP の transport descriptor の
  `receiveBufferSize` (組み込みの UDPv4 transport では `listen_socket_buffer_size`) が
  `net.core.rmem_max` より大きい、またはその `sendBufferSize` (`send_socket_buffer_size`) が
  `net.core.wmem_max` より大きい。カーネルはエラーにせず要求を切り詰めるので、ソケットはプロファイルの
  値より小さくなります。0 はカーネルの既定値を求めるもので、指摘にはなりません。上限が読めない場合も
  指摘しません。比べるのはプロファイルの UDP transport の中で最大の値です。証明できるのはツールの
  participant についてだけです。別のプロファイルや別の環境で起動したノードは見えません。
  `FASTDDS_BUILTIN_TRANSPORTS` (`LARGE_DATA?sockets_size=...` など) は participant の作成時に適用され、
  プロファイルには入らないので、そのソケットサイズは比べません。カーネルは切り詰めた値を管理用に 2 倍にするので、
  `ss -m` には `rmem_max` の 2 倍 (4194304 なら `rb8388608`) が出ます。要求の 2 倍と比べてください。対処:
  `sysctl -w net.core.rmem_max=<bytes>` (送信バッファなら `net.core.wmem_max`) で要求まで上げ、
  `/etc/sysctl.d` のファイルに残す、またはプロファイルの値を下げます。warning なので `doctor` の
  終了コードを変えます。
- **`interface-whitelist-unknown`** (warning): 同じ既定のプロファイルの UDP transport の
  ホワイトリスト (Fast DDS 2.14 以降で `interfaces`/`allowlist` があればそれで、そのとき Fast DDS は
  `interfaceWhiteList` を無視します。無ければ `interfaceWhiteList`) のエントリが、ツールのネットワーク
  名前空間の、Fast DDS が使うどのインターフェースにもありません。Fast DDS が数えるのは、動作中
  (`IFF_RUNNING`) で transport のファミリのアドレスを持つインターフェースだけです。ダウンしている、
  またはアドレスの無いインターフェースは unknown で、UDPv4 transport のホワイトリストにある IPv6
  アドレス (またはその逆) も unknown です。エントリはそのようなアドレスでもなく (Fast DDS と同じく
  文字列で比べます。`getnameinfo` の表記で、IPv6 アドレスは `%` の前まで。`0:0:0:0:0:0:0:1` は `::1`
  ではありません)、Fast DDS 2.13 以降ではそのようなインターフェースの名前でもありません。Fast DDS はそのエントリを省き、
  エントリが 1 つも残らなければ `All whitelist interfaces were filtered out` をログに出し、その
  transport には送信に使えるインターフェースがありません。**Humble の Fast DDS 2.6 はアドレスしか
  比べません**: `lo` や `eth0` のような名前はそこでは一致しないので、ツールは 2.13 より前では名前を
  すべて unknown とします (測定: `lo` だけをホワイトリストに入れた transport だけを持つ talker と
  listener は、Humble では何も受け取らず、Jazzy と Lyrical ではすべてのサンプルを受け取りました)。
  unknown なアドレスはそのまま出しますが、unknown な名前は位置 (`entry 3 of 3`) だけで出します。
  ツールはインターフェース名を出さないからです。エントリは transport の順に、ファミリごとに 1 回ずつ
  数えます。インターフェースはツールの開始時に 1 回だけ、プロファイルと同じく読みます。Fast DDS も
  transport を作るときに 1 回だけホワイトリストを絞り込みます。証明できるのはツールの participant の、
  その時点についてだけです。後から立ち上がる
  インターフェースや、別のプロファイル・別の名前空間のノードは見えません。対処: エントリをこのホストの
  インターフェースのアドレス (2.13 以降では名前も可) に直す (`ip -brief address`)、またはインターフェースが
  立ち上がってからノードを起動します。TCP の transport、`blocklist` のエントリ、`allowlist` の
  エントリの `netmask_filter` は調べません。
- **`udp-fragmentation-heavy`** (info、`--stats` のときだけ): ツールのホスト ID を持つ writer が、
  別ホストの reader へ、Linux が 8 個以上の IP フラグメントに分ける UDP データグラムを送っています。
  フラグメントが 1 つ失われるとデータグラム全体が失われます。`BEST_EFFORT` ではサンプルが失われ、
  `RELIABLE` ではデータグラムが再送されます。**大きさは平均で「約」です**: reader のリモートの UDP
  ユニキャストロケータへのペアのバイト数 (`RTPS_SENT`) を、writer の DATA と DATA_FRAG サブメッセージ数
  (`DATA_COUNT`) で割ったものです。サンプルの大きさではありません (`maxMessageSize` を超えるサンプルは
  複数の DATA_FRAG サブメッセージになります)。データグラムは少なくとも 1 つのサブメッセージを運び、
  Fast DDS は `maxMessageSize` まで複数を 1 つにまとめるので、平均はデータグラムの平均以下です。writer に
  ほかの reader があるとさらに小さくなります: `DATA_COUNT` はサブメッセージごとにすべての宛先ロケータを、
  SHM やループバックのものも数えます。**そのため、実際にフラグメント化している writer を見逃すことが
  あります** (偽陰性)。報告するものは小さめに見積もっています。逆に、`RTPS_SENT` はそのロケータへの
  参加者全体を数えるので、同じ参加者の別の writer が同じ reader の参加者へ送る分も加わります。UDP の
  最大ペイロード (IPv4 で 65507 バイト、IPv6 で 65527) を超える平均はペアのデータグラム 1 つではありえず、
  行になりません。ただし大きな writer の隣の小さな writer が大きすぎるように示されることはあります。
  MTU は reader のロケータへの経路のもので、カーネルが知った経路 MTU を含みます: ツールはロケータへ UDP
  ソケットを connect し (何も送りません)、カーネルに尋ねます (`IP_MTU`、`IPV6_MTU`)。Linux がそのソケットの
  データグラムをフラグメント化する大きさです。インターフェース名は出しません。カーネルが知らないその先の
  小さな MTU では再びフラグメント化されます。このホストの宛先はループバックを通るので検出になりません。
  このホストの Docker ブリッジ上のコンテナのアドレスは、ツールにとっては別ホストのものです (データグラムは
  ブリッジの MTU で出ていき、回線上と同じくフラグメント化されます)。マルチキャストのロケータ、経路の無い
  ペア、別ホストの writer (そこでツールを実行してください) は調べません。フラグメント数は Linux のものです:
  MTU から 28 バイト (IPv4。IPv6 では 48) 引いた大きさまでは 1 つ、それより大きければ MTU 1500 で
  1 フラグメントあたり UDP データグラムの 1480 バイト (IPv6 では 1448)。`doctor` の終了コードは変えません。
  対処: IP ではなく Fast DDS にフラグメント化させる (writer の participant のプロパティ
  `fastdds.max_message_size` を MTU から 28 バイト (IPv6 では 48) 引いた値以下にする)、`RELIABLE` にする、
  または経路全体で 1 つの大きな MTU を使います。このプロパティが制限するのは participant が送る大きさ
  だけです。transport descriptor の `maxMessageSize` は受信バッファの大きさも決めるので、それより大きな
  データグラムは受信時に切り詰められます。
- **`multicast-unavailable`** (info): ツールが `SIMPLE` discovery で動いていて (別ホストの participant を
  マルチキャスト 239.255.0.1 で見つけます)、別のホスト ID の participant が 1 つも見えず、このホストの
  立ち上がって動作中のネットワークインターフェース (ループバックを除く) が 1 つ以上あり、そのどれにも
  `MULTICAST` フラグ (`IFF_MULTICAST`。`ip link` に出るもの) がありません。トンネルや VPN のインターフェース
  (WireGuard、`tun`)、またはフラグを落としたインターフェースです。**これは兆候で、証明ではありません。**
  フラグはインターフェースの自己申告で、Linux は IPv4 ソケットがグループに参加したり送信したりするときに
  これを見ないので、Fast DDS は試みます。見つける相手のホストが無いだけのホストも同じに見えますし、
  フラグがあってもネットワークがマルチキャストを落とすことがあり (Wi-Fi のアクセスポイントに多い)、
  それはツールには見えません。Discovery Server を使うとき、ツールの環境のデフォルトの participant
  プロファイルが initial peers (`initialPeersList`) や `SIMPLE` 以外の discovery プロトコルを指定するとき、
  環境が相手を指定するかこのホストに discovery を閉じるときは出しません。環境は、ツールのディストリビューションの
  `rcl` と `rmw_fastrtps` がノードのために読むとおりに読みます。Humble では `ROS_LOCALHOST_ONLY=1` だけです
  (`ROS_STATIC_PEERS` と `ROS_AUTOMATIC_DISCOVERY_RANGE` はありません)。Jazzy では `ROS_LOCALHOST_ONLY=1`、
  範囲が `LOCALHOST` か `OFF` (`localhost` のように `rcl` の知らない値は `LOCALHOST` として扱われます)、
  そして範囲が `SUBNET` か未設定のときの `ROS_STATIC_PEERS` です (`SYSTEM_DEFAULT` では peer は加わりません)。
  Kilted と Lyrical では同じですが、`ROS_LOCALHOST_ONLY` はもう読まれません。ループバックしか無いホスト (`--network none` で
  起動したコンテナ) は検出になりません。届く相手のホストが無く、同じホストのノードどうしは見つけ合えます。
  239.255.0.1 への経路が無いことも調べません。Fast DDS はマルチキャストのソケットごとにインターフェースを
  指定し、そのとき Linux は経路が無くても送るからです。`doctor` の終了コードは変えません。対処: 相手の
  ホストを指定するか Discovery Server を使う (どちらも
  [discovery が負荷になるとき](pitfalls.ja.md#when-discovery-is-the-load) にあります)、またはインターフェースが
  実際にはマルチキャストを運ぶなら `ip link set <interface> multicast on` (カーネルはフラグの変更を
  デバイスのドライバに渡し、ドライバの受信フィルタはこれに依存することがあります。コードも出なくなります)。
- **`ip-reassembly-failed`** (info): 名前空間で、カーネルがフラグメント化されたデータグラムの再構成を
  諦めました。DDS の通信とは限らないので、`doctor` の終了コードは変えません。
- **`host-counters-unreadable`** (info): IPv4 のカウンタまたは `/proc/net/udp` が読めない (`/proc` の無い
  コンテナ、macOS)、またはカウンタが減りました。

JSON では同じデータが `host` オブジェクトになります。無い文書 (以前のバージョン) は何も述べていません。
ネットワークインターフェース名は含みません。その `profile` は、ツールの環境のプロファイルが transport に
求めるもの (`receive_buffer_bytes`、`send_buffer_bytes`、`max_message_bytes`、`shm_segment_bytes`。それぞれ
その種類の transport の中で最大の値で、その種類が無ければ null。プロファイルがそれより小さい
プロパティ `fastdds.max_message_size` を設定していれば、`max_message_bytes` はその値です。participant が
実際に送る大きさだからです。`whitelist_entries` は UDP transport の
ホワイトリストの (ファミリごとに) 異なるエントリの数で、UDP transport が無ければ null。`whitelist_unknown` はここの
どのインターフェースにも無いエントリで、`{"position": 3, "address": null}` のように、アドレスのエントリは
そのアドレス、名前は null。インターフェースを列挙できなければ null) です。プロファイルが無い、または transport を
Fast DDS の組み込みのままにするプロファイルでは null で、以前のバージョンの文書にはそれが無いか、
`whitelist_*` のキーがありません。その `fragmentation` は、データグラムが 2 個以上の IP フラグメントで
出ていくペアを `{"writer_guid", "reader_guid", "mtu", "sample_bytes", "ip_fragments"}` として並べます。
MTU は経路のもので、インターフェース名はありません。無ければ `[]`、`--stats` が無ければ null、以前のバージョンの文書にはありません。その `multicast_interfaces` は、
立ち上がって動作中で、ループバックではなく、`MULTICAST` フラグを持つインターフェースの数です。数だけで名前は
ありません。インターフェースを列挙できなければ null、以前のバージョンの文書にはありません。文書を読むコマンド (`diff`、`whatif`、ファイルを渡した
`check`、`doctor`、`advise`) はその `host` オブジェクトを使い、実行しているマシンのカウンタは使いません。
`check` は、ペアに付かない他のコードと同じく、この 7 つのコードを `forbid_codes` で拒否します。

このページ群のうち、この行ができる前に採取した出力には、この行はありません。

## discovery の負荷 {#discovery-load}

その次の行は、発見の対象がどれだけあるかと、`--stats` ならそれにかかっている metatraffic です
([#253](https://github.com/atinfinity/fastdds_transport_viz/issues/253))。JSON では
`discovery_load` オブジェクトになります:

```
discovery: 2 participants (SIMPLE) in 2 processes on 1 host, 2 pairs, 58 endpoints | metatraffic 979 B/s (multicast 588 B/s), to this tool 783 B/s, other 242 B/s over 8.0 s
```

- **数えるもの** は、発見した participant、そのプロセスとホスト (どちらも GUID prefix から。独自の prefix や
  他ベンダーのように prefix から分からないときは省き、JSON では `null`)、アナウンスされた discovery
  プロトコル、そして全エンドポイントです (`--topic`、`--node`、`--all` の影響を受けません)。**ツール自身の participant はどの数にも
  入りません**。その数は `own_participants` です。
- **pairs** (`participant_pairs`) は計算値で、実測ではありません。互いに発見し合う `SIMPLE` の participant
  n 個に対する n × (n - 1) です。Discovery Server のクライアントは入りません。
- **metatraffic** (SPDP、EDP、liveliness、type lookup。カウンタでは区別できません) は、観測中に participant が
  metatraffic locator に**送った**と報告した量 (`RTPS_SENT`) を観測時間で割ったものです。このため
  [ノードで statistics を有効にする](statistics.ja.md#enabling-statistics-on-the-observed-nodes)必要があります。届いた量は測っていません。
  マルチキャストのパケットは、受け手が何人いても 1 つと数えます。metatraffic locator とみなすのは、participant がアナウンスしたものと、
  `239.255.0.1` の、ツール自身の discovery のマルチキャストポート (ツールのポートパラメータによるもの。既定では
  7400 + 250 × domain) です (Fast DDS は既定ではこれをアナウンスしません)。マルチキャスト分はツールにも届きます。
- **to this tool** は、ツール自身の participant 宛てにユニキャストで送られた metatraffic です。ツールが動いているから
  発生しているものですが、例外が 1 つあります。`LOCALHOST` や static peer、initial peer では、ノードは決まった一連のポートに自分をアナウンスします。
  ツールのポートがそこに含まれていると、その分はツールが動いていなくても送られます。ツールのプロセスが待ち受けている UDP ポートで見分けます。
- **other** は残りすべてです。ユーザーデータ、ツールがいるためにノードが送る statistics トピック、そして区別
  できないもの (TCP のように 1 つの locator を両方に使う場合や、どの participant もアナウンスしていない宛先:
  static peer や initial peer のアドレス、metatraffic 用にはアナウンスされない共有メモリのポート) です。
- **at least** (`lower_bound`) は、実際より少ない可能性があると分かっている数字に付きます。報告していない participant がある
  (`N of M reporting`)、writer の上限である [10 個の locator](statistics.ja.md#pitfall-the-10-instance-limit) をちょうど報告している participant がある、
  statistics のサンプルを失った、判別できない宛先にパケットが送られた、のいずれかです。これが無くても、ノードが
  最初のサンプルの到着前に送った分は含まれないことがあります。
- **`--watch` では**、`host:` の行のような直近の数秒ではなく開始からの全体で、宛先は今いる participant で見分けます。ノードが
  いなくなると、そのノード宛てに送られた分は **other** に移り、以後 **at least** が付くことがあります。
- ノードで statistics が有効でないとき、そして Humble では常に、**測れません** (`traffic` は `null`)。`--stats`
  を付けていれば、行にそう表示します。測れないことを 0 とは表示しません。

これについてのコードは 3 つあります。1 つ目は **`discovery-participants-high`** (warning) です。`SIMPLE` discovery を使う
participant が、ツール自身のものを除いて 40 以上あるときに付きます。`discovery:` の行の下の 1 行、文書の
`discovery_load.warnings`、対処付きの `doctor` の指摘 (終了ステータス 1)、Web ビューアの環境の問題として出ます:

```
discovery: 40 participants (SIMPLE) in 40 processes on 1 host, 1560 pairs, 820 endpoints
  !discovery-participants-high: 40 or more SIMPLE participants, each discovers every other one
```

40 という数は [規模の検証](development.md#scale-verification)
([#74](https://github.com/atinfinity/fastdds_transport_viz/issues/74)、[検証ログ](verification-log.md) の
"Scale results") から決めました。検証用の合成システムは、8 CPU のホスト 1 台の上の、ノード 1 つのプロセス
10、20、40 個と、トピック 100、500、1000 個です。起動したばかりの participant は、仕事を始める前にほかのすべてを
発見しなければならず、ツールもそういう participant です。40 プロセスでは、Humble、Jazzy、Kilted、Lyrical の
どれでも、当時の `--timeout` の既定だった 3 秒以内に発見が終わりませんでした (3.0 から 3.1 秒、つまりタイムアウト。Kilted では 40 のうち
37 の participant しか見えませんでした)。20 プロセスでは、Jazzy では終わり (1.4 から 2.5 秒)、Lyrical では
1 回を除いて終わりませんでした (3.0 秒)。つまり 40 は、測ったすべてのディストリビューションでタイムアウトに達した最小の規模であり、
どれか 1 つで達した最小の規模ではありません。既定は現在 6 秒で
([#405](https://github.com/atinfinity/fastdds_transport_viz/issues/405))、この規模を 6 秒では測り直していません。
40 が表すのは発見に 3 秒より長くかかる規模であり、ツールの実行がタイムアウトする規模ではありません。このコードから
言えないこと:

- **兆候であって証明ではありません**。このコードのために何かを測ってはおらず、participant が 40 のシステムが
  問題なく動くこともあります。検証の各段階はトピック数も違うので、participant の数だけの影響は測っていません。
  また、ホスト 1 台はネットワークではありません
- 数えるのはツールが発見したものです。`--timeout` が短いと、実際より少なく見えることがあります
- Discovery Server のクライアントと、種別を知らせない participant は数えません。これらは互いを 1 つずつ
  発見しないからです

2 つ目は **`discovery-traffic-dominant`** (info) で、`--stats` のときだけ付きます。participant が送った
**metatraffic がそれ以外のすべての合計より多く**、かつ **10 kB/s 以上**のときです。これも `discovery:` 行の下の行と
`discovery_load.warnings` に出ます。シンプル表示では note、Web ビューアでは環境についての info として出て、
`doctor` の終了ステータスは変えません:

```
discovery: 12 participants (SIMPLE) in 12 processes on 1 host, 132 pairs, 300 endpoints | metatraffic 26.6 kB/s (multicast 1.44 kB/s), to this tool 14.1 kB/s, other 5.28 kB/s over 8.0 s
  !discovery-traffic-dominant: more metatraffic than everything else the nodes sent, 10 kB/s or more
```

(Jazzy のコンテナで、20 個のトピックを 20 秒に 1 回 publish する `scale_load` プロセス 12 個を動かしたときの出力です。
この実行の記録は [よくある落とし穴](pitfalls.ja.md#when-discovery-is-the-load) にあります。)

- **比べるもの**は行の 2 つの数、**metatraffic** (マルチキャストとユニキャスト) と **other** です。
  **to this tool** はどちらにも入れません。ツールが動いているから流れるものだからです
- **それ以外のすべてより多い**ことに閾値は要りません。"dominant" の意味そのものです。**other** はユーザーデータに
  加えて、ツールが求める statistics のトピックや判別できない宛先も含むので、この比較では大きすぎる方向にしか
  ずれません。つまり、このコードは付きすぎるより付かなさすぎる側に寄ります
- **10 kB/s は下限であって、限界値ではありません。** 何も流れていないシステムでは metatraffic が常に通信の大半を
  占めるので、下限が無いと何も送らない 2 つのノードにもコードが付きます。この下限は選んだ値です。
  [discovery が負荷になるとき](pitfalls.ja.md#when-discovery-is-the-load) の表にある、デモの 2 ノードの
  どの観測 (discovery の設定によらず 152 B/s から 7.76 kB/s) よりも上に置きました。これより少なければ無害、
  多ければ有害ということを示す測定はしていません。participant がもっと多く、ほとんど何も送らないシステムはこれを超えます
  (例の 12 プロセスがそうです)
- **`at least` の付く値では付きません。** 行に **at least** が付くときは、どちらの数も実際より小さい可能性があり、どちらが大きいかは
  分かりません。そのときコードは付きません。測定が無いときも付きません
- **このコードが示すのは通信の内訳であって、何かがおかしいということではありません。** info なのはそのためです。
  例の 12 プロセスには、起動の 1 秒後にも 1 分以上あとにも、Jazzy でも Lyrical でもコードが付きました。同じ
  12 プロセスが 10 Hz で publish すると、metatraffic は同じくらいでもコードは付きませんでした。もともと送る
  データが少ないシステムではコードは付いたままで、それで問題ないこともあります。起動直後の 1 回の実行が起動時の
  discovery をどれだけ見るかは、これらの実行では区別して測っていません。また、ツール自身も測っているものに
  加わっています
- discovery の方式によらず付きます。Discovery Server のクライアントも metatraffic を送るからです

3 つ目は **`discovery-multicast-over-wifi`** (info) で、`--stats` の有無によらず付きます。このホストの participant が
マルチキャストの discovery を使っていて、その discovery 用のソケットが無線インターフェースにバインドされているときです。
出る場所は 2 つ目と同じで、これも `doctor` の終了ステータスは変えません。行は次の形になります (`-v` の行は
記録していません。コードが付いた実行は下にあります):

```
discovery: 2 participants (SIMPLE) in 2 processes on 1 host, 2 pairs, 58 endpoints
  !discovery-multicast-over-wifi: SIMPLE participants of this host use multicast discovery on a Wi-Fi interface
```

- **なぜ知らせるのか。** `SIMPLE` discovery の participant は、アナウンスを `239.255.0.1` 宛てに、使っている
  すべてのインターフェースから送ります。ノードがすべてこのホストにあっても同じです。Wi-Fi ではマルチキャストは
  低いレートで再送なしに送られることが多く、転送しないアクセスポイントもあるので、ホスト間の discovery が遅くなったり
  不完全になったりすることがあります
- **条件**は、ツール自身ではない 1 つの participant について次のすべてです。`SIMPLE` を知らせている。ホスト id が
  ツールと同じ。そのユニキャストの discovery ポートにある、ツール自身のものではない UDP ソケットが、
  無線インターフェースの IPv4 アドレスにバインドされているか、無線インターフェースがある状態で
  すべてのアドレス (`0.0.0.0`、Fast DDS の既定) にバインドされている。そして、ツール自身のものではないソケットが、
  discovery のマルチキャストポート (ツール自身のポートパラメータによるもの。既定では 7400 + 250 x ドメイン) で、
  すべてのアドレスかグループアドレスにバインドされて待ち受けている (または participant が discovery 用の UDPv4
  マルチキャストロケータをアナウンスしている。Fast DDS は既定ではアナウンスしません)。
  ただし、すべてのアドレスにバインドされたソケットは、下のグループの確認が拒否したときは数えません。
  ソケットは `/proc/net/udp` のものです。インターフェースは、立ち上がって動作中で、ループバックではなく、
  `MULTICAST` フラグと IPv4 アドレスがあり、カーネルが無線としているもの
  (`/sys/class/net/<interface>/wireless` か `phy80211` がある) を数えます。UDPv6 のユニキャストロケータについても、
  それぞれのファミリーのソケットとアドレスで同じことを調べます。ソケットは `/proc/net/udp6` のもの、すべての
  アドレスは `::`、グループアドレスは `ff00::/8`、UDPv6 のマルチキャストロケータ、IPv6 アドレスのあるインターフェースです
- **グループの確認は拒否だけをします。** すべてのアドレスにバインドされたソケットがグループに入っているとは
  限りません (ただの UDP ソケットや、ユニキャストだけで待ち受ける participant がそこにバインドしている場合)。
  `/proc/net/igmp` (UDPv6 では `/proc/net/igmp6`) が読めて解釈でき、上で数えた無線インターフェースがすべて載っていて、
  そのどれも `239.255.0.1` (`ff1e::ffff:efff:1`) に参加していないとき、そのようなソケットは数えません。
  この確認はコードを消すことしかしません。グループアドレスにバインドされたソケットとアナウンスされたマルチキャスト
  ロケータはこれまでどおり数え、表が読めない、解釈できない、インターフェースのどれかが載っていないときは何も
  変わりません。表が示すのはインターフェースが参加しているグループで、どのソケットが参加したかではないので、
  ツール自身の参加も数に入ります。そのため UDPv4 では、この確認が効くのはツールが Wi-Fi のインターフェースで
  グループに参加していないときだけです。たとえば `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` (Jazzy 以降。Jazzy
  では `ROS_LOCALHOST_ONLY=1` も)、インターフェースのホワイトリストがそのインターフェースを含まないプロファイル、
  discovery 用のマルチキャストロケータの無いプロファイル (`config/unicast_discovery.xml`) のときです。既定の
  実行ではツール自身の 2 つの participant がそこで `239.255.0.1` に参加しているので、UDPv4 ではこの確認は何も
  変えません。既定では UDPv6 を使わないので、UDPv6 では効きます。ツールは自身の参加を差し引きません。表には
  ソケットの持ち主が無く、数で差し引くと正しいコードまで消すことがあるからです
- **ツール自身のソケットを数えない理由。** Fast DDS はユニキャストのポートをアドレスの再利用なしにバインドするので、
  ツールと同じネットワーク名前空間の participant のユニキャストの discovery ポートが、ツールのソケットにあることは
  ありません (インターフェースのホワイトリストでは、両方が同じ番号を別のアドレスで、それぞれ自分のソケットに持つことが
  あり、そのときは participant のソケットが数えられます)。ツールと同じホスト id で、ツールだけが持っているポートを
  アナウンスしている participant は、この名前空間にはいません。同じ IPv4 アドレスを持つ別のネットワーク名前空間か、
  ホスト id がツールと衝突する別のホストにいます ([ホストとアドレス](#hosts-and-addresses))。
  Fast DDS はそのアドレスを `127.0.0.1` に書き換えることがあるので、どちらなのかはアナウンスされたアドレスからは
  分からず、そのソケットもここからは読めません。残る点として、この名前空間の別のプロセスが同じ番号の
  ポートを持っていると、その participant は条件に合ってしまいます
- **見ているのは誰が待ち受けているかで、誰が送っているかではありません。** 既定の設定の participant は、アナウンスを
  グループ宛てに送り、同じグループで待ち受けます。`ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` の participant は
  どちらもしません。そのため、待ち受けているソケットを送信の代わりに見ています。このソケットは participant に
  結び付けられません。このポートは、このホストの同じドメインのすべてのプロセス (DDS のベンダーを問わず) が共有します
- **アナウンスされたアドレスではなくソケットを見る理由。** Fast DDS は、同じホストの participant のユニキャスト
  アドレスを、ツールが受け取る時点で `127.0.0.1` に書き換えます。そのためアナウンスされたアドレスを
  インターフェースのアドレスと比べることはできません。ポートは比べられます
- **推測では付けません。** インターフェース、`/sys`、`/proc/net/udp`、ツール自身のソケットが読めないとき、
  またはインターフェースの 1 つが無線かどうかをカーネルが示さないときは、コードは付きません。`/proc/net/udp6` が
  読めないときはホストに IPv6 が無いものとし、IPv6 アドレスだけのインターフェースが無線かどうかをカーネルが示さないときは
  IPv6 を不明とします。どちらも UDPv6 の部分だけが付かなくなります。`--json` にはコード以外のフィールドは無く、
  インターフェース名も出しません
- **見えないもの。** 別ホストの participant (そのインターフェースはここでは分かりません)。ネットワーク名前空間が
  別のコンテナ (その先が何であれインターフェースは仮想です)。participant の initial peers (アナウンス
  されません)。無線インターフェースを含まないホワイトリストを使う participant は別のアドレスにバインドされるので
  付きません。`ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST` の participant だけのときも、マルチキャストポートにソケットを
  開かないので付きません。待ち受けているソケットは participant に結び付いていません。既定の participant の隣では
  `LOCALHOST` の participant も条件を満たし、`LOCALHOST` のノードだけのときに別のプロセスのただの UDP ソケットを
  マルチキャストポートに置くとコードが付きました。誤った報告です ([測定](pitfalls.ja.md#when-discovery-is-the-load))。
  ツールも `LOCALHOST` で動かすときは、上のグループの確認がこれを消します
  ([測定](verification-log.md#verification-results)、2026-12-08)。
  **同梱の `config/unicast_discovery.xml` は見落とします。** その participant もこのポートで
  待ち受けないのでコードは消えますが、range が既定のままならアナウンスはグループ宛てに送られ続けます
  ([測定](pitfalls.ja.md#when-discovery-is-the-load))
- **兆候であって証明ではなく、測定でもありません。** 無線リンクでは何も測っていません。マルチキャストの discovery が
  問題なく動く Wi-Fi でもコードは付いたままです。Wi-Fi のほかにもインターフェースが立ち上がっているホストでは、
  既定の設定の participant は両方のアドレスを知らせ、コードが付きます (もう 1 つのインターフェースを Docker の
  ブリッジとした場合と、有線のインターフェースとした場合で測りました)
- **Wi-Fi が立ち上がっているホストでは、既定の設定のシステムすべてにこのコードが付きます** (ツールをそのホストのネットワークで動かすとき)。 条件をまとめると
  そうなります。既定のソケットはすべてのアドレスにバインドされ、既定の participant はマルチキャストポートで
  待ち受けるからです。このときコードが示すのは discovery がどこへ出ていくかであって、何かがおかしいということでは
  ありません。discovery が動いているなら何も変わらず、`doctor` はコードが無いときと同じように終了します
- **確認の方法。** ユニットテストで、保存したソケットとグループの表と偽の `/sys` を使っています。ルールが
  前提にしているバインド先のアドレスとマルチキャストポートは、`lo` だけのコンテナで読みました ([検証ログ](verification-log.md#verification-results))。
  Wi-Fi のインターフェースが立ち上がっているホストでの実行 1 回でコードが付きました。Jazzy で、ホストのネットワークを
  使い、既定の設定のデモの talker と listener を動かしたものです (検証ログの 2026-12-04 の行)。ホストは 1 台だけで、
  別のホストへは何も送っておらず、リンクでは何も測っていません。その後の Wi-Fi だけの
  ホストでの実行と、同じ Wi-Fi ネットワークの 2 台のホストでの実行は、
  [対処と合わせてまとめています](pitfalls.ja.md#when-discovery-is-the-load)。待ち受けているソケットの持ち主、
  設定が混在するホスト、インターフェースが複数あるホスト、IPv6 は 2026-12-05 に、ホスト間で動く IPv6 の discovery は
  2026-12-07 に確認しました ([よくある落とし穴の同じ節にまとめています](pitfalls.ja.md#when-discovery-is-the-load))。
  そこではルールが `/proc/net/udp` しか読まなかったのでコードは付きませんでした。その後に加えた UDPv6 の部分では、
  同じ構成でコードが付きました。有線と Wi-Fi のインターフェースが両方立ち上がっているホストは 2026-12-08 に
  確認しました ([同じ節](pitfalls.ja.md#when-discovery-is-the-load))。自分の host id を持つ別のネットワーク名前空間の participant も
  同じ日に確認しました ([#387](https://github.com/atinfinity/fastdds_transport_viz/issues/387))。Fast DDS 2.14.6 と 3.6.2 は、ループバック以外の動いている
  インターフェースの IPv4 アドレスから host id を作ります (1 つも無いときは 127.1)。そのため、別の名前空間の participant が
  ツールと同じ host id になるのは、その名前空間に同じアドレスがあるときだけです (この構成は試していません)。Docker の既定のブリッジに置いた talker は、
  Jazzy でも Lyrical でも別の host id になり、Lyrical ではブリッジのアドレスを知らせ、コードは付きませんでした
  ([検証ログ](verification-log.md#verification-results))。
  ホスト間で動く IPv6 の discovery と `config/unicast_discovery.xml` の見落としは 2026-12-07 に確認しました ([同じ節](pitfalls.ja.md#when-discovery-is-the-load))。`portBase` や
  `domainIDGain` を変えた participant は、ツールを同じポートパラメータで動かすとコードが付きます。マルチキャストで
  その participant を見つけるには、ツールにも同じパラメータが要ります。これは 2026-12-08 に確認しました
  ([検証ログ](verification-log.md#verification-results))。ツールと別のポートパラメータを使い、initial peers でだけ
  見つかる participant は対象外です (ホストのほかのプロセスがツールのポートで待ち受けているか、participant が
  discovery 用のマルチキャストロケータをアナウンスしているときだけコードが付きます)

`diff` はこの行を比較しません (上の 2 行と同じく、2 つ目の文書の行を表示するだけです)。`/metrics` には出ません。対処は
[よくある落とし穴](pitfalls.ja.md#when-discovery-is-the-load) を参照してください。以前のバージョンの文書ではこの行は出ません。
このページ群のうち、この行ができる前に採取した出力にもありません。

## Watch モード {#watch-mode}

`--watch` は `--interval` 秒ごとに再観測して再描画します。端末では代替スクリーンバッファを使い
(ちらつかず、終了時に元に戻る)、行を端末幅で切り詰め、端末に収まらない行はスクロールでき、
前フレームからの変化を強調します。

| 印 | 意味 |
|---|---|
| `+` (緑) | ペアが現れた |
| `~` (黄) | transport、確信度、実測 transport、選ばれた locator、実測 locator、警告のいずれかが変わった |
| `-` (薄い) | ペアが消えた。行は薄い表示で残る |

どの印も変化から 3 フレーム残り、その後は通常の行に戻ります (消えたペアの行は削除)。

トピック行にはそのペアの印が付き、表の後に `changes:` の要約行が出ます。新しい
listener が現れた直後の 1 フレーム (`+` と `changes: +1 pair`)。UDP の listener はその前のフレームで
消えており、その行はゴースト (`-`) として残っています:

![watch frame](images/example-watch.svg)

watch 中のキー: `q` 終了、
`p` 一時停止/再開 (停止中の変化は再開時に強調)、`v` ペア行の切り替え、`e` 理由コード凡例の
切り替え、`a` `--all`、`--all --no-fold`、オフの順の切り替え、`l` `--locators` の切り替え、`f` `--advise` (対処) の切り替え、
`?` ヘルプ (どのキーでも閉じる)。stdin と stdout の両方が端末でない限り、フレームを順に出力します
(`--color always` でなければエスケープシーケンス無し)。`--json` では各フレームが 1 つの JSON Lines 文書になり、`changes` オブジェクト
(`added_pairs`、`removed_pairs`、`from`/`to` 付きの `changed_pairs`) が加わります。

フレームが端末の行数より長いときは、表の行と、それに続く `e` の凡例がスクロールします。矢印キーか
`j` `k` で 1 行、Space か PgDn と `b` か PgUp で 1 ページ、`g` か Home と `G` か End で先頭と末尾に移ります。
タイトル、列見出し、表の下の行は固定で、`rows 12-38 of 108   changed outside: 2 above, 1 below` のような行が、
見えている範囲 (1 行を 1 と数えるので、`v` ではペアの行も含む) と、印が付いているのに見えていない行の数を示します。
表示位置はフレームが変わっても同じトピックに留まります (先頭にあるときは先頭のまま)。スクロール、ヘルプ、
ウィンドウのサイズ変更は、一時停止中も含めて最後のフレームを描き直すだけです。再観測はせず、印の残り
フレーム数も減りません。小さいウィンドウでは、表の行を 3 行残すために、表の下の行から先に切り詰めます (`… +2 lines`)。

色 (`--color auto|always|never`、既定は `auto` で、`auto` は `NO_COLOR` を尊重) は一回きりの表にも適用されます。
transport は web viewer と同じ配色、エラーは赤、警告は黄で、`NONE` はペアにエラーがあれば赤です。
端末ではどちらの表の行も端末の幅に合わせて省略されます ([`REASON` 列](cli.ja.md#the-reason-column))。watch モードでは、
それでも長い行は端末の右端で切れます。

![colored table](images/example-table.svg)

どちらの画像も実際の出力です (`scripts/render_examples.sh` が `--color always` で採取し、
`scripts/ansi2svg.py` が ANSI の色を SVG に変換します)。表は 155 桁の端末で、フレームは端末なしで
採取したので、フレームの長い行は画像の幅で切れています。

## 2 つのスナップショットの比較 {#comparing-two-snapshots}

よくある流れは *プロファイルや環境変数を変えて、もう一度実行して、何が変わったかを見る*
です。`transport_viz diff before.json after.json` (`ros2 transport diff`) は、watch モードの比較を
保存した 2 つの `--json` 文書に対して行います。DDS participant は作りません。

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
[detailed 表示](cli.ja.md#simple-and-detailed) のもので、simple 表示ではトピックの行に印が付きます。
`--changes-only` は印か削除されたペアのあるトピックだけを残します。`--problems`、`--transport`、
`--code` は比較の後に適用され、比較の対象ではなく行を選びます
([ペアの絞り込み](cli.ja.md#filtering-the-pairs))。`--sort` と `--top` も同じです
([行の並べ替え](cli.ja.md#sorting-the-rows))。

**ペアの対応付け。** `--watch` はフレーム間でペアを `(トピック, writer GUID, reader GUID)` で
対応付けます。2 回の実行の間にはたいていノードを再起動し、再起動のたびにエンドポイントの GUID
は変わるので、この鍵ではすべてのペアが削除されて追加し直されたように見えます。そのため `diff`
は既定で `(トピック, writer ノード, reader ノード)` で対応付けます (`--key node`)。1 つのノードが
同じトピックに複数の writer や reader を持つ場合は GUID 順に対応付け、ROS ノード名の無い
エンドポイントは GUID で対応付けます。同じ理由で、node キーでは選ばれた locator と実測 locator の
ポート番号は無視します (再起動で 7413、7415、… と participant id ごとに振り直されるため)。
種類とアドレスは比較対象のままです。`--key guid` は同じ実行の 2 フレームに対する `--watch`
そのものの意味になります。

**終了コード** は `diff(1)` に従います: 変化なしで 0、変化ありで 1、使い方の誤り、読めない
ファイル、別の `schema_version` の文書、不正な文書で 2。2 つの文書のドメインが違う場合は
警告だけです。片方の文書は `-` (標準入力) にでき、`--watch --json` が書いた JSON Lines ファイルは
最後の文書が使われます (stderr にその旨が出ます)。

**JSON。** `--json` では、後の文書に `--watch --json` の `changes` オブジェクトが加わったものが
出ます: `added_pairs`、`removed_pairs`、`changed_pairs` (各ペアの鍵は `topic`、GUID、
`writer_node` / `reader_node` を持ち、`changed_pairs[].from` は前の文書でのペアの GUID も持つ)
に加えて `key` (`node` か `guid`) と `before` (前の文書の `observed_at` と `domain`)。
`--changes-only` は表と同じように `topics` を刈り込みます。文書はスキーマに適合するので、
`jq .changes` で比較だけを取り出せ、[web viewer](web-viewer.ja.md#comparing-two-documents) はそれを強調表示します
(viewer 自身で 2 つの文書を比較することもできます)。

## What-if: 設定の予測 {#what-if-predicting-a-setting}

表が示すのはノードの現在の状態です。`transport_viz whatif` (`ros2 transport whatif`) は、何も再起動しないうちに、
ある設定に対して判定ルールが出す結果を示します。保存した `--json` 文書を 1 つ読み、DDS participant は
作りません:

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

**設定。** `--set` はキーと値、その後に `@` で始まるセレクタです:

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
ものを [隠します](#fast-dds-26-ros-2-humble)) や、UDPv6 か TCP の locator を広告するエンドポイントを持つ participant に
対しても拒否します。

**比較。** 両側とも同じエンドポイントに対する予測で、設定なしと設定ありです。実測は、当時有効でなかった設定について
何も語らないので、両側からも出力からも除きます。`--stats` で確認できていたペアも、ルールだけでは
確実と言えなければ `likely` (`?`) に戻ります。動くペア (transport、選ばれた locator、警告のいずれかが変わる) は
`likely` で、`whatif-setting` が付きます。ほかのペアはその 3 つが変わりませんが、設定による理由コードが付くことは
あります (上の `/listener_udp` へのペアの `writer-no-shm-locator`)。判定するのは文書にあるペアだけで、
追加も削除もしません。サービスとすべてのペアを対象にするには、`--all` を付け、フィルタなしで文書を
保存します。設定が無くてもこのバージョンの判定が文書と違うペアがあれば (別のバージョンの文書)、
その数を stderr に警告します。1 つのホスト内のペアが `NONE` に動き、片側の UDPv4 locator が隠れているかも
しれないとき (Fast DDS < 2.10 の文書。そのホストに SHM とネットワークの locator の両方を示すエンドポイントが 1 つも無い) も警告します。表の下の行 (`shared memory:`、`host:`、`discovery:`) とその警告は観測時のままです。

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

**分からないこと。** 何も再起動しないので、ポート、GUID、locator は文書のもので、Fast DDS は同じ種類の別の locator を
選ぶかもしれません。ノードが広告するものは設定のすべてではないので、設定を適用してから `diff` で
比べて確かめてください。

## Doctor: コードごとの報告 {#doctor-a-report-by-code}

`transport_viz doctor` (`ros2 transport doctor`) は一回きりの実行と同じく観測し、表の代わりに
何が問題かを理由コード・警告コードごとにまとめて出します。次の例では `/scan` の best-effort の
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

各コードには重大度があります:

- **error**: そのペアは通信できない。`no-common-transport`、`shm-ipc-namespace-split`、
  `qos-incompatible*` のコード、型の不一致 (`type-name-mismatch`、`type-hash-mismatch`、
  `type-information-mismatch`) です。
- **warning**: 通信はするが本来より悪い (片側に SHM が無い、パケットの欠落、想定と違う実測
  transport)、`*-but-delivered` のコード (規則では通信できないはずなのにサンプルが届いた)、
  環境の共有メモリに手当てが要る (`shm-stale-files`、`shm-nearly-full`)、またはノードの UDP ソケットが
  受信バッファのあふれでデータグラムを破棄した (`udp-receive-buffer-overflow`)、またはプロファイルが
  カーネルの許さないソケットバッファを求めている (`socket-buffer-too-small`)、またはこのホストに無い
  インターフェースをホワイトリストに入れている (`interface-whitelist-unknown`。
  [ホストのカーネルカウンタ](#kernel-counters-of-the-host) 参照)。
- **info**: それ以外。正常な状態 (`different-host`、`both-shm-locators`、上限の無い型での
  data-sharing OFF) や観測の限界 (`no-matching-reader`、`stats-not-enabled-on-writer`、
  `shm-not-visible`) で、対処があっても info です。

`doctor --json` は各コードの重大度を持ち、`--json` のスナップショットは自身に現れる全コードの
重大度を `reason_code_severities` (`reason_code_descriptions` と同じキー) に持ちます。
`--list-codes` は持ちません。

1 つの問題はペアごとに 1 回だけ数えます。`*-but-delivered` の警告は、そのペアで矛盾するエラーに
置き換わります (`qos-incompatible-but-delivered` は `qos-incompatible*` のコード、
`type-*-mismatch-but-delivered` は型の不一致、`shm-ipc-namespace-split-but-delivered` は分断)。
したがって実際に届いているペアはエラーではなく警告です。一般的な `qos-incompatible` は一致しない
ポリシー (`qos-incompatible-reliability` など) と並ぶときは除き、`type-information-mismatch` は
`type-hash-mismatch` と並ぶときは除きます。後者は同じ 2 つの定義について同じことを ROS 2 の
言葉で言うためです。`type-unbounded` は、自身が原因を示す `datasharing-disabled-writer` /
`-reader` に置き換わります。残ったコードが `--json` のスナップショットでの各ペアの `problem_codes` で、
[web viewer](web-viewer.ja.md#problems) の **Problems** タブはこれを数えます。

項目は重大度、次にペア数の順に並びます。コードはそれを持つペアごとに 1 回数え、出現した
トピックを挙げます (3 つまで、残りは `+N more`)。ペアの無いコードはトピック数を数えるか
(相手のいないトピックの `no-matching-*`)、`environment` と出します (このホストの共有メモリやカーネルカウンタについての
文書全体の警告: `shm-stale-files`、`shm-nearly-full`、`udp-receive-buffer-overflow`、
`socket-buffer-too-small`、`interface-whitelist-unknown`)。`udp-receive-buffer-overflow` には、ソケットごとにノード、データグラム数、ポート、期間の行が付きます
(`/large_array_sub lost at least 977 datagram(s) on UDPv4 port 7411 (over 6.0 s)`)。`--top N` (既定 10) はエラーと警告を最大 N 件表示し、残りは
件数だけ出します。info のコードは 1 行にまとめ、そのいずれかを持つペアの数を添えます。
`--stats` が無いときは、計測からしか出ない警告もあるので、最後の行で何も計測していないことを
伝えます。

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

**終了コード**: コードが無いか info だけで 0、最悪が警告で 1、エラーで 2、使い方の誤りや
実行時の失敗 (別の RMW、例外、読めない文書、中断、書き出せない出力) で 3 です。2 つの場合は独自の値になります:
`ros2` の引数解析が拒否するオプションや値を付けた `ros2 transport doctor` は 2、
バイナリの起動時に読み込めない RMW はツールが動く前に rcl が 1 で終了します。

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

## Check: 期待するトランスポートのポリシー {#check-a-policy-of-expected-transports}

`transport_viz check --expect POLICY.json` (`ros2 transport check`) は表が示す内容を
アサーションにします。トランスポート層の退行は、誰かが手でツールを実行するのを待たずにジョブの
失敗になります。たとえば Dockerfile やプロファイルの変更で SHM だったトピックが UDPv4 に
落ちる、QoS の変更でペアが通信できなくなる、ノードが購読しなくなる、といった退行です。
ポリシーは JSON 文書です
([schema/transport_viz_expect.schema.json](https://github.com/atinfinity/fastdds_transport_viz/blob/main/schema/transport_viz_expect.schema.json)):

```json
{
  "expect_version": 1,
  "rules": [
    {"topic": "^/camera/", "transport": ["SHM", "DATA_SHARING"]},
    {"topic": "^/cmd_vel$", "max_latency_us": 1000, "max_loss": 0},
    {"topic": ".*", "forbid_codes": ["qos-incompatible", "type-name-mismatch"]},
    {"node": "^/controller_server$", "min_pairs": 3}
  ]
}
```

ルールには少なくとも 1 つの **セレクタ** があり、両方あれば AND です。意味は `--topic` と
`--node` と同じです:

- `topic`: トピックの表示名 (ROS 名) を検索する正規表現
- `node`: writer または reader のノードの完全名を検索する正規表現

そして少なくとも 1 つの **アサーション** があり、選ばれたすべてのペアが満たす必要があります:

- `transport`: 判定として許すトランスポート (`UDPv4`、`UDPv6`、`TCPv4`、`TCPv6`、`SHM`、
  `DATA_SHARING`、`NONE`。綴りは `--json` と同じ)
- `forbid_codes`: 選ばれたペアの理由・警告に、また選ばれたトピックの unmatched の理由
  (`no-matching-reader`) にあってはならないコード (`--list-codes`)。ホストや実行についての
  スナップショット単位のコード (`shm-not-visible`、`shm-stale-files`、`shm-nearly-full`、
  `udp-receive-buffer-overflow`、`socket-buffer-too-small`、`interface-whitelist-unknown`、
  `udp-fragmentation-heavy`、`multicast-unavailable`、`ip-reassembly-failed`、
  `host-counters-unreadable`、`stats-samples-lost`、`rtps-sent-absent`、`discovery-participants-high`、
  `discovery-multicast-over-wifi`、`discovery-traffic-dominant`) は
  ペアにもトピックにも付かないので、ここでは
  拒否します
- `max_latency_us`: ペアの書き込みから通知までの平均レイテンシの上限 (マイクロ秒)
- `max_loss`: ペアの RTPS_LOST パケット数の上限 (表と同じく参加者単位)
- `min_pairs`: 選ばれたペアのうち通信できるものの数の下限。判定が `NONE` のペアは数えません

どのペアも選ばないルールは違反 (`no-match`) です。`/cmd_vel` についてのポリシーが、
`/cmd_vel` が無くなったことで成功してはいけないからです。`NONE` のペアも他と同じく
選ばれるので、`transport` と `forbid_codes` はそれについても報告します。`max_latency_us` と `max_loss` は
計測が必要です。計測の無いペア (`--stats` なしの実行や `FASTDDS_STATISTICS` なしのノード)
では成功ではなく違反 (`not-measured`) になります。`latency-clock-skew-suspected` の付いた
ペアの `max_latency_us` も同じです (そのレイテンシは 2 つのホストの時計のずれです)。未知のキー、
重複したキー、不正な正規表現、未知の
トランスポートやコード、セレクタやアサーションの無いルールはポリシーの誤りです。ポリシーは
観測の前に読みます。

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

**終了コード**: すべてのルールが成り立てば 0、違反があれば 1、使い方の誤り、ポリシーの誤り、
読めない文書、実行時の失敗 (別の RMW、例外、書き込めない出力) で 3 です。SIGINT や SIGTERM で
中断された観測には判定が無く、これも 3 です。0 から 232 の範囲外のドメインと 2 つ目の
`--expect` も 3 です。doctor と同じく、`ros2` の引数解析が拒否するもの
(`--expect` の不足も) は 2 で終了し、バイナリの起動時に読み込めない RMW では
ツールが動く前に rcl が 1 で終了します。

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

## Advise: 適用できる設定 {#advise-configuration-to-apply}

`transport_viz advise` (`ros2 transport advise`) は `doctor` と同じく観測するか、オプションの後に
渡した保存済みの `--json` 文書 (`-` は標準入力) を読み、使われている理由コードについて、どこに何を
設定すればよいかを出します:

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

**確かめること。** advise に見えるのはノードが通知している内容で、そう設定した理由ではありません。
出すものは提案です:

- SHM を戻す設定 (`unset FASTDDS_BUILTIN_TRANSPORTS` とプロファイル) が正しいのは、ノードが
  `/dev/shm` を共有しているときだけです。SHM の無いノードには調べるポートが無いので、advise には
  判断できません。内容自体にその条件を書き、`unset` はコメントアウトして出します。
  `stat -c %d:%i /dev/shm` は、それを共有するすべてのコンテナ (とホスト) で同じ値を表示します。
- IPC 名前空間の分断に対する最後の選択肢、片側の `FASTDDS_BUILTIN_TRANSPORTS=UDPv4` は、その
  ノードを SHM の無いノードにします。以後の実行は、そのノードに 1 つ目の項目を出します。名前空間が
  別々のあいだは適用しないでください。

**ホストについての指摘。** [カーネルカウンタ](#kernel-counters-of-the-host)の 3 つのコードには、
数値の入った設定を出します。数値は観測結果または保存済み文書の `host` から取ります:

```
[3] command  socket-buffer-too-small, udp-receive-buffer-overflow
    nodes:  /large_array_sub
    lost:   /large_array_sub lost at least 978 datagram(s) on UDPv4 port 7411 (over 6.0 s)

        sysctl -w net.core.rmem_max=8388608
        sysctl -w net.core.wmem_max=8388608
```

- `socket-buffer-too-small`: `net.core.rmem_max` と `net.core.wmem_max` のうち、プロファイルの要求が
  上回っているものだけを、プロファイルが求める値そのもの (`host.profile.receive_buffer_bytes`、
  `send_buffer_bytes`) にします。丸めません。カーネルが切り詰めなくなる値がそれだからです。
- `udp-receive-buffer-overflow`: `net.core.rmem_max` を、いまソケットが持てる最大のバッファ
  (`net.core.rmem_max` と `net.core.rmem_default` の大きいほう) の 2 倍にし、MiB (1048576 バイト)
  単位に切り上げます。4194304 なら 8388608、カーネルの既定の 212992 なら 1048576 です。破棄から
  わかるのはバッファが足りなかったことだけで、どれだけ足りないかはわかりません。この値は計算した
  必要量ではなく、適用してからもう一度観測するための一歩です。コマンドは上限を上げるだけです。
  participant がそのバッファを求める必要があり (プロファイルの `<listenSocketBufferSize>`、または
  UDP の transport descriptor の `<receiveBufferSize>`)、`apply` がその値とともに述べます。両方の
  コードがあるとき、`rmem_max` の行は 2 つの値の大きいほうです。
- どちらのコマンドも、挙げたノードではなくホスト全体の設定を 1 つ変え、root (`sudo`) が必要です。
  sysctl を書けないコンテナでは、ホストで設定します。`/etc/sysctl.d` のファイルに書かなければ、
  再起動までしか残りません。項目の note がこれらをすべて述べます。sysctl が持てる最大の
  2147483647 を超える値は出しません。
- `udp-fragmentation-heavy`: `host.fragmentation` の行の IP フラグメントが 8 個以上の writer の
  ノードに、プロファイルファイルを 1 つ出します。participant のプロパティ
  `fastdds.max_message_size` (`<rtps><propertiesPolicy><properties><property>`) を設定するもので、
  値は行の MTU から 28 バイト (IPv4 の 20 と UDP の 8) を引いたものです。writer のどれかが UDPv6 の
  locator を通知していれば 48 バイト (IPv6 の 40 と 8) を引きます。MTU 1500 なら 1472 か 1452 です。
  行が複数あれば最小の MTU を使います。Fast DDS はサンプルを、IP パケット 1 つに収まるデータグラムに
  分けるようになります。このプロパティは participant が送る RTPS メッセージの最大の大きさで、その
  participant のすべてのトピックと transport に効きます (Fast DDS 2.6、2.14、3.x の
  `RTPSParticipantImpl::setup_output_traffic`)。transport は指定せず、ノードが受信するものも
  変えないので、必要なのは writer のノードだけです。advise は transport descriptor の
  `<maxMessageSize>` を出しません。Fast DDS はその値で transport の受信バッファの大きさも決めるので、
  それを設定したノードは、既定の大きさで送り続ける participant からの、それより大きなデータグラムを
  すべて失います。

**出さないもの。**

- 正常な状態のコード (`different-host` など)、サンプルの到着が確認できたペア、別ベンダの DDS の
  participant には何も出しません。
- 2 つの IPC 名前空間にまたがるか、その可能性のあるペア (`shm-ipc-namespace-split`。
  `host-id-match-but-ip-differs` は、両方の participant がツールの `/dev/shm` に見えるときを除く) か、
  ツールの `/dev/shm` に見えない participant があるホストのノードには、SHM を出しません。Fast DDS が
  共有メモリを選び、サンプルがすべて失われるためです。`/dev/shm` がほぼ満杯のときも同じです。
- `host-id-match-but-ip-differs` でも、両方の participant がツールの `/dev/shm` に見えるときは
  `ipc: host` を出しません。すでに共有しています。
- UDPv6 や TCP を使うノード (transport を選んで設定している) に SHM のプロファイルは出しません。
  また、別の項目がプロファイルファイルを与えるノードに 2 つ目は出しません。Fast DDS が読むのは
  プロセスごとに 1 つです。
- メッセージの大きさのプロファイルは、576 未満の MTU と、ほかの項目がすでにプロファイル
  ファイルを出しているときには出しません。`host.fragmentation` の
  ない文書 (`--stats` なしで保存したもの、以前のバージョンのもの) からも出しません。
- `sysctl` の行は、`host.sysctl` のない文書、`socket-buffer-too-small` では `host.profile` のない
  文書からは出しません。対処は文章のまま、理由とともに残ります。
- data-sharing のプロファイルは出しません。すでに SHM があるペアの最適化にすぎず、テスト中に一度、
  生成したプロファイルで起動した publisher (Jazzy、Fast DDS 2.14.6) が "cannot publish data" で
  異常終了しました。再現できず原因も不明なので、不具合ではない `datasharing-disabled-*` と `type-unbounded` には何も
  出しません。
- ROS 2 の writer が提供できない durability と、サービス・アクションの QoS の行は出しません。

これらの判断には、`--topic`、`--node`、`--all` で出力を絞る前の、観測したすべてを使います。1 つの
ペアだけを表示する実行でも、ほかのペアを考慮します。保存済みの文書はそれを書いた実行が対象にした
ものしか持たないので、フィルタなし、`--all` 付きで保存してください。どの項目にも、ほかに何が変わるかの
注意 (note) が付きます。適用する前に読んでください。`fastdds shm clean` に `--force` を付けて出す
ことはありません。

**選択肢。** `alternative 1 of 2` の付いた項目は同じ問題の別の解決策です。1 つの番号 (1 が推奨) を
選び、その番号の項目をすべて適用します (上の例の 2 はファイルとそれを読ませる行です。`code` の 1 つの
番号は、同じ変更を 2 つの言語で示したものです)。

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

advise は `--domain`、`--timeout`、`--quiet`、`--stats`、`--topic`、`--node`、`--all`、`--color`、
`--json`、`--kind`、`--target` を取ります。`--json` と `--kind` は排他で、最初の 4 つは文書とともには
使えません。`--watch`、`--interval`、`--csv`、`-v`、`--explain`、`--locators`、`--advise`、
`--wide`、`--list-codes` は受け付けません。`list` の `--advise` は別のもので、表に対処を文章で加えます。

**終了コード**: 項目の有無によらず実行できれば 0 (判定を返すのは `doctor` です)、使い方の誤り、
読めない文書、実行時の失敗で 3。SIGINT や SIGTERM で中断された観測は何も出さずに 3 で終わります。
まだ見ていないものによっては、項目が有害になりうるためです。doctor と同じく、`ros2` の引数解析が
拒否するものは 2、バイナリの起動時にロードできない RMW は 1 です。discovery が途中の場合は stderr に警告が出ます。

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
