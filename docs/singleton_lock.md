# Process singleton lock

Opt-in feature in `Engine_Config.app_name`. Set it to a short binary-style
name (e.g. `"<game>"`); `arc_engine_create()` then flock-protects
`/tmp/<app_name>.lock` so two processes with the same `app_name` can't
run simultaneously.

## Behaviour

- `app_name == NULL` -> no lock (legacy default).
- First process: opens the lock file, acquires `flock(LOCK_EX | LOCK_NB)`,
  rewrites the file with `pid=`, `started=`, `cwd=`, `argv=`, and holds
  the fd until process exit. Kernel auto-releases on termination
  (including SIGKILL / crash).
- Second process with same `app_name`: `flock` fails non-blocking, the
  contents of the lock file are echoed to stderr so the user can identify
  the holder, then `arc_engine_create()` returns NULL. Caller's existing
  `arc_engine_run(NULL)` check exits non-zero.
- Different `app_name` -> different lock file -> not mutually exclusive.
  Distinct games can run side by side.

## Isolated headless processes on macOS

A headless session owner can set `ARC_HEADLESS_INSTANCE` to the absolute, canonical path of the child working directory. The owner creates that directory and its `tmp/` subdirectory before launch. The engine maps its lock and engine-mediated `/tmp/` paths into that private directory. A second process using the same directory still contends for the same lock. An invalid working directory or an inaccessible private lock fails startup. Each windowed process continues using its application lock.

## Failure modes

- `open()` failure (e.g. `chmod 000`): warn to stderr and fail-open. Local
  dev shouldn't be blocked by a misconfigured `/tmp/`.
- Stale lock from a crashed process: kernel already released flock on
  termination, so the next launch acquires cleanly. Manual `rm` only
  needed in edge cases (e.g. zombie lock from a different filesystem
  mount).

## Platform

POSIX only (macOS / Linux) via `<sys/file.h>` flock. Windows lands in a
later sprint with `CreateMutex`.

## Motivation

Prevents runaway processes (e.g. an AI automation loop spawning many
instances) without requiring the host shell to coordinate.
