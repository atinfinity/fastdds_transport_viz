# JSON 文書とスキーマ {#json-documents-and-schema}

> 英語版が正です。この文書は 2026-12-13 時点の英語版に対応しています。

このページは、ツールが出す JSON 文書の契約をまとめたものです。

## 文書 {#documents}

| 文書 | 内容 |
|---|---|
| `transport_viz --json` | `schema_version`、`schema/transport_viz.schema.json` ([JSON スキーマ](#json-schema)) |
| `--watch --json`、`--record` | 1 行に 1 文書 (JSON Lines) ([ストリーム](#watch-json-stream)) |
| `diff --json` | `changes` ([diff](cli.ja.md#diff-compare-two-documents)) |
| `advise --json` | `advise_version`、`schema/transport_viz_advise.schema.json` ([advise](cli.ja.md#advise-configuration-to-apply)) |
| `transport_viz_hosts` | `merged_schema_version`、`schema/transport_viz_hosts.schema.json` ([transport_viz_hosts](cli.ja.md#transport_viz_hosts-the-documents-of-several-hosts-as-one)) |
| `agent` オブジェクト | `/latest.json` と `/events` の文書のルート ([agent オブジェクトと時刻ヘッダ](server.ja.md#agent-and-clock-header)) |

## JSON スキーマ {#json-schema}

`schema/transport_viz.schema.json` (JSON Schema 2020-12) が viewer の依存する契約です。必須キーと
列挙値を列挙し、未知のキーは許容するので、ツールは `schema_version` を上げずにフィールドを追加
できます。互換性の無い変更では番号を上げます。サンプル文書とライブの `--json` 出力は `colcon test`
でスキーマ検証されます (`test_json_schema` と `test_json_schema_live.py`、`python3-jsonschema` 使用)。

`observed_at_ns` ([#319](https://github.com/atinfinity/fastdds_transport_viz/issues/319)) は `observed_at` の時刻を Unix
エポック (UTC) からのナノ秒で表したもので、`observed_at` はその秒の部分です。それより前の版の文書には
ありません。値は 2^53 を超えるので、double にして読むもの (JavaScript や 1.7 より前の jq) では最大
128 ns 丸められます (2043 年まで)。viewer はこの値を使いません。

## `--watch --json` のストリーム {#watch-json-stream}

`transport_viz --watch --json` 自体は 1 行に 1 つのコンパクトな文書 (JSON Lines) を出力するので、
他のプログラムからも同じストリームを読めます。その文書の `changes` オブジェクトは
`transport_viz diff --json before.json after.json` が出すものと同じです
([cli.ja.md](cli.ja.md#diff-compare-two-documents) 参照)。viewer は
どちらの場合もそれを強調表示します ([2 つの文書の比較](web-viewer.ja.md#comparing-two-documents))。
