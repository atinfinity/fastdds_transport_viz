# 用語集 {#glossary}

> 英語版が正です。この文書は 2026-12-01 時点の英語版に対応しています。

| 用語 | 意味 |
|---|---|
| UDP | ネットワークの transport。`UDPv4` または `UDPv6`。UDPv4 は、ホスト間と、同一ホストで片方に SHM が無い場合の既定です。 |
| SHM | Fast DDS の共有メモリ transport。`/dev/shm` を使います。同一ホストで [両方が広告し](how-it-works.ja.md#decision-rules)、data-sharing にならないとき、通常はこれが使われます。 |
| data-sharing | 同一ホストでの zero-copy 配送。`DATA_SHARING` と表示します。reader が writer の履歴をマップします。ROS 2 では [既定で無効](data-sharing.ja.md) です。 |
| ペア (pair) | トピックの writer (publisher) 1 つと reader (subscription) 1 つの組。transport と理由はペアごとに付きます。 |
| locator | participant が受信先として広告する [アドレス](how-it-works.ja.md#hosts-and-addresses)。例: `UDPv4 127.0.0.1:7411`、`SHM port 7415`。 |
| 理由コード | 判定の根拠 1 つに付けた名前。例: `reader-no-shm-locator`。警告 (`!…`) もコードです。説明は [`--explain`](how-it-works.ja.md#reason-codes) で出ます。[全コードの一覧](reason-codes.ja.md)もあります。 |
| 予測 / 実測 | discovery データから求めた、Fast DDS が使うはずの transport / `--stats` の [statistics](statistics.ja.md) から得た、実際に使われたと観測した transport。 |
| simple / detailed | 表の 2 つの[表示](cli.ja.md#simple-and-detailed)。トピックごとの判定を言葉で示す既定の表示 / すべてのトピックの型、レート、理由コードを示す表示 (`-v` または `--view detailed`)。 |
| `?` | transport の後ろに付き、判定の確度 (confidence) が `certain` ではなく `likely` であることを示します。理由は [理由コード](how-it-works.ja.md#reason-codes) で分かります。 |
