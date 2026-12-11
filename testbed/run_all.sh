#!/bin/bash
# Usage: run_all.sh [--quick | --all] [--since <commit>] [--headless-only]
#   (no tier flag)  quick and slow tiers
#   --quick         quick tier only
#   --all           quick, slow and sanitizer tiers
#   --since <c>     also run a sanitizer entry when the working tree differs
#                   from <c> under one of its "watch" paths
set -euo pipefail

TESTBED_DIR="$(cd "$(dirname "$0")" && pwd -P)"
ENGINE_ROOT="$(cd "$TESTBED_DIR/.." && pwd -P)"
LOG_DIR="$TESTBED_DIR/build/logs"
mkdir -p "$LOG_DIR"

HEADLESS_ONLY=0
MODE=default
SINCE=""
while [ $# -gt 0 ]; do
  case "$1" in
    --headless-only) HEADLESS_ONLY=1 ;;
    --quick) MODE=quick ;;
    --all) MODE=all ;;
    --since)
      [ $# -ge 2 ] || { echo "[testbed] --since needs a commit" >&2; exit 2; }
      SINCE="$2"
      shift
      ;;
    *)
      echo "[testbed] unknown option: $1" >&2
      exit 2
      ;;
  esac
  shift
done

CHANGED_FILE="$LOG_DIR/.since_changed"
: > "$CHANGED_FILE"
if [ -n "$SINCE" ]; then
  git -C "$ENGINE_ROOT" rev-parse --verify --quiet "$SINCE^{commit}" > /dev/null \
    || { echo "[testbed] --since: not a commit: $SINCE" >&2; exit 2; }
  {
    git -C "$ENGINE_ROOT" diff --name-only "$SINCE"
    git -C "$ENGINE_ROOT" ls-files --others --exclude-standard
  } > "$CHANGED_FILE"
fi

PROJECTS=$(python3 - "$TESTBED_DIR/catalog.json" "$HEADLESS_ONLY" "$MODE" "$SINCE" "$CHANGED_FILE" <<'PY'
import json, sys
catalog_path, headless_only, mode, since, changed_path = sys.argv[1:6]
with open(catalog_path, "r", encoding="utf-8") as f:
    catalog = json.load(f)
with open(changed_path, "r", encoding="utf-8") as f:
    changed = [line.strip() for line in f if line.strip()]
tiers = {"quick": ("quick",), "default": ("quick", "slow"), "all": ("quick", "slow", "sanitizer")}[mode]
for p in catalog.get("projects", []):
    tier = p["tier"]
    if tier not in ("quick", "slow", "sanitizer"):
        sys.exit(f"catalog: {p['name']}: unknown tier {tier!r}")
    if headless_only and p.get("windowed", False):
        continue
    action = "run" if tier in tiers else "omit"
    if action == "omit" and tier == "sanitizer" and since:
        hit = next((c for c in changed for w in p.get("watch", []) if c == w or c.startswith(w + "/")), None)
        action = f"run:{hit}" if hit else "skip"
    if action == "omit":
        continue
    print(f"{p['name']}\t{p['dir']}\t{p.get('target', 'test')}\t{p['budget_seconds']}\t{action}")
PY
)

pass_count=0
fail_count=0
failed_names=()
total_start=$SECONDS

while IFS=$'\t' read -r name rel_dir target budget action; do
  [ -z "$name" ] && continue
  if [ "$action" = "skip" ]; then
    echo "=== [testbed] SKIP: $name (watch paths unchanged since $SINCE) ==="
    continue
  fi
  if [ "$action" != "run" ]; then
    echo "=== [testbed] $name added: ${action#run:} changed since $SINCE ==="
  fi
  proj_dir="$TESTBED_DIR/$rel_dir"
  log_file="$LOG_DIR/${name}.log"
  echo "=== [testbed] running $name (budget ${budget}s, log: $log_file) ==="
  start=$SECONDS
  if make -C "$proj_dir" "$target" < /dev/null 2>&1 | tee "$log_file"; then
    elapsed=$((SECONDS - start))
    if [ $((elapsed * 2)) -gt $((budget * 3)) ]; then
      echo "=== [testbed] FAIL: $name over time budget: took ${elapsed}s, budget ${budget}s (limit 1.5x); the test itself passed ===" >&2
      fail_count=$((fail_count + 1))
      failed_names+=("$name(time)")
    else
      echo "=== [testbed] PASS: $name (${elapsed}s, budget ${budget}s) ==="
      pass_count=$((pass_count + 1))
    fi
  else
    elapsed=$((SECONDS - start))
    echo "=== [testbed] FAIL: $name (${elapsed}s, see $log_file) ===" >&2
    fail_count=$((fail_count + 1))
    failed_names+=("$name")
  fi
done <<< "$PROJECTS"

echo ""
echo "[testbed] Summary: PASS=$pass_count FAIL=$fail_count total=$((SECONDS - total_start))s (logs in $LOG_DIR)"
if [ "$fail_count" -ne 0 ]; then
  echo "[testbed] Failed projects: ${failed_names[*]}" >&2
  exit 1
fi
