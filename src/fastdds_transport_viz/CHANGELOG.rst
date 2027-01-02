^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package fastdds_transport_viz
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

3.1.1 (2027-01-02)
------------------
* Under DDS Security, a run that ended before the tool had authenticated its own ROS node, as over a
  slow link, showed the nodes of the tool's host on another host. Their shared-memory locator now
  tells the tool's host. The docs say to give a run more time over such a link, and
  ``docs/verification-log.md`` has a test between two physical hosts (#651).

3.1.0 (2027-01-02)
------------------
* Under DDS Security, a pair on other hosts whose endpoints share only some addresses is ``likely``
  with ``host-inferred-from-addresses`` also when the host of one of them is known, for example from
  a node without security; it was ``certain`` ``different-host``. The notes about a missing enclave
  name the one given with ``--ros-args --enclave``, and with ``--publish`` the topic it needs to
  publish (#651).
* ``--stats`` under DDS Security: ``docs/statistics.md`` and ``.ja.md`` say which topics the
  permissions of the nodes and the tool must allow and how to sign them again, and that nodes with
  ``FASTDDS_STATISTICS`` crash on Jazzy, and on Lyrical before Fast DDS 3.6.3, without them. When
  the tool cannot start with security on, its note names the topics it needs. The metatraffic a
  secured participant of another host sent to its own loopback is no longer matched with the
  participants of the tool's host (#650).
* The tool observes a graph under DDS Security (SROS 2): with the ``ROS_SECURITY_*`` variables and an
  enclave of its own in the nodes' keystore it shows their endpoints and transports. Without
  credentials a warning says why the endpoints are missing, and with credentials a note says so when
  no other participant was seen. ``list`` ends with a message and exit status 1 instead of aborting
  when it cannot start, as with an enclave that is not in the keystore and
  ``ROS_SECURITY_STRATEGY=Enforce``. On Humble with ``rmw_fastrtps_dynamic_cpp``, where a process
  that matched a secured peer crashes at exit, it ends with the status of the run (#649).
* With DDS Security on, the host of a participant comes from its SHM locator or its addresses, not
  from the GUID prefix, which then is a hash of the certificate's subject name: two enclaves on one
  host were shown as two hosts, and one enclave on two hosts as one. A pair told apart by part of
  its addresses only is ``likely`` with the new reason ``host-inferred-from-addresses``.
  ``transport_viz_hosts`` takes the host of a participant from the agent on that host (#648).
* The README recording and the web viewer, rqt and Fast DDS Monitor screenshots in the docs (and
  ``.ja.md``) have numbered marks, and the text says what to look at.
* The transport benchmark results in ``docs/verification-log.md`` and
  ``docs/data/benchmark/jazzy.json.gz`` are from a re-run on a quiet host (2026-12-18, the other
  cores at most 0.23 in every repeat), so no cell is marked †. The p99 tails at 64 KiB and 1 MiB
  are gone; one repeat at 4 MiB still has one. The numbers that the READMEs and ``docs/index.md``
  (and ``.ja.md``) quote move by a few percent (#625).
* ``docs/comparison.md`` and ``.ja.md``: the paragraph on the Fast DDS Monitor's empty ``RTPS_SENT``
  counts links the upstream report eProsima/Fast-DDS-statistics-backend#328 (#638).
* ``docs/comparison.md`` and ``.ja.md``: why the Fast DDS Monitor shows no RTPS packets or bytes.
  Its release build leaves them out of the chart dialog, and its statistics backend 2.5.0 drops
  every ``RTPS_SENT`` sample (looked up as the participant's metatraffic DataWriter), as a run of the
  backend alone showed (``tools/probes/p638``); recorded in the verification log (#638).
* The READMEs and ``docs/index.md`` (and ``.ja.md``) quote only benchmark cells the verification log
  does not mark as disturbed (†), word the UDPv4-versus-SHM gap as the log does (about 1.3x at
  1 MiB), and say that data-sharing needs a bounded message type (#625).
* ``docs/comparison.md`` and ``.ja.md``: a new section, "What the other tools showed", has three
  Fast DDS Monitor screenshots and the ros2_tracing output of the runs of #626.
* ``docs/comparison.md`` and ``.ja.md``: the Fast DDS Monitor and ros2_tracing rows come from runs
  against the ``demo_nodes_cpp`` talker and listener on SHM and UDPv4 (Monitor 4.2.0, tracetools
  8.2.6), recorded in the verification log, instead of from their documentation (#626).
* ``docs/statistics.md`` and ``.ja.md``: the ``RTPS_LOST`` bullet on multicast destinations links
  the upstream report eProsima/Fast-DDS#6710 of the per-socket sequence stamping measured in
  #130 (#198).

3.0.3 (2026-12-17)
------------------
* The package builds without warnings on GCC 13 (``-Wdangling-reference``,
  ``-Wmissing-field-initializers``), and the test ``FakeShmDir.CleanDirectoryHasNoWarnings`` no
  longer depends on the free space of the host's ``/tmp``: on a build agent with a nearly full
  ``/tmp`` it failed on ``shm-nearly-full`` (#630). The tool's output is unchanged.
* The READMEs and ``docs/index.md`` (and ``.ja.md``) say that ``rmw_fastrtps_cpp`` is the default
  RMW of Humble, Jazzy, Lyrical and Rolling, so the tool applies unless ``RMW_IMPLEMENTATION``
  selects another RMW (#624).

3.0.2 (2026-12-17)
------------------
* ``docs/statistics.md`` and ``.ja.md``: the stalled-counters pitfall says that the built-in
  pull-mode statistics writer QoS paces delivery at the 3 s heartbeat on 2.14 as well, that a
  larger history depth does not help, and links the upstream discussion
  eProsima/Fast-DDS#6703 (#157).
* ``docs/how-it-works.md`` and ``.ja.md``: the Easy Mode bullet gives the right cause for a
  topic that a host without a node on it cannot see (servers relay another host's endpoints
  only to clients with an endpoint of the same topic; it is not type resolution) and links
  the upstream reports eProsima/Fast-DDS#6346 and ros2/rmw_fastrtps#1003 (#100).
* The JSON ``participants[].shm_ports[].lock`` of a number held in the tool's IPC namespace
  reads ``held`` when the same ``/dev/shm`` also holds a file of that number under the other
  Fast DDS major version's prefix (``fastrtps_port<N>`` next to ``fastdds_port<N>``), such as
  one a participant of that version left behind; it read ``absent`` or ``stale`` when that file
  came last in the directory listing (#618). Verdicts were not affected.

3.0.1 (2026-12-15)
------------------
* The tests declare ``ros2run``, ``ros2topic`` and ``ros_environment`` as test dependencies
  (#609): the ROS build farm installs only what a package declares, and there the launch tests
  found no ``ros2 run`` and the tests no ``ROS_DISTRO``.
* Two nodes in the tool's IPC namespace that announce the same SHM port number are no longer
  reported ``NONE`` with ``shm-ipc-namespace-split`` (#616): a Fast DDS release removes the lock
  file another participant holds, and the next participant takes the same number. When the SHM
  ports of both participants are open in the tool's namespace and both participants' processes
  (found by the pid in the GUID prefix and another of their ports) hold the shared number's
  lock there, by name or through a removed lock file, ``shm-port-collision`` is not counted;
  this needs the nodes' processes in the tool's PID namespace and readable by it. Such a
  number also proves the participant's namespace when it is an endpoint's port, not only the
  ``ros_discovery_info`` reader's. The
  JSON ``participants[].shm_ports[]`` entry of such a number carries ``"held_twice": true``.

3.0.0 (2026-12-13)
------------------
* The package ``rqt_transport_viz`` is renamed to ``rqt_fastdds_transport_viz`` (#606), as the
  rosdistro review asked: the panel covers Fast DDS only. This breaks its public API: the Python
  module, the plugin type ``rqt_fastdds_transport_viz.plugin.TransportPlugin`` and the executable
  (``ros2 run rqt_fastdds_transport_viz rqt_fastdds_transport_viz``) use the new name, and a saved
  perspective that has the panel no longer finds it: add the panel again. The panel itself, its
  label ``Fast DDS Transports`` and its settings are unchanged. A source build must remove
  ``build/rqt_transport_viz`` and ``install/rqt_transport_viz`` once, or rqt lists the panel twice.
* A one-shot run whose ``--topic`` matches no topic prints ``note: no topic matches '<regex>'`` on
  stderr (#600); stdout and the exit status are as before, and ``--watch`` prints no note.

2.12.0 (2026-12-13)
-------------------
* Foxglove panel: the Transport column shows a pill in the colour of the web viewer (white text on
  the ``--f-*`` fills, the same in both themes); a ``likely`` pair gets a dashed outline and a
  ``?`` after the name.
* Web viewer Merged view: a flag badge such as ``one-sided`` stays on one line instead of wrapping
  inside a narrow Flags column.
* ``transport_viz_hosts`` serves ``/hosts/<id>/events`` (#587): Server-Sent Events of one agent's
  document, as in ``/hosts/<id>/latest.json``, sent on connect and again only when that agent's
  document changed, with a ``status`` event when the agent turns stale, unreachable or
  incompatible (the stream stays open) and ``ended`` on shutdown; the 404 of ``/latest.json`` and
  ``/events`` points to the ``/hosts/<id>/`` routes.
* The Foxglove panel and ``rqt_transport_viz`` open one host of a merge server (#587): a Server
  URL ``http://<merge>/hosts/<id>/`` reads that host's ``/events``, a merged document says which
  hosts it has and the URL of one host (not an empty table), a ``stale`` or ``unreachable`` status
  is a warning that keeps the last document (only ``ended`` ends the stream), and a 404 for a host
  is retried until the merge server has polled it. Read from ``/merged/events``, the merged
  document names ``http://<merge>/hosts/<id>/`` too.
* Web viewer Problems tab and junction sample (#566): a document written before severities lists
  only its warnings until the ``reason`` kind is ticked, so normal reasons such as
  ``both-shm-locators`` are no longer shown as problems; ``web/sample/junction.json`` no longer says
  that no packet was seen on a pair with 12 measured packets.
* Web viewer graph legibility (#566): the pair and topic counts in the header and the transport
  filter counts follow the view (the topic, node and internal-topic filters, and changes only in a
  comparison), an unmatched endpoint count has its own muted line on the node, the transport badges and
  pills use white text on darker fills (WCAG AA contrast, a likely one keeps a dashed outline; the warning and kind badges and the text of the selected row meet it too, and a selection fades
  only the shapes of the rest, not their text), edge labels no longer overlap each other, junction
  names or nodes (labels that collide are spread up and down around where they belong), and the fit
  on load leaves room for the legend.
* Fix the web viewer on narrow screens (#566): the detail pane is collapsed while nothing is selected
  and, on screens below 900 px, shares the height with the view once something is selected, so the
  graph and the table keep the full width; the selected row is kept in view, and the Transport and
  Verdict columns of the table come right after Topic.
* Reason codes page (#566): ``docs/reason-codes.md`` lists every code of the table with its description,
  remedy and severity. It is generated by ``ReasonCodesPage.ListsEveryCodeOfTheTable`` (run with
  ``FTV_UPDATE_DOCS=1`` to rewrite it), which fails when the page and the table differ.
* Keyboard and screen reader access in the web viewer (#566): the tabs are a tablist moved with
  Left, Right, Home and End, the Pairs rows and the graph's arrows, nodes and junctions take focus and
  open their panel on Enter or Space with a visible focus ring, and a screen reader hears the topic and
  pair counts when they change.
* Web viewer empty state and load errors (#566): opened with no ``?src=``, ``?sample=`` or ``?live=``
  the page is empty, with Open…, Load sample and a drop hint, instead of showing the sample as if it
  were the reader's own capture (``?sample=1`` opens it, with a SAMPLE chip). A failed load is
  shown in a box above the graph with the real cause: the HTTP status, invalid JSON, or the
  ``file://`` limit only when the page is on ``file://``.
* Fix the web viewer graph not marking a pair whose verdict is a warning or an error (#566): an
  edge, a junction spoke and the red mark now follow the verdict that Table and Problems show, so a
  pair warned only by a reason-code severity gets the warning halo too; the halo is darker and wider.
  A document without severities follows the same verdict (a NONE pair now gets the error halo).
* Web viewer Problems pill and live motion (#563): the Problems tab pill shows ``errors · warnings``
  in red (any error) or yellow (warnings only), a problems summary in the header opens the tab, and in
  live mode the rows and edges changed by the newest frame light up briefly and the pill blinks when
  the count grows; the motion stops under the OS reduced-motion setting.
* Merged view in the web viewer (#558, part of #539): ``transport_viz_hosts`` serves the viewer
  (``http://127.0.0.1:8766/?live=merged``), and a merged document opens by ``?src=`` or Open….
  A band shows each host's state (``connected``, ``stale``, ``unreachable``) and clock offset; the
  Merged tab lists the pairs with ``seen_by`` and the ``views-disagree``, ``one-sided`` and
  ``ambiguous`` flags, a row opens what each host saw, and a host chip shows that host's document in
  Graph, Table and Problems.
* Exit hardening (#559): the discovery participant's listener is detached before the participant is
  deleted, and a failed ``set_listener``/``delete_*`` call at exit (discovery, statistics and
  ``ros_discovery_info`` observers) prints one ``warning:`` line on stderr instead of passing
  silently. This does not fix the rare SIGSEGV at exit (7 in 2000 runs of ``--timeout 0.3`` under
  load on arm64 before, 2 in 2000 after): it happens in a Fast DDS 3.x TypeLookup thread while a
  participant is deleted, after the output was written; see the next item.
* Fix the rare exit status 139 (245 through ``ros2 run``; SIGSEGV) after complete output on
  Fast DDS 3.x before 3.6.3 (3.2.x: before 3.2.6) (#559): deleting a participant there can
  SIGSEGV in a TypeLookup thread (fixed upstream by eProsima/Fast-DDS@3b4966787c). After the output is flushed, a SIGSEGV of the
  teardown ends the process with the run's own status and a ``warning:`` line on stderr.
* ``transport_viz_web`` stops cleanly on SIGINT, SIGTERM and SIGHUP (part of #559): the handler
  asks the server to shut down instead of raising, which Python could drop inside a weakref
  callback and leave the server running; a stop by signal exits 0 without the ``stream ended`` line.
* ``transport_viz doctor``/``check``/``advise`` interrupted by a signal while the node is being
  created say ``interrupted before the observation ended`` with the error in parentheses (exit
  status 3) instead of the bare rcl error (part of #559).
* Tests (part of #559): the ``advise``, ``diff``, ``datasharing_stats`` and ``host_overflow`` launch
  tests wait up to 60 s each time instead of a fixed number of tries, and their ``TIMEOUT`` holds
  every wait (``advise`` and ``diff`` 300 s, ``host_overflow`` 180 s).
* ``transport_viz_hosts`` serves the merge (part of #539): without ``--json`` it keeps running and answers
  ``/merged.json``, ``/merged/events`` (Server-Sent Events) and ``/hosts/<id>/latest.json`` on
  ``--bind``/``--port`` (default 127.0.0.1:8766), polling each agent every ``--poll`` seconds (default 1).
  A host is ``connected``, ``stale`` (GETs work but the document has not advanced for 3 x the interval
  between documents; still merged) or ``unreachable`` (no document, or GETs failing for more than 3 x that
  interval; the document is dropped). A ``--bind`` that
  is not loopback prints a warning; there is no viewer yet, so ``/`` is 404.
* ``transport_viz_hosts`` (#556, part of #539): ``transport_viz_hosts --agent http://HOST:8765 --agent ... --json``
  fetches ``/latest.json`` from the ``transport_viz_web`` of several hosts and prints one merged document
  (``hosts``, ``participants`` with ownership, ``pairs`` with ``views`` and ``flags``, ``warnings``) with
  its own schema ``schema/transport_viz_hosts.schema.json`` (``merged_schema_version`` 1). Exit status 0 if
  an agent answered with a document (also an incompatible one), 1 if none did, 2 for bad arguments
  (a repeated ``--agent`` too). ``--timeout`` also bounds the sampling of one agent.
* ``transport_viz_web`` for several hosts (#552, part of #539): ``/latest.json`` answers with
  ``X-Transport-Viz-Time-Ns`` (the host's ``time.time_ns()``), every document of ``/latest.json``
  and ``/events`` has an ``agent`` object (``name``, ``boot_id``; ``--agent-name`` sets the name),
  and a ``--bind`` that is not a loopback address prints a warning. The schema has the optional
  ``agent`` property (``schema_version`` stays 1); ``--record`` files are unchanged.
* A transport benchmark by message size (#538): ``scripts/transport_benchmark.py`` (not part of CI)
  runs UDPv4, SHM, data-sharing and data-sharing with a loaned message at 1 KiB, 64 KiB, 1 MiB and
  4 MiB, checks with the tool that each cell used the transport it intended, and
  ``scripts/benchmark_report.py`` turns the data into p50, p99 and CPU-per-message tables, marking
  cells below 99 % received and cells with a repeat on a busy host. The Jazzy results are in
  ``docs/verification-log.md`` ("Transport benchmark results"). No change to the tool itself.
* The multi-host design (``docs/multi-host-design.md``, #539) records the checks on a PC and a
  Jetson and the decisions on its open questions. No change to the tool itself.
* ``docs/how-it-works.md`` and ``.ja.md`` have seven diagrams (#546): an overview, the decision
  rules, the GUID prefix, services and actions as DDS topics, the 3.5 s lower bound, split IPC
  namespaces and what is in ``/dev/shm``. No change to the tool itself.
* ``docs/statistics.md``, ``pitfalls.md`` and ``data-sharing.md`` and their ``.ja.md`` have
  three diagrams (#546): the statistics topics and what they feed, the pitfalls by symptom
  and the confidence of a data-sharing verdict. No change to the tool itself.
* ``docs/cli.md``, ``web-viewer.md`` and ``getting-started.md`` and their ``.ja.md`` have one
  diagram each (#546): how the subcommands relate through the ``--json`` document, the live mode
  of the web viewer and the five steps of getting started; ``docs/multi-host-design.md`` draws its
  overview as Mermaid. No change to the tool itself.
* ``docs/development.md`` has three diagrams (#546): the namespaces of three multi-container
  scenarios, the two builds of the documentation site and the order of the release steps. No
  change to the tool itself.
* ``docs/how-it-works.md``, ``pitfalls.md`` and ``data-sharing.md`` and their ``.ja.md`` have
  three hand-drawn SVG illustrations (#546, ``docs/images/*.svg`` and ``*.ja.svg``): split IPC
  namespaces (replacing the Mermaid diagram), the containers without a shared IPC namespace and
  the data-sharing delivery. No change to the tool itself.

2.11.0 (2026-12-11)
-------------------
* The web viewer hides the arrow labels, transport pills and junction names when zoomed out below 60 %, so a
  large graph stays readable; the selected or hovered arrow or junction keeps its labels
  (docs/web-viewer.md and .ja.md).
* The web viewer marks a warning in amber, like its yellow card, and an error in red: the ``!`` badge is an
  amber triangle for a warning and stays the red square for an error, the edge halo, the matrix cell frame
  and the junction halo follow, and the legend names "warning" and "error"
  (``docs/web-viewer.md`` and ``.ja.md``).
* A topic with three or more endpoints is drawn through one junction when that takes fewer arrows than one per pair (for example 2 publishers x 3 subscribers); otherwise it keeps one arrow per pair.
  The junction is a dot with the topic name once and one spoke per node, role and transport, carrying the transport pill, an arrowhead only toward the readers; a click on it selects all pairs of the topic and a warning shows on it. Not used inside a collapsed dense process frame or in the matrix
  (``docs/web-viewer.md`` and ``.ja.md``, sample ``web/sample/junction.json``).

2.10.0 (2026-12-11)
-------------------
* A ``CITATION.cff`` at the repository root (its version follows the release), and a Roadmap
  summary in the README and ``README.ja.md``. No change to the tool itself.
* ``fastdds_transport_viz_cli.testing`` adds ``assert_transport``, ``assert_policy``, ``check`` and
  ``assert_no_problems`` for unittest, pytest and launch_testing: they run ``transport_viz check`` /
  ``doctor`` with ``--json`` (the verdict is the binary's, not Python's), run again while the system
  starts and tell a failed assertion from a tool that cannot answer (``docs/testing.md`` and ``.ja.md``).
* The docs have a section on Docker and Kubernetes configurations (``docs/how-it-works.md`` and
  ``.ja.md``, linked from ``docs/pitfalls.md``): one container, ``--ipc=host``, ``container:``
  network and IPC namespaces and the ``host`` modes, with the transport measured with Docker (the
  reason code for all but ``--ipc=host`` on a bridge; two rows are from earlier runs, one on arm64);
  the Kubernetes rows are predicted from them, not run. No change to the tool itself.
* The comparison page (``docs/comparison.md`` and ``.ja.md``) adds ros2_tracing: it answers callback
  durations, time between callbacks and message age and size from LTTng tracepoints in rclcpp / rcl /
  rmw, and does not see inside Fast DDS or which transport carried a message. No change to the tool
  itself.
* The docs say that rclcpp intra-process communication (``use_intra_process_comms``) is not seen:
  the tool's ``intra-process`` is Fast DDS delivery inside one process, and such a pair looks the
  same with the rclcpp feature on and off, measured on Jazzy (README, ``docs/how-it-works.md``,
  ``docs/limitations.md`` and ``.ja.md``). No change to the tool itself.
* Web viewer: the panel of an arrow or bundle with a multicast locator says it is
  sent once on the wire but counted in full on every arrow and bundle that reaches a reader of the
  group, so the widths can add up to more than the wire traffic (#508). The counting is unchanged.
* Web viewer: the label of an arrow that enters a process frame from the side no longer covers the
  frame's label or its matrix | lines switch; it is lifted above the frame (#519).
* A troubleshooting page, ``docs/troubleshooting.md`` (and ``.ja.md``), from what the tool prints to
  the reason codes and the section that deals with them (#521); a test checks that every code of
  ``ros2 transport codes`` is on both pages. No change to the tool itself.
* Web viewer: with ``?inside=show``, folding one process no longer folds the dense processes
  that appear in a later document or live frame; they open expanded, and the process you folded
  stays folded (#506).
* The README shows the before/after example as a GIF of a terminal (#517):
  ``scripts/render_readme_gif.sh`` captures the real output of the example from the published
  image run with ``--network none`` and renders ``docs/images/readme-before-after.gif``. No change
  to the tool itself.
* Web viewer and Foxglove panel: "hide ROS internal topics" also hides ``/bond`` (the
  lifecycle heartbeat, a full mesh between managed nodes) (#509). With it on, the Nav2
  capture's ``pid 72`` has 30 arrows inside and is drawn as usual.
* The web viewer offers the ``matrix | lines`` switch on the frame of every process with 2 or
  more nodes, not only on the dense ones (#516). A dense process still opens as a matrix
  (``?inside=lines|show`` opens it as lines); any other process opens as lines and the switch
  turns it into a matrix, its label reading ``<label> · N node pairs`` with the matrix widened so
  the label fits (in lines mode a long process label is cut with ``…``, the full text on hover). The matrix of a small process is at least as wide as its frame in
  lines mode.
* The web viewer draws a process of more than 8 nodes with more than 30 arrows between them as
  a matrix by default: the node names are the rows (writers) and the columns (readers), and a
  cell is a writer → reader node pair with its number of topics, in the color of its transport,
  outlined in red when a pair has a warning. A click on a cell lists its pairs in the right panel
  and is linked to the Table and the Problems tab, a click on a name selects the node, and rows
  are ordered by how many nodes of the process a node talks to, then by name. ``matrix | lines``
  in the frame label switches a process to the arrows of #499; ``?inside=lines`` opens such
  processes that way, ``?inside=show`` with the inside arrows drawn (#510).
* The web viewer no longer draws the arrows inside a process of more than 8 nodes with more
  than 30 arrows between them: the frame label reads ``pid 72 · 211 arrows inside hidden
  (20 warnings) · show`` and a click draws them (``?inside=show`` draws them at load);
  selecting a node of the process draws its arrows and dims the rest. Node names too long for
  the box are cut in the middle, the full name on hover (#499). The arrows between a node
  outside and such a process are bundled into one arrow per node, direction and transport that
  ends at the frame and says how many nodes it reaches; a click lists its pairs, and selecting a
  node of the process draws that node's arrows, the ones inside the process as lines without
  labels. The columns of such a process are wider apart, and a graph wider or taller than the
  graph area is fitted to it once when a document opens.
* Prediction accuracy (#500): ``scripts/accuracy_collect.sh`` collects ``--stats`` documents of
  12 configurations and ``scripts/accuracy_report.py`` compares the prediction rebuilt from
  each document with its measurement. On Jazzy, 159 of 159 verifiable participant pairs
  agree (649 of 649 pairs); 1314 pairs could not be checked. The result, its limits and how
  to reproduce it are in ``docs/prediction-accuracy.md``. No change to the tool itself.

2.9.0 (2026-12-10)
------------------
* ``iproute2`` is a new ``test_depend``: Fast DDS 3.x's ``fast-discovery-server`` runs
  ``ss -lun`` and the easy mode test failed on a clean ``ros:lyrical``, which lacks it (#494).
* The web viewer moves from ``web/`` at the repository root into the package directory
  (``src/fastdds_transport_viz/web``), so that a release built from the package directory alone
  still installs it; ``web`` at the top level stays as a symlink. The new CMake option
  ``FTV_INSTALL_WEB`` (default ``ON``) controls the installation of the viewer and
  ``transport_viz_web``; with it ``ON`` and the viewer missing, the configuration now stops
  with an error instead of a warning. The install tree is unchanged.

* ``host-id-match-but-ip-differs`` no longer says SHM can work for participants of one host
  whose interface whitelists share no interface (#477, #482): such participants do not
  discover each other, with or without initial peers, so no data flows between them,
  although the tool sees both and pairs them as SHM. The explanation also says that a pair
  with a whitelist on one side may still exchange data: a participant with no whitelist and
  one limited to ``eth0`` exchange data over SHM and get the same warning, because a
  participant of the tool's host with no whitelist shows ``127.0.0.1`` only, like one
  limited to ``lo``; with statistics, ``measured-shm-traffic`` or ``no-traffic-observed``
  tells the two apart. The verdict is unchanged. The remedy starts with giving both a common
  interface and IP family if no data flows; it no longer names the XML transport profile.

* The CLI package ``ros2transport`` is renamed to ``fastdds_transport_viz_cli``. The command is
  unchanged: ``ros2 transport`` and all its verbs work as before. The Python module, the
  ``ros2cli`` extension point group (``fastdds_transport_viz_cli.verb``) and the
  ``exec_depend`` of ``rqt_transport_viz`` use the new name. A source build must remove
  ``build/ros2transport`` and ``install/ros2transport`` once, or the old package keeps
  registering the ``transport`` command next to the new one (#486).
* ``demo_nodes_cpp`` is a ``test_depend`` of ``fastdds_transport_viz`` instead of an
  ``exec_depend`` (#488): the tool does not load it, so an apt install no longer pulls in the demo
  nodes. The examples of the documentation that run ``ros2 run demo_nodes_cpp talker`` need
  ``ros-<distro>-demo-nodes-cpp`` installed separately; ``rosdep install`` on a source tree still
  installs it. The Docker images still include the demo nodes. The three ``package.xml`` have ``<url>`` tags for the website, the bug tracker and
  the repository.

2.8.0 (2026-12-07)
------------------
* ``host-id-match-but-ip-differs`` no longer calls itself typical of containers (#477): a
  container with a network namespace of its own normally gets a host id of its own. The
  explanation names the two causes: addresses other than those the host id is made from (one
  host, where SHM can work) and a 16-bit host id collision (possibly different hosts, where it
  cannot). The remedy says to disable SHM and data-sharing on one side for nodes on different
  machines.
* ``discovery-traffic-dominant`` knows the discovery multicast by the tool's own port (#476): with
  a custom ``portBase`` or ``domainIDGain`` in the tool's profile, as in the nodes', a send to
  ``239.255.0.1`` on that port counts as multicast metatraffic, as on ``7400 + 250 x domain`` by
  default; the default port then no longer counts.
* ``discovery-multicast-over-wifi`` checks the group (#387): a socket bound to every address on
  the multicast port of discovery no longer counts when ``/proc/net/igmp`` (``igmp6`` for UDPv6)
  lists every wireless interface and none of them has joined ``239.255.0.1``
  (``ff1e::ffff:efff:1``). Only a veto: a table that cannot be read or lacks an interface changes
  nothing. The table names no socket, so in a default run, where the tool's own participants have
  joined ``239.255.0.1`` there, the check changes nothing for UDPv4.
* ``discovery-multicast-over-wifi`` covers IPv6 (#387): a ``SIMPLE`` participant that announces a
  UDPv6 unicast locator for discovery is judged by the sockets of ``/proc/net/udp6`` (``::`` for
  every address, a group address in ``ff00::/8``) and the IPv6 addresses of the wireless
  interfaces, each family with its own sockets. Before, only ``/proc/net/udp`` was read, and a
  two-host run with UDPv6 only on Wi-Fi did not get the code although the multicast port was
  bound to ``::``. A ``/proc/net/udp6`` that cannot be read is no IPv6; the JSON is unchanged.
* A node's SHM port whose lock file is gone from ``/dev/shm`` counts as held when another
  process there still holds the lock on the removed file (#461). Fast DDS removes a lock file by
  name just after it releases it, and can so remove the lock another participant has just taken
  on the same port; the pair of two nodes in one container was then ``NONE`` / ``certain`` with
  ``shm-reader-port-not-visible`` while the samples arrived. The tool looks at
  ``/proc/<pid>/fd`` of the processes it may read, only when a node port is not held by name.
* On Fast DDS 3.x the tool loads ``FASTRTPS_DEFAULT_PROFILES_FILE`` only while the installed
  rmw_fastrtps_cpp is older than 9.6.3, the first release that ignores it
  (ros2/rmw_fastrtps#986, #329). With a newer one it prints a warning, does not load the file,
  and so takes the same default participant profile as the nodes. The version comes from the
  ``package.xml`` of rmw_fastrtps_cpp; when it cannot be read, the file is loaded as before.
  The text of ``socket-buffer-too-small`` and the schema say so.

2.7.1 (2026-12-05)
------------------
* The why sentence of a pair without SHM on one side names the cause, as with
  ``FASTDDS_BUILTIN_TRANSPORTS`` or a profile without SHM (#455).

2.7.0 (2026-12-05)
------------------
* Every one-shot run observes for at least 3.5 s before it stops on quiet, whatever the
  discovery range, static peers or distribution, Humble included (#433). Before, the floor held
  only with initial peers, and with the default settings 2 in 100 single-host runs on Jazzy
  stopped after about 1.15 s without the node on the tool's own host and still reported
  discovery complete; its next announcement comes within the 3 s period of Fast DDS. A
  ``--timeout`` below 3.5 s still stops a run sooner, ``--watch`` has no floor, and
  ``discovery.min_observation_seconds`` is 3.5 for every one-shot run and 0 with ``--watch``
  (``schema_version`` stays 1). It does not help when two hosts never discover each other.
* The verdict card of the web viewer says why a pair got its verdict in one sentence (#441), under
  the badge and the verdict, in place of the description line. The sentence is written from the
  transport, the reasons and the problems of the pair (``whyOf`` in ``web/verdict_why.js``);
  a warning's How to fix stays right under the card. The JSON document is unchanged.
* The graph of the web viewer frames only a process with several nodes (#442), in the style of
  #436: a thin frame in the rail colour with a faint fill, and its pid label once above it, with
  no pid line on the nodes inside. A process with one node has no frame, and its pid (or
  ``process <bytes>``) is on the second line of the node. The legend shows "process" only when
  the graph has such a frame. Nodes in one column are 20 px apart, columns and zones 34 px.
* On a terminal, the detailed view of the table (``-v``, ``--view detailed``) shows the state of
  the transport and the problems, one line to a row (#445): a one-line header, the pair rows
  under the columns of the topic rows, and in ``REASON`` only the errors, the warnings and the
  codes with a ``!``. The host id and the process id are there only where they tell nodes apart,
  the ``MEASURED`` column is gone (a pair whose measured transport differs has
  ``(measured X)`` after its ``TRANSPORT``), ``LATENCY`` is the mean, and below the table there
  are the ``!`` lines of the machine, the first part of the ``discovery:`` line and a ``more:``
  line. A row that is too wide is fitted in three steps (``/msg/`` to ``/``, names cut with
  ``…``, the last column cut). ``--wide`` and a pipe or a file print what they did before, byte for
  byte, and ``--explain`` brings back the codes of every row, the ``codes:`` lines and the legend;
  ``--json``, ``--csv`` and the simple view are unchanged.
* The Table tab of the web viewer keeps every row on one line at 1280 px with the details pane
  open, in the Simple and the Detailed view (#443). Cells no longer wrap: Type, Writer, Reader
  and Measured stop at 12em and end in an ellipsis, with the full text on hover; the last column
  (Reasons, or Verdict in Simple) takes the remaining width, down to 140 px, and below that the
  table scrolls sideways. The column order, the sorting and the CSV/JSON output are unchanged.

2.6.0 (2026-12-05)
------------------
* A new look for the web viewer (#436), with no new dependency. One app bar holds the view tabs
  (Problems with a count badge), the summary as stat chips, Simple/Detailed, Open… and
  Compare…, and a ``⋯`` menu with Load sample and Save recording; ``/dev/shm`` and Fast DDS
  figures are a status chip, amber when there are stale files. The transport filter and the
  colour legend are one row of toggle chips with a pair count each. On the graph an edge label
  is the topic and a transport badge, and selecting a pair dims the rest. The details pane has
  a pair title, a verdict card, **How to fix** right under it on a warning, a **Measured** grid,
  one row per reason with a short summary (warnings first, and open in Detailed), and the two
  endpoints; it has a close button and a width that can be dragged or set by keys and is kept
  in ``localStorage``. The page follows the system's dark scheme. The JSON document and the
  verdicts are unchanged.

2.5.0 (2026-12-05)
------------------
* The panel of the Foxglove extension has a live source (#313): with **Source** at **Live
  (transport_viz_web)** it reads the ``/events`` stream of ``transport_viz_web`` at the
  **Server URL** (``http://localhost:8765`` by default) instead of a topic, and ignores
  Foxglove's timeline. Its bar shows the state of the stream (connecting, live, not connected
  or reconnecting while the browser retries, or retrying every 5 s with the
  ``--allow-origin`` value the server needs); a URL other than http or https is refused, and
  an edit of the URL connects once the typing stops. The topic source stays the default and is
  unchanged.

2.4.0 (2026-12-05)
------------------
* ``transport_viz_web --allow-origin ORIGIN`` lets a page of another origin, such as the
  Foxglove app, read ``/latest.json`` and the ``/events`` stream (#313), for the coming live
  source of the Foxglove extension. The option is repeatable and matched exactly against the
  request's ``Origin``, which a match gets back in ``Access-Control-Allow-Origin``; the two
  paths then answer with ``Vary: Origin`` and ``OPTIONS`` on them answers a preflight. A value
  is written as a browser sends it (lower case, no default port, punycode, a compressed IPv6
  address); ``*``, ``null``, schemes other than http and https, hosts with ``ß``, ``ς``, ZWJ or
  ZWNJ (which Python and browsers encode differently; give those in their ``xn--`` form) and
  values that are no origin are refused at startup, and without the option the server sends no CORS header. The server
  has no authentication: list only origins you trust.
* A pair in one IPC namespace is no longer reported as ``NONE`` / ``certain`` with
  ``shm-ipc-namespace-split`` and ``shm-reader-port-not-visible`` when its samples arrive
  (#416). Fast DDS opens the lock file of every SHM port it writes to for a moment, to test
  whether the port is a zombie; when the tool listed its own open port locks at that moment,
  the reader's port was taken for the tool's own and so for missing. The tool's own ports
  are now only the lock files its process holds locked (the ``lock:`` lines of
  ``/proc/self/fdinfo``).
* The 3.5 s observation floor of a one-shot run now applies under ``LOCALHOST`` without
  static peers too (#405). With ``ROS_AUTOMATIC_DISCOVERY_RANGE=LOCALHOST`` and no peers, 2 of
  90 runs stopped on quiet after 1.2 to 1.3 s with a node missing and discovery reported
  complete; with a 3.5 s window none of 60 did. Its loopback initial peers are the same
  unicast path as static peers, so the floor now applies whenever the observer participant
  got initial peers: the range ``LOCALHOST``, or ``ROS_STATIC_PEERS`` with ``SUBNET``. The
  default range, ``--watch`` and Humble are unchanged. The new JSON key
  ``discovery.min_observation_seconds`` gives the floor of the run, 3.5 or 0 without one;
  ``schema_version`` stays 1 and a document without the key reads as 0.
* On Humble, a pair across two hosts is no longer reported as ``NONE`` / ``certain`` with
  ``no-common-transport`` when its end on the tool's host shows only an SHM locator (#430).
  Fast DDS below 2.10 hides the network locators of that end from the tool. When the end on
  the other host announces a UDP locator, the pair is now ``UDPv4`` / ``likely`` (``UDPv6``
  with ``remote-udpv6-only`` when that end announces UDPv6 alone, which assumes UDPv6 is
  configured on the end here), with the new reason ``local-locators-hidden`` beside
  ``different-host``. An endpoint on another host that shows only SHM still gives ``NONE``.
  The decision table gains the step ``local-hidden``, and the samples carry it.

2.3.0 (2026-12-05)
------------------
* A one-shot run no longer stops on quiet while a discovered participant has no endpoint
  discovered (#405). Over Wi-Fi a run stopped after 1.15 s with the remote participant known
  but none of its endpoints, showed no pair and still reported discovery complete. The run
  now waits up to 2 s past ``--quiet`` for that participant's endpoints, counted from the last
  discovery event like the wait for a ``ros_discovery_info`` sample (#331), so the two do not
  add up. If the participant still has none when the run ends, the new JSON key
  ``discovery.participants_without_endpoints`` counts it, ``discovery.complete`` is false and
  stderr says so, adding that a longer wait does not help a participant that is unreachable or
  creates no endpoint. ``--watch`` does not wait, but its frames count such participants too,
  so a frame can show discovery incomplete until their endpoints arrive. The tool's own
  participants, Discovery Servers and another instance's observer are not counted.
  ``schema_version`` stays 1: the key is additive, and a document without it reads as 0.
* With static peers a one-shot run observes for at least 3.5 s before it stops on quiet
  (#405). Under ``LOCALHOST`` with a static peer on another host, runs stopped after about
  1.2 s with the remote node and without a local one. A participant whose first exchange with
  the tool is missed announces itself again within the 3 s announcement period of Fast DDS, so
  the quiet stop now waits for that period and 0.5 s when static peers were applied to the
  observer participant (``ROS_STATIC_PEERS`` with the range ``LOCALHOST`` or ``SUBNET``, Jazzy
  and later).
  ``observation_seconds`` shows the longer run; an explicit ``--timeout`` stays the cap, and
  ``--watch``, Humble, profile-only initial peers and Discovery Servers without
  ``ROS_STATIC_PEERS`` are unchanged.
* ``--timeout`` defaults to 6 s instead of 3 without ``--stats`` (#405); with ``--stats`` it
  stays 30 s. A cap of 3 s sat below the 3.5 s floor above and left a run whose discovery is
  still going, as over a slow link, no time past it. The quiet stop still ends most runs
  early, so the 6 s are only a cap: a run on a domain with no other participant, or one whose
  discovery does not go quiet, now takes 6 s.

2.2.0 (2026-12-04)
------------------
* The observer participant gets ``ROS_AUTOMATIC_DISCOVERY_RANGE`` and ``ROS_STATIC_PEERS`` as
  the nodes do (#397, Jazzy and later). It was created from the default participant profile
  alone, without the discovery options that rmw_fastrtps applies on top of it, so it had no
  static peer: under unicast discovery between two hosts the tool saw one of two nodes that
  were exchanging data, and reported 0 pairs. The options are those of the tool's own rcl
  context, and the QoS changes are those of rmw_fastrtps: the peers as initial peers with the
  range ``SUBNET`` or ``LOCALHOST`` (and 239.255.0.1 after them with ``SUBNET``), and with
  ``LOCALHOST`` no multicast metatraffic locator, SHM and UDPv4 with ``maxInitialPeersRange``
  32, and 127.0.0.1 as a peer. ``OFF`` is not applied: it leaves room for one participant, and
  the observer keeps the profile's discovery as before. Humble has no such options and is
  unchanged. With ``ROS_STATIC_PEERS`` set, the observer no longer falls back to the initial
  peers Fast DDS picks by default: like a node, it finds the participants of its own host only
  through multicast or through this host's address among the peers
  (``config/unicast_discovery.xml`` says to list it).
* The profiles variable is named per distribution (#329): ``FASTRTPS_DEFAULT_PROFILES_FILE`` on
  Humble and Jazzy (Fast DDS 2.x), ``FASTDDS_DEFAULT_PROFILES_FILE`` on Kilted and later (Fast
  DDS 3.x). The next Rolling release of rmw_fastrtps no longer reads the first one on Fast DDS
  3.x (ros2/rmw_fastrtps#986), so the docs no longer say that it works for ROS 2 nodes on every
  distribution; ``docs/statistics.md`` says where it still does (Kilted and Lyrical). Changed:
  the remedies of ``stats-writer-instance-limit-suspected`` and ``rtps-sent-absent`` and the
  ``rtps-sent-absent`` warning line, the docs and their examples (one labelled line for each
  group of distributions), and the header comments of the shipped profiles in ``config/``.
  The compose services that set both variables name the generated profile in the build tree:
  under ``--symlink-install`` the installed one is a symlink, and Fast DDS 3.x parsed it twice
  and logged an ``XMLPARSER`` error for each profile. The tool's own loading of
  ``FASTRTPS_DEFAULT_PROFILES_FILE`` on Fast DDS 3.x is unchanged.
* A one-shot run no longer stops on ``--quiet`` before a participant other than the tool's own
  is live (#296). The tool discovers its own participants within milliseconds, and their events
  alone ended runs on quiet after about 1 s with ``topics: []`` while the nodes were still to
  answer (1 to 2 of 40 runs next to a talker and a listener). On a domain with no other participant
  a one-shot run now waits the whole ``--timeout`` (3 s, or 30 s with ``--stats``, which
  no longer settles there at about 5 s); ``--watch`` keeps the old rule. The image
  smoke test prints the whole document and the tool's stderr when its ``--json`` step fails.
* ``discovery-multicast-over-wifi`` (#253, information, never changes the exit code of
  ``doctor``): a participant of the tool's host uses ``SIMPLE`` discovery, the UDP socket on its
  unicast discovery port is bound to the address of a wireless interface of this host, or to
  every address while such an interface is up and carries multicast, and a socket that is not
  the tool's listens on the multicast port of discovery (7400 + 250 x domain). The
  announcements of a participant with the default settings then go out over Wi-Fi as
  multicast, where multicast is commonly slow and sometimes not forwarded. It is in the places of
  ``discovery-traffic-dominant``: a line under the ``discovery:`` line, a note in the simple
  view, ``discovery_load.warnings`` of ``--json`` (no new key), an information code of
  ``doctor`` and of the environment in the web viewer, refused by ``check`` in
  ``forbid_codes``. Wireless is what the kernel says (``/sys/class/net/<interface>/wireless``
  or ``phy80211``), the sockets are those of ``/proc/net/udp``; the announced address is not
  used, as Fast DDS rewrites it to loopback for a participant of the same host. Never said
  when one of these cannot be read, for another host, or for IPv6, and no interface is named.
  A sign, not a proof: nothing is measured on the link, and it sees who listens, not who
  sends (a participant with ``config/unicast_discovery.xml`` does not listen and can still
  send to the group).
  Tested with saved socket tables and a fake ``/sys``, and seen in one live run on a host whose
  Wi-Fi interface was up (Jazzy, the demo talker and listener with the default settings); no
  discovery between hosts over Wi-Fi was run (``docs/verification-log.md``). Every system
  with the default settings has the code on such a host when the tool runs in its network. An IPv4 alias (``wlan0:1``) is
  looked up as its interface.
* ``discovery-traffic-dominant`` (#253, information, never changes the exit code of ``doctor``):
  with ``--stats``, the participants sent more metatraffic (discovery) than everything else
  together during the observation, and 10 kB/s of it or more: ``traffic`` of
  ``discovery_load``, ``multicast`` and ``unicast`` against ``other``; ``to_tool`` is on
  neither side. It is a line under the ``discovery:`` line, a note with its sentence in the
  simple view, in ``discovery_load.warnings`` of ``--json``, one of the information codes of
  ``doctor``, and an information of the environment in the web viewer. ``check`` refuses it
  in ``forbid_codes``. The 10 kB/s are a floor meant to keep a small idle system silent, a choice
  above every observation of two demo nodes in ``docs/pitfalls.md`` (at most 7.76 kB/s) and
  not a measured limit. Never said when the numbers are a lower bound (``at least``). It says
  what the traffic is made of, not that something is wrong: 12 nearly silent ``scale_load``
  processes had the code one second after their start and still more than a minute later, on
  Jazzy and Lyrical, where the same 12 with data did not have it
  (``docs/verification-log.md``); a system that sends little data by design keeps it.
* ``discovery-participants-high`` (#253, warning): 40 or more participants use ``SIMPLE``
  discovery, the tool's own not counted, so each of them discovers every other one. It is a line
  under the ``discovery:`` line of the detailed view, a problem with its sentence in the simple
  view, ``discovery_load.warnings`` of ``--json`` (a new key, an empty array without the code;
  ``schema_version`` stays 1, and a document without the key reads as no warning), a finding of
  ``doctor`` with its fix (fewer participants by composition, or a Discovery Server), which
  then exits with 1, and a problem of the environment in the web viewer, where the discovery
  line is now also in the simple view when it warns. ``check`` refuses the code in
  ``forbid_codes``, as it does every code of no pair. The 40 are from the scale verification
  (#74): the smallest synthetic system (40 processes of one node each, 1000 topics, one 8-CPU
  host) in which the tool, a participant that had just started, finished discovering within
  its default 3 s on none of Humble, Jazzy, Kilted and Lyrical (on Kilted it saw 37 of the 40);
  with 20 processes it finished on Jazzy and, in all runs but one, not on Lyrical. A sign, not a
  proof: nothing is measured for it, clients of a Discovery Server are not counted, and a system
  of this size can work well.
* CI: the subject of every non-merge commit of a pull request has to be a Conventional Commit
  (``feat``, ``fix``, ``docs``, ``test``, ``ci``, ``build``, ``refactor``, ``perf``, ``style`` or
  ``chore``, an optional scope, ``!`` for a breaking change), which ``CI result`` counts;
  ``scripts/check_commit_subjects.py`` is the check, and ``CONTRIBUTING.md`` has the rule (#326).
* ``--watch --publish`` also publishes every frame on ``/transport_viz/document`` as a
  ``std_msgs/msg/String``, the one-line document of ``--watch --json``, so that ``ros2 bag record``
  has the transports in the bag of the data (#318). The topic is that of ``ros2 transport bag``.
  Stdout stays the table, ``--json`` or ``--csv``, and the message is the line of ``--json`` for
  the same options, ``--sort`` and ``--top`` included. The topic is in no document: its writer is on
  the tool's own participant, whose endpoints were never in the result, and its readers (the
  recorder) are left out with it; the tool's own entry in ``participants`` counts one more
  writer. QoS: reliable, keep last 1, volatile. ``--ros-args -r /transport_viz/document:=/other``
  gives another name. Without ``--watch`` the option is an error (exit status 2, or 3 from a
  command with a verdict).
* Follow-ups to the filters and the sort of ``list`` and ``--watch`` (#366). A table without a
  row is the same in every view: the detailed view no longer prints its column header alone (a
  filter that leaves nothing, ``--top 0``, a domain without endpoints), and the foot of such a
  table has no blank line before it, so ``--top 0 --summary`` under ``--watch`` has one blank
  line between the summary and ``changes:``, not two. The rows of removed pairs are followed by
  a blank line also where no ``changes:`` line comes after them. Under ``--watch``, the ``a``
  key starts the comparison anew when it turns ``--all`` on or off, as ``/`` does: the services
  it shows or hides are no ``+`` or ``-`` rows. A frame that a key brings does not count for the
  three frames a measured ``--sort`` key holds the order, and a key that changes which rows
  there are (``a``, ``w``, ``/``) orders them on its frame. The line of the keys names ``/ topic``,
  ``w problems`` and ``s sort`` where the terminal is wide enough for them. The lines at the
  foot of the simple view (``note: 5 pairs: ...``, ``?: likely, not certain``) count the pairs
  of the rows ``--top`` leaves out too, as the summary line does. Under ``--watch``, Esc and a
  key that arrive in one read are those two keys, no longer Alt and the key, which was dropped
  (``Esc`` ``q`` in the ``/`` line now leaves it and quits); the ``/`` line on a terminal too
  narrow for it keeps the end of what is typed, the cursor and the error in sight; and a frame
  that sorts builds its rows once. Documented, with tests, and not changed: the loss of a
  filtered topic is the highest count per pair of participants, and a filter takes the request
  and the reply topic of a service each on its own, so ``--all --code no-matching-reader``
  keeps the reply half of a service without a client.
* ``--group`` after the review of #351 (#352). With ``--stats``, a pair without a rate stays on
  its own only when its reader's participant publishes ``HISTORY_LATENCY``: a reader started
  without ``FASTDDS_STATISTICS`` next to readers that have it no longer becomes a row to look at.
  The direction is part of what makes a group, so the request and the reply of an action member
  (both ``send_goal``) on one host are not one group of two. The latency of a group says how many
  of its pairs it covers when not all of them are measured: ``199-231 µs (max 268 µs, 3 of 7)``.
  With ``--locators`` and ``--stats`` the locators of a group are compared without their packet
  counts, and the one line of the group has none: ``locators: UDPv4 10.0.0.1:7411 (selected =
  measured)``. Where the codes of the line of a group go to a ``codes:`` line (a terminal without
  ``--wide``), the line no longer ends in blanks.
* The limit of 12 of ``--matrix`` no longer folds one row or column alone (#359): ``+1 more``
  took the slot of the node or process it hid, so a 13th is now shown and the fold starts at
  ``+2 more``. The width of a terminal still folds one column where that fits. An endpoint without a
  GUID prefix (a malformed document) is labelled ``participant ?`` and ``host(?)`` instead of
  ``participant`` with a trailing blank and ``local()``.
* With ``--stats``, two data-sharing readers of one writer get the same verdict whatever
  the order of the pairs (#356). Where the writer's ``DATA_COUNT`` grew, the first pair judged
  became ``SHM (certain)`` with ``datasharing-data-submessages-sent`` and
  ``datasharing-not-used``, and the next one then took it for a reader without data-sharing and
  stayed ``DATA_SHARING (likely)`` with ``datasharing-ambiguous-mixed-readers``. Whether every
  reader of a writer uses data-sharing is now read from the predicted verdicts, so both pairs
  are reported as not using data-sharing.
* The card of a selected pair in the web viewer shows the measured path below the predicted one
  (#309): with statistics, the questions of the ``measured`` table on a dashed rail, ending in
  ``confirmed: X``, ``replaced by X`` or ``prediction kept: X``, then the codes that neither path
  accounts for. Without statistics the card says *Not measured*; a document with statistics but
  without the ``measured`` table is shown as before.
* ``--watch`` has three more keys on a terminal (#283): ``/`` types a regex of ``--topic`` on the
  line of the keys (Enter applies, Esc cancels, an empty one shows every topic), ``w`` turns
  ``--problems`` on and off, and ``s`` goes to the next key of ``--sort`` and back to the order by
  name; the title line shows them as it shows the options. With ``latency``, ``hz``, ``loss`` and
  ``bytes`` the rows are ordered on the first frame after the key was chosen and then every third
  frame, and keep their places in between, so they no longer jump with every frame. On a terminal
  too short for the foot of the table, ``+N more rows`` and the ``filter:`` line are the last of
  it to give way. Under ``--matrix`` the ``?`` help lists only the keys the matrix takes (#359):
  ``q``, ``p``, ``a``, ``/``, ``w``, the scroll keys and ``?``. The frame after Enter on ``/``
  compares with nothing, so the topics the regex hides or shows again are not marked as gone or
  new.
* The ``decision_rules`` of the ``--json`` document have a ``measured`` table (#309): the order in
  which the statistics judge a pair, of the same shape, whose answers end in ``confirmed``,
  ``replaced`` or ``unchanged`` for the predicted transport (``schema_version`` stays 1). A
  document of an earlier version has none, so its rules are not this binary's: ``diff`` writes
  it again without ``decision_rules``, as it does a document of before #257.
* ``--matrix host|node|process`` prints, instead of the table, a matrix of the pairs (#285): a
  row for each host, node or process that writes, a column for each one that reads, and in a cell
  the pairs between the two by transport, ``SHM 17, UDPv4 10!, DATA_SHARING 1``, the most pairs
  first and ``NONE`` last, ``!`` where one of them has an error (red) or a warning (yellow), and
  with ``--stats`` the packets lost; ``-`` without a pair. A node is one of the summary line; a
  process is the first 8 bytes of a Fast DDS GUID prefix, shown as ``host(pid)`` where the
  document has the pid and as its part of the prefix where it has not. Hosts are all shown; of the
  nodes and processes the 12 rows and columns with the most pairs, the others in a ``+N more`` row
  and column that a line at the foot explains, and on a terminal the columns that do not fit go
  there too (not with ``--wide``); ``--matrix-all <axis>`` shows them all. It is for the
  one-shot run, ``--watch`` (keys ``q``, ``p``, ``a``, ``?``), ``diff`` (the after document) and
  ``whatif`` (the prediction), with the ``changes:`` line and the exit status unchanged. The
  filters and ``--all`` choose the pairs it counts, ``--summary`` puts its line on top;
  ``--sort``, ``--top``, ``--view``, ``-v``, ``--explain``, ``--locators``, ``--advise`` and
  ``--group`` are an error with the matrix (exit status 2), ``$TRANSPORT_VIZ_VIEW`` is left out,
  ``--json`` and ``--csv`` ignore it (and so take those options) and ``doctor``, ``check`` and
  ``advise`` refuse it (exit status 3).
* ``--sort <key>`` orders the rows of the table and ``--top <n>`` shows the first of them (#283),
  for the one-shot run, ``--watch``, ``diff`` and ``whatif``. The keys are ``name`` (the default,
  the order so far), ``transport`` (``NONE`` first, then UDP, TCP, ``SHM``, ``DATA_SHARING``, a
  row by the farthest of its pairs), ``latency`` (the slowest pair of a row), ``hz`` (its highest
  delivered rate), ``loss`` (lost packets, then resent samples), ``bytes`` (all its pairs added
  up) and ``severity`` (errors, then warnings, then the number of pairs with a problem). What
  there is to look at comes first; a row without the value, as every row for a measured key
  without ``--stats``, comes last and nothing is refused; equal rows stay by name. With ``--all``
  the rows are sorted inside each kind. ``--top <n>`` counts rows of the whole table and says
  what it left out in a line at the foot, ``+52 more rows (raise --top)``, before the ``filter:``
  line; the rows of what is gone in ``diff`` and ``--watch`` are not counted. Both apply after
  the filters and after the comparison, so the ``changes`` and the exit status are unchanged;
  with ``--json`` and ``--csv`` they order ``topics`` and keep its first ``<n>``; ``--watch``
  orders every frame anew and names the options in its title. ``--top`` of ``doctor`` is as it
  was and ``doctor`` does not take ``--sort``; ``check`` and ``advise`` take neither (exit
  status 3; 2 from ``ros2 transport check`` and ``advise``, whose command line refuses them).
  Outside ``doctor``, ``--top`` was an error before.
* ``--problems``, ``--transport <list>`` and ``--code <list>`` choose the pairs that are shown
  (#283): those with an error or a warning as ``doctor`` and the simple view count them, those
  whose transport is one of a comma separated list (``UDPv4``, ``UDPv6``, ``TCPv4``, ``TCPv6``,
  ``SHM``, ``DATA_SHARING``, ``NONE``, in any case), those that carry one of a list of reason
  codes (and the topics without pairs that do). The three combine with AND, also with ``--topic``
  and ``--node``, and filter by pair as ``--node`` does: a topic keeps the pairs that pass and
  their endpoints, ``PUBS``, ``SUBS``, ``TRANSPORT``, ``LATENCY`` and ``LOSS`` count those, and a
  topic left without a pair has no row. A line at the foot of the table counts the pairs shown
  and the pairs there are, ``filter: --problems: 3 of 57 pairs``, and ``--watch`` names the
  options in its title. Both views take them, ``--json`` and ``--csv`` are pruned the same way,
  and in ``--watch``, ``diff`` and ``whatif`` they apply after the comparison, so the
  ``changes`` and the exit status are those of the whole documents. An unknown transport or
  code, and a code about the whole observation, exit with 2; ``doctor``, ``check`` and
  ``advise`` do not take the options.
* The table starts with a summary line on a terminal (#285):
  ``42 topics, 310 pairs: SHM 190, UDPv4 96, NONE 12 | 2 errors, 1 warning | 3 hosts, 18 nodes``,
  and a blank line. A pipe or a file has it only with ``--summary``, so what a script reads is
  unchanged; ``--no-summary`` leaves it out on a terminal too, and of the two the last one counts.
  It is on the table of ``list``, ``--watch``, ``diff`` and ``whatif``, in both views, and counts
  what the table shows, after ``--topic``, ``--node``, ``--all`` and the pair filters: topics and
  pairs and the error and warning codes as the first line of ``doctor``, the pairs of each
  transport (the most first, ``NONE`` last), and the hosts and nodes of the endpoints. With the
  colors on a second line draws the shares as a bar. A view without a topic has none. ``--json``
  and ``--csv`` ignore the options and the document is unchanged; ``doctor``, ``check`` and
  ``advise`` refuse them. A line wider than the terminal breaks at a ``|``. Under ``--watch`` it
  is cut instead, and on a small terminal the blank line gives way first, and the line itself
  after the foot and before the keys and the column header.
* ``--group`` puts the pairs of a topic that agree under one line (#284), for ``list``, ``--watch``,
  ``diff`` and ``whatif``. It is opt-in and implies ``-v``; without it the output is unchanged. Pairs
  with the same member, transport and confidence, reason codes in order, writer host and reader
  host are a group: ``7 pairs, local -> local  SHM  199-231 µs (max 268 µs)  <codes>``, with the range
  of the mean latencies and the highest maximum, then the first 5 pairs, two blanks further in, with their measured cells and without the
  codes, then ``+N more`` when there are more than 5. ``--group-all`` lists every pair. A pair with
  an error, a warning or a ``!`` code is never in a group and comes first under its topic, and so
  does, with ``--stats``, a pair with a loss or a resend, with ``measured=none``, or without a rate
  although its writer publishes statistics and another pair of the topic has a rate (the pairs of
  an idle topic, where none has a rate, group as usual); so does, after those, a pair with a mark
  (``+``, ``~``) of ``--watch``, ``diff`` and ``whatif``, and a removed
  pair stays last. The line of a group has no mark. ``--locators`` prints one line for a group whose
  pairs have the same one, else a line under each listed pair; ``--advise`` prints the ``fix`` lines
  once per group. ``--json`` and ``--csv`` ignore the option, ``--view simple`` refuses it, and
  ``doctor``, ``check`` and ``advise`` reject it like ``-v``. ``--watch`` has no key for it.
* ``advise`` prints configuration with its number for three findings on the host (#252), from an
  observation or from a saved document. ``socket-buffer-too-small``: ``sysctl -w
  net.core.rmem_max=N`` and ``net.core.wmem_max=N``, each only where the profile asks for more,
  with exactly the profile's value. ``udp-receive-buffer-overflow``: ``sysctl -w
  net.core.rmem_max=N`` with twice the larger of ``net.core.rmem_max`` and ``rmem_default``, up to
  a whole MiB, a step to observe again after and not a computed need; the action carries
  ``overflows`` and ``window_s`` in the JSON (the entry in ``prose`` did, and still does when the
  command is withheld) and a ``lost:`` line in the text. Both are of kind ``command``, change
  one setting of the whole host and need root, which the action says. ``udp-fragmentation-heavy``
  (``--stats``): a profiles file of kind ``xml`` for the writers' nodes, with the participant
  property ``fastdds.max_message_size`` of the route's MTU less 28 bytes, or less 48 when a
  writer announces UDPv6. The property bounds what the participant sends and names no
  transport; a ``maxMessageSize`` of a transport descriptor is not advised, as it sizes the
  receive buffers too, and the fix text of the code now says the property.
  ``host.profile.max_message_bytes`` is the property where a profile sets a smaller one.
  Withheld, with the reason and the remedy as prose, without the figures in the document,
  above 2147483647, for an MTU below 576, or when another action writes the profiles file. The advise schema gains the optional ``overflows`` and ``window_s`` of an action;
  ``advise_version`` stays 1.
* ``-v`` heads the cells of the pair rows (#284): a second header line, ``WRITER -> READER
  TRANSPORT  LATENCY  HZ  LOSS  REASON`` (with ``--stats`` also ``MEASURED``), indented like the
  pair rows, and the pair rows of every topic of a table share one set of column widths, so that
  each cell stands under its heading (before, the widths were those of the pairs of one topic).
  A pair without a rate has a blank under ``HZ``, as before, and a removed pair of ``--watch``
  has ``(removed)`` under ``REASON``. A table without a pair row has no such line. The cells,
  their order and the lines under a pair (``codes:``, locators, ``fix``) are unchanged, and so are
  ``--json``, ``--csv`` and the simple view; a script that reads the text of ``-v`` meets one more
  line, indented like a pair row (four blanks; seven under ``--watch``, ``diff`` and ``whatif``,
  whose rows begin with a mark), and more blanks between the cells. A long pair label now
  widens the pair rows of every topic.
* ``multicast-unavailable`` (#252, information, never changes the exit code of ``doctor``):
  the tool discovers by ``SIMPLE`` discovery, sees no participant of another host, and of
  the network interfaces of its host that are up and running, loopback aside, there is at
  least one and none has the ``MULTICAST`` flag (a tunnel or VPN interface, or the flag turned
  off). A sign, not a proof: Linux does not look at the flag when an IPv4 socket joins or
  sends. Not reported with a Discovery Server, with a default participant profile that names
  initial peers or a discovery protocol other than ``SIMPLE``, or when the tool's
  environment, read as ``rcl`` and ``rmw_fastrtps`` of its distribution read it, names peers
  or keeps discovery on this host (Humble: ``ROS_LOCALHOST_ONLY=1`` only; Jazzy: that, a range
  of ``LOCALHOST``, ``OFF`` or an unknown value, and ``ROS_STATIC_PEERS`` unless the range is
  ``SYSTEM_DEFAULT``; Kilted and Lyrical: the same without ``ROS_LOCALHOST_ONLY``), nor on a
  host with loopback only. The route to 239.255.0.1 is not
  looked at: Fast DDS names the interface on its multicast sockets, and Linux then sends
  without one. The ``host:`` line says ``interfaces that carry multicast: 0``;
  ``host.multicast_interfaces`` is the count, null when the interfaces could not be listed
  (``schema_version`` stays 1). No interface is named.
* ``udp-fragmentation-heavy`` (#252, information, never changes the exit code of ``doctor``):
  with ``--stats``, a writer with the tool's host id sends UDP datagrams to a reader's remote
  unicast locator that Linux splits into 8 or more IP fragments. The datagram is about the
  pair's ``RTPS_SENT`` bytes over the writer's ``DATA_COUNT``, a mean that is at most that of a
  datagram (a datagram carries at least one submessage, and ``DATA_COUNT`` counts every
  destination locator, SHM ones too), so a writer that fragments can be missed; a mean above the
  largest UDP payload (another writer of the participant) gives no row. The MTU is that of the
  route to the locator, with a path MTU the kernel has learned (``IP_MTU`` / ``IPV6_MTU`` of a
  connected UDP socket that sends nothing); the fragments are those Linux sends (1480 bytes of the
  datagram each at MTU 1500 over IPv4, 1448 over IPv6). A destination of this host (loopback),
  a multicast locator or a writer on another host is not looked at. The ``host:`` line says
  ``UDP datagrams in many IP fragments: 1 pair(s), the most about 64000 B in 44 IP fragments at
  MTU 1500``; ``host.fragmentation`` lists every pair with two or more fragments
  (``schema_version`` stays 1). No interface is named.
* ``interface-whitelist-unknown`` (#252, warning, so ``doctor`` exits 1): an entry of the
  interface whitelist of a UDP transport of the same default profile (its
  ``interfaces``/``allowlist`` on Fast DDS 2.14 and later when it has one, else its
  ``interfaceWhiteList``) is neither an address (compared as text, as Fast DDS does) nor, from
  Fast DDS 2.13, the name of a running interface of the tool's network namespace with an address
  of the transport's family, so Fast DDS leaves it out. The interfaces are read once, at start. Humble's Fast DDS 2.6 matches addresses only, so a name is always unknown there.
  The ``host:`` line says ``unknown in the profile's interface whitelist: 10.9.9.9, entry 3 of 3``:
  an address as it is, a name only by its position. ``host.profile`` gains ``whitelist_entries``
  and ``whitelist_unknown`` (``schema_version`` stays 1).
* ``--all`` folds the parameter and type description services of a node into one row (#286):
  ``SERVICE /listener/*  - -> /listener`` with ``[7 parameter / type description services]`` (six on
  Humble) in TYPE, or after the name in the simple view. Only the services rclcpp offers on every
  node fold (``rcl_interfaces/srv/*Parameters*`` and ``GetTypeDescription``, by name and type), and
  only those of one participant that no client calls, two or more of them; a service with a client
  keeps its row. ``--no-fold`` or ``-v`` shows every service as before. The ``--watch`` key ``a``
  goes from off to all, then all unfolded. ``--json``, ``--csv``, the web viewer and ``doctor`` are
  unchanged.
* A table with rows of more than one kind (``--all``) lists the kinds one after the other, each
  under a heading and by name inside it (#286): ``topics:``, ``actions:``, ``services:``,
  ``non-ROS topics:``, in both views, ``diff``, ``whatif`` and ``--watch``. A kind without rows has
  no heading and a table of one kind has none, so the default output is unchanged. In ``diff`` and
  ``--watch`` the topics, services and actions that are gone stay last, under ``removed:``.
  ``--json``, ``--csv`` and the web viewer are unchanged.
* The ``--json`` document has ``observed_at_ns`` (#319): the time of ``observed_at`` in ns since the
  Unix epoch, which has only the whole second (``schema_version`` stays 1). ``diff`` and ``whatif``
  keep that of the document they render; a document of an earlier version has none. A reader that
  makes it a double (JavaScript, jq before 1.7) rounds it by up to 128 ns.
* ``socket-buffer-too-small`` (#252, warning, so ``doctor`` exits 1): the default participant
  profile of the tool's environment, read through Fast DDS, asks for a UDP socket buffer above
  ``net.core.rmem_max`` (``receiveBufferSize``, ``listen_socket_buffer_size``) or
  ``net.core.wmem_max`` (``sendBufferSize``, ``send_socket_buffer_size``), which the kernel caps
  without an error. The ``host:`` line says ``profile requests receive 8388608 > rmem_max
  4194304``, the JSON ``host`` object has ``profile`` (null without a profile; ``schema_version``
  stays 1), and ``shm-nearly-full`` also warns when less is free in ``/dev/shm`` than one SHM
  segment of that profile.
* The default text output of ``transport_viz``, ``diff`` and ``whatif`` changed (#299): it is now a
  simple view with a verdict per topic in words, and below it what is wrong with its pairs and how
  to fix it. The table of before, unchanged (on a terminal the title of ``--watch`` says
  ``[detailed]``), is the detailed view: ``--view detailed``, ``-v``, ``--explain``, ``--locators``
  or ``--advise``, or ``TRANSPORT_VIZ_VIEW=detailed`` to make it the default. Scripts that read the
  table text without one of these need ``--view detailed``. In ``--watch`` the key ``d`` switches.
  ``--json``, ``--csv``, ``doctor``, ``check``, ``advise`` and the exit statuses did not change.
* The web viewer has the same two views (#299). The simple one is the default: a verdict in words
  in the side panel and the table, the fixes of the problems, the latency and the loss, and the
  rest folded. **Detailed** in
  the header or ``?view=detailed`` in the address shows everything, as before.
* New package ``rqt_transport_viz`` (#258): an rqt panel with the pairs, their transports and their
  problems. It is the only package that brings Qt, and it is not in the published image.
* The card of a selected pair in the web viewer shows its decision path (#257): the questions
  of the rules in their order, the answer of the pair with the codes that tell it, and the
  predicted transport. The ``--json`` document carries the rules as ``decision_rules``
  (``schema_version`` stays 1); a document of an earlier version has none, and the card says so.
* What observing costs is measured (#261): ``scripts/overhead_measure.py`` (not part of CI) and
  the section "What observing costs" of the statistics documentation. The verification node
  ``rate_load`` has ``--size``.
* ``transport_viz whatif DOCUMENT.json --set KEY=VALUE`` predicts what a setting would change in
  a saved ``--json`` document, without observing anything (#250): ``reliability``,
  ``durability``, ``datasharing=off`` and ``builtin_transports=UDPv4``, for the endpoints that
  ``@topic=``, ``@node=`` and ``@role=`` select. The pairs that move are marked as in ``diff``
  and carry the new reason code ``whatif-setting``; with ``--json`` the predicted document has the
  ``changes`` object (``schema_version`` stays 1). Exit status 0 when no pair moves, 1 when
  one does, 2 on an error.
* On Humble ``transport_viz`` no longer crashes at exit now and then, after its output was written
  (#215): Fast DDS below 2.14.4 can call a reader that is already deleted when it delivers inside
  one process, so the tool turns that delivery off for itself.
* On Lyrical and Rolling ``transport_viz`` (seen with ``--stats``, Fast DDS 3.6.2) could stall and
  then hang at exit now and then (#327): the type lookup services of its two participants could
  wait for each other's locks forever. The tool turns the delivery inside its process off on every
  Fast DDS 3.x as well. It loads ``FASTRTPS_DEFAULT_PROFILES_FILE`` itself before that, as
  rmw_fastrtps 9.6.2 and earlier do, and drops the variable afterwards.
* A one-shot run no longer reports ``discovery.complete`` null now and then for a settled system
  on a loaded host (#331): discovery could go quiet before the nodes' ``ros_discovery_info``
  samples were read. The run now waits for them up to 2 s past ``--quiet``; ``--watch`` is
  unchanged.
* The text output shows control characters in names visibly (#280): a node, topic, type, host,
  code or path from the network or a document that holds C0, DEL or C1 controls, Unicode
  bidirectional controls, U+2028 / U+2029 or bytes that are not UTF-8 prints them as ``\n``,
  ``\x1b``, ``\u202e`` and so on, and a backslash as ``\\``. Such a name can no longer color the
  terminal, start a line that looks like the tool's own or reorder a line. The table,
  ``--watch``, ``diff``, ``whatif``, ``doctor``, ``check``, ``advise`` and the stderr messages
  that quote a document or a policy are covered; ``--json``, ``--csv`` and the matching of
  ``--topic`` and ``--node`` are unchanged. ``transport_viz_web``'s ``/metrics`` no longer fails
  on a name that is a lone surrogate (``\udc00``) in the document.
* The table puts errors and warnings first in ``REASON`` (#281), then the other codes with a
  ``!``, then the rest. The order changed in every text output, pipes included; which codes there
  are did not. On a terminal the rows are shortened to its width: errors, warnings and codes
  with a ``!`` stay, the others become ``+N codes`` in a topic or service row and go to a
  ``codes:`` line below a pair row. ``--wide`` (list and diff) prints the rows in full, as
  without a terminal.
  With colors, errors are red and warnings yellow whether they have a ``!`` or not, and
  ``NONE`` is no longer dimmed: red with an error, else plain. A ``!`` code which is only an
  info is no longer red, nor is an error that a ``*-but-delivered`` code of its pair
  contradicts. ``--json``, ``--csv`` and the exit statuses did not change.
* Documentation: the README is short, with a quick start from the prebuilt image, and the front
  page of the site is a guide by purpose (#288). The synopsis, options and exit statuses are on
  a page of their own (Command line), and so are the limitations.
  The README shows a topic that ``doctor`` brings from UDPv4 to SHM, and a glossary is
  linked from it (#289).
* ``--watch`` scrolls on a terminal (#282): rows beyond the last line were not reachable.
  Arrow keys or ``j`` ``k``, Space or PgDn, ``b`` or PgUp, ``g`` or Home and ``G`` or End
  move the rows and the legend; the title, the column header and the footer stay, a line says
  which rows are in sight and how many changed ones are not, and the view keeps to its topic
  from frame to frame. ``?`` shows the keys and marks, a resize redraws at once. A frame as
  high as the terminal no longer loses its first line, and arrow keys no longer toggle ``a``
  or other keys. Without a terminal and with ``--json`` or ``--csv`` nothing changed.
* Discovery load (#253): a ``discovery:`` line in the table and the web viewer and a
  ``discovery_load`` object in the JSON (``schema_version`` stays 1) with the participants,
  processes, hosts, protocols and endpoints and, with ``--stats``, the metatraffic the nodes
  say they sent: multicast, unicast, to the tool itself, and everything else. The tool's own
  participants are counted apart. Entries of ``participants`` have ``endpoints``,
  ``metatraffic_multicast_locators`` and ``discovery_traffic``. No reason code and nothing in
  ``doctor``; not measured (``null``) on Humble. The ``shared memory:``, ``host:`` and
  ``discovery:`` lines have a row each in the header of the web viewer: next to each other
  they left the graph no room.
* Web viewer: the nodes of a host column are nested in the boxes of their process, from the
  GUID prefix, and of the tool's IPC namespace (#254). Nodes that the document only says are
  in other namespaces are listed below a heading without a box, apart from those it says
  nothing about. Pairs with
  ``shm-ipc-namespace-split`` are named on their arrow (``✕ IPC split``) and counted where
  they cross the box of the tool's namespace.
* Kernel counters of the host (#252): a ``host:`` line in the table and the web viewer and a
  ``host`` object in the JSON (``schema_version`` stays 1) with what the kernel counted in the
  tool's network namespace while it observed: UDP receive- and send-buffer errors, failed IP
  reassemblies, ``net.core.rmem_max``. ``udp-receive-buffer-overflow`` (warning, so ``doctor``
  exits 1) names the node whose own socket dropped datagrams, only where that is proven; ``doctor``
  and ``advise`` (text and JSON) list the sockets with node, port, count and window;
  ``ip-reassembly-failed`` and ``host-counters-unreadable`` are information.
* Web viewer: **width: bytes/s** (#255, off by default, ``?width=bytes``) draws each arrow as
  wide as the RTPS bytes/s measured between its two participants on its own transport, the
  mean over the observation, on a fixed logarithmic scale. An arrow without a measurement is
  faint, never 0.
* Web viewer: the arrows follow the boxes that a filter or a new frame moves (#255). An arrow
  kept from the last drawing lagged one drawing behind.
* ``type-unbounded`` (info, #251): the type of an endpoint that announces data-sharing ``OFF``
  has a string or an unbounded sequence, so data-sharing is not possible for it. Taken from
  the installed type description whose hash is the announced one (Jazzy and later); nothing
  is said otherwise. Endpoints have ``type_bounded`` and ``type_unbounded_members`` in the
  JSON (``schema_version`` stays 1) and an ``unbounded`` row in the web viewer, and ``doctor``
  counts the code instead of ``datasharing-disabled-*``. New dependency: ``ament_index_cpp``.
* Documentation: common pitfalls, from the symptom to the fix and its confirmation, with
  captured output where one container reproduces the problem (#262).
* Web viewer: the **Problems** tab (#256) lists the reason and warning codes grouped by code,
  with the severities and counts of ``doctor --all``, the remedy, and a click that selects
  the pairs in the graph and the table. Codes that appeared or went away are marked in live
  mode and when two documents are compared. An older document is listed without severities,
  and the tab says so.
* ``--json`` carries ``reason_code_severities`` (same keys as ``reason_code_descriptions``) and
  ``problem_codes`` per pair, the codes ``doctor`` counts for it; ``schema_version`` stays 1
  (#256).
* ``transport_viz doctor [DOCUMENT.json]`` reports on a saved ``--json`` document and observes
  nothing (#256). As ``check`` does, ``doctor`` now exits 3 when it is interrupted or its
  output cannot be written, and refuses a domain outside 0..232.
* Documentation: how the tool differs from Fast DDS Monitor, ``ros2 doctor``, ``rqt_graph``
  and ``ros2 topic hz`` / ``bw``, and which to use when (#263).
* ``transport_viz advise [DOCUMENT.json]`` (#248): prints configuration that applies the
  remedies of what it observes, or of a saved ``--json`` document: Fast DDS profiles files
  (``xml``), shell lines (``env``), container options (``container``), commands
  (``command``) and QoS lines for rclcpp and rclpy (``code``), each with the topics and nodes
  it is for, how to apply it and what else it changes; alternatives are marked. ``--kind``
  prints one kind alone, ``--target`` selects the ROS 2 distribution of the nodes (default
  ``ROS_DISTRO``) and ``--json`` prints a document of its own (``advise_version: 1``,
  ``schema/transport_viz_advise.schema.json``). It withholds SHM on a host where nodes are
  seen to be, or may be, in several IPC namespaces and while ``/dev/shm`` is nearly full;
  elsewhere SHM is printed with the condition to confirm (the nodes share ``/dev/shm``), the
  ``unset`` commented out. It has no data-sharing profile (a publisher started with one
  aborted once in the tests, cause unknown) and prints nothing for a normal state. Exit
  status 0, or 3 on a usage or runtime failure. ``doctor`` points to it; the ``--json`` snapshot schema is unchanged.
* Fast DDS log lines go to stderr. An error one, as for a wrong
  ``FASTDDS_BUILTIN_TRANSPORTS``, was on stdout in front of the ``--json`` document (#248).
* The remedies of ``datasharing-disabled-writer`` / ``-reader`` say ``AUTOMATIC`` instead of
  ``ON``, with which a node of an unbounded type fails to start, and those of
  ``*-no-shm-locator`` say that ``FASTDDS_BUILTIN_TRANSPORTS`` needs Fast DDS 2.6.7+,
  2.10.3+, 2.11.3+, 2.12.2+ or 2.13+, not 2.11: Humble's binaries have it (#248).
* CI runs the package's CTest tests eight at a time in containers with a 512 MB ``/dev/shm``,
  and ``CI result`` no longer waits for the Rolling job, which never counted (#265). In CI
  apt prefers Azure's Ubuntu mirror. Each launch test runs on a ROS domain of its own, handed
  out by ``ftv_add_launch_test`` in ``CMakeLists.txt`` from 10 upward, so that parallel tests
  do not see each other's nodes.
  The tests that map large SHM segments do not overlap (``RUN_SERIAL``, ``RESOURCE_LOCK``);
  CI, with its larger ``/dev/shm``, lifts that with ``-DFTV_LARGE_DEV_SHM=ON`` (#277).
  A local ``colcon test`` stays serial unless ``CTEST_PARALLEL_LEVEL`` is set. A
  parallel run starts the longest tests first (#277). The pull request jobs on Humble, Jazzy
  and Lyrical run on a weekly image with the dependencies installed, and fall back to the
  upgrade and ``rosdep install`` when it is missing, 8 days old or short of a dependency (#276).
* ``transport_viz check --expect POLICY.json`` (#249): checks a JSON policy of rules against
  what it observes, or against a saved ``--json`` document given after the options (nothing
  is observed then). A rule selects pairs by ``topic`` and / or ``node`` regex (ANDed, as
  ``--topic`` and ``--node``) and asserts the allowed ``transport``\ s, ``forbid_codes``
  (reasons, warnings and unmatched reasons), ``max_latency_us``, ``max_loss`` or
  ``min_pairs`` on every selected pair; a rule that selects no pair is a ``no-match``
  violation, a latency or loss assertion on a pair without measurement (or a latency with
  ``latency-clock-skew-suspected``) a ``not-measured`` one. ``min_pairs`` counts the pairs
  that communicate (not ``NONE``), and ``forbid_codes`` refuses the snapshot-level codes,
  which no pair or topic carries. It prints a summary line and one line per violation, or
  with ``--json`` a document of its own (``check_version: 1``, with
  ``discovery_complete``). The exit status is 0 (every rule holds), 1 (a violation) or 3 (a
  usage, policy or runtime failure, an interrupted observation or an unwritable output). The
  policy schema is ``schema/transport_viz_expect.schema.json``; the ``--json`` snapshot schema is unchanged.
* ``transport_viz doctor`` (#247): observes like a one-shot run and prints a short report
  instead of the table, each reason or warning code in use grouped by code with its pair and
  topic counts, up to three topic names and its remedy. Every code now has a severity in the
  code table (error: the pair cannot communicate; warning: it communicates worse than it
  could, a ``*-but-delivered`` code, or the shared memory of the environment needs
  attention; info: a normal state or a limit of the observation). Errors come first, then
  warnings (``--top N``, default 10, caps them and counts the rest), then one line counting
  the info codes, and a hint when ``--stats`` was not given. A problem counts once per pair:
  a ``*-but-delivered`` warning replaces the error it contradicts, the general
  ``qos-incompatible`` is left out next to the policy that does not match, and
  ``type-information-mismatch`` next to ``type-hash-mismatch``. ``--json`` prints a document of
  its own (``doctor_version: 1``) with every problem. The exit status is 0 (nothing or info
  only), 1 (a warning), 2 (an error) or 3 (a usage or runtime failure). The severity is not
  added to ``--list-codes`` or the ``--json`` snapshot; the schema is unchanged.
* ``diff`` and ``check`` name a document they cannot read (a directory) and exit 2 and 3;
  ``diff`` terminated on one. ``check``'s incomplete-discovery warning says nothing about
  0 unseen endpoints and names stdin as such (#249).
* Rolling no longer ships ``rmw_fastrtps_dynamic_cpp`` (removed upstream in
  ros2/rmw_fastrtps#923, released in rmw_fastrtps 9.6.1), which broke ``rosdep`` and the
  image build there (#245). The ``rmw_fastrtps_dynamic_cpp`` test dependency and the
  image's install of it are limited to Humble, Jazzy and Lyrical, and the weekly Rolling run
  tests ``rmw_fastrtps_cpp`` only. The tool still accepts ``rmw_fastrtps_dynamic_cpp``.
* CI: a new push to a pull request cancels its ``CI`` and ``Docs`` runs that are still going;
  runs on ``main`` and manual runs are never cancelled by a later one. ``CI result`` and
  ``Docs result`` fail when the changed paths were not determined or a job was skipped that
  should have run, which counted as passed (#278).
* CI: the Jazzy multi-container scenarios of a merge run in two halves on a runner each.
  ``scripts/integration_test.sh`` takes ``<k>of<n>`` and ``list``, and
  ``scripts/check_integration_shards.sh`` checks on pull requests that the halves add up (#279).
* The development image sets ``PYTHONDONTWRITEBYTECODE=1``: the containers run as root on
  the mounted repository, and the ``__pycache__`` directories they wrote next to the sources
  could not be deleted by the host user. The ``release`` image is unchanged.
* The documentation site is built with Zensical instead of MkDocs and Material for MkDocs
  (#243): ``zensical.toml`` replaces ``mkdocs.yml``, and ``scripts/build_docs.py`` builds
  the English and the Japanese site, since Zensical has no i18n plugin. The page URLs and the
  language selector are unchanged.

2.1.0 (2026-09-22)
-------------------
* A ready-to-run image on GHCR (#78): ``ghcr.io/atinfinity/fastdds_transport_viz`` with
  ``:<X.Y.Z>-<distro>``, ``:<distro>`` (Humble, Jazzy, Lyrical) and ``:latest`` (Jazzy),
  for x86_64 and arm64. It is the new ``release`` stage of ``docker/Dockerfile``
  (``ros:<distro>-ros-core`` with both packages in ``/opt/fastdds_transport_viz``, default
  command ``ros2 transport list``), built at every release tag by
  ``.github/workflows/release.yml`` and pushed only after ``scripts/image_smoke_test.sh``
  passed on every distribution and architecture. CI builds and smoke-tests it on Jazzy
  whenever ``docker/`` changes. ``docs/getting-started.md`` shows how to run it
  (``--net host --ipc host``, the environment to pass on, the web viewer).

2.0.1 (2026-09-22)
-------------------
Documentation and CI only; no change to the binary, the JSON document or the web viewer (#224).

* The user and developer docs are brought in line with 2.0.0: broken links and anchors,
  the landing pages, architecture, how it works, statistics, the web viewer, the Japanese
  pages, ``CONTRIBUTING.md``, the quality declarations and the issue templates.
* The README / docs example output, the web viewer screenshots and ``web/sample`` are
  regenerated with 2.0.0.
* The scale and verification results move from ``docs/development.md`` to the new
  ``docs/verification-log.md``; the budget table keeps only the rules, and
  ``development.md`` gains a release procedure.
* The type-rule probes behind #193, #206, #210 and #213 are committed under
  ``tools/probes/`` (ignored by colcon).
* CI checks the Markdown links offline with lychee (#225) and the workflows with
  actionlint (#226).

2.0.0 (2026-09-22)
-------------------
Breaking changes (the public API is declared in ``QUALITY_DECLARATION.md``):

* ``stats.lost[]`` keys are renamed and the direction is corrected (#122):
  ``receiver_participant_guid_prefix`` / ``from_locator`` become
  ``src_participant_guid_prefix`` / ``dst_locator``, with the new
  ``reporter_participant_guid_prefix``, and ``lost_packets`` is ``null`` when the reader's
  participant publishes no ``RTPS_LOST``. Documents with the old keys still load.
* ``measured.throughput_bytes_per_s`` and ``topics[].throughput_bytes_per_s`` are always
  ``null`` and ``stats.throughput`` is ``{}`` (#137): ``PUBLICATION_THROUGHPUT`` is not a
  rate, and the tool no longer subscribes to it. The table's ``RATE`` column is replaced
  by ``HZ`` (#143).
* ``type-name-mismatch`` is a reason on a ``NONE`` pair instead of a topic-level
  ``unmatched_reasons`` entry (#85), and where both endpoints announce an XTypes
  ``TypeInformation`` (Lyrical and later) the type names are no longer compared at all
  (#213).
* An endpoint whose node name is unknown has an empty name instead of
  ``_NODE_NAMESPACE_UNKNOWN_/_NODE_NAME_UNKNOWN_`` (#112).
* The tool, and ``ros2 transport list``, exit 1 on an RMW other than
  ``rmw_fastrtps_cpp`` / ``rmw_fastrtps_dynamic_cpp`` instead of running (#72).

Changes:

* A REP 2004 quality declaration, ``QUALITY_DECLARATION.md``: Quality Level 3, Linux only
  (Windows 10 is the declared exception), with the public API that the version numbers follow
  (#87). ``SECURITY.md`` at the repository root is the vulnerability disclosure policy.
* ``transport_viz_web`` stops its ``transport_viz`` child when it is sent SIGTERM or SIGHUP
  (#195), as it did on Ctrl-C: the default disposition used to end the server outright and
  leave the child running as a live DDS participant until its next frame hit the closed
  pipe. The server exits 0 and prints nothing.
* Every endpoint in ``--json`` carries ``type_information_hash``, the XTypes ``EK_COMPLETE``
  equivalence hash it announces (``""`` without one, as on Fast DDS 2.x), which the
  ``type-information-mismatch`` rule of #213 compares (#206). Declared in the schema;
  ``schema_version`` stays 1.
* Discovery Servers and their clients (#86). Every live participant has an entry in
  ``participants[]``, servers included, with ``discovery_protocol``, ``name``, ``vendor``
  and ``metatraffic_locators``; ``discovery_server`` names the server a client is inferred
  to use (the single SERVER in view, or in Easy Mode the auto-started server of the same
  host id; ``null`` otherwise, since a client's server list is not on the wire).
  ``discovery{}`` records how the tool joined (``observer_protocol``,
  ``discovery_servers``, ``easy_mode``). The verbose table footer lists the servers and how
  many participants each serves; the web viewer draws a server as a pill and links its
  clients with a dotted edge. ``web/sample/easy_mode.json`` is a capture. Additive.
* The web viewer renders on demand (#136): the model is built once per document, a
  selection only toggles classes, and the two filter inputs are debounced by 100 ms. On
  the large scale document the first render takes 53 ms instead of 156 ms.
* The web viewer's Table tab groups the pairs under a collapsible header row per topic
  (#144), with the topic aggregates of ``topics[]`` (endpoint counts, latency, loss,
  resends, unmatched reasons) that never reached the viewer before, and Collapse all /
  Expand all. Numeric columns sort numerically, missing values last.
* ``--stats`` one-shot runs stop on a settle rule instead of a fixed 5 s window (#168,
  #179, #200). A run ends once discovery is quiet, every ``RTPS_SENT`` writer the readers
  matched has been heard from and the number of ``RTPS_SENT`` entries measured towards a
  discovered reader has stopped growing for ``max(--quiet, 3 s)``; never before 5 s, and
  ``--timeout`` (default 30 s with ``--stats``) is the cap, where one stderr line names what
  is still missing. At 20 processes the fixed window had measured no pair at all on Jazzy
  and Lyrical; the rule measures all of them. ``--json`` gains ``stats.writers_announced``,
  ``writers_heard``, ``settled``, ``settled_at_s`` and ``measured_instances`` and
  ``discovery.stopped_on`` ``"settled"``; ``measured_instances`` is the same in a one-shot,
  under ``--quiet 0`` and in ``--watch``. Additive.
* Shipped statistics profiles (``config/statistics.xml``,
  ``config/datasharing_auto_stats.xml``): the statistics writers send on
  ``FastDDSStatisticsFlowControllerDefault`` like Fast DDS's built-in QoS (#154), the
  counter writers get a 500 ms heartbeat period on Fast DDS 3.x, where they otherwise
  deliver almost only on the 3 s periodic heartbeat (#152), and the ``HISTORY_LATENCY``
  writer keeps the last 100 samples instead of 10, which a starved CPU overran at 1000 Hz
  (#170). The files are generated by CMake for the Fast DDS of the build from one writer
  fragment, ``config/statistics_writers.xml.in`` (#159). ``fastdds.push_mode=false`` stays
  out on purpose: pull mode delivers no latency proof in 60 s on Jazzy.
* A pair with proven deliveries whose locators carried no packet during the observation
  reads ``(unmeasured, delivered)`` with ``delivered-without-measured-traffic`` instead of
  ``(idle)`` (#149): the link is not idle, the statistics samples did not arrive.
  ``(idle)`` stays for pairs without a proof. JSON and ``diff`` are unchanged.
* Incomplete discovery is reported (#133). A one-shot run ends after ``--quiet`` seconds
  without discovery events, and a large system falls silent between two batches of
  announcements, so the table could look normal while short of pairs. The tool compares
  the endpoints the live participants announce in ``ros_discovery_info`` with what it
  discovered: ``--json`` always carries ``discovery{}`` (``complete``, ``stopped_on``,
  ``events``, ``endpoints``, ``announced_not_discovered``), and an incomplete view prints
  one stderr line naming a longer ``--quiet`` / ``--timeout``. Defaults and exit codes are
  unchanged; ``diff`` ignores the field.
* Lost statistics samples are reported (#134): the document-level warning
  ``stats-samples-lost``, the table's ``statistics:`` footer, one stderr line in a one-shot
  run and ``stats.samples_lost`` / ``samples_rejected`` / ``samples_lost_at_start`` in
  ``--json``. What is lost while the statistics writers are still matching (5 s after each
  match) is the normal start-up burst, counted apart and never warned about.
* Fast DDS 3.x Easy Mode (``ROS2_EASY_MODE``) and its ``P2P`` builtin transport are
  verified on Lyrical 3.6.2 (launch test, ``easy_mode_shm`` / ``easy_mode_tcp`` scenarios,
  a CI entry) and by hand on Kilted 3.2.4 (#71). The ``fastdds discovery auto`` CLI that
  Fast DDS runs for every participant in Easy Mode reports on stdout, which landed in
  front of the ``--json`` document; the tool now routes it to stderr and says that it
  observes through this host's Discovery Server.
* Verified on large systems (#74): Nav2 + TurtleBot3 and a synthetic ``scale_load`` ladder
  up to 40 processes and 4000 pairs, with fixed budgets in ``scripts/scale_test.sh`` (the
  medium rung fails the script when a budget fails, #167) and ``FTV_PROFILE=1`` per-phase
  timings on stderr. Two fixes came out of it: the ``--quiet`` window counts only once
  something has been discovered (a busy host printed an empty table), and a Ctrl-C during
  a slow graph query no longer aborts the process.
* Metrics export (#83). ``transport_viz_web`` serves ``/metrics``: the latest document in the
  Prometheus text format, built when it is scraped, for a Grafana dashboard next to the rest
  of the robot. Pair gauges carry ``topic``, the writer and reader node, host and GUID
  labels: ``pair_transport{transport}``, ``pair_warning{code}`` and, with ``--stats``,
  ``pair_measured_transport{transport}``, ``pair_packets``, ``pair_bytes``,
  ``pair_delivered_per_second``, ``pair_latency_seconds{stat}``, ``pair_lost_packets`` and
  ``pair_resent_datas``; the ``shm_*`` gauges carry the tool's host, and ``up``,
  ``documents_total``, ``info``, ``last_document_timestamp_seconds`` and ``stats_enabled``
  describe the stream. A null value has no series, and the startup lines name the URL.
  ``transport_viz --csv`` (and ``ros2 transport list --csv``) prints one CSV row per pair
  (RFC 4180, LF line ends, an empty cell for null, lists joined with ``;``) with a header
  line, which ``--watch`` prints once. ``--csv`` is exclusive with ``--json`` and rejected
  by ``diff``. There is no throughput metric or column: ``throughput_bytes_per_s`` has been
  null since #137. Documents are unchanged (``schema_version`` 1).
* The web viewer's live mode keeps the frames it receives (#218). From the second frame on,
  the replay timeline follows the newest frame and the charts of a selected pair cover the
  kept frames. A move on the timeline stops on that frame while the frames keep coming
  (``live: viewing #k of N``), ``live ▶|`` / End / **Resume** follow the newest frame again,
  and **Save recording** downloads the kept frames as JSON Lines. The history lives in the
  page, bounded by ``?history=<MB>`` (default 512, ``0`` keeps none); over the bound the
  oldest tenth is dropped at once. ``transport_viz_web`` numbers its ``document`` events
  with SSE ``id:``, so the viewer counts the frames a slow page skipped, does not add the
  document sent again on a reconnect, and tells a restarted server. The series of a pair
  that leaves a recording for good now reads absent to the end (it read undefined past its
  first allocation, which the charts drew as values).
* The web viewer replays recordings (#82). ``transport_viz_web --record FILE`` writes every
  document of the live stream to ``FILE`` as it arrives - the same JSON Lines that
  ``transport_viz --watch --json > FILE`` prints - and the viewer opens such a file (Open,
  drag & drop, ``?src=``) with a timeline: a slider, previous / next frame (also the arrow
  keys), previous / next frame with changes, a tick per such frame, ``&frame=N`` in the
  address, and the ``diff`` key that tells how a pair is followed across frames. Each frame
  is marked with its own ``changes``; the selection follows its pair or its nodes, and the
  card of a selected pair charts its transport, ``delivered/s``, per-interval latency and
  lost packets over the whole recording, with a click to jump. The file is read in chunks
  and never held whole, so a recording of hundreds of megabytes opens in a couple of
  seconds. A file with one document is still a document, **Compare with…** leaves the
  replay, and a recording stands for its last document wherever one document is expected.
  Documents are unchanged (``schema_version`` 1). ``scripts/integration_test.sh
  record_flip`` records a transport flip on every image; ``web/sample/recording.jsonl`` is
  its Jazzy capture.
* Type matching now mirrors Fast DDS 3.x (#213). Where both endpoints announce an XTypes
  ``TypeInformation`` - every ROS 2 endpoint on Lyrical and later - Fast DDS matches them
  when the complete *or* the minimal type identifiers agree, and ignores the type names.
  The tool now does the same. A pair whose identifiers both differ is ``NONE`` with the
  reason ``type-information-mismatch`` (it was a warning on a pair that kept its
  transport, and was checked only when a side lacked a ROS 2 type hash), which on Lyrical
  also covers two versions of one ROS 2 message: those were shown with a transport and
  ``type-hash-mismatch``, although Fast DDS never matches them. Two names for one type
  are matched, with the reason ``type-names-differ-same-type``, instead of ``NONE`` with
  ``type-name-mismatch``. A peer created with ``fastdds.type_propagation=minimal_bandwidth``
  announces only the minimal identifier, which ``--json`` now records as
  ``type_information_minimal_hash`` on each endpoint (``schema_version`` unchanged, empty
  when read from an older document). ``--stats`` warns
  ``type-information-mismatch-but-delivered`` if such a pair is proven delivered anyway.
  Fast DDS 2.x announces no ``TypeInformation``, so Humble and Jazzy keep the name rule.
* Services and actions are one row each under ``--all``, instead of their raw ``rq/`` /
  ``rr/`` topics (#84). A service is two DDS topics that both demangle to the same ROS
  name, so ``--all`` printed two rows with identical text; an action is eight of them, the
  five ``rcl_action`` members under ``<action>/_action/``. They now collect into one
  ``SERVICE`` / ``ACTION`` row per client-server pair, named after the service or action
  and after both sides (participant prefix where the node name is unknown, as service
  endpoints carry none). The two sides are *directions of travel* rather than request and
  reply, which is what lets an action fit on one line: ``PUBS`` and ``SUBS`` count the
  member pairs each way, so a complete service reads ``1``/``1`` and a complete action
  ``3``/``5``, and ``feedback`` and ``status`` fold in with the replies. Endpoints in no
  pair keep a half-open row (``- -> /talker``), so an uncalled parameter service stays
  visible - on a single node that turns 14 rows into 7. ``ACTION`` is claimed only when the
  names *and* the types agree, because ``/_action/`` is not reserved and a plain service
  may wear an action's exact DDS names (``ros2 action list`` is itself fooled by a
  ``feedback`` / ``status`` pair); a group that fails the check falls back to ``SERVICE``
  or to plain topics. ``<node>/_service_event`` stays a plain topic, being visible in the
  default view. ``--json`` gains ``kind`` / ``group`` / ``direction`` on each entry of
  ``topics[]`` (``schema_version`` unchanged, the raw topics still in the document, and a
  document written before them is classified again when read back), and the web viewer's
  Table tab groups the same way with a ``SERVICE`` / ``ACTION`` badge; the graph is
  unchanged. ``web/sample/services.json`` is a capture to try it on.
* Measured why the Humble type-definition gap cannot be closed, and said so in the
  Limitations (#193). Fast DDS carries an older description of a type than the ROS 2 type
  hash (``TypeIdV1``, ``TypeObjectV1``, ``TypeInformation``), which looked like a way to
  tell two definitions of one message apart on Humble, where the rmw announces no
  REP-2011 hash. It is not: no Humble endpoint announces any of the three (0 of 36 across
  17 type names, under ``rmw_fastrtps_cpp`` and ``rmw_fastrtps_dynamic_cpp`` alike), and
  neither does Jazzy (0 of 40) - ``rmw_fastrtps``'s ``TypeSupport`` is a plain
  ``TopicDataType``, so nothing is registered in the ``TypeObjectFactory`` that Fast DDS
  2.x fills those parameters from, and they never reach the wire. The gap is
  publisher-side and no setting of the tool's own participant can recover a value the
  sender never wrote, so no detection is shipped and no field is added. The four
  Limitations sections now state this as a measured fact with the remedy (rebuild every
  node against the same message package; observe the same graph from a machine with Jazzy
  or later, where the tool does report the mismatch), and ``docs/development.md`` records
  the numbers and the Fast DDS source chain. Fast DDS 3.x does fill the XTypes 1.3
  ``type_information`` on every endpoint, which is tracked separately for the non-ROS-peer
  case.
* Pairs delivered inside one process are named, and no longer keep a ``--stats`` one-shot
  waiting (#201). Fast DDS hands a sample from a writer to a reader of the *same process*
  inside the participant (``intraprocess_delivery``, ``FULL`` by default) and puts nothing
  on a transport - it beats data-sharing too - so no ``RTPS_SENT`` or ``DATA_COUNT``
  counter can ever move for such a pair, while ``HISTORY_LATENCY`` proves the delivery.
  The tool recognises it from the GUID prefixes (equal first 8 bytes of an eProsima
  prefix, what ``RTPSDomainImpl::should_intraprocess_between()`` compares), gives the pair
  the reason ``intra-process`` on every run and every distribution, and shows
  ``(intra-process)`` in the ``MEASURED`` column instead of ``(unmeasured, delivered)``.
  A same-process data-sharing pair gets ``intra-process`` in place of
  ``datasharing-unverified-by-traffic`` and no ``certain`` upgrade from a silent
  ``DATA_COUNT``. Such pairs leave ``stats.pairs_delivered``, as data-sharing pairs
  already did, so they no longer feed ``pairs_delivered_unmeasured`` /
  ``pairs_delivered_absent``, ``rtps-sent-absent`` or the ``stats_watch_coverage``
  denominator. The settle rule gains "nothing is measurable": ``stats.measurable_pairs``
  counts the pairs whose two ends are in different processes (over-approximating QoS
  compatibility, the tool's own participants excluded), and a run with 0 of them settles
  at the 5 s minimum window rather than burning ``--timeout`` and then warning that no
  ``RTPS_SENT`` entry towards a reader was measured. A publisher-only system settles the
  same way. ``stats.measurable_pairs`` is additive in ``--json``; ``schema_version``
  stays 1. The ``rtps-sent-absent`` remedy no longer blames Fast DDS 3.6 alone: Fast DDS's
  built-in statistics writers are in pull mode on every version, so ``config/statistics.xml``
  is the answer everywhere.
* A multicast-only pair now lets a ``--stats`` one-shot settle (#196): the settle rule
  counted ``RTPS_SENT`` instances towards a discovered reader's *unicast* port only, while
  the measurement attributes packets to any locator the reader receives on, so a run whose
  readers announce a multicast group and no unicast locator settled at ``--timeout``
  instead and printed "no measured RTPS_SENT entry to a discovered reader" although every
  packet had been attributed. The rule now counts an instance whose destination is a
  reader's unicast ``(kind, port)`` or a multicast group the reader announces, matched on
  the whole locator; the ``#179`` exclusion of metatraffic and the tool's own ports is
  unchanged, and needs no exception for ``239.255.0.1:7400``, which is a participant
  locator that no endpoint announces. No output or schema change.
* ``transport_viz_web`` asks the browser to reconnect a second after a lost connection
  (#191): the ``/events`` stream now opens with ``retry: 1000`` instead of leaving the
  browser's own default (3 s in Chrome), so the viewer's "live: connection lost,
  reconnecting…" banner clears sooner. The server already sends the latest document to
  every new connection, so a reconnect heals the view without waiting for the next
  ``--interval``; the browser test covers the banner and the recovery.
* Type mismatches on the same topic (#85): a writer and a reader whose DDS type names
  differ are a ``NONE`` / ``certain`` pair with the reason ``type-name-mismatch``
  (it used to be a topic-level ``unmatched_reasons`` entry, so the two endpoints were not
  shown as a pair at all), and no traffic is attributed to it -
  ``type-name-mismatch-but-delivered`` when the statistics say otherwise. The same type
  name with two different ROS 2 type hashes (REP-2011) keeps its transport and gains the
  warning ``type-hash-mismatch``: on Fast DDS 2.x the pair matches and delivers while the
  subscription gets nothing, on 3.x it never matches. The hash is read out of the
  endpoint's ``USER_DATA`` and published as ``type_hash`` on every endpoint of
  ``--json`` (``""`` when it announces none, as on Humble); a ``type hash`` row in the web
  viewer's endpoint panel. Additive, ``schema_version`` stays 1.
* Per-endpoint data-sharing segment visibility in ``--json`` (#163):
  ``datasharing_segment_visibility`` (``visible``, ``not-visible``, ``unprobed``) on every
  writer and reader, the evidence behind ``datasharing-*-segment-not-visible``; probed only
  for an endpoint on the tool's host whose QoS announces data-sharing. Round-tripped by
  ``diff``; a ``data-sharing`` row in the web viewer's endpoint panel. Additive.
* Per-participant SHM ports and visibility in ``--json`` (#125): a ``participants``
  array with one entry per discovered participant (``guid_prefix``, ``host_id``, ``host``,
  ``host_name``, ``own``, ``shm_visibility``) and its announced SHM ports on the tool's
  host with the lock state probed from the tool's IPC namespace (``held``, ``own``,
  ``absent``, ``stale``, ``unknown``, ``unprobed``), ``announced_by`` and ``proof``;
  ``shm.unknown_ports`` next to ``missing_ports``. The web viewer shows it as an ``shm``
  row of the endpoint panel. Additive, ``schema_version`` stays 1.
* A delivered rate per pair (#143): the ``HZ`` column of the table (right of ``LATENCY``),
  ``measured.delivered_per_s`` in the document and ``Hz`` in the web viewer count the
  ``HISTORY_LATENCY`` samples the reader-side participant reports, one per delivered sample
  on every path (UDP, SHM, same-process, data-sharing), as (samples - 1) / (last - first
  source timestamp): the whole observation in a one-shot run, the last 5 s in ``--watch``
  (``delivered_per_s_window_s``). ``null`` and a blank cell under two samples. When the
  tool's reader misses samples of the reporting participant (sequence gaps; the ceiling is
  the depth of 100 every 50 ms, 2000 samples/s), every rate read from it is a lower bound:
  ``≥`` in the table, ``delivered_per_s_lower_bound`` in the document. The
  ``HISTORY_LATENCY`` reader depth goes from 10 to 100; the medium scale rung stays within
  its budgets. ``throughput_bytes_per_s`` stays ``null``, the diff ignores the rate, the
  properties are optional and the schema version is unchanged. ``rate_load`` and the
  ``rate_stats`` integration scenario verify the rate at 10, 100 and 1000 Hz on SHM,
  same-process and data-sharing pairs.
* An unmeasured pair is no longer blamed on the tool when no lost sample explains it (#152).
  ``stats.pairs_delivered_absent`` counts the pairs with a delivery proof and no measured
  packet that the tool never saw an ``RTPS_SENT`` instance for, and every such pair of a run
  that lost no counter sample; they raise the new document-level warning
  ``rtps-sent-absent`` (one stderr line, the ``statistics:`` footer, the web viewer), whose
  remedy is the shipped statistics profile: on Fast DDS 3.6 the statistics writers deliver
  almost only on their 3 s periodic heartbeat. ``stats-samples-lost`` now counts only the
  pairs a loss can explain, and both warnings can appear in one run. The property is
  optional, so documents written earlier still validate and the schema version is unchanged.
* A ``--watch`` frame on a large graph is two to five times faster (#135): 152 ms instead of
  344 ms at 20 processes and 2400 pairs with ``--stats``, 1.6 s instead of 8.9 s at 40
  processes. The ROS graph is queried only on the frames that follow a discovery event or a
  ``ros_discovery_info`` sample, or come within 5 s of the last event, instead of twice per
  topic on every frame; and the previous frame is kept by move for its ghost rows instead of
  being copied, summarized and given its statistics a second time. ``scripts/scale_test.sh``
  also times a ``--watch`` run without ``--stats``.
* The tool keeps up with the statistics its readers are sent, on systems where it used to
  miss most of them (#141). Two things changed. ``StatsObserver`` now owns a thread that
  takes from every reader every 50 ms, for as long as the observer lives -- in both modes
  and while ``--watch`` is paused; until now the only drain during ``--watch`` was the one
  ``snapshot()`` does inside ``collect()``, once per ``--interval`` (two seconds by default)
  and not at all while paused, and the readers keep only the newest sample of an instance,
  so what bounds the loss is the time between two takes. And the readers no longer take the
  Fast DDS default resource limits: the statistics topics are keyed, the default allows ten
  instances per reader, and past that a reader stops receiving a participant's samples
  altogether -- the same limit the tool already warns about on the writer side. Instances
  and ``max_samples`` are now unlimited and only ``max_samples_per_instance`` is bounded,
  because a total cap would refuse samples once enough instances exist and a refusal is
  counted as ``samples_rejected``. At 20 processes and 2400 pairs this takes the 5 s
  statistics coverage of a one-shot run from 0.947 (the build just before this change) to 1.0
  and the one-shot table from one measured pair to all 2400.
  ``HISTORY_LATENCY`` also goes best-effort and volatile: it is by far the loudest topic,
  nothing it carries is cumulative, it is the only one that never reads ``first``, and
  receiving it reliably costs more than it is worth -- measured at the same size, its
  acknacks and retransmissions dropped the coverage to 0.746 and took the ``--watch`` frame
  p95 to 20 s. Its losses are now visible, counted apart in
  ``stats.samples_lost_latency`` (below), which is a report rather than a regression: the
  samples were being discarded before too, silently, by a reliable reader overwriting its
  own unread history.
* ``stats.writers_incompatible_qos`` counts the statistics DataWriters the readers could not
  match because the writers' QoS is incompatible with theirs (#141). Nothing such a writer
  publishes is ever received and nothing is counted as lost either -- a reader is only told
  about the samples of writers it did match -- so that loss was invisible, which is the one
  thing #134 set out to end. Writers, not samples: folding them into ``samples_rejected``
  would take back the meaning #134 gave it. The property is optional, so documents written
  earlier still validate and the schema version is unchanged, and it raises no warning code:
  with ``FASTDDS_STATISTICS`` set as the docs recommend the number is zero, and it is the
  profile of the observed nodes that would have to change for it not to be.
* Losing a ``HISTORY_LATENCY`` sample and losing a counter sample are no longer one number
  (#141). The latency reader is best-effort by design -- that is what lets the tool keep up
  -- so it reports every sequence gap in the loudest topic there is, and ``samples_lost``
  therefore grew by orders of magnitude in the very change that took the 5 s statistics
  coverage at 20 processes to 1.0 (from 0.74 in the #74 measurement, before #137, and from
  0.947 just before this change): the tool measures every pair and says louder than ever
  that it cannot keep up. ``stats.samples_lost_latency`` now counts that part apart -- as a
  part of ``samples_lost``, so nothing about the existing field changes -- and the
  ``stats-samples-lost`` warning, the one stderr line, the table's ``statistics:`` footer,
  the web viewer's meta bar and the scale harness's dropped-samples count all judge
  ``samples_lost`` without it and name the latency losses separately (the count is
  record-only: ``stats_watch_coverage`` replaced its ``stats_dropped_samples`` budget,
  #147). The two are not
  the same failure: a counter is read as ``last - first`` over the observation window, so
  losing a counter sample shortens the window that difference covers and, when it leaves an
  instance with fewer than two samples in it, costs the entity its measurement, while a
  latency sample is one observation reduced to a mean and a max, so losing one only
  coarsens a number the pair still shows. The property is optional, so documents written
  earlier still validate and the schema version is unchanged.
* The ``RATE`` column is gone, and the tool no longer subscribes to
  ``PUBLICATION_THROUGHPUT``. That statistic is not a rate: Fast DDS publishes one sample
  per ``write()`` whose value is that sample's payload divided by the interval since the
  same writer's previous ``write()``, so a writer that sends one burst and then falls
  silent was shown orders of magnitude too fast (``/parameter_events`` reached 1.7 GB/s at
  scale) and an idle writer kept its last value. Averaging cannot repair it either: the
  statistics readers keep one sample per instance of a counter topic and are drained
  every 50 ms, so everything but the newest value is gone.
  ``PUBLICATION_THROUGHPUT_TOPIC`` is out of the documented ``FASTDDS_STATISTICS`` value and
  out of the shipped XML profiles. The JSON keys stay so
  that documents written earlier keep validating, fixed to ``null``
  (``measured.throughput_bytes_per_s``, ``topics[].throughput_bytes_per_s``) and to ``{}``
  (``stats.throughput``); the schema version is unchanged. The cumulative counters an
  honest rate can be computed from are already in the document -- ``stats.data_count`` and
  ``stats.traffic`` next to ``observation_seconds`` -- and ``docs/statistics.md`` says how;
  bringing a real rate column back is #143 (#137).
* ``RTPS_LOST`` was matched in the reverse direction: the ``lost`` of a pair was what the
  writer's participant missed from the reader's, and real writer → reader loss never
  showed. Fast DDS publishes ``RTPS_LOST`` from the receiving participant with the sender's
  GUID and the receiver's own locator the sender addressed; a pair now counts what the
  reader's participant reports from the writer's participant on the reader's unicast
  locators (multicast destinations are left out). The loss belongs to the participant pair:
  every pair between the same two participants shows it, and the topic's ``lost_packets``
  counts each report once. When the reader's participant publishes no ``RTPS_LOST`` the
  loss is unknown: ``lost_packets`` is ``null`` in the JSON (pair and topic) and the
  ``LOSS`` column shows ``- lost``, while the other reliability counters stay. The
  ``stats.lost[]`` keys are renamed to ``src_participant_guid_prefix`` / ``dst_locator``,
  with the new ``reporter_participant_guid_prefix`` (schema version unchanged; documents
  with the old ``receiver_participant_guid_prefix`` / ``from_locator`` still load). A
  ``diff`` of a capture taken before this change against one taken after it can show
  ``rtps-packets-lost`` moving between pairs. New integration scenario
  ``stats_loss_multi_container`` (#122). The loss on a multicast destination stays out of
  the count, and #130 measured what it would have been: Fast DDS spends one statistics
  sequence number per socket a multicast send goes out on, so a sender with N interfaces
  reads as exactly N lost packets per message at a receiver in another network namespace,
  while nothing is lost on the wire (``scripts/multicast_stamping_test.sh``, #130).
* ``stats-writer-instance-limit-suspected``: the remedy named
  ``FASTDDS_DEFAULT_PROFILES_FILE``, which Fast DDS 2.x does not read, while 2.x (Jazzy's
  2.14) is where the statistics DataWriters keep the 10-instance limit. It now names
  ``FASTRTPS_DEFAULT_PROFILES_FILE`` for Fast DDS 2.x and ``FASTDDS_DEFAULT_PROFILES_FILE``
  for 3.x. Fast DDS 3.5 made the limit unlimited by default, so a tool built with 3.5 or
  later (Lyrical, Rolling) no longer reports the warning, which could only be a false alarm
  there; such pairs get ``delivered-without-measured-traffic`` or ``no-traffic-observed``
  (#127).
* Native-buffer companions (``rmw_fastrtps_cpp`` on Lyrical and later): a writer or reader
  of a type with an unbounded ``uint8[]`` field gets a companion on ``<topic>/_buf_cpu`` in
  the same participant, and when every subscription supports native buffers the samples go
  through the companions only. The parent pair showed 0 DATA submessages, no heartbeats and
  no delivery while the data flowed. The tool links each companion to its parent (same
  participant, kind and type, several candidates told apart by the entity key) and adds the
  companion's per-entity counters (delivered samples, DATA_COUNT, resends, heartbeats, gaps,
  acknacks, nackfrags, latency) to the parent pair, which gets
  ``buffer-companion-folded``. The companion topic keeps its own numbers with
  ``buffer-companion`` and is shown only with ``--all`` (and with "hide ROS internal
  topics" off in the web viewer) when all its endpoints are linked; an unlinked one stays
  visible with ``buffer-companion-unmatched``. New optional endpoint field
  ``buffer_parent_guid`` in the JSON (schema version unchanged). A ``diff`` of a capture
  taken before this change against one taken after it lists the companion pairs as removed
  unless ``--all`` is given (#119).
* Split IPC namespaces seen from one side's namespace (``shm-reader-port-not-visible`` /
  ``shm-writer-port-not-visible``): a participant counts as listening in the tool's
  namespace when every SHM port of it is held there and one of them is announced by no
  other participant and by an endpoint other than its ``ros_discovery_info`` reader. A held
  port whose number another participant announced too made the participant undecidable, so
  a talker whose 7000+ number a second node in the listener's namespace also took was
  ``SHM`` / ``certain`` without a warning while nothing arrived. The reader's 7000+ port no
  longer counts as proof: any Fast DDS participant of the namespace takes such numbers,
  whatever its domain. Humble, with one SHM port per participant numbered per IPC
  namespace, cannot tell this case. New integration scenario
  ``hostnet_split_shm_shared_port`` (#118).
* ``--stats``: ``stats.participants_with_stats`` (and the footer's "statistics from N
  participant(s)") lists the participants that published a statistics sample, taken from
  the sample's writer GUID. It also held the participants named in a sample: the remote
  sender of ``RTPS_LOST`` (the tool's own participants, from the nodes' lost multicast
  discovery datagrams, also of earlier runs since statistics are TRANSIENT_LOCAL) and the
  remote writer of ``HISTORY_LATENCY``. When only the reader's participant had statistics,
  the writer's counted as having them, so ``stats-not-enabled-on-writer`` was missing and
  a data-sharing pair could get ``datasharing-confirmed-no-traffic`` with ``certain``
  confidence. Older JSON documents can keep the extra prefixes. The launch test adds a pair
  with statistics on the listener only; ``stats_multi_container`` and
  ``hostnet_split_stats`` check the exact set (#113).
* Node names across IPC namespaces: the tool reads ``ros_discovery_info`` itself, with a
  reader on its raw participant that announces only the non-SHM unicast locators the
  participant listens on (like the statistics readers), and names the endpoints the ROS
  graph API cannot name from it. rclcpp's participant announces SHM, so a same-host node in
  another IPC namespace than the tool wrote those samples into its own ``/dev/shm`` and the
  tool showed ``_NODE_NAMESPACE_UNKNOWN_/_NODE_NAME_UNKNOWN_``. On Humble the reader has a
  participant of its own without the SHM transport (Fast DDS 2.6 gives a participant with
  SHM only the SHM locator of a same-host endpoint). A name that is still unknown
  (a node or tool with SHM only, or a node of another ROS distribution) is now empty, like a
  raw DDS endpoint's, instead of merging every such endpoint into one node: the table labels
  it by GUID and the web viewer shows its participant. ``diff`` and the web viewer read the
  unknown name of older JSON documents as empty, so ``diff --key node`` matches such pairs by
  GUID where it matched them by that name before. New dependencies ``rmw_dds_common`` and
  ``rosidl_typesupport_fastrtps_cpp``. Integration scenarios ``hostnet_noipc_shm`` and
  ``hostnet_split_*`` check the node names (#112).
* ``--stats`` on a split IPC pair: the new warning
  ``shm-ipc-namespace-split-but-non-shm-traffic`` flags non-SHM packets (UDP, TCP) measured
  during the observation between endpoints that both announce SHM and were judged to be in
  different IPC namespaces. Fast DDS sends same-host traffic between them over SHM only, so
  the split detection may be wrong; the verdict stays ``NONE`` / ``certain`` and the
  description asks for a report. Data-sharing splits without SHM on one side are not flagged
  (the other endpoints of the two participants use UDP), nor are kinds seen only before the
  observation (#111).
* Same host id, separate IPC namespaces, data-sharing: a data-sharing pair whose endpoints
  use different ``/dev/shm`` is ``NONE`` / ``certain`` with ``shm-ipc-namespace-split``
  instead of ``DATA_SHARING`` (Fast DDS pairs them on QoS alone, the reader cannot open the
  writer's history and no sample arrives). The evidence is the SHM port evidence of #101
  when both announce SHM, or the new ``datasharing-reader-segment-not-visible`` /
  ``datasharing-writer-segment-not-visible`` (the writer's history is in the tool's
  ``/dev/shm`` and the reader's notification segment is not, or the reverse), which works
  without the SHM transport. The warning's description covers data-sharing segments and its
  remedy adds ``data_sharing`` OFF. Such a reader no longer makes the writer's other
  data-sharing readers ``datasharing-ambiguous-mixed-readers`` under ``--stats``. The
  ``shm`` object counts the readers' notification segments in the new
  ``datasharing_notifications`` instead of ``datasharing_unmatched``. Integration scenarios
  ``hostnet_split_datasharing`` and ``hostnet_split_datasharing_udp`` (#110).
* ``--stats`` across IPC namespaces: the statistics readers announce only the non-SHM
  unicast locators the tool's participant listens on (UDP, or TCP with ``LARGE_DATA``),
  read once from a probe reader. A same-host writer in another IPC namespace than the tool
  selected SHM for its statistics, wrote them into its own ``/dev/shm`` and showed
  ``stats-not-enabled-on-writer``; they now arrive over the network stack, and a split
  pair shows its undelivered SHM traffic. The ``stats-not-enabled-on-writer`` description
  adds a writer with no transport in common with the statistics readers (SHM only).
  Integration scenario ``hostnet_split_stats`` (#106).
* Same host id, separate IPC namespaces: a pair whose participants listen for SHM in
  different ``/dev/shm`` is ``NONE`` / ``certain`` with the warning
  ``shm-ipc-namespace-split`` instead of ``SHM`` (Fast DDS selects SHM there and every
  sample is lost). The evidence is ``shm-port-collision`` (both announce the same SHM port
  number, which one participant per IPC namespace can listen on) or
  ``shm-reader-port-not-visible`` / ``shm-writer-port-not-visible`` (from the tool's IPC
  namespace every port of one side is held and a port of the other is not). ``--stats``
  keeps such a pair ``NONE``, since the writer's SHM traffic is expected, and adds
  ``shm-ipc-namespace-split-but-delivered`` when a delivery is proven. New sample
  ``web/sample/shm_split.json``; integration scenarios ``hostnet_split_shm`` and
  ``hostnet_split_shm_visible``. The descriptions of ``shm-not-visible`` and
  ``host-id-match-but-ip-differs`` point to the new warning (#101).
* Shared-memory line: the tool's own participants are found with
  ``DomainParticipantFactory::lookup_participants()`` instead of through endpoints that
  resolve to its node name (on Lyrical and Rolling rclcpp creates none, so the tool's rmw
  participant counted as a node), and its own SHM ports include every port lock the
  process holds (the discovery participant announces none). Either gap let a node in
  another IPC namespace with a colliding port number look visible. The ``shm-not-visible``
  description adds that nodes with the same host id in different IPC namespaces still
  pick SHM between themselves and lose every message (#51).
* Web viewer: compare two documents (``Compare with…``, ``?src=a&diff=b[&key=guid]``) and
  highlight the ``changes`` object of a ``transport_viz diff --json`` file or a live frame:
  ``+`` / ``~`` / ``-`` marks in the table with ``before → after`` transports and ghost
  rows, halos and dotted ghost edges in the graph, a ``changes only`` switch and the
  ``changes:`` summary; live marks stay three frames like ``--watch``. The comparison is
  a JavaScript port of ``diff_snapshots()`` tested against the binary's output on the
  shared fixtures (``web/sample/diff.json``). Hidden elements no longer show through a
  ``display`` rule (the live indicator was visible on a static page) (#77).
* ``transport_viz diff <before.json> <after.json>``: compare two saved ``--json``
  documents without observing anything (change a profile or an environment variable, run
  again, see what moved). The after snapshot is printed with the ``+`` / ``~`` / ``-``
  marks, ghost rows and ``changes:`` line of ``--watch``, or with ``--json`` as the after
  document plus the ``changes`` object. Pairs are matched by ``(topic, writer node, reader
  node)`` by default (``--key node``), so restarting the nodes between the two runs is not
  a change (the node key also ignores the locator port numbers a restart renumbers);
  ``--key guid`` matches by GUIDs as ``--watch`` does. ``--changes-only`` keeps
  the topics that moved; ``--topic``, ``--node``, ``--all`` and the rendering options apply
  to both documents. One document may be ``-`` (stdin) and a ``--watch --json`` log counts
  by its last document. Exit status 0 without changes, 1 with, 2 on an error (#77).
* The ``changes`` object (``--watch --json`` and ``diff --json``) gains ``key``
  (``guid`` / ``node``), ``writer_node`` / ``reader_node`` in every pair key, the before
  GUIDs in ``changed_pairs[].from`` and, for ``diff``, ``before`` (``observed_at`` and
  ``domain`` of the before document); ``schema_version`` stays 1. New library functions
  ``parse_json()`` (the inverse of ``render_json()``) and ``diff_snapshots()``.
* The tool refuses to start on an RMW other than ``rmw_fastrtps_cpp`` (exit 1, the
  message names the RMW and the fix), asking the RMW layer itself before any participant
  is created, so an unset ``RMW_IMPLEMENTATION`` resolves to the distro's default.
* ``rmw_fastrtps_dynamic_cpp`` is supported: the full test suite and the multi-container
  scenarios pass on it (Jazzy and Lyrical locally; CI runs the suite on it for Humble,
  Jazzy and Lyrical on x86_64), so it is accepted silently instead of with a warning
  (#73). ``compose.yaml`` honours ``RMW_IMPLEMENTATION`` from the host shell.
* ``--advise``: what to change to get past the reason codes in use. Every code now has a
  remedy (one sentence naming the environment variable, XML element or QoS policy) or an
  explicit none. The flag adds a ``fix <code>: ...`` line under each pair for its codes
  that have one and the remedy under each code of the legend (implies ``-v`` and
  ``--explain``; toggled with ``f`` in ``--watch``). ``--list-codes`` prints the remedy after
  each description, ``--json`` carries ``reason_code_remedies`` (same keys as
  ``reason_code_descriptions``, ``null`` for none; always emitted, ``schema_version``
  stays 1) and the web viewer shows them under the descriptions. The remedies that a few
  descriptions used to contain (``shm-stale-files``, ``shm-nearly-full``,
  ``stats-not-enabled-on-writer``, ``stats-writer-instance-limit-suspected``,
  ``datasharing-unverified-by-traffic``, ``no-traffic-observed``,
  ``latency-clock-skew-suspected``) moved into the remedy, so each is said once.

1.1.0 (2026-09-12)
-------------------
* ``--locators``: a line under each pair of the verbose table with the locator the tool
  selected from the reader's announced locators and, with ``--stats``, the locators that
  actually carried packets. Implies ``-v``; ignored with ``--json``. Toggled with ``l``
  in ``--watch``.
  For an SHM verdict the selected locator is the reader's ``/dev/shm`` port, so it lines
  up with the ``fastrtps_port<N>`` files in the shared-memory line.
* JSON gains ``pairs[].locator`` (nullable, with a ``multicast`` flag) and
  ``pairs[].measured.locators[]`` (per-locator ``packets``/``bytes`` as deltas over the
  observation, so they are a breakdown of ``measured.packets``/``bytes``). Both are
  always emitted, not gated by ``--locators``; ``schema_version`` stays 1.
* New warning ``measured-locator-mismatch``: the transport kind agrees but the locator
  the prediction selected carried no packets at all, so the traffic took another locator
  the reader also announced - typically a different interface of a multi-homed host.
* ``--watch`` marks a pair whose selected or measured locator changes.
* Web viewer: the selected locator is marked in the reader's locator list, and the
  ``Measured`` column carries the addresses next to their transports.
* Supported distributions: ROS 2 Lyrical Luth (Fast DDS 3.6) replaces Kilted, which
  reaches EOL in December 2026. Humble, Jazzy and Rolling are unchanged.

1.0.0 (2026-09-06)
-------------------
* Initial release: predicts which Fast DDS transport (``UDPv4``, ``UDPv6``, ``TCPv4``/
  ``TCPv6``, ``SHM``, zero-copy ``DATA_SHARING``) each ROS 2 topic is communicated over
  and why, from Fast DDS discovery data alone; every verdict carries machine-readable
  reason codes (``--explain``, ``ros2 transport codes``).
* QoS request/offer compatibility check: pairs whose reliability, durability, deadline,
  liveliness, ownership or partition do not match are shown as ``NONE`` with the policy
  that breaks them.
* Measurement with ``--stats`` via the Fast DDS statistics module: the transport that
  actually carried packets, payload rate (``RATE``), write-to-notification latency
  (``LATENCY``), lost/resent packets (``LOSS``), host names and process ids, and proof of
  zero-copy data-sharing delivery through ``HISTORY_LATENCY``/``DATA_COUNT``; a
  measurement that contradicts the prediction is flagged.
* Several front-ends: a colored table, ``--watch`` (live terminal view marking
  added/changed/removed pairs), ``--json`` with a published JSON Schema, and a web viewer
  (graph/table view, live updates through ``transport_viz_web``).
* ``--topic``/``--node`` regex filters, ``--all`` for services/actions and non-ROS DDS
  topics.
* Shared-memory report: ``/dev/shm`` capacity, Fast DDS segments/ports/data-sharing
  histories in it, stale leftovers, and whether the observed nodes actually share it.
* Supports ROS 2 Humble (Fast DDS 2.6, prediction only — no statistics module in the
  binary), Jazzy (Fast DDS 2.14) and Kilted (Fast DDS 3.2), on x86_64 and arm64.
