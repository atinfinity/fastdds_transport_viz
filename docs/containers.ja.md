# コンテナと Kubernetes {#containers-and-kubernetes}

> 英語版が正です。この文書は 2026-12-13 時点の英語版に対応しています。

このページは、ノードをコンテナや Kubernetes の Pod で動かしていて、transport が想定と違う場合のためのものです。

先に答えを言うと、同じコンテナ、`--network=host --ipc=host`、`--network=container:A --ipc=container:A` のノードは `SHM` になります (1 つの Pod の 2 つのコンテナも `SHM` と予測していますが、測定はしていません)。ネットワーク名前空間が別のノードは、`/dev/shm` を共有していても `UDPv4` です。ネットワークは共有しても IPC 名前空間を分けると `NONE` になります。ホスト id が同じなので Fast DDS は共有メモリを選び、何も届かないためです。ツールは判別できれば `shm-ipc-namespace-split` と報告します ([IPC 名前空間の分断](#split-ipc-namespaces) 参照)。

## ノードと同じ場所でツールを実行する {#run-the-tool-where-the-nodes-run}

ツールはノードのネットワーク名前空間 (検査によっては IPC 名前空間も) で実行する必要があります。[ノードと同じ場所で実行する](how-it-works.ja.md#run-it-where-the-nodes-run)を参照してください。

## IPC 名前空間の分断 {#split-ipc-namespaces}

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
  ネットワーク) で動かす必要があります。Fast DDS の競合で、1 つの名前空間の 2 つの participant が
  同じ番号を持つことがあります。解放処理が他の participant の保持しているロックファイルを消し、
  次の participant が新しいロックファイルを作って保持するためです。両方の participant の SHM ポートが
  ツール自身の IPC 名前空間で開いていて、その番号のロックを両方の participant のプロセスが
  (名前経由か、消されたファイル経由で) 保持しているのがツールの `/proc` から見えるとき
  (pid は GUID プレフィックスにあり、そのプロセスが participant の別のポートも保持していることを
  確かめます) は、衝突を根拠に数えません。ノードのプロセスがツールと同じ PID 名前空間にいて、
  ツールから読めることが条件です ([制限事項](limitations.ja.md) 参照)
  ([#616](https://github.com/atinfinity/fastdds_transport_viz/issues/616))。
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
表示されます: ツールは UDP でノード名を読みます (「[ノード名とツール自身の痕跡](how-it-works.ja.md#node-names-and-the-tools-own-footprint)」、[#112](https://github.com/atinfinity/fastdds_transport_viz/issues/112))。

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

2 つのコンテナにどの[規則](how-it-works.ja.md#reason-codes)が当てはまるかは、次の 2 つだけで決まります。ネットワーク名前空間を共有するか (共有すると、Fast DDS が IPv4 インターフェースから作るホスト id が同じになります。[ホストとアドレス](how-it-works.ja.md#hosts-and-addresses) 参照)、そして `/dev/shm` を共有するか ([IPC 名前空間の分断](#split-ipc-namespaces) 参照) です。ノードがネットワーク名前空間を共有する行 (D1、D4-D7) ではツールをその中で実行し、共有しない D2 と D3 では、ブリッジネットワーク上の独立したコンテナで実行しています (D3 では `--ipc host` 付き)。Docker の行は `demo_nodes_cpp` の `talker` と `listener` で測定したもので、2026-12-11 の行は x86_64、Fast DDS 2.14.7 (Jazzy イメージ)、`ROS_DOMAIN_ID=77` です。Docker の行はすべて[検証ログ](verification-log.md#verification-results)にあります。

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
