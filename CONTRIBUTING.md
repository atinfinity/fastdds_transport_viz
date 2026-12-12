# Contributing

Thanks for considering a contribution to `fastdds_transport_viz`.

## Reporting bugs / requesting features

Use the issue templates ([bug report](.github/ISSUE_TEMPLATE/bug_report.yml),
[feature request](.github/ISSUE_TEMPLATE/feature_request.yml)) — they ask for the ROS 2
distro and OS/architecture up front, which is almost always the first thing needed to
reproduce a transport/verdict issue. Usage questions not covered by the
[docs](https://atinfinity.github.io/fastdds_transport_viz/) are welcome as a blank issue.

## Development environment

See [docs/development.md](docs/development.md) (with [tests-and-ci.md](docs/tests-and-ci.md), [verification.md](docs/verification.md) and [release.md](docs/release.md)) for the full picture: the
[Docker environment](docs/development.md#docker-environment),
[multi-container scenarios](docs/development.md#multi-container-scenarios),
[verification nodes](docs/development.md#verification-nodes),
[tests](docs/tests-and-ci.md#tests) and
[continuous integration](docs/tests-and-ci.md#continuous-integration); the package layout is
in [docs/architecture.md](docs/architecture.md#repository-layout). The short version:

```
docker compose build
docker compose run --rm dev bash       # shell in the dev container, repo mounted at /ws
colcon build --symlink-install
source build/$ROS_DISTRO/install/setup.bash
colcon test && colcon test-result --verbose
```

`ament_lint_auto` (cpplint, uncrustify, flake8, pep257, ...) is wired into the normal
`colcon test` run — there's no separate lint step or command to remember.

The web viewer has its own tests, unit tests under Node and headless-browser tests (Node >= 22
and Chrome), and the documentation site is built strictly; both run from the repository root:

```
node --test "web/test/*.test.js"
python3 scripts/build_docs.py      # pip install -r docs/requirements.txt
```

CI also builds the repository the way the ROS build farm does: dependencies from `rosdep` only on a
clean `ros:<distro>`, then no network, whole-repository `colcon build` and `colcon test`, and each
package built alone from its own directory. Run it before a change that adds a dependency or moves
a file: `scripts/offline_build_test.sh jazzy` (needs Docker; see
[docs/tests-and-ci.md](docs/tests-and-ci.md#continuous-integration)).

A change that alters behavior updates the documentation (`README*.md`, `docs/*.md`, `--help`
text) and `CHANGELOG.rst` in the same pull request, with the Japanese pages (`*.ja.md`) kept in
step with the English ones.

## Branches and pull requests

- Branch names follow `feature/<issue-number>-<slug>` for work tied to an issue, or
  `docs/<slug>` for docs-only changes.
- Open the PR against `main`; the [PR template](.github/PULL_REQUEST_TEMPLATE.md) will be
  applied automatically.
- Two aggregate checks are required to pass before merging: `CI result` of
  `.github/workflows/ci.yml` (`colcon build` and `colcon test` against Humble, Jazzy and
  Lyrical, a coverage build, the web viewer tests and the
  [commit subjects](#commit-messages)) and `Docs result` of
  `.github/workflows/docs.yml` (a strict Zensical build of the site and an offline link check of every
  Markdown file with lychee). Rolling is a job of its own that `CI result` does not wait for:
  a Rolling failure does not block a pull request, and the weekly `.github/workflows/rolling.yml` run reports it.

## Commit messages

The subject of every commit follows [Conventional Commits](https://www.conventionalcommits.org/):

```
<type>[(<scope>)][!]: <description>
```

- The type is one of `feat`, `fix`, `docs`, `test`, `ci`, `build`, `refactor`, `perf`, `style`
  and `chore`, in lower case. `feat` is a new feature and raises the minor version at the next
  release, `fix` a bug fix and raises the patch version; the others make no release of their own.
- The scope is optional and names the part that changes, without a space:
  `feat(whatif): ...`, `test(stats): ...`, `fix(list,watch): ...`.
- A breaking change has `!` before the colon (`feat(json)!: ...`) or a `BREAKING CHANGE: ...`
  footer in the body. Use them where the
  [API stability policy](src/fastdds_transport_viz/QUALITY_DECLARATION.md#api-stability-policy-1iv)
  calls the change major, and only there.
- One space follows the colon. The issue goes at the end: `fix(watch): Esc and a key (#366)`.

Pull requests are merged with a merge commit, so each of their commits reaches `main`: the
`commit subjects` job of `ci.yml` checks every commit the merge would bring to `main`, not the
title of the pull request, and skips merge commits. git's own subject of a revert,
`Revert "<subject>"`, passes when the subject in the quotes does, so the revert of a merge commit
(`Revert "Merge pull request ..."`) does not. release-please skips a `Revert "..."` subject: it
makes no release of its own and does not take back the bump of the commit it reverts, so use a
`fix: revert ...` subject where the revert should make a release. A `fixup!`, `squash!` or
`amend!` commit does not pass: squash it. Nor does `Reapply "..."`, the subject git 2.43 and
later gives a revert of a revert: reword it with the type of the commit it brings back
(`feat: reapply ...`). To check before pushing:

```
python3 scripts/check_commit_subjects.py origin/main..HEAD
```

`git rebase -i origin/main` with `reword` changes the subject of a commit that does not fit
([#326](https://github.com/atinfinity/fastdds_transport_viz/issues/326)).

## License

By contributing, you agree that your contributions are licensed under the project's
[Apache-2.0 license](LICENSE).
