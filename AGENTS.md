# AGENTS.md — playos-samples

> **Implementation status:** 🟢 21 samples — 17 Raylib/C++ apps using `libplayos`, two raw Wayland/EGL/Vulkan WSI reference clients (`gl-wsi-demo`, `vulkan-wsi-demo`, device/emulator profiles, no raylib), plus `cloud-demo` (Sprint 112 raw libplayos cloud services reference) and `galaga-psp` (local-only, gitignored, not a release artifact). `sdk-reference` is the canonical one-source/three-profiles example; `osk-demo` and `touch-demo` cover the S17 OSK/touch extensions and now ship a `CMakeLists.txt` like the rest (the image package still compiles them directly). Every shipped sample ships a `manifest.json` with `api_version: 1`. The SDK's richer copyable `raylib-2d-starter` template and developer docs live in `playos-tools` (`docs/cookbook.md`, `docs/api-reference.md`, S95).

## What this repository is

Example games and applications for PlayOS, demonstrating correct use of `libplayos` (the public C ABI from `playos-platform-api`). These samples serve as reference implementations for game developers targeting the PlayOS platform.

## Golden Rules

1. **Use `libplayos` exclusively.** Samples must only call the public Platform API — never access `/run/playos/` IPC, DRM/KMS, or compositor internals.
2. **Engine-agnostic where possible.** Provide samples in raw C99 + libplayos. Engine-specific wrappers (Raylib, SDL2, etc.) are welcome as additional examples.
3. **Build with CMake.** Each sample should have its own `CMakeLists.txt` that links `libplayos`.
4. **Document the API surface used.** Each sample README must list which `playos_*` functions it exercises, so developers can use it as a learning reference.
5. **Spec first.** Sample behavior and API usage must conform to `playos-spec/src/platform-api.md`.

## Samples

| Sample | Purpose |
|---|---|
| `sdk-reference` | Canonical reference: one `main.c` for device/desktop/emulator; system, lifecycle, input, storage, logging + raylib scene |
| `invaders` | Complete single-screen arcade shooter (full game reference) |
| `bunnymark` | Up to 80,000 textured bunnies — renderer throughput |
| `rotating-squares` | Minimal raylib animation through the PlayOS backend |
| `colors-palette` | Interactive 7×3 grid of raylib's 21 built-in colours |
| `bullet-hell` | Radial bullet fan with live spawner tuning |
| `background-scrolling` | Port of raylib `textures_background_scrolling` |
| `cel-shading` | Port of raylib `shaders_cel_shading` |
| `fog` | Port of raylib `shaders_fog_rendering` |
| `spotlight` | Port of raylib `shaders_spotlight_rendering` |
| `controller-visualizer` | On-screen gamepad driven by `playos_input_get_controller_state()` |
| `audio-sine` | Audio-device state probe (sine playback placeholder) |
| `audio-module` | `.xm` module playback with visualizer (raylib audio) |
| `metracker` | Tracker player: `.xm`/`.mod` playback, pattern grid, channel meters, scope/spectrum/waterfall at native 1080p |
| `cloud-demo` | PlayOSUniverse leaderboards/achievements/cloud-saves reference: manifest definitions, local-first offline queue, versioned save slot (`playos_cloud_save_*`), `playos_cloud.h` calls |
| `cpp-demo` | C++17 + Raylib 6.0 reference (`PLAYOS_RAYLIB_VARIANT=es3\|gl43`) proving the public libplayos C ABI from C++ |
| `osk-demo` | Raises the system OSK via `playos_input_request_text()` and echoes committed text |
| `touch-demo` | Draws/logs touch contacts via `playos_input_get_touch_state()` |
| `gl-wsi-demo` | Raw Wayland + EGL reference client: GLES3 default or desktop GL 4.6 core (`PLAYOS_GL_API=gl46`); no raylib |
| `vulkan-wsi-demo` | Raw Wayland + Vulkan 1.3 reference client with committed SPIR-V shaders; no raylib |
| `galaga-psp` | Local-only Galaga port; ignored, not a release artifact |

## Repository Layout

Each sample is self-contained: `src/main.c`, `manifest.json` (`id`, `executable: bin/game`, `api_version`), assets, README and a `CMakeLists.txt`.

```
sdk-reference/
├── README.md
├── CMakeLists.txt
├── manifest.json
├── assets/
└── src/main.c
```

## Code Conventions

- C99 for raw libplayos samples.
- Raw WSI samples (`gl-wsi-demo`, `vulkan-wsi-demo`) target the device/emulator profiles and the PlayOS game-window contract (`playos-spec/src/game-window-contract.md`); they use only `libplayos` + system graphics libs and no raylib.
- Each sample is self-contained — no shared libraries between samples.
- `README.md` in each sample directory explains build, run, and API surface used.
- Use the SDK's desktop profile (stub backend) for host development; device binaries must be musl.

## Build Commands

The SDK tree (`PLAYOS_SDK=/path/to/playos-tools/sdk`) is generated from a
Buildroot output with `playos-refdistro/scripts/export-sdk.sh output/ally`.

```sh
export PLAYOS_SDK=/path/to/playos-tools/sdk

# Per-sample, same source for all three profiles:
"$PLAYOS_SDK/scripts/build-device.sh"  sdk-reference    # musl bin/game
"$PLAYOS_SDK/scripts/build-desktop.sh" sdk-reference    # host window
"$PLAYOS_SDK/scripts/build-emulator.sh" sdk-reference   # device build in QEMU
```

## Running on the Ally

Copy the built sample directory (binary, `manifest.json`, assets) to
`/data/games/<manifest-id>/` (using `playos-dev`/SSH), then launch it from the
shell library or boot with `playos.autostart=<id>`. The directory name must be
the manifest `id`, not the source directory name.

## What NOT to Do

- Do not add samples that bypass `libplayos` — no direct IPC, no raw DRM/KMS.
- Do not depend on systemd, PulseAudio, PipeWire, or desktop environment APIs.
- Do not add samples that require network access (Wi-Fi/cloud are post-MVP).
- Do not commit build artifacts — use `.gitignore`.
