# Data-sharing (zero-copy) 配送 {#data-sharing-zero-copy-delivery}

> 英語版が正です。この文書は 2026-12-13 時点の英語版に対応しています。

writer と reader が同じホストにあり、型が bounded (サイズ上限あり) なら、Fast DDS はすべての
transport を迂回できます。reader が writer の履歴を直接マップする data-sharing 配送です。
ツールはこれを `SHM` transport とは区別して `DATA_SHARING` と表示します。

<!-- keep in sync with the text below -->
![同じホストでは、reader が writer の履歴を直接マップし、すべての transport が迂回される。ツールは DATA_SHARING と表示する。](images/data-sharing.ja.svg)

## ROS 2 ノードが広告するもの {#what-ros-2-nodes-announce}

`rmw_fastrtps_cpp` は既定ですべてのエンドポイントに data-sharing `OFF` を広告するため、ROS 2 の
トピックは通常 `SHM` になり、`DATA_SHARING` にはなりません。Fast DDS は `AUTO` を型の boundedness
と履歴メモリポリシーに基づいて discovery の *前* に解決するので、ツールが広告 QoS で見るのは
実効的な設定です (`std_msgs/String` の writer は `AUTO` を指定しても `OFF` を広告します)。

bounded な型 (例: `std_msgs/Int32`) で有効にするには:

```
# Humble と Jazzy (Fast DDS 2.x):
export FASTRTPS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/datasharing_auto.xml
# Lyrical 以降 (Fast DDS 3.x):
export FASTDDS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/datasharing_auto.xml
export RMW_FASTRTPS_USE_QOS_FROM_XML=1
ros2 run fastdds_transport_viz bounded_pub &
ros2 run fastdds_transport_viz bounded_sub &
ros2 transport list -v                              # /bounded -> DATA_SHARING? (likely)
```

既定プロファイルには `ON` ではなく `AUTO` (XML では `<kind>AUTOMATIC</kind>`。どの Fast DDS でも
通る綴り) を使ってください。`ON` だと `/rosout` のような
unbounded な型で writer の作成が失敗します。

### どの型で使えるか {#which-types-can-use-it}

data-sharing を使うには型が bounded である必要があり、それは型のフィールドだけで決まります。rmw は、生成された
シリアライズコードがメッセージの大きさの上限を持つときに型を bounded として Fast DDS に伝え、
Fast DDS はそれ以外の型で `AUTO` を `OFF` に解決します。bounded は必要条件で、十分条件では
ありません (表の下を参照)。

| 型のフィールド (入れ子の型も含む) | bounded: `AUTO` の解決結果 | loaned message |
|---|---|---|
| プリミティブと、その固定長配列 | はい: data-sharing | 可 (メモリ上の配置が、パディングも含めてシリアライズ後と同じとき) |
| 上記に加えて、上限付きシーケンス (`int32[<=8]`) | はい: data-sharing | 不可 |
| `string` / `wstring` (`string<=32` のような上限付きも含む)、または上限の無いシーケンス (`uint8[]`) | いいえ: `OFF` | 不可 |

文字列に上限を付けても変わりません。生成コードはすべての文字列を unbounded として扱います。
そのため `std_msgs/Header` を含む型はすべて unbounded です (`frame_id`)。サービスの request /
response やアクションの型も同じ規則です。この表は `rmw_fastrtps_cpp` と
`rmw_fastrtps_dynamic_cpp` の両方に当てはまります。計測方法は
[検証記録](verification-log.md) (英語) にあります。

bounded な型でも使えないことがあります。

- **キー付きの型 (Lyrical)。** `@key` のメンバーを持つ型 (`.idl` のみ) は、bounded でも `AUTO` で
  `OFF` を広告し、`ON` では作成が失敗します。キー付きの型が `@key` の無いメンバーの中に入れ子になっている場合は該当しません。
  Jazzy では、キー付きの型も data-sharing を広告します。
- **大きさ。** writer の履歴全体が、各サンプルを型の最大サイズとして、`/dev/shm` の 1 つのファイルに
  なります。およそ (履歴の深さ + 1) × 最大サイズです。4 GiB を超えるか、そこに収まらないと
  (深さ 10 の `uint8[<=100000000]` と、既定のコンテナの 64 MB など)、Fast DDS は
  `Failed to create segment` を出力し、writer は `OFF` を広告します。reader は data-sharing を
  広告したままです。

ツールはキーも大きさも見ません。そのようなエンドポイントは `type_bounded: true` で、ペアには
`type-unbounded` の無い `datasharing-disabled-writer` (または `-reader`) が付きます。

