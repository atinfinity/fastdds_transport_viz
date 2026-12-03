^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
Changelog for package rqt_transport_viz
^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^

Forthcoming
-----------
* New package: an rqt plugin that shows the transport of each writer -> reader pair from
  ``transport_viz --watch --json`` (#258).
* The columns ``Latency`` and ``Hz`` with ``Stats``, as ``LATENCY`` and ``HZ`` of the command line,
  and the packets and bytes sent in the details of a pair. A ``Doctor`` tab with the report of
  ``transport_viz doctor --all`` on the latest document. A screenshot in the documentation and a
  quality declaration (#315).
