# 制限事項 {#limitations}

> 英語版が正です。この文書は 2026-12-13 時点の英語版に対応しています。

最初の 3 つと、ベンチマークではないことで、このツールが向いているかどうかが決まります。残りは出力を読むときに知っておくことです。

- **Fast DDS の RMW 専用。** `rmw_fastrtps_cpp` と `rmw_fastrtps_dynamic_cpp` に対応しています
  (launch テスト一式が両方で通ります。CI 参照。dynamic は Lyrical までで、Rolling では
  [ros2/rmw_fastrtps#923](https://github.com/ros2/rmw_fastrtps/pull/923) で削除されました)。CycloneDDS、Connext のノードは対象外で、
  ROS ノードでない Fast DDS participant は `--all` でのみ表示されます (エンドポイントを持たない
  Discovery Server は `--json` の `participants`、`-v` のフッタ、web viewer にだけ出ます)。
  別の RMW ではツールは起動しません (その RMW 名を示して exit 1、`doctor`、`check`、`advise` では 3)。
  保存した文書を読むだけのコマンドは、インストール済みならどの RMW でも動きます。
  `rmw_zenoh_cpp` のように DDS を使わない RMW のノードは DDS discovery に現れないため、一覧に
  出ません。ツールはそれを検出も警告もできません。したがって行が無いことは、ノードが無いことを
  意味しません。そのノードを起動したシェルの `RMW_IMPLEMENTATION` を確認してください。
- **Linux 専用。** macOS には `/dev/shm` が無く、Docker Desktop からホスト上のノードは観測できません。
- **ノードと同じ場所で実行する必要があります。** 同じドメイン、同じ環境変数と XML プロファイル、
  同じネットワーク/IPC 名前空間。`ROS_AUTOMATIC_DISCOVERY_RANGE=OFF` では何も見えません。
- **type hash には ROS 2 Jazzy 以降が必要です。** 型 *名* が違う writer と reader は `NONE` と
  `type-name-mismatch` で表示されます。例外は Fast DDS 3.x (Lyrical 以降) で両方が一致する XTypes の `TypeInformation` を広告する場合で、Fast DDS は型名に
  かかわらずマッチさせ、ペアには `type-names-differ-same-type` が付きます
  ([#213](https://github.com/atinfinity/fastdds_transport_viz/issues/213))。同じメッセージ定義の
  別バージョンを見分けるのは ROS 2 の type hash (REP-2011) ですが、これを広告するのは Jazzy 以降の
  rmw だけです。Humble ではそうしたペアは健全に見え、それでも subscription には何も届きません。
  Fast DDS 自身が持つ、より古い型情報で代用することもできません。2026-09-21 の実測では、Humble の
  エンドポイントは `TypeIdentifier` も `TypeObject` も `TypeInformation` も広告しませんでした。
  これらの供給元である `TypeObjectFactory` に `rmw_fastrtps` が型を登録しないためで、Fast DDS 2.14
  (つまり Jazzy) も同様に広告しません ([検証ログ](verification-log.md) 参照)。Humble では、すべてのノードを
  同じバージョンのメッセージパッケージでビルドし直してインストールしてください。Jazzy 以降のマシンが
  あれば、同じグラフをそちらで観測すればツールが不一致を報告します。
- **予測はモデルです。** 判定は Fast DDS の選択規則を写したもので、`--stats` で確認するまで
  `likely` (`?` 付き) のままの状況があります。実測には観測対象ノードの *起動前* に
  `FASTDDS_STATISTICS` を設定する必要があり、10 を超える locator と通信するノードには同梱の
  プロファイルも必要です。
- **`whatif` が予測するのは 4 つの設定だけ。** ほかの設定は、それが何を変えるかが文書から分からないので拒否します。
  判定するのも文書にあるペアだけです ([仕組み](how-it-works.ja.md#what-if-predicting-a-setting))。
- **statistics は participant 単位** (ROS ノードごとに 1 つ) なので、同じ 2 ノード間の複数トピックは
  1 つの測定値を共有します。
- **ベンチマークではありません。** `LATENCY` は Fast DDS 自身の statistics
  (`HISTORY_LATENCY`: 2 つの履歴間の write-to-notification) を短い観測の間にサンプリングした値で、
  負荷試験やエンドツーエンドの測定の代わりにはなりません。ホスト間では遅延にクロックのずれが
  含まれます。`HZ` は各 reader に届いたサンプルを数えたものです
  ([#143](https://github.com/atinfinity/fastdds_transport_viz/issues/143))。writer 側の publish
  レートは出しません。`PUBLICATION_THROUGHPUT` はレートに見えてレートではないためです
  ([#137](https://github.com/atinfinity/fastdds_transport_viz/issues/137))。
  観測そのもののコストは [観測のコスト](statistics.ja.md#what-observing-costs) にあります。
- **DDS Security (SROS2) ではツールにも証明書が必要です。** ノードの keystore にツール専用の enclave を
  作ります。このとき見えるのは同じ CA で認証できる participant だけなので、セキュリティを使うノードと
  使わないノードを 1 回の実行では見られません。実行方法とその他の違いは
  [DDS Security でのホスト](how-it-works.ja.md#hosts-under-dds-security) にあります。
- **ツール自身の痕跡。** ツールはドメインに自身の participant を 2 つ、Humble では 3 つ
  (ノード名を読む SHM 無しの participant `fastdds_transport_viz_names`) 追加します。いずれも
  出力からは除外されます。
- **共有メモリの分断。** ホスト id が同じで IPC 名前空間が別のノード同士 (`ipc: host` の無い
  `network_mode: host`) でも Fast DDS は SHM や data-sharing を選び、その間のメッセージはすべて失われ
  ます。ツールが見分けられる場合、つまり 2 つが同じ SHM ポート番号を広告している
  (`shm-port-collision`。コンテナにノードが 1 つずつの典型的な構成) か、ツールが片方と同じ IPC 名前空間に
  いる (SHM ポートや data-sharing のセグメントが片方の分しか見えない) 場合、ペアは `NONE` と
  `shm-ipc-namespace-split` になります。それ以外では `SHM` または `DATA_SHARING` のままで、手がかりは
  共有メモリ行の `shm-not-visible` だけです
  ([#101](https://github.com/atinfinity/fastdds_transport_viz/issues/101)、[#110](https://github.com/atinfinity/fastdds_transport_viz/issues/110))。
  逆に、Fast DDS の競合で、同じ IPC 名前空間の 2 つのノードが同じ SHM ポート番号を持つことがあります。
  ツールがその名前空間にいて、ツールの `/proc` からノードのプロセスが見えれば、ペアは `SHM` の
  ままです (ロックを持つプロセスを GUID プレフィックスの pid と照合します)。別の IPC 名前空間、
  別の PID 名前空間 (`--ipc=host` だけで `--pid=host` なしに起動したノードや、ツールだけ別の
  コンテナ)、ノードの fd を読めない場合 (root でない別ユーザー) は見分けられず、ペアは `NONE` と
  `shm-port-collision` になります
  ([#616](https://github.com/atinfinity/fastdds_transport_viz/issues/616))。GUID プレフィックスの pid はノードの PID 名前空間の中の番号です。ツールの
  名前空間と同じ launch を、IPC と PID の名前空間を分けた別コンテナで動かしていて、ツール側の
  双子のノードが発見されていない (別ドメイン、または発見が終わっていない) と、双子のロックが
  相手ノードのものに見え、分かれたペアが `SHM` になることがあります。
- **3.6.3 より前の Fast DDS 3.x での終了時のクラッシュ。** 出力がすべて終わった後に、ツールが SIGSEGV で終わることが
  あります。Fast DDS の type lookup service のスレッドが動いているうちに、そのエンドポイントが
  削除されるためです。負荷をかけた Lyrical (3.6.2) で 3600 回中 1 回起きました。Fast DDS 3.6.3 は先にスレッドを
  止めます。Lyrical と Rolling は 3.6.3 を配布しているので、`apt` で更新してください。3.6.3 では 3591 回中
  0 回でした ([#215](https://github.com/atinfinity/fastdds_transport_viz/issues/215))。
- **`/dev/shm` が満杯になったときの起動時のハング。** `/dev/shm` が満杯のとき、Fast DDS は中身の無い SHM の
  ポートのファイルを残すことがあり、後からそのポートを使う participant は、ツールのものもノードのものも、
  永久に待ち続けます。Docker の既定の 64 MB は、ツールを 12 本同時に起動すると満杯になりました。600 回中
  13 回止まり、`--shm-size=1g` では 0 回でした。コンテナには大きめの `--shm-size` (Compose では
  `shm_size`) を指定してください。起動できたツールは、`/dev/shm` が満杯に近いと `shm-nearly-full` で
  警告します。ただし、起動の途中で止まったときは何も出力しません。ポートを空けるには、中身の無い
  `fastdds_port*` のファイルを削除してください。修正は upstream の
  [eProsima/Fast-DDS#6575](https://github.com/eProsima/Fast-DDS/pull/6575) で提案されています
  ([#459](https://github.com/atinfinity/fastdds_transport_viz/issues/459))。
- **native buffer のコンパニオン。** Lyrical 以降の `rmw_fastrtps_cpp` は、上限の無い `uint8[]`
  フィールドを持つ型のサンプルをコンパニオントピック `<topic>/_buf_cpu` で送ります。ツールは
  コンパニオンのカウンタを親のペアに加算し (`buffer-companion-folded`)、コンパニオンのトピックは
  `--all` のときだけ表示します。親に結び付けられないコンパニオンは `buffer-companion-unmatched` 付きで
  表示されたままで、そのとき親のペアには自身のトラフィックが見えません
  ([#119](https://github.com/atinfinity/fastdds_transport_viz/issues/119))。
- **rclcpp のプロセス内通信は見えません。** `NodeOptions::use_intra_process_comms(true)` のとき、
  rclcpp は publisher から subscription へメッセージを DDS を通さずに渡します。discovery データには
  その印が無いので、ツールは検出できず、Fast DDS 自身のプロセス内配送とも区別できません。ペアは
  `intra-process` (`ok: inside one process`) として表示され、`--stats` でもこの機能の有無にかかわらず
  配送は表示されません。Jazzy だけで測定しています
  ([仕組み](how-it-works.ja.md#rclcpp-intra-process-communication))。
- **録画を bag にする。** `ros2 transport bag` は文書をテキストとして書くので、数値をグラフにする
  ツールでもグラフになりません。`--numeric` を付けると、グラフにできる数値を文書ごとにいくつか加えます
  (トランスポートごとのペア数と、計測値の合計)。個々のペアの数値はありません
  ([#316](https://github.com/atinfinity/fastdds_transport_viz/issues/316))。`observed_at_ns` より前の版の録画
  ([#319](https://github.com/atinfinity/fastdds_transport_viz/issues/319)) には `observed_at` の秒単位の時刻しか
  なく、同じ 1 秒の中でデータとトランスポートのどちらが先かは分かりません。公開している Docker イメージに rosbag2 はありません
  ([#259](https://github.com/atinfinity/fastdds_transport_viz/issues/259))。
- **文書をトピックにする。** `--watch --publish` は `--interval` ごとに文書全体を送ります。2400 ペアでは
  1 メッセージが約 5.7 MB になり (その文書の大きさです。この大きさのメッセージは試していません)、`--changes-only` も、プロットできる数値もありません
  (どちらも `ros2 transport bag` のものです)。記録側はメッセージに `observed_at_ns` ではなく
  受信した時刻を付けます。このトピックとその reader はトピック名で文書から除くので、`--publish` のない
  `transport_viz` には見えます。記録側が観測される participant であることは変わりません
  ([#318](https://github.com/atinfinity/fastdds_transport_viz/issues/318))。

## 検証済みの環境 {#verified-on}

Jazzy (Fast DDS 2.14) と Lyrical / Rolling (Fast DDS 3.x)、x86_64 と arm64、
Discovery Server、`LARGE_DATA` (TCP)、`UDPv6`、`LOCALHOST` の discovery range、大きな SHM
サンプル、zero-copy data-sharing、2 台の物理ホスト (x86_64 ↔ Jetson Orin NX、Wi-Fi 経由、両方向の
予測と実測)。
詳しくは [検証ログ](verification-log.md) (英語) を参照してください。
