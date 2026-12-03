This document is a declaration of software quality for the `rqt_transport_viz` package, based on the guidelines in [REP-2004](https://www.ros.org/reps/rep-2004.html).

# `rqt_transport_viz` Quality Declaration

The package `rqt_transport_viz` claims to be in the **Quality Level 3** category, with one exception to the platform support requirement: Windows 10, a tier 1 platform of [REP-2000](https://www.ros.org/reps/rep-2000.html), is not supported (see [Platform Support](#platform-support-6)).

`rqt_transport_viz` is an rqt plugin: a panel that runs the `transport_viz` binary of [`fastdds_transport_viz`](../fastdds_transport_viz/QUALITY_DECLARATION.md), which is declared at the same level and does the work, and shows what it prints.

Below are the rationales, notes and caveats for this claim, organized by each requirement listed in the [Package Requirements for Quality Level 3 in REP-2004](https://www.ros.org/reps/rep-2004.html).

## Version Policy [1]

### Version Scheme [1.i]

`rqt_transport_viz` uses `semver` according to the recommendation for ROS Core packages in the [ROS 2 Developer Guide](https://docs.ros.org/en/rolling/The-ROS2-Project/Contributing/Developer-Guide.html#versioning).
It is released together with `fastdds_transport_viz`, with the same version: the `<version>` of [`package.xml`](package.xml), a `vX.Y.Z` tag in the repository and [`CHANGELOG.rst`](CHANGELOG.rst).

### Version Stability [1.ii]

`rqt_transport_viz` has the version of `fastdds_transport_viz`, which is stable, i.e. `>= 1.0.0`. The package is newer than the last release, so no released version has it yet: its first release is the next one of the repository. Until then its [`package.xml`](package.xml) already says `2.1.0`, the version of the existing tag `v2.1.0`, which has no `rqt_transport_viz` files.

### Public API Declaration [1.iii]

The public API is what a user of rqt depends on: the plugin `rqt_transport_viz.plugin.TransportPlugin` that [`plugin.xml`](plugin.xml) declares, the executable `rqt_transport_viz` of `ros2 run`, and the names of the settings that rqt saves with a perspective.
The controls, the columns and the text of the panel are for a person to read and are not part of it; what they show comes from the `--json` document, which the [`fastdds_transport_viz` quality declaration](../fastdds_transport_viz/QUALITY_DECLARATION.md#public-api-declaration-1iii) declares.

The Python modules of the package are not part of the public API.

### API Stability Policy [1.iv]

Changes follow `semver` as for `fastdds_transport_viz`: removing or renaming the plugin or the executable, or no longer reading a saved setting, is a major change; adding one is a minor change.

### ABI Stability Policy [1.v]

`rqt_transport_viz` is a Python package with no compiled code, so there is no ABI.

### ABI and ABI Stability Within a Released ROS Distribution [1.vi]

Not guaranteed, as for `fastdds_transport_viz`: one `main` branch serves every distribution, and a major release reaches all of them at once.

## Change Control Process [2]

`rqt_transport_viz` lives in the same repository and follows the same process as `fastdds_transport_viz`: see its [Change Control Process](../fastdds_transport_viz/QUALITY_DECLARATION.md#change-control-process-2).
All changes go through pull requests against `main`, whose required checks build and test this package on Humble, Jazzy and Lyrical in CI. The tests that need Qt run in one job of Humble (Qt 5) and one of Lyrical (Qt 6); the other jobs have no Qt and run the tests of the model and the linters only.

## Documentation [3]

### Feature Documentation [3.i]

Not required at Level 3. The panel is documented in [`docs/rqt.md`](../../docs/rqt.md) and the [documentation site](https://atinfinity.github.io/fastdds_transport_viz/).

### Public API Documentation [3.ii]

Not required at Level 3; see above.

### License [3.iii]

The license for `rqt_transport_viz` is Apache License 2.0, declared in [`package.xml`](package.xml) and in the repository's [`LICENSE`](../../LICENSE) file.

### Copyright Statements [3.iv]

The package's source files carry a `Copyright 2026 atinfinity` line and an `SPDX-License-Identifier: Apache-2.0` header.

### Quality Declaration [3.v]

This document is the quality declaration. It is linked from the Quality Declaration section of the repository's [README](../../README.md#quality-declaration).
No centralized list of Level 3 packages exists, and the claim has not been through an external peer review.

## Testing [4]

Level 3 has no testing requirement. The package has, run by `colcon test` in CI:

- pytest tests of the rows and the details made from a document and from a report of `doctor`, with every sample document of the repository and with values of the wrong type; they need no Qt;
- pytest tests of the child processes with a fake binary (its documents, its report, its end, none left behind), and of the report of the real `transport_viz doctor` on a sample document;
- pytest tests of the other sources: a file of documents and the events of a stream, which need no Qt, and the connection to a server on the loopback (its documents, a lost connection, what is no stream) and to the real `transport_viz_web` with a fake binary;
- pytest tests of the panel without a display: the controls, the rows, the tabs and the saved settings;
- `flake8` and `pep257`.

## Dependencies [5]

Levels are those declared by each package's quality declaration on 2026-12-03; they are the same on Humble, Jazzy and Lyrical.

### Direct Runtime ROS Dependencies [5.i]

| Dependency | Quality level | Used for |
|---|---|---|
| `fastdds_transport_viz` | [3](../fastdds_transport_viz/QUALITY_DECLARATION.md) | the `transport_viz` binary that does the work |
| `ros2transport` | [3](../ros2transport/QUALITY_DECLARATION.md) | finding the `transport_viz` binary, the check of the RMW |
| `python_qt_binding` | none declared (5) | Qt: the widgets and the child processes |
| `rqt_gui` | none declared (5) | rqt, which loads the plugin |
| `rqt_gui_py` | none declared (5) | the base class of a Python plugin of rqt |

`python_qt_binding`, `rqt_gui` and `rqt_gui_py` have no quality declaration. They are what every Python plugin of rqt is built on, so there is no alternative for this package.

### Optional Direct Runtime ROS Dependencies [5.ii]

None.

### Direct Runtime non-ROS Dependencies [5.iii]

None beyond the Python standard library; Qt (5 on Humble and Jazzy, 6 on Lyrical) comes with `python_qt_binding`.

## Platform Support [6]

`rqt_transport_viz` runs wherever `transport_viz` does, so it shares its platform support and its exception: Linux only, **Windows 10 (amd64), a tier 1 platform of REP-2000, is not supported**. The supported platforms and how each one is verified are listed in the [`fastdds_transport_viz` quality declaration](../fastdds_transport_viz/QUALITY_DECLARATION.md#platform-support-6).

## Security [7]

### Vulnerability Disclosure Policy [7.i]

This package follows the repository's [security policy](../../SECURITY.md): vulnerabilities are reported privately through GitHub's private vulnerability reporting, acknowledged within 7 days, and fixed or published as a GitHub Security Advisory within 90 days. Fixes go to the latest release and `main`.
