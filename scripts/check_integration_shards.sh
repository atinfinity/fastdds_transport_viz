#!/usr/bin/env bash
# Fails unless the shards of the `integration` job in ci.yml run every scenario of
# scripts/integration_test.sh exactly once, and every scenario_* function is one of them.
# Needs no Docker.
set -euo pipefail
cd "$(dirname "$0")/.."

matrix="$(sed -n 's/^ *shard: \[\(.*\)\]$/\1/p' .github/workflows/ci.yml)"
read -ra shards <<< "${matrix//,/ }"
if ((${#shards[@]} == 0)); then echo "ERROR: no shard matrix in ci.yml" >&2; exit 1; fi
if ! grep -qF 'matrix.scenarios || matrix.shard' .github/workflows/ci.yml; then
  echo "ERROR: the integration job does not run its shard" >&2; exit 1
fi

in_shards="$(for s in "${shards[@]}"; do scripts/integration_test.sh list "$s" || exit 1; done | sort)"
all="$(scripts/integration_test.sh list all | sort)"
defined="$(sed -nE 's/^(function +)?scenario_([A-Za-z0-9_]+).*/\2/p' scripts/integration_test.sh | sort)"
echo "shards: ${shards[*]}; $(wc -l <<< "$all") scenarios"
ok=0
diff <(echo "$all") <(echo "$in_shards") || { echo "ERROR: the shards (>) are not the list (<)" >&2; ok=1; }
diff <(echo "$all") <(echo "$defined") || { echo "ERROR: the functions (>) are not the list (<)" >&2; ok=1; }
exit $ok
