# Foxglove extension (work in progress)

A [Foxglove](https://foxglove.dev) extension with one panel, **Transport Viz**: the pair table
of fastdds_transport_viz (the transport and the warnings of every writer/reader pair) from the
`std_msgs/msg/String` documents that `transport_viz --watch --publish` writes to
`/transport_viz/document`, live or from a bag
([#313](https://github.com/atinfinity/fastdds_transport_viz/issues/313)). It reads the
documents with the web viewer's own `web/model.js`. How to publish the documents, install the
`.foxe` of a release and use the panel: [docs/foxglove.md](../docs/foxglove.md).

The panel shows the latest document of the current frame: one row per pair with its topic,
writer and reader nodes, transport, confidence, measured traffic, verdict and warnings (the
findings are the tooltip of the warnings). Internal topics are hidden until you clear **Hide
internal topics**: `/parameter_events`, `/rosout` and the folded buffer companion topics, whose
counters are already in their parent's pairs. The topic is a panel setting, chosen from the
String topics of the data source, for a document topic renamed with `--ros-args -r`. A message
that is not a document shows why.

Build it with Node.js 22.18 or later, in this directory:

```bash
npm ci
npm run typecheck
npm run package     # writes atinfinity.fastdds-transport-viz-foxglove-<version>.foxe
npm test            # the panel's tests need dist/extension.js and Chrome, or they skip
```

The panel's tests run the built `dist/extension.js` in headless Chrome with a fake panel
context, through `web/test/cdp.js` (set `$CHROME` if Chrome is not on the `PATH`).
