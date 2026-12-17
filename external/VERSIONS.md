# External Dependencies — Version Record

Snapshot date: 2026-12-11 (first recorded 2026-04-24, when the engine was extracted from its first consumer)

## Management

| Library | Form | Pin |
|---------|------|-----|
| jtask | git submodule | `d956d54431dde9af2988113f5e712f685ce6a5c6` |
| ltask | git submodule | `7c0123f71f9222a9e69831f74771ad1c1c2f0c8d` |
| quickjs | git submodule | `1f6db55f57c959aae7b54e18b51686d157e0f135` (QuickJS-NG 0.18.0) |
| ozz-animation | git submodule | `6cbdc790123aa4731d82e255df187b3a8a808256` (0.16.0) |
| cimgui | source in-tree | 1.92.6 snapshot |
| sokol | source in-tree | Oct 2025 snapshot |
| stb | source in-tree | image 2.30 / ds 0.67 |
| miniaudio | source in-tree | 0.11.25 (+ bundled stb_vorbis.c) |
| JoltPhysics | git submodule | v5.7.0 |

The pins are what `git submodule status` reports at the snapshot date.

## License Summary

| Library | License | Source |
|---------|---------|--------|
| sokol | zlib | https://github.com/floooh/sokol |
| QuickJS-ng | MIT | https://github.com/lumin3000/quickjs/tree/coroutine-support |
| jtask | custom | Internal task scheduler built on ltask/QuickJS |
| ltask | MIT | https://github.com/cloudwu/ltask |
| Dear ImGui (cimgui) | MIT | https://github.com/cimgui/cimgui |
| stb_image | Public domain | https://github.com/nothings/stb |
| stb_ds | Public domain | https://github.com/nothings/stb |
| miniaudio | Public domain (Unlicense) or MIT-0 | https://github.com/mackron/miniaudio |
| JoltPhysics | MIT | https://github.com/jrouwe/JoltPhysics |

## Notes

- **sokol**: No formal version tags. Identified by CHANGELOG.md first entry (10-Oct-2025).
- **QuickJS-ng**: Version from `QJS_VERSION_MAJOR/MINOR/PATCH` defines in `quickjs.h`.
- **jtask**: Custom library, architecturally aligned with ltask but uses QuickJS instead of Lua.
  Depends on ltask (header-only: queue.h, atomic.h, service.h). Coroutines are internal to
  jtask since 365d4c9 (Tina retired, checkout removed 2026-09-20).
- **miniaudio**: Single-header audio backend for `src/bedrock/sound/sound.h`. Version from
  `MA_VERSION_*` defines in `miniaudio/miniaudio.h`. Replaced FMOD (removed in 48fc282).
- **cimgui**: C wrapper around Dear ImGui. Version from `IMGUI_VERSION` define in `imgui/imgui.h`.
- **JoltPhysics**: Rigid body physics behind `src/bedrock/physics/physics.h`. Pinned to the release tag; its
  source list for the build is `external/jolt_sources.mk`, copied from `Jolt/Jolt.cmake`.
