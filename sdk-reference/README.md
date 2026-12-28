# PlayOS SDK Reference

A minimal PlayOS game built **entirely with the PlayOS SDK** — no Buildroot tree,
no component sources. It is the sample used to validate the three SDK build
profiles (`device`, `desktop`, `emulator`) and to show what a third-party game
looks like.

One `src/main.c` builds for every profile; nothing is forked per target.

## Build and run

```sh
export PLAYOS_SDK=/path/to/playos-tools/sdk

# Device (musl) — shippable artifact
"$PLAYOS_SDK/scripts/build-device.sh" sdk-reference

# Desktop (native window)
"$PLAYOS_SDK/scripts/build-desktop.sh" sdk-reference

# Emulator (device build in QEMU) — needs a built emulator image:
#   (cd playos-refdistro && make emulator-build)
PLAYOS_REFDISTRO=/path/to/playos-refdistro \
    "$PLAYOS_SDK/scripts/build-emulator.sh" sdk-reference

# Contract checks and test report (Sprint 122; read-only check, then builds):
"$PLAYOS_SDK/bin/playos" check sdk-reference --json
"$PLAYOS_SDK/bin/playos" test sdk-reference --report report.json
```

See `playos-tools/docs/sdk.md` for SDK layout, profiles, the compatibility matrix and
commands; `playos-tools/README.md` is the SDK entry point.

## API surface exercised

| Module | Calls | Why |
|---|---|---|
| system | `playos_system_api_version`, `_os_version`, `_device_model`, `_gpu_description` | ABI check + identity in the HUD |
| lifecycle | `playos_lifecycle_poll` | Foreground/background/suspend/resume/terminate, with near-zero CPU while hidden |
| input | `playos_input_controller_connected`, `playos_input_get_controller_state`, `playos_input_button_down` | Left stick moves the marker; B exits this sample |
| storage | `playos_storage_get_saves_path`, `playos_storage_free_bytes`, `playos_storage_atomic_write` | Per-game saves; run counter written atomically on suspend/terminate |
| logging | `playos_log` (`PLAYOS_LOG_I/W`) | Boot, save and lifecycle lines |
| raylib | `InitWindow`, `BeginDrawing`/`EndDrawing`, `DrawRectanglePro`, `DrawText`, `TextFormat` … | Animated scene, so the compositor has frames to present |

Nothing touches `/run/playos`, DRM/KMS, or compositor internals — the public
`libplayos` API only.

## Per-profile validation (2026-12-28)

Builds/run re-verified on the host against the current exported SDK (`libplayos` 0.9.0,
`PLAYOS_API_VERSION 1`, S84+ stack; S95 readiness check).

| Profile | Build | Run | Evidence |
|---|---|---|---|
| `device` | **OK** — musl, `ld-musl-x86_64.so.1`, NEEDED `libplayos.so.0` + `libraylib.so.600` (ES3) | not re-run on an Ally in this session | `file`/`readelf -d` on `/tmp/s95-sdkref-dev/bin/game` |
| `desktop` | **OK** — glibc x86-64, host SDK libplayos shim + desktop raylib framework | **started under Xvfb** (raylib/OpenGL/font initialized; timeout-killed after 8 s) | `xvfb-run -a` smoke log, 2026-12-28 |
| `emulator` | **OK** — device musl build + emulator script | **PASS** (2026-12-28) | `build-emulator.sh ../playos-samples/sdk-reference` → `emulator run PASSED`; game spawned and compositor rendered |

`emulator` run on 2026-12-28 (`playos.autostart=com.playos.sdk-reference`; minimal PlayOS
QEMU image):

- init: autostart requested → spawning `com.playos.sdk-reference/bin/game` under the
  Sprint 12 sandbox.
- game: `sdk-reference 1.0.0 starting (libplayos 1, os unknown)`; saves path per profile;
  raylib `Platform backend: PLAYOS (Wayland + EGL/GLES2)`; lifecycle `FOREGROUND`.
- runner: `[ok] device artifact passed manifest/exec/sandbox checks` and
  `[ok] compositor rendered the game (1 commits/s)` → **emulator run PASSED**.

## Notes

- **`os unknown` on the emulator** is what `playos_system_os_version()` returns in that
  minimal image; the HUD prints it verbatim. The API call itself works.
- **The run counter is not visible in the emulator run** because QEMU is killed on the
  timeout, so no `SUSPEND`/`TERMINATE` arrives and the save is never written; storage read
  paths (`0 previous run(s)`, free bytes) are exercised.
- **The desktop window needs a display** (or `xvfb-run` for a bounded headless smoke); the
  PlayOS desktop shim stubs lifecycle/storage/input. A device build/run is the hardware
  evidence; see `docs/cookbook.md` and `docs/quickstart.md`.
- **Code entry points**: `sdk/bin/playos` CLI (`new`/`validate`/`check`/`build`/`run`/
  `deploy`/`logs`/`test`/`ci init`/`pkg`) and the underlying `sdk/scripts/build-*.sh`; see
  `playos-tools/docs/sdk.md`, `docs/cookbook.md`, `docs/api-reference.md`.
