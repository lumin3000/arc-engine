#!/bin/bash
set -euo pipefail

TESTBED_DIR="$(cd "$(dirname "$0")" && pwd -P)"
LOG_DIR="$TESTBED_DIR/build/logs"
mkdir -p "$LOG_DIR"

HEADLESS_ONLY=0
for arg in "$@"; do
  case "$arg" in
    --headless-only) HEADLESS_ONLY=1 ;;
    *)
      echo "[testbed] unknown option: $arg" >&2
      exit 2
      ;;
  esac
done

PROJECTS=$(python3 - "$TESTBED_DIR/catalog.json" "$HEADLESS_ONLY" <<'PY'
import json, sys
with open(sys.argv[1], "r", encoding="utf-8") as f:
    catalog = json.load(f)
headless_only = sys.argv[2] == "1"
for p in catalog.get("projects", []):
    if headless_only and p.get("windowed", False):
        continue
    print(f"{p['name']}\t{p['dir']}\t{p.get('target', 'test')}")
PY
)

pass_count=0
fail_count=0
failed_names=()

while IFS=$'\t' read -r name rel_dir target; do
  [ -z "$name" ] && continue
  proj_dir="$TESTBED_DIR/$rel_dir"
  log_file="$LOG_DIR/${name}.log"
  echo "=== [testbed] running $name (log: $log_file) ==="
  if make -C "$proj_dir" "$target" < /dev/null 2>&1 | tee "$log_file"; then
    echo "=== [testbed] PASS: $name ==="
    pass_count=$((pass_count + 1))
  else
    echo "=== [testbed] FAIL: $name (see $log_file) ===" >&2
    fail_count=$((fail_count + 1))
    failed_names+=("$name")
  fi
done <<< "$PROJECTS"

echo ""
echo "[testbed] Summary: PASS=$pass_count FAIL=$fail_count (logs in $LOG_DIR)"
if [ "$fail_count" -ne 0 ]; then
  echo "[testbed] Failed projects: ${failed_names[*]}" >&2
  exit 1
fi
