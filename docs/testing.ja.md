# テストでトランスポートを検証する {#asserting-transports-in-tests}

> 英語版が正です。この文書は 2026-12-11 時点の英語版に対応しています。

`fastdds_transport_viz_cli.testing` を使うと、unittest、pytest、`launch_testing` のテストから、
動いているシステムの各ペアがどの Fast DDS トランスポートを使うかを、
[`ros2 transport check`](cli.ja.md#check-a-policy-of-expected-transports) と同じやり方で検証できます。
`transport_viz check --json` (または `doctor --json`) を実行し、その答えを例外に変えます。
判定は Python ではなくバイナリが行うので、テストと `check` を回す CI の結果は一致します。
標準ライブラリとパッケージの `api` モジュールにしか依存せず、pytest プラグインも
`package.xml` の新しい依存もありません。

```python
from fastdds_transport_viz_cli.testing import assert_no_problems
from fastdds_transport_viz_cli.testing import assert_transport

assert_transport('/chatter', 'SHM')
assert_no_problems(allow_warnings=True)
```

talker と listener を起動する完全な launch テストは
`src/fastdds_transport_viz_cli/test/test_testing_live.py` です。

## 関数 {#functions}

| 関数 | 検証すること |
|---|---|
| `assert_transport(topic, transport, *, node=None, min_pairs=None, **run)` | トピック (完全一致の名前) のすべてのペアが `transport` (文字列、または許す値のリスト) を使う。`node` はノードの正規表現、`min_pairs` はペア数の下限 |
| `assert_policy(policy, **run)` | `policy` のすべてのルールが成り立つ。`{"rules": [...]}` の dict (`expect_version` は補われます) か、`--expect` と同じポリシーファイルのパス |
| `check(policy, **run)` | 何も検証せず、`CheckResult` (`ok`、`violations`、`pairs`、`rules_total`、`discovery_complete`、`document`) を返す |
| `assert_no_problems(*, allow_warnings=False, ignore_codes=(), **run)` | `doctor` がエラーを、`allow_warnings` でなければ警告も見つけない。`ignore_codes` のコードは除く |

検証する関数は、成り立てば結果を返します。`CheckResult.discovery_complete` は `True`、`False`、またはバイナリが判断できないとき (`ros_discovery_info` のないシステム。`show_all` での素の DDS トピックなど) の `None` で、未完了として扱うのは `False` だけです。`run` のオプションは次のとおりです。

| オプション | 意味 |
|---|---|
| `domain`、`timeout`、`stats`、`show_all` | `ros2 transport check` のオプション (`show_all` は `--all`) |
| `document` | 観測せずに調べる保存済みの `--json` ファイル。再実行しません。`domain`、`timeout`、`stats` と一緒に渡すとバイナリが拒否します (終了コード 3、つまり `TransportToolError`) |
| `wait` | システムの起動中に再実行する秒数 (既定 20) |
| `binary`、`env` | 実行する `transport_viz` (既定は `TRANSPORT_VIZ_BINARY`、パッケージ、`PATH` の順) と、それに渡す環境変数。`env` の `RMW_IMPLEMENTATION` と `TRANSPORT_VIZ_BINARY` は、RMW の確認とバイナリの探索にも効きます |

## 失敗の種類 {#failures}

テストの失敗と、道具が答えられないことは区別されます。

| 起きたこと | バイナリの終了コード | 送出されるもの |
|---|---|---|
| すべてのルールが成り立つ、または `doctor` が何も (info だけも) 見つけない | 0 | なし |
| 違反がある、`doctor` が警告 (1) またはエラー (2) を見つけた | 1 (`check`、`doctor` の警告)、2 (`doctor` のエラー) | `AssertionError` |
| 使い方・ポリシーの誤り、バイナリがない、別の RMW、タイムアウト、JSON でない出力 | 3、またはなし | `testing.TransportToolError` (`RuntimeError`) |

`AssertionError` のメッセージは違反の数で始まり、違反ごとに 1 行、ルール、トピック、ノード、期待した値と
見つけた値を示します。`TransportToolError` のメッセージには、コマンド行、終了コード、標準エラー出力の末尾が入ります。

## システムの起動を待つ {#waiting-for-the-system}

launch の直後は、すべてのノードがまだ発見されていません。`document` を指定しないとき、`no-match` と
`min-pairs` の違反だけで失敗した check、または発見が完了していない check は、各実行の 1 秒後に、`wait` 秒が過ぎるまで
再実行されます。1 回の実行は観測 1 回分 (既定 6 秒、`stats` では 30 秒) なので、最後の実行は `wait` を過ぎて終わることがあります。期待と違う `transport` など、ほかの違反はすぐに失敗するので、否定的な結果は遅れません。
1 回だけ実行するには `wait=0` を指定します。

## RMW {#rmw}

このツールは Fast DDS を観測します。`RMW_IMPLEMENTATION` が `rmw_fastrtps_cpp` と
`rmw_fastrtps_dynamic_cpp` 以外のときは、関数は実行せずに `TransportToolError` を送出します。
`test_testing_live.py` がノードに対して行っているように、テストの環境で設定してください。
