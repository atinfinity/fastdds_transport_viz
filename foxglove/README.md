# Foxglove extension (work in progress)

A [Foxglove](https://foxglove.dev) extension that will show the pair table of fastdds_transport_viz
(the transport and the warnings of every writer/reader pair) from the `std_msgs/msg/String`
documents that `transport_viz --watch --publish` writes to `/transport_viz/document`, live or
from a bag ([#313](https://github.com/atinfinity/fastdds_transport_viz/issues/313)). It reads
the documents with the web viewer's own `web/model.js`. So far it has the adapter and a
placeholder panel.

Build it with Node.js 22.18 or later, in this directory:

```bash
npm ci
npm run typecheck && npm test
npm run package     # writes atinfinity.fastdds-transport-viz-foxglove-<version>.foxe
```
