# Glossary

| Term | Meaning |
|---|---|
| UDP | Network transport, `UDPv4` or `UDPv6`. UDPv4 is the default between hosts, and on one host when one side has no SHM. |
| SHM | The shared-memory transport of Fast DDS, through `/dev/shm`. Normally used on one host when [both sides announce it](how-it-works.md#decision-rules) and data-sharing does not apply. |
| data-sharing | Zero-copy delivery on one host, shown as `DATA_SHARING`: the reader maps the writer's history. [Off by default](data-sharing.md) in ROS 2. |
| pair | One writer (publisher) and one reader (subscription) of a topic. Each pair has its own transport and reasons. |
| locator | An [address](how-it-works.md#hosts-and-addresses) where a participant says it can be reached, such as `UDPv4 127.0.0.1:7411` or `SHM port 7415`. |
| reason code | A name for one fact behind a verdict, such as `reader-no-shm-locator`; warnings (`!…`) are codes too. [`--explain`](how-it-works.md#reason-codes) describes it; [Reason codes](reason-codes.md) lists all of them. |
| prediction / measurement | What Fast DDS should use, from discovery data / what was observed to be used, from its [statistics](statistics.md) with `--stats`. |
| simple / detailed | The two [views](cli.md#simple-and-detailed) of the table: a verdict per topic in words, the default / the types, rates and reason codes of every topic, `-v` or `--view detailed`. |
| `?` | After a transport: the confidence of the verdict is `likely`, not `certain`. [Its reason codes](how-it-works.md#reason-codes) say why. |
