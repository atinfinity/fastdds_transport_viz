# Release procedure

How a release is made; part of the [development guide](development.md).

The packages are released together under one version; 1.1.0, 2.0.0, 2.0.1 and 2.1.0 were made
by hand, later versions by release-please
([`release-please.yml`](https://github.com/atinfinity/fastdds_transport_viz/blob/main/.github/workflows/release-please.yml),
[#326](https://github.com/atinfinity/fastdds_transport_viz/issues/326)).

<!-- keep in sync with the steps below -->
```mermaid
flowchart LR
    subgraph PR["one ordinary pull request"]
        direction TB
        S1["1. CHANGELOGs<br/>add the missing Forthcoming entries"]
        S2["2. Version<br/>check the release pull request title"]
        S3["3. Roadmap<br/>update the Roadmap and the READMEs"]
        S1 --> S2
        S2 --> S3
    end
    subgraph REL["release pull request"]
        direction TB
        S5["5. Check it<br/>date Forthcoming commit, checks passed"]
        S6["6. Merge it<br/>release vX.Y.Z is marked latest"]
        S5 --> S6
    end
    subgraph AFTER["after the merge"]
        direction TB
        S7["7. Release notes<br/>summary + new CHANGELOG sections"]
        S8["8. Images<br/>X.Y.Z-distro for every distribution"]
        S9["9. Foxglove extension<br/>the .foxe asset is attached"]
        S7 --> S8
        S8 --> S9
    end
    PR -->|"4. merge it"| REL
    REL --> AFTER
```

## What release-please does

- On every push to `main` it rebuilds one release pull request, `chore(main): release X.Y.Z`,
  labelled `autorelease: pending`. The version follows from the Conventional Commits since the
  last release (`feat` a minor, `fix` a patch, `!` or `BREAKING CHANGE:` a major) and is
  written into the three `package.xml`, the two `setup.py`, `foxglove/package.json` (`version`),
  `foxglove/package-lock.json` (`version` and `packages[""].version`) and
  `.release-please-manifest.json`.
- The job `date Forthcoming` of the same run adds a commit to that branch,
  `docs(changelog): date Forthcoming as X.Y.Z (YYYY-MM-DD)`, with the day of the run in UTC.
  A `CHANGELOG.rst` without a `Forthcoming` section, or with an empty one, belongs to a package
  without a change of its own: it gets a section for this version with the entry
  `* No changes.`, with a notice. The job fails, and writes nothing, when no file has an entry or a file is not as
  expected.
- The branch is rebuilt from `main` on every push, so an edit made on it is lost. Everything
  goes into `main` by an ordinary pull request, and the next run rebuilds and dates the branch.
- Merging the release pull request is the release: the run of that merge creates the GitHub
  release and with it the lightweight tag `vX.Y.Z` on the merge commit, and relabels the pull
  request `autorelease: tagged`. The tag starts
  [`release.yml`](https://github.com/atinfinity/fastdds_transport_viz/actions/workflows/release.yml)
  ([#78](https://github.com/atinfinity/fastdds_transport_viz/issues/78)), which builds the
  images and attaches the [Foxglove extension](foxglove.md) to the release
  ([#313](https://github.com/atinfinity/fastdds_transport_viz/issues/313)).

## Steps

1. **CHANGELOGs.** Go through `git log vX.Y.Z..main` (the last tag) and add a `Forthcoming`
   entry for every user-visible change that lacks one, in the `CHANGELOG.rst` of
   `src/fastdds_transport_viz`, `src/fastdds_transport_viz_cli` and `src/rqt_fastdds_transport_viz`.
2. **Version.** Check the version in the title of the release pull request against the
   `semver` rules of the
   [quality declaration](https://github.com/atinfinity/fastdds_transport_viz/blob/main/src/fastdds_transport_viz/QUALITY_DECLARATION.md#api-stability-policy-1iv)
   (a breaking change to the declared public API is a major release). To choose another one,
   merge a commit to `main` with a `Release-As: X.Y.Z` footer. List the breaking changes at
   the top of the `Forthcoming` sections.
3. **Roadmap.** Update the [Roadmap](roadmap.md): the Done entries, the Open list and its
   "As of" date, and the summary in the Roadmap section of both READMEs. The READMEs and the getting-started pages name no version: they link the
   newest release and point to Forthcoming for what came after it.
4. Merge steps 1 to 3 in one ordinary pull request.
5. **Check the release pull request.** Wait for the run of that merge. The release pull request
   should have the `date Forthcoming` commit on top, and its checks should have passed. In the
   run's notices, look for a `CHANGELOG.rst` that should not have been skipped. The date is the
   day of the last run, that is of the last push to `main`, not of the merge of the release
   pull request: to release on a later day, re-run the last run of the workflow on `main`
   first (`gh run rerun <run>`).
6. **Merge the release pull request.** Then check the run of the merge: the release `vX.Y.Z`
   exists and is marked latest.
7. **Release notes.** release-please's notes are the body of the release pull request: the
   `feat` and `fix` commits, and a section of breaking changes when there are any. Replace
   them with a short summary followed by the new CHANGELOG sections:
   `gh release edit vX.Y.Z --notes-file <notes>`.
8. **Images.** Check that `release.yml` passed and that the
   [package](https://github.com/atinfinity/fastdds_transport_viz/pkgs/container/fastdds_transport_viz)
   has `X.Y.Z-<distro>` for every distribution, and `<distro>` / `latest` on the new digests. A
   failed run publishes nothing. Re-run it after the fix with
   `gh workflow run release.yml -f tag=vX.Y.Z`; the same command rebuilds a release on updated
   base images. The first run creates the package as private: make it public once in its
   settings (Package settings → Change visibility).
9. **Foxglove extension.** Check that the release has the asset
   `atinfinity.fastdds-transport-viz-foxglove-X.Y.Z.foxe`, from the `Foxglove extension` job of
   the same run. On a pushed tag the job fails when `foxglove/package.json` does not have the
   version of the tag; that is fixed only by a new release. Running
   `gh workflow run release.yml -f tag=vX.Y.Z` again helps only when the release was missing or
   the upload failed: it builds the `.foxe` and replaces the asset. Run by hand for an older tag
   whose `foxglove/package.json` has another version, or none, the job skips the extension with
   a notice.

## When release-please fails

- **The release pull request is wrong, or the dating failed.** Correct `main` by a pull
  request; the run of its merge rebuilds the branch and dates it again. A failed run can also
  be re-run: `gh run rerun <run> --failed`.
- **The release pull request was merged, but no release or tag was made.** Re-run the failed
  run of the merge first. Failing that, make them by hand from the merge commit:
  - `git tag vX.Y.Z <merge commit>`, then `git push origin vX.Y.Z` (a lightweight tag, as
    release-please makes);
  - `gh release create vX.Y.Z --title vX.Y.Z --notes-file <notes> --latest`;
  - on the release pull request, replace the label `autorelease: pending` with
    `autorelease: tagged`, or the next run tries to release it again.

  A tag pushed with your own credentials starts `release.yml` (steps 8 and 9); its
  `Foxglove extension` job waits five minutes for the release, so create it right after the
  push, or run the workflow again once it exists.
- **Without release-please.** Make the release pull request by hand on a `release/X.Y.Z`
  branch:
  - set the version in the three `src/*/package.xml`, in `src/fastdds_transport_viz_cli/setup.py` and
    `src/rqt_fastdds_transport_viz/setup.py`, in `foxglove/package.json` and the two `version` of
    `foxglove/package-lock.json`, and in `.release-please-manifest.json`, so that the next
    release is counted from this one;
  - date the CHANGELOGs with
    `python3 scripts/date_forthcoming.py X.Y.Z YYYY-MM-DD src/*/CHANGELOG.rst`.

  Before the merge, close the release pull request of release-please and turn the workflow off
  with `gh workflow disable release-please.yml`. Otherwise the run of the merge finds the
  manifest at X.Y.Z with no release of it yet: it counts the commits from the start of the
  history, opens a release pull request with a wrong version, and its `date Forthcoming` job
  fails. Merge once CI is green, tag and release as above (no label to change), then turn the workflow on again with
  `gh workflow enable release-please.yml`. The next push to `main` counts from the new release.

Releasing into the ROS build farm with `bloom-release` is not done yet
([#50](https://github.com/atinfinity/fastdds_transport_viz/issues/50)).

