^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package rqt_fastdds_transport_viz
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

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
* The package ``rqt_transport_viz`` is renamed to ``rqt_fastdds_transport_viz`` (#606), as the
  rosdistro review asked: the panel covers Fast DDS only. This breaks its public API: the Python
  module, the plugin type ``rqt_fastdds_transport_viz.plugin.TransportPlugin`` and the executable
  (``ros2 run rqt_fastdds_transport_viz rqt_fastdds_transport_viz``) use the new name, and a saved
  perspective that has the panel no longer finds it: add the panel again. The panel itself, its
  label ``Fast DDS Transports`` and its settings are unchanged. A source build must remove
  ``build/rqt_transport_viz`` and ``install/rqt_transport_viz`` once, or rqt lists the panel twice.

2.12.0 (2026-12-13)
-------------------
* A host of a merge server opens as it is: ``http://<merge>/hosts/<id>/`` (with or without the last
  ``/``) reads ``/hosts/<id>/events``. A merged document, from a file or from a stream, is not shown
  silently empty: the panel names the hosts and the URL ``http://<merge>/hosts/<id>/``, also when
  it read ``/merged/events``.
* The event stream bounds Qt's read buffer to 1 MiB (part of #559): Qt no longer reads ahead
  without limit, so an answer that is not a stream (``text/plain``, an HTTP error) is closed after
  at most 1 MiB, and a stream the panel does not keep up with pushes back on ``transport_viz_web``.

2.11.0 (2026-12-11)
-------------------
* No changes.

2.10.0 (2026-12-11)
-------------------
* No changes.

2.9.0 (2026-12-10)
------------------
* The package now depends on ``fastdds_transport_viz_cli`` instead of ``ros2transport``. A
  source build must remove ``build/ros2transport`` and ``install/ros2transport`` once (#486).

2.8.0 (2026-12-07)
------------------
* No changes.

2.7.1 (2026-12-05)
------------------
* No changes.

2.7.0 (2026-12-05)
------------------
* No changes.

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
* No changes.

2.2.0 (2026-12-04)
------------------
* New package: an rqt plugin that shows the transport of each writer -> reader pair from
  ``transport_viz --watch --json`` (#258).
* The columns ``Latency`` and ``Hz`` with ``Stats``: the mean latency and the delivered rate that
  ``LATENCY`` and ``HZ`` of the command line show, without its ``(max ...)`` and with ``-`` where
  nothing was measured, and the packets and bytes sent in the details of a pair. A ``Doctor`` tab
  with the report of ``transport_viz doctor --all`` on the latest document. A screenshot in the
  documentation and a quality declaration (#315).
* The ``Doctor`` tab: ``transport_viz doctor`` is ended, and the tab says so, when it has not
  answered after 120 s; "printed no report" comes with what the binary said, as one without
  ``doctor`` does; what is kept of its stderr is bounded while it runs; a document with a ``NaN`` or
  an ``Infinity`` is not given to it, with a message of its own; and the line above the report says
  how many rows over 5000 it leaves out (#378).
* More sources, with the new ``Source`` control: a file, which is a ``--json`` document or a
  recording (JSON Lines) whose documents ``Frame`` steps through, and the URL of a
  ``transport_viz_web``, whose ``/events`` the panel reads and connects to again when the connection
  is lost, until the stream says that its observation ended. The line at the bottom starts with
  the source and its state, and the ``Doctor`` tab reports on every source (#314).
