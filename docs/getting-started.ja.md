# はじめに {#getting-started}

> 英語版が正です。この文書は 2026-12-13 時点の英語版に対応しています。

このページでは、素の ROS 2 環境から、最初の `ros2 transport list`、statistics、web viewer
までを通します。動作環境は Linux です。ツールは Fast DDS を観測するので、観測対象のノードは
`rmw_fastrtps_cpp` (Jazzy、Lyrical、Rolling の既定 RMW) か `rmw_fastrtps_dynamic_cpp` (Humble、Jazzy、Lyrical。Rolling には含まれなくなりました) を使っている必要があります。
`ros2 doctor`、`rqt_graph`、Fast DDS Monitor との違いは[他のツールとの違い](comparison.ja.md)を参照してください。

<!-- keep in sync with the text below -->
```mermaid
flowchart LR
    S1["1. ビルド"]
    S2["2. 最初の実行<br/>ros2 transport list"]
    S3["3. 実測する<br/>--stats"]
    S4["4. 見続ける<br/>--watch"]
    S5["5. ブラウザで見る<br/>transport_viz_web"]
    S1 --> S2
    S2 --> S3
    S3 --> S4
    S4 --> S5
```

| ROS 2 ディストリビューション | Fast DDS | 備考 |
|---|---|---|
| Humble (Ubuntu 22.04) | 2.6 | 予測のみ: Humble のバイナリには statistics モジュールが無く `--stats` は何も測れない。同一ホストの相手は SHM locator しか見えない ([仕組み](how-it-works.ja.md#fast-dds-26-ros-2-humble) 参照) |
| Jazzy (Ubuntu 24.04) | 2.14 | 主対象 |
| Lyrical (Ubuntu 26.04) | 3.6 | 現行 LTS |
| Rolling | 3.x | ベストエフォート (CI は失敗を許容) |

Kilted は 1.0.0 までの対応で、EOL が 2026 年 12 月のため 1.1.0 以降は対象外です。
`1.0.0` タグは Kilted でもビルドでき、動作します。

## 1. ビルド {#1-build-it}

`src/` に 3 つのパッケージがあります: `fastdds_transport_viz` (C++ のツール本体)、
`fastdds_transport_viz_cli` (`ros2 transport` コマンド) と `rqt_transport_viz` ([rqt パネル](rqt.ja.md))。他の ROS 2 パッケージと同じように colcon
ワークスペースでビルドします。

### ネイティブ環境 (推奨) {#native-recommended}

前提: ROS 2 の desktop または base インストール、`python3-colcon-common-extensions`、
`rosdep` (初回のみ `sudo rosdep init && rosdep update`)。

```
mkdir -p ~/ws/src && cd ~/ws
git clone https://github.com/atinfinity/fastdds_transport_viz.git src/fastdds_transport_viz
source /opt/ros/jazzy/setup.bash              # or humble / lyrical / rolling
rosdep install --from-paths src --ignore-src -y
colcon build --symlink-install
source install/setup.bash
```

`rosdep` はビルド依存 (`rclcpp`、Fast DDS のヘッダ、`nlohmann-json`)、実行時依存
(`rmw_fastrtps_cpp`)、テスト依存 (例で使う `demo_nodes_cpp` を含む) を入れます。[rqt パネル](rqt.ja.md) の依存は、
rqt が未導入なら 500 MB 以上です。使わないなら
`--skip-keys "python_qt_binding rqt_gui rqt_gui_py"` を付けてください。ほかはすべて
そのまま動きます。ツールを動かす
シェルでは毎回 `source install/setup.bash` が必要で、これが `ros2 transport` コマンドも
登録します。

### Docker: ビルド済みイメージ (GHCR) {#docker-prebuilt-image-ghcr}

2.1.0 以降の各リリースは、そのまま動くイメージとして x86_64 と arm64 向けに公開されます:

| タグ | 内容 |
|---|---|
| `ghcr.io/atinfinity/fastdds_transport_viz:jazzy` (`:latest`) | ROS 2 Jazzy 上の最新リリース |
| `ghcr.io/atinfinity/fastdds_transport_viz:humble`, `:lyrical` | Humble / Lyrical 上の最新リリース |
| `ghcr.io/atinfinity/fastdds_transport_viz:<X.Y.Z>-<distro>` | 特定のリリース (例: `2.1.0-jazzy`) |

イメージの中身は[最新リリース](https://github.com/atinfinity/fastdds_transport_viz/releases)です。その後に入った変更
([CHANGELOG](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/fastdds_transport_viz/CHANGELOG.rst) の Forthcoming
にあるもの) には、ネイティブ環境か開発用イメージでのビルドが必要です。

イメージは `ros:<distro>-ros-core` に両パッケージ (と例で使う `demo_nodes_cpp`) を入れた
もので、コマンドを指定しなければ `ros2 transport list` を実行します。Docker ホスト上の
ノードを観測するには、ホストのネットワーク名前空間と IPC 名前空間で、ノードと同じ
ディストリビューションのタグを使って実行します:

```
docker run --rm --net host --ipc host ghcr.io/atinfinity/fastdds_transport_viz:jazzy \
    ros2 transport list -v
```

`--net host` が無いとコンテナからはホスト上の何も発見できません。`--ipc host` が無いと
コンテナは自分専用の `/dev/shm` を持ちます。ペアの予測は出ますが、共有メモリの行は
`!shm-not-visible` を報告し、ホストではなくコンテナの `/dev/shm` を表示します。これが
動くのは Linux の Docker ホストだけです。Docker Desktop (macOS、Windows) のホスト
ネットワークはその VM のもので、ノードが動いているマシンのものではありません。コンテナや Pod のノードについては[コンテナと Kubernetes](containers.ja.md)を参照してください。

コンテナはまっさらな環境で起動するので、ノードが発見と RMW のために設定しているものは
`-e` で渡します。違いがあるとノードが見えなくなったり予測が変わったりします:

- `ROS_DOMAIN_ID`
- `RMW_IMPLEMENTATION` (イメージでは `rmw_fastrtps_cpp`。`rmw_fastrtps_dynamic_cpp` も
  入っています。Rolling には含まれなくなったので除く)
- `ROS_AUTOMATIC_DISCOVERY_RANGE` と `ROS_STATIC_PEERS` (Jazzy 以降)、
  `ROS_LOCALHOST_ONLY` (Humble)
- `ROS_DISCOVERY_SERVER`、`ROS2_EASY_MODE`
- `FASTDDS_DEFAULT_PROFILES_FILE` / `FASTRTPS_DEFAULT_PROFILES_FILE`。ファイルは同じパスに
  マウントします (`-v /path/profiles.xml:/path/profiles.xml:ro`)

[5 章](#5-see-it-in-the-browser) の web viewer は、ホストの `http://127.0.0.1:8765/` で開けます (コンテナは
ホストのネットワーク上にあるので、既定の `127.0.0.1` はホストのものです):

```
docker run --rm -it --net host --ipc host ghcr.io/atinfinity/fastdds_transport_viz:jazzy \
    ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1
```

コンテナ内のツールは root で動くため、その participant がホストの `/dev/shm` に作る SHM
ファイルは root の所有になります。止めるときは Ctrl-C を使います (そのための `-it`)。
コンテナを kill すると (`docker kill`、またはタイムアウトした `docker stop`)、残った
セグメントが `!shm-stale-files` として表示され、一般ユーザーには削除できません。同じ
ディストリビューションのイメージで削除してください。Humble と Jazzy (Fast DDS 2.x) の
`fastdds shm clean` が扱うのは `fastrtps_*` のファイルだけで、Lyrical (3.x) のものは
`fastdds_*` のファイルだけです:

```
docker run --rm --ipc host ghcr.io/atinfinity/fastdds_transport_viz:jazzy fastdds shm clean
```

### Docker: 開発用イメージ {#docker-development-image}

リポジトリには `compose.yaml` があり、開発用イメージ (`ros:jazzy`、または
`ROS_DISTRO=humble` / `lyrical` / `rolling`)、`/ws` にマウントしたリポジトリ、ホストの共有メモリが
ツールから見えるようにする `ipc: host` を定義しています:

```
docker compose build
docker compose run --rm dev bash
colcon build --symlink-install && source build/$ROS_DISTRO/install/setup.bash
```

このページの残りはそのシェルの中でも同じように動きます。コンテナはネットワーク名前空間が
別なので、同じコンテナ内のノードは観測できますが Docker ホスト上のノードは観測できません。
そのための `hostnet` サービスは [development.md](development.md#docker-environment) (英語)
を参照してください。

## 2. 最初の実行 {#2-first-run}

デモノードを 2 つ起動して見てみます:

```
ros2 run demo_nodes_cpp talker &
ros2 run demo_nodes_cpp listener &
ros2 transport list
```

```
TOPIC              PUBS  SUBS  TRANSPORT  VERDICT
/chatter           1     1     SHM x1     ok: shared memory
/parameter_events  2     2     SHM x4     ok
/rosout            2     0     -          no subscriber

details: -v  (pairs, types, reason codes; --explain says what they mean)
```

トピックごとに 1 行で、判定を言葉で示します。`/chatter` のサンプルは共有メモリを通っています。問題のあるトピックでは、
その行の下に問題と対処が出ます ([cli.ja.md](cli.ja.md#simple-and-detailed))。次に、同じノードを詳しく見ます:

```
ros2 transport list -v --explain --topic '^/chatter$'
```

```
TOPIC     TYPE                 PUBS  SUBS  TRANSPORT  LATENCY  HZ  LOSS  REASON
/chatter  std_msgs/msg/String  1     1     SHM x1     -        -   -     same-host-guid,datasharing-disabled-writer,type-unbounded,both-shm-locators
  /talker -> /listener                   SHM        -        -   -     same-host-guid,datasharing-disabled-writer,type-unbounded,both-shm-locators

shared memory: /dev/shm 2.62 MB used of 67.1 MB (64.5 MB free) | Fast DDS 2.56 MB in 4 segment(s), 7 port(s), 0 data-sharing histories
host: this network namespace over 3.5 s: UDP receive-buffer drops 0 (IPv6 0), send-buffer errors 0 (IPv6 0), failed IP reassemblies 0 (IPv6 0) | net.core.rmem_max 4194304 | sockets of 2 of 2 participant(s) checked

Reason codes:
  both-shm-locators
      Both endpoints announce a shared-memory locator ...
```

見えているもの:

- トピックごとに 1 行、(`-v` で) writer → reader のペアごとに 1 行。予測された transport と、
  その根拠の理由コード (`--explain` で説明を表示、`ros2 transport codes` で全コードを一覧)。
  `--explain` がなければ、端末には問題のコードだけが出ます ([cli.ja.md](cli.ja.md#the-reason-column))。
- `shared memory:` の行は、ツールが動いている環境の `/dev/shm` の状態です
  ([how-it-works.ja.md](how-it-works.ja.md#shared-memory-of-the-environment))。
- `host:` の行は、観測中にこのマシンのカーネルが数えたものです
  ([how-it-works.ja.md](how-it-works.ja.md#kernel-counters-of-the-host))。
- `discovery:` の行は、発見の対象の数と、`--stats` なら metatraffic の量です
  ([how-it-works.ja.md](how-it-works.ja.md#discovery-load))。

共有メモリを使えない 2 つ目の listener を作ると、判定が変わります:

```
FASTDDS_BUILTIN_TRANSPORTS=UDPv4 ros2 run demo_nodes_cpp listener &
ros2 transport list --topic '^/chatter$'
```

```
TOPIC     PUBS  SUBS  TRANSPORT         VERDICT
/chatter  1     2     SHM x1, UDPv4 x1  warning: 1 of 2 pairs
  ! /talker@local -> /listener@local: same host, but the reader has no shared
    memory transport (reader-no-shm-locator)
    fix: Enable SHM on the reader's participant: unset
      FASTDDS_BUILTIN_TRANSPORTS or set it to DEFAULT / LARGE_DATA (Fast DDS
      2.6.7+, 2.10.3+, 2.11.3+, 2.12.2+ or 2.13+), or add a SHM
      <transport_descriptor> to its XML participant profile.

details: -v  (pairs, types, reason codes; --explain says what they mean)
```

ここまで、観測対象のノードには何も要求していません。判定はどの Fast DDS participant も
広告する discovery データから求めています。

!!! note "ノードと同じ場所で実行する"
    discovery データは同じ DDS ドメインからしか見えず、共有メモリは同じ IPC 名前空間からしか
    見えません。観測するノードと同じ環境変数 (`ROS_DOMAIN_ID`、`FASTDDS_BUILTIN_TRANSPORTS`、
    XML プロファイル、Discovery Server の設定)、同じネットワーク/IPC 名前空間でツールを
    実行してください。[how-it-works.ja.md](how-it-works.ja.md#run-it-where-the-nodes-run) を参照。

## 3. 予測ではなく実測する (`--stats`) {#3-measure-instead-of-predict---stats}

予測は Fast DDS の statistics モジュールで確認できます。観測対象のノードは起動前に
環境変数で有効にしておく必要があります:

```
export FASTDDS_STATISTICS="RTPS_SENT_TOPIC;RTPS_LOST_TOPIC;HISTORY_LATENCY_TOPIC;PHYSICAL_DATA_TOPIC;DATA_COUNT_TOPIC;RESENT_DATAS_TOPIC;HEARTBEAT_COUNT_TOPIC;ACKNACK_COUNT_TOPIC;NACKFRAG_COUNT_TOPIC;GAP_COUNT_TOPIC"
# Humble と Jazzy (Fast DDS 2.x):
export FASTRTPS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/statistics.xml
# Lyrical 以降 (Fast DDS 3.x):
export FASTDDS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix fastdds_transport_viz)/share/fastdds_transport_viz/config/statistics.xml
ros2 run demo_nodes_cpp talker &
ros2 run demo_nodes_cpp listener &
ros2 transport list -v --stats
```

ペアの行の `LATENCY` 列にそのペアの write-to-notification
遅延 (平均。`--wide` は最大と実測のパケット `measured=SHM 47pkt 3.20 kB` も出します)、`HZ` 列に reader に届いた 1 秒あたりのサンプル数 (statistics の一部が失われて
下限になったときは `≥` 付き)、`LOSS` 列に欠落と再送が出ます。ホスト ID とプロセス id は、ノードの見分けに要るときだけ付きます。プロファイルファイルは statistics writer の
リソース制限を外すためのものです。トピックの説明と回避する落とし穴は
[statistics.ja.md](statistics.ja.md) を参照してください。

## 4. 見続ける {#4-keep-watching}

```
ros2 transport list --watch --stats --interval 2
```

2 秒ごとに再観測し、前のフレームからの変化に印を付けます (`+` 現れた、`~` 変わった、`-`
消えた)。キー: `q` 終了、`p` 一時停止、`d` simple/detailed の切り替え、`v` ペア表示、`e` 凡例、`a` 全トピックを種類ごとの見出し付きで (次に畳まずに、次にオフ)、`l` locator、`f` 対処 (`--advise`)。
端末に収まらない表は矢印キー、PgUp、PgDn、Home、End でスクロールします。`?` はヘルプです。

## 5. ブラウザで見る {#5-see-it-in-the-browser}

```
ros2 run fastdds_transport_viz transport_viz_web --stats --interval 1
# transport_viz_web: listening on http://127.0.0.1:8765/  (serving .../share/fastdds_transport_viz/web)
```

URL を開くと、ホストが列、ノードが箱、ペアが transport ごとに色分けされた矢印として
ライブで更新されます。`ros2 transport list --json > snapshot.json` で作った文書は、同じ
ページ (`web/index.html`) でオフラインでも開けます。[web-viewer.ja.md](web-viewer.ja.md) を
参照してください。

サーバは `127.0.0.1` でだけ待ち受けます。Docker 環境では、viewer のポートを公開してシェルを起動し、
コンテナ内ではすべてのアドレスで待ち受けると、ホストのブラウザから届きます:

```
docker compose run --rm --service-ports dev bash
ros2 run fastdds_transport_viz transport_viz_web --bind 0.0.0.0 --stats --interval 1
```

同じ `--bind 0.0.0.0` で、ノート PC からロボットを見ることもできます。

## 6. コマンドリファレンス {#6-command-reference}

すべてのコマンド (`list`、`diff`、`whatif`、`doctor`、`check`、`advise`、`codes`) の書式と終了コード、`list` のオプションは
[コマンドライン](cli.ja.md) にあります。

## うまくいかないときの最初の確認 {#first-checks-when-something-is-off}

`ros2 transport list --advise` は、使われている理由コードを解消するには何を変えるかを
ペアの下と凡例に出します (`fix reader-no-shm-locator: Enable SHM on the reader's
participant: unset FASTDDS_BUILTIN_TRANSPORTS ...`)。`ros2 transport codes` は全コードの対処を
一覧し、`ros2 transport advise` は設定そのもの (XML プロファイル、環境変数の行、コンテナの
オプション。[CLI リファレンス](cli.ja.md#advise-configuration-to-apply) 参照) を出します。[よくある落とし穴](pitfalls.ja.md) では、8 つの問題を症状から対処まで
順に説明しています。下の表は理由コードにならないものを扱います。

| 症状 | 確認すること |
|---|---|
| `ros2: error: argument Call ... invalid choice: 'transport'` | このシェルで `source install/setup.bash` (Docker イメージでは `build/$ROS_DISTRO/install/setup.bash`) したか。`fastdds_transport_viz_cli` が同じワークスペースでビルドされているか。 |
| `RMW is rmw_cyclonedds_cpp; this tool observes Fast DDS ...` (exit 1) | ツールは Fast DDS でしか動きません。ツールを実行するシェルで `RMW_IMPLEMENTATION=rmw_fastrtps_cpp` (または `rmw_fastrtps_dynamic_cpp`) を設定する (既定が Fast DDS の distro なら未設定でもよい)。 |
| トピックが 1 つも出ない | ノードと同じ `ROS_DOMAIN_ID` か。`ROS_AUTOMATIC_DISCOVERY_RANGE=OFF` は各 participant を自分だけに限定する。Discovery Server 使用時はツールにも同じ `ROS_DISCOVERY_SERVER` が必要 (自動で SUPER_CLIENT になる)。 |
| 別マシンのノードが出ない | 相手のマシンにマルチキャストで届くか、`ROS_STATIC_PEERS` に列挙するか、双方が Discovery Server を使う。複数のマシンのノードを 1 つの画面で見るには[複数のホスト](multiple-hosts.ja.md)を参照。 |
| `--stats` で `!stats-not-enabled-on-writer` | ノードが `FASTDDS_STATISTICS` 無しで起動された (変数はノードの起動前に設定する) か、その participant が SHM transport しか持たない。ツールの statistics reader は UDP か TCP で受信する。 |
| `!stats-samples-lost`、または `warning: ... statistics samples were lost` | statistics の一部がツールに届かず、配送が証明されているのに実測パケットの無いペアが 1 つ以上ある (`stats.pairs_delivered_unmeasured`)。実際には通信していても、ペアが `(unmeasured, delivered)` や `none(delivered)` と表示され得る。実測を失わせなかった損失は、この警告なしで `N sample(s) lost` とだけ出る。statistics を有効にするノードを減らすか、`FASTDDS_STATISTICS` を必要な別名に絞る (transport を見るだけなら `RTPS_SENT_TOPIC;RTPS_LOST_TOPIC` で足りる)。`--timeout` を延ばしても損失は減らず、より多く集めるだけ。`--json` では `stats.samples_lost` に数が出る。そのうち `stats.samples_lost_latency` は best-effort で受け取る `HISTORY_LATENCY` の分で、どのペアの実測も失わせないため警告には数えない。`stats.samples_lost_at_start` は reader がマッチする前の正常な分で、警告にはならない。 |
| `!shm-not-visible` | ノードが別の `/dev/shm` (別コンテナまたは別ホスト) を使っている。共有メモリの行はツールの環境だけを表す。 |
| `!udp-receive-buffer-overflow` | ノードの UDP ソケットの読み出しが遅く、カーネルがデータグラムを捨てた。[pitfalls.ja.md](pitfalls.ja.md#a-receive-buffer-that-overflows) 参照。 |
| `!socket-buffer-too-small` | ツールの環境のプロファイルが `net.core.rmem_max` や `wmem_max` より大きな UDP ソケットバッファを求めていて、カーネルはそれより小さくする。[pitfalls.ja.md](pitfalls.ja.md#a-receive-buffer-that-overflows) 参照。 |
| `!interface-whitelist-unknown` | ツールのプロファイルのインターフェースのホワイトリストのエントリが、このホストのどのインターフェースにも無く (書き間違い、まだ立ち上がっていないインターフェース、またはアドレスしか受け付けない Fast DDS 2.6 の Humble での名前)、Fast DDS はそれを省く。[pitfalls.ja.md](pitfalls.ja.md#an-interface-whitelist-entry-that-matches-nothing) 参照。 |
| `!udp-fragmentation-heavy` | `--stats` を付けたとき、このホストの writer が、経路の MTU で Linux が 8 個以上の IP フラグメントに分ける UDP データグラムを送っていて、フラグメントが 1 つ失われるとデータグラム全体が失われる。info のみ。[pitfalls.ja.md](pitfalls.ja.md#large-messages-over-a-lossy-link) 参照。 |
| `!multicast-unavailable` | ツールが別ホストをマルチキャストで探していて (`SIMPLE` discovery) 1 つも見えず、立ち上がっているネットワークインターフェース (ループバックを除く) のどれにも `MULTICAST` フラグが無い (トンネルや VPN のインターフェース、またはフラグを落としたもの)。兆候で、証明ではない。info のみ。`ROS_STATIC_PEERS` で相手のホストを指定するか Discovery Server を使う ([pitfalls.ja.md](pitfalls.ja.md#when-discovery-is-the-load))、または `ip link set <interface> multicast on`。 |
| `!discovery-participants-high` | `SIMPLE` discovery を使う participant が 40 以上あり、それぞれがほかのすべてを発見する。このツールの規模の検証で、測ったすべてのディストリビューションでツールの発見に 3 秒 (当時のタイムアウト。現在は 6 秒) より長くかかった最小の規模。兆候であって証明ではない。ノードを 1 つのプロセスにまとめるか、Discovery Server を使う ([pitfalls.ja.md](pitfalls.ja.md#when-discovery-is-the-load))。 |
| `!discovery-traffic-dominant` | `--stats` で、ノードが送った metatraffic (discovery) がそれ以外のすべての合計より多く、かつ 10 kB/s 以上。10 kB/s は、小さくて何も流れていないシステムでコードを付けないための下限で、選んだ値であり、測って決めた限界値ではない。通信の内訳を示す info であって、何かがおかしいという意味ではない (もともと送るデータが少ないシステムでは付いたままになる)。データがもっと流れているはずなら、届いていないものを探す。discovery を減らすなら participant を減らすか Discovery Server を使う ([pitfalls.ja.md](pitfalls.ja.md#when-discovery-is-the-load))。 |
| `!discovery-multicast-over-wifi` | このホストの `SIMPLE` の participant の discovery 用のソケットがこのホストの無線インターフェース (または、無線インターフェースがある状態ですべてのアドレス) にバインドされていて、ツール以外のプロセスが discovery のマルチキャストポートで待ち受けている。既定の設定の participant のアナウンスはマルチキャストで Wi-Fi に出ていき、Wi-Fi ではマルチキャストが遅いことや転送されないことがある。info で、兆候であって証明ではない。Wi-Fi が立ち上がっているホストでは、そのホストのネットワークでツールを動かすと既定の設定のシステムすべてに付き、discovery が動いているなら何も変わらない。リンクでは何も測っておらず、インターフェースが何であるかをカーネルが示さないときは付かない。discovery が動いているなら直すものはない。そうでなければ、1 台のホストなら `ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST`、ホスト間なら Discovery Server ([pitfalls.ja.md](pitfalls.ja.md#when-discovery-is-the-load))。 |
| `NONE` のペアに `!shm-ipc-namespace-split` | 2 つのノードのホスト id は同じだが `/dev/shm` が別 (ホストネットワークで IPC 名前空間が別) なので、Fast DDS が SHM や data-sharing を選んでも受信側には何も届かない。両方のコンテナに `ipc: host` を付けるか、片側の SHM (と data-sharing) を無効にする (`--advise` で対処を表示できる)。 |
| `!shm-stale-files` | クラッシュしたプロセスがセグメントを残している。`fastdds shm clean` で削除できる。 |
| 実際にはあるペアが表に出ない、または `warning: discovery was still in progress (...)` | ノードが endpoint を announce し終える前に観測が終わっている。観測は discovery イベントが `--quiet` 秒間ないと終わるが、大規模なシステムでは announce の合間にも無音になる。メッセージが示す値で取り直す (`--quiet 3 --timeout 10` から。`--stats` 付きなら `--quiet 3 --timeout 60`)。ただし、到達できない participant や endpoint を作らない participant は、長く待っても endpoint が無いままなので効果がない。メッセージが `had no endpoint discovered` の participant を数えているときは、メッセージ自身もそう書く。`--json` では `discovery.complete` が `false` になり、その文書は diff にかける価値がない。 |
| ツール自身がノードとして出る | 出ないはずです。自身のノード `/_transport_viz_<pid>` と participant は除外されます。出た場合は `--json` 出力を添えて issue を立ててください。 |

次は判定ルールを知る [仕組み](how-it-works.ja.md)、ツールを変更するなら
[Architecture](architecture.md) (英語) へ。