ROS 2 Jazzy 以降では、ツールがこれを表示します ([#251](https://github.com/atinfinity/fastdds_transport_viz/issues/251))。同じホストのペアで、
`datasharing-disabled-writer` (または `-reader`) のエンドポイントの型が unbounded なら、info の
コード `type-unbounded` も付きます。エンドポイントは JSON に `type_bounded` (`true` / `false` /
`null`) と `type_unbounded_members` (`header.frame_id: string` など、最初の 8 個) を持ち、web viewer の
エンドポイントパネルには `unbounded` の行が出ます。このとき `doctor` は `datasharing-disabled-*` の
代わりに `type-unbounded` を数えます。プロファイルで `AUTO` にしてもそのペアは何も変わらず、`ON` に
するとエンドポイントの作成が失敗するからです。

ツールは、メッセージパッケージとともにインストールされた型の記述
(`share/<package>/msg/<Name>.json`) を読みます。使うのは、その型のハッシュがエンドポイントの広告する
[type hash](how-it-works.ja.md#the-ros-2-type-hash) と一致するときだけです。それ以外では何も言わず、
`type_bounded` は `null` で、ペアには `datasharing-disabled-*` だけが付きます。

- type hash を広告しないエンドポイント (ROS 2 Humble、または ROS 2 ノードでないもの)
- `transport_viz` を実行する場所にパッケージが無い (ワークスペースを source していないなど)
- そこにあるパッケージが、エンドポイントのビルドに使われたものと違うバージョン

したがって、`type-unbounded` が無いことは型が bounded であることを意味しません。それを意味するのは
`type_bounded: true` だけで、それも data-sharing を使えることまでは意味しません。このコードが示すのは data-sharing を使えない理由で、それが要求された
ことは示しません。`rmw_fastrtps` は既定で、型にかかわらず `OFF` を要求します。

Lyrical の `rmw_fastrtps_cpp` は、`uint8[]` のフィールドを持つトピックに 2 つ目のエンドポイントの組
(`/_buf_cpu` の companion) を作り、ツールはそれを親にまとめます。型は unbounded のままで、そのように
報告されます。

## 確信度 {#confidence}

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    L["likely (DATA_SHARING?)<br/>両方が data-sharing を<br/>広告し、domain id に<br/>共通部分がある<br/>(または片方が<br/>広告していない)"]
    SPLIT["NONE (certain)<br/>shm-ipc-namespace-split"]
    INTRA["intra-process<br/>likely のままで<br/>certain にならない"]
    STATS{"HISTORY_LATENCY が<br/>配送を証明するか?"}
    DC{"すべての reader が<br/>data-sharing か?"}
    C1["certain<br/>datasharing-confirmed-no-traffic"]
    C2["certain<br/>datasharing-confirmed-no-data-submessages"]
    MIX["likely<br/>datasharing-ambiguous-mixed-readers"]
    USED["実測した transport<br/>(certain)<br/>datasharing-data-submessages-sent<br/>と警告<br/>datasharing-not-used"]
    AMB["likely<br/>datasharing-ambiguous-participant-traffic"]
    NODEL["datasharing-no-delivery-observed"]
    L -->|"writer と reader が<br/>別々の IPC 名前空間に<br/>あり、ツールが<br/>判別できるとき"| SPLIT
    L -->|"writer と reader が<br/>同じプロセス"| INTRA
    L -->|"それ以外で、<br/>--stats あり"| STATS
    INTRA -.->|"writer の participant<br/>からパケットを実測"| STATS
    STATS -->|"はい、かつ reader の<br/>locator にパケットが<br/>届いていない"| C1
    STATS -->|"はい、<br/>DATA_COUNT_TOPIC あり"| DC
    DC -->|"いいえ: DATA_COUNT に<br/>両方の経路が混ざる"| MIX
    DC -->|"はい、DATA_COUNT が<br/>増えていない"| C2
    DC -->|"はい、それでも<br/>DATA_COUNT が増える"| USED
    STATS -->|"それ以外で、<br/>リンクにトラフィック"| AMB
    STATS -->|"トラフィックも<br/>配送の証明もない"| NODEL
```

両エンドポイントが data-sharing を広告し、domain id に共通部分があれば (または少なくとも片方が
domain id を広告していなければ)、判定は `likely` (`DATA_SHARING?`) です。ただし例外が 2 つあります。

- writer と reader が別々の IPC 名前空間にある場合
  ([#110](https://github.com/atinfinity/fastdds_transport_viz/issues/110)): Fast DDS はそれでも QoS だけで
  両者をペアにしますが、reader は writer の履歴を開けず、何も届きません。ツールがそれを判別できる
  とき (両方が SHM を持ち [IPC 名前空間の分断](how-it-works.ja.md#split-ipc-namespaces) の SHM の
  証拠がある場合、または 2 つの data-sharing セグメントの片方だけがツールの `/dev/shm` にある場合。
  `datasharing-reader-segment-not-visible` / `datasharing-writer-segment-not-visible`) は、判定は
  `NONE` (`certain`) で警告 `shm-ipc-namespace-split` が付き、`--stats` でも変わりません (配送の
  証明があれば `shm-ipc-namespace-split-but-delivered` が加わります)。
- writer と reader が同じプロセスにある場合
  ([#201](https://github.com/atinfinity/fastdds_transport_viz/issues/201)): Fast DDS はサンプルを
  data-sharing セグメント経由ではなくプロセス内で受け渡すので、理由は
  `datasharing-unverified-by-traffic` ではなく `intra-process` になり、判定は `certain` になりません。
  パケットも `DATA_COUNT` もセグメント経由の配送も無いので、確かめようがないためです。writer の
  participant から reader へのパケットが実測されたときだけ `intra-process` の理由が外れ、以下の
  規則が適用されます。

それ以外では、`--stats` を付けると次の 2 通りで `certain` になります。

- `HISTORY_LATENCY` が配送を証明し、かつ reader の locator にパケットが 1 つも届いていない
  (`datasharing-confirmed-no-traffic`)。
- `HISTORY_LATENCY` が配送を証明し、かつ観測中に writer の `DATA_COUNT` が増えていない
  (`datasharing-confirmed-no-data-submessages`)。reliable な data-sharing エンドポイントは SHM 上で
  heartbeat を交換し続けますが、zero-copy 配送は DATA サブメッセージを一切生成しないので、この
  カウンタで両者を区別できます。観測対象ノードの `FASTDDS_STATISTICS` に `DATA_COUNT_TOPIC` が
  必要です。

  ```
  # Humble と Jazzy (Fast DDS 2.x):
  export FASTRTPS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/datasharing_auto_stats.xml
  # Lyrical 以降 (Fast DDS 3.x):
  export FASTDDS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/datasharing_auto_stats.xml
  export RMW_FASTRTPS_USE_QOS_FROM_XML=1
  export FASTDDS_STATISTICS="RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;HISTORY_LATENCY_TOPIC;PHYSICAL_DATA_TOPIC;DATA_COUNT_TOPIC;RESENT_DATAS_TOPIC;HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;NACKFRAG_COUNT_TOPIC;GAP_COUNT_TOPIC"
  ros2 run fastdds_transport_viz bounded_pub &
  ros2 run fastdds_transport_viz bounded_sub &
  ros2 transport list -v --stats                      # /bounded -> DATA_SHARING (certain)
  ```

writer が data-sharing でない reader も相手にしている場合、その `DATA_COUNT` には両方の経路が
混ざるので判定は `likely` のままです (`datasharing-ambiguous-mixed-readers`)。別の IPC 名前空間にいる
data-sharing の reader (`shm-ipc-namespace-split`) には writer が DATA を送らないので、これには数えません。すべての reader が
data-sharing なのにカウンタが増える場合、Fast DDS は zero-copy を使っていません。判定は実測された
transport (`certain`) に変わり、理由
`datasharing-data-submessages-sent` と警告 `datasharing-not-used` が付きます。`DATA_COUNT_TOPIC` が
無い場合、または `HISTORY_LATENCY` がまだ配送を証明していない場合、リンク上のトラフィックがあると
判定は `likely` のままです (`datasharing-ambiguous-participant-traffic`)。トラフィックも配送の証明も
無ければ `datasharing-no-delivery-observed` です。
JSON の `measured` オブジェクトには `data_submessages` (`DATA_COUNT` の増分。取得できなければ
`null`) と `delivered_samples` が入ります。

`ros2 transport advise` は data-sharing のプロファイルを出しません
(理由は [Advise](how-it-works.ja.md#advise-configuration-to-apply) 参照)。

## 履歴のサイズ {#history-size}

data-sharing の writer は履歴を `/dev/shm` の `fast_datasharing_<writer の GUID>` というファイルに
置きます。ツールからそのファイルが見える (同じ IPC 名前空間) 場合、そのサイズを writer に紐付けて
JSON の `datasharing_history_bytes` と web viewer のエンドポイント詳細に出します。data-sharing の
エンドポイントのセグメント (writer の履歴、reader の通知ファイル) がそもそもそこにあるかは
`datasharing_segment_visibility` です ([#163](https://github.com/atinfinity/fastdds_transport_viz/issues/163))。環境の共有メモリの
行はこうした履歴をすべて数えます ([how-it-works.ja.md](how-it-works.ja.md#shared-memory-of-the-environment) 参照)。
Fast DDS は writer が kill されてもこのファイルを消さないので、終了した writer の履歴は
`fastdds shm clean` を実行するまで *unmatched* として現れます。data-sharing の reader は通知セグメント
`fast_datasharing_<reader の GUID>` を作り、これは `datasharing_notifications` として数えます。writer の
履歴とその reader の通知セグメントの片方だけがツールの `/dev/shm` にあれば、2 つは別々の IPC 名前空間に
います ([IPC 名前空間の分断](how-it-works.ja.md#split-ipc-namespaces) を参照)。
