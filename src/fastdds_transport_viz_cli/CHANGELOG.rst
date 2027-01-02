^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package fastdds_transport_viz_cli
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

3.1.1 (2027-01-02)
------------------
* No changes.

3.1.0 (2027-01-02)
------------------
* No changes.

3.0.3 (2026-12-17)
------------------
* No changes.

3.0.2 (2026-12-17)
------------------
* No changes.

3.0.1 (2026-12-15)
------------------
* No changes.

3.0.0 (2026-12-13)
------------------
* ``ros2 transport list`` takes topic names as arguments (``ros2 transport list /chatter /tf``)
  and shows only the topics with exactly these names; ``--topic REGEX`` stays for the rest (#600).

2.12.0 (2026-12-13)
-------------------
* The MCP server adds ``list_hosts`` (the hosts and the merged rows of a ``transport_viz_hosts``
  document with ``seen_by`` and the flags ``one-sided``, ``views-disagree`` and ``ambiguous``), and
  ``list_pairs`` takes ``host`` to read the document of one host of such a document (#587).
* ``transport_viz graph`` draws UDPv4 in the darker blue of the web viewer's light theme
  (``#2681c4``), which reaches WCAG AA contrast (#566).

2.11.0 (2026-12-11)
-------------------
* No changes.

2.10.0 (2026-12-11)
-------------------
* ``fastdds_transport_viz_cli.testing`` adds ``assert_transport``, ``assert_policy``, ``check`` and
  ``assert_no_problems`` for unittest, pytest and launch_testing: they run ``transport_viz check`` /
  ``doctor`` with ``--json`` (the verdict is the binary's, not Python's), run again while the system
  starts and tell a failed assertion from a tool that cannot answer (``docs/testing.md`` and ``.ja.md``).

2.9.0 (2026-12-10)
------------------
* The package ``ros2transport`` is renamed to ``fastdds_transport_viz_cli``. The command is
  unchanged: ``ros2 transport`` and all its verbs work as before. The Python module, the
  ``ros2cli`` extension point group (``fastdds_transport_viz_cli.verb``) and the
  ``exec_depend`` of ``rqt_transport_viz`` use the new name. A source build must remove
  ``build/ros2transport`` and ``install/ros2transport`` once, or the old package keeps
  registering the ``transport`` command next to the new one (#486). The ``serverInfo.name`` of
  the MCP server is now ``fastdds_transport_viz_cli``.

2.8.0 (2026-12-07)
------------------
* No changes.

2.7.1 (2026-12-05)
------------------
* No changes.

2.7.0 (2026-12-05)
------------------
* The help of ``--quiet`` says that a one-shot run never stops before 3.5 s and that
  ``--watch`` has no such floor (#433).
* The help of ``--wide`` says what it prints in full on a terminal (the host ids, the measured
  transport, the maximum latency and the ``codes:`` line) and that ``--explain`` adds the reason
  codes (#445).

2.6.0 (2026-12-05)
------------------
* No changes.

2.5.0 (2026-12-05)
------------------
* No changes.

2.4.0 (2026-12-05)
------------------
* No changes.

2.3.0 (2026-12-05)
------------------
* The help of ``--timeout``, the MCP argument ``timeout_s`` and the MCP instructions give the
  new default of 6 s (30 s with ``--stats``), and the MCP deadline of a run without
  ``timeout_s`` allows for it (#405). The quiet stop still ends most runs early.

2.2.0 (2026-12-04)
------------------
* ``ros2 transport list --watch --publish`` (#318): the option of the binary that also publishes
  every document on ``/transport_viz/document``, for ``ros2 bag record``.
* ``ros2 transport unbag BAG -o RECORDING`` writes the documents of a bag back as the JSON Lines
  that the web viewer replays (#317), the other way of ``ros2 transport bag``, for someone who
  was only given the bag. It reads ``/transport_viz/document`` (``--topic``) of
  ``std_msgs/msg/String`` from the directory of a bag or a file of it, and writes each message as
  it is, in the order of the times in the bag, to a file that must not exist or to stdout
  (``-o -``). The other topics, those of ``--numeric`` among them, are not read, and a message
  that is no document is skipped and counted on stderr. A bag without the topic, or with the
  topic in another type, is refused. A compressed bag is read as well.
* ``ros2 transport bag --numeric`` also writes numbers that a tool can plot (#316), on topics
  beside the document topic (``/transport_viz/...``): ``pairs/total``, ``pairs/<transport>``
  (``shm``, ``data_sharing``, ``udpv4``, ``udpv6``, ``tcpv4``, ``tcpv6``, ``none``) and
  ``warnings``, the pairs with a warning, as ``std_msgs/msg/UInt32``, and for a recording with
  ``--stats`` ``delivered_per_s`` and ``bytes`` of all pairs as ``std_msgs/msg/Float64``. Every
  document gives one message on each, at its time, also one that ``--changes-only`` leaves out.
  Without the option the bag is as before.
* ``ros2 transport bag --changes-only`` writes a document only when its pairs differ from those of
  the document written before it (#316): a pair that was added or removed, or one whose transport,
  confidence, measured transports, locators or warnings differ, as ``--watch`` marks them. The
  counters and rates, which differ in every document, do not count. The first document is always
  written, and the documents left out are counted on stderr.
* ``ros2 transport list``, ``diff`` and ``whatif`` take ``--matrix AXIS`` and ``--matrix-all AXIS``
  (#285), ``host``, ``node`` or ``process``: a matrix of the pairs instead of the table, see the
  changelog of ``fastdds_transport_viz``. Of the two the axis given last counts, with every row
  and column once ``--matrix-all`` was given, as in the binary. ``doctor``, ``check`` and
  ``advise`` do not take them.
* ``ros2 transport list``, ``diff`` and ``whatif`` take ``--sort KEY`` and ``--top N`` (#283) and
  pass them to the binary, which checks the key; ``doctor`` keeps its own ``--top``. See the
  changelog of ``fastdds_transport_viz``. ``ros2 transport check`` and ``advise`` take neither,
  and no longer accept a shortened option name: ``--top 3`` was read as ``--topic 3``, and is
  now a usage error (exit status 2), as every other abbreviation of an option of the two.
* ``ros2 transport list``, ``diff`` and ``whatif`` take ``--problems``, ``--transport LIST`` and
  ``--code LIST`` (#283) and pass them to the binary, which checks the names; see the changelog
  of ``fastdds_transport_viz``.
* ``ros2 transport list``, ``diff`` and ``whatif`` take ``--summary`` and ``--no-summary`` (#285):
  the summary line the table starts with on a terminal, see the changelog of
  ``fastdds_transport_viz``.
* ``ros2 transport list``, ``diff`` and ``whatif`` take ``--group`` and ``--group-all`` (#284): the
  pairs of a topic with the same transport, reason codes and hosts under one line, see the changelog
  of ``fastdds_transport_viz``.
* ``ros2 transport list -v``, ``diff -v`` and ``whatif -v`` head the cells of the pair rows with a
  second header line (#284), see the changelog of ``fastdds_transport_viz``.
* ``ros2 transport graph DOCUMENT.json --format mermaid|dot`` draws a ``--json`` document as a graph
  (#287): nodes in a box per host, an edge per node pair and transport in the colour of the web
  viewer, dashed with its codes where a pair has a warning. ``--topic`` and ``--node`` narrow it, and
  above ``--max-edges`` (200 for Mermaid) nothing is written.
* ``ros2 transport list``, ``diff`` and ``whatif`` have ``--no-fold`` (#286): with ``--all``, every
  parameter and type description service of a node on a row of its own, as before.
* The text of ``ros2 transport list``, ``diff`` and ``whatif`` with ``--all`` lists topics, actions,
  services and non-ROS topics under a heading each (#286), as ``transport_viz`` does.
* ``ros2 transport bag`` stamps a document with its ``observed_at_ns`` (#319), so the documents of
  one second are placed among the data of that second; a recording of an earlier version keeps the
  whole second of ``observed_at``.
* ``ros2 transport list``, ``diff`` and ``whatif`` have ``--view simple|detailed`` (#299), and their
  default text output changed to the simple view; ``--view detailed`` or
  ``TRANSPORT_VIZ_VIEW=detailed`` gives the table of before.
* ``ros2 transport bag RECORDING -o BAG_DIR`` writes a recording of ``--watch --json`` into a rosbag2
  bag, as ``std_msgs/msg/String`` on ``/transport_viz/document`` (#259); it needs ``rosbag2_py``.
* ``ros2 transport mcp`` serves ``list``, ``doctor``, ``codes`` and ``diff`` to a Model Context
  Protocol client over stdin and stdout (#260), with summaries and pages of a limited size;
  ``--allow-dir`` names directories whose documents the client may read.
* ``ros2 transport whatif DOCUMENT.json --set KEY=VALUE`` runs ``transport_viz whatif`` (#250).
* ``ros2 transport list`` and ``diff`` have ``--wide`` (#281): the rows of the table in full on a
  terminal.
* ``ros2 transport list --help`` names the scroll keys of ``--watch`` and ``?`` (#282).
* ``ros2 transport doctor [DOCUMENT.json]`` forwards a saved document to
  ``transport_viz doctor`` (#256); the RMW is then not checked, as nothing is observed.
* ``ros2 transport advise [DOCUMENT.json]`` runs ``transport_viz advise`` (#248) with the
  options of ``doctor`` other than ``--top`` plus ``--kind`` and ``--target``; it exits 3
  when the RMW is not Fast DDS (only when it observes) or the binary cannot be run.
* ``ros2 transport check --expect POLICY.json [DOCUMENT.json]`` runs ``transport_viz check``
  (#249) with the options of ``doctor`` other than ``--top``; it exits 3 when the RMW is not
  Fast DDS (only when it observes, not on a saved document) or the binary cannot be run, so
  that 1 keeps meaning a violation.
* ``ros2 transport doctor`` runs ``transport_viz doctor`` (#247) with the options of
  ``list`` that apply to it plus ``--top N``; it exits 3 when the RMW is not Fast DDS or the
  binary cannot be run, so that 1 and 2 keep meaning a warning and an error.
* No change to the package. ``rmw_fastrtps_dynamic_cpp`` stays accepted; it exists on
  Humble, Jazzy and Lyrical only, since Rolling removed it (ros2/rmw_fastrtps#923, #245).

2.1.0 (2026-09-22)
-------------------
* No change to the package; released with ``fastdds_transport_viz`` 2.1.0, whose image on
  GHCR includes it (#78).

2.0.1 (2026-09-22)
-------------------
* ``ros2 transport list --help`` gives the right ``--timeout`` default with ``--stats``
  (30 s, not 5 s) and describes the ``--stats`` settle rule under ``--quiet`` instead of
  calling it ignored, as the binary's own ``--help`` does (#224).

2.0.0 (2026-09-22)
-------------------
Breaking change: ``ros2 transport list`` exits 1 on an RMW other than ``rmw_fastrtps_cpp`` /
``rmw_fastrtps_dynamic_cpp`` instead of running (#72). When ``RMW_IMPLEMENTATION`` names
another middleware it prints the binary's message under a ``ros2 transport:`` prefix before
spawning the binary; otherwise the binary checks the RMW itself.

* A REP 2004 quality declaration, ``QUALITY_DECLARATION.md``: Quality Level 3, like
  ``fastdds_transport_viz`` (#87).
* ``ros2 transport list --csv`` passes ``--csv`` to the binary: one CSV row per pair
  (#83). ``diff`` does not take it.
* ``ros2 transport diff BEFORE AFTER``: runs ``transport_viz diff`` with the two documents
  and the ``--key``, ``--changes-only`` and view/rendering options; a missing input file is
  reported before the binary is started (#77).
* ``rmw_fastrtps_dynamic_cpp`` is supported like ``rmw_fastrtps_cpp`` (#73); the live
  test follows ``RMW_IMPLEMENTATION`` instead of pinning ``rmw_fastrtps_cpp``.
* Pass ``--advise`` through to ``transport_viz``; ``ros2 transport codes`` prints the
  remedy of each code after its description.

1.1.0 (2026-09-12)
-------------------
* Pass ``--locators`` through to ``transport_viz``.
* Supported distributions: ROS 2 Lyrical Luth replaces Kilted (EOL December 2026).

1.0.0 (2026-09-06)
-------------------
* Initial release: ``ros2 transport list``/``ros2 transport codes`` ``ros2cli``
  extension, a thin wrapper around the ``transport_viz`` binary of
  ``fastdds_transport_viz``.
