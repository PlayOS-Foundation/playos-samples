# PlayOS SDK Reference

A minimal PlayOS game built **entirely with the PlayOS SDK** — no Buildroot tree,
no component sources. It is the sample used to validate the four SDK build
profiles (`device`, `desktop`, `emulator`, `session`) and to show what a third-party game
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
| logging | `playos_log` (`PLAYOS_LOG_I/W`) | Boot, save, lifecycle and power/quality context lines |
| power | `playos_power_get_quality_recommendation`, `playos_power_get_info` | ≤1 Hz `LOW`/`BALANCED`/`HIGH` recommendation + profile/battery/thermal state on the HUD and in logs |
| display | `playos_display_get_info` | Read-only EDID refresh rate for the refresh-aware frame cap (cached; 60 Hz fallback when unavailable) |
| raylib | `InitWindow`, `BeginDrawing`/`EndDrawing`, `DrawRectanglePro`, `DrawCircleV`, `DrawText`, `SetTargetFPS`, `TextFormat` … | Animated scene scaled by quality (500/1000/2000 particles), refresh-aware frame cap |

Nothing touches `/run/playos`, DRM/KMS, or compositor internals — the public
`libplayos` API only.

## Per-profile validation (2026-12-30)

Builds/run re-verified on the host and ROG Ally against the refreshed exported SDK
(`libplayos` 0.12.0, `PLAYOS_API_VERSION 1` / minor 12, S124/S127; S125 evidence below was captured on 0.10.0).

| Profile | Build | Run | Evidence |
|---|---|---|---|
| `device` | **OK** — musl, `ld-musl-x86_64.so.1`, NEEDED `libplayos.so.0` + `libraylib.so.600` (ES3), references `playos_power_get_quality_recommendation` | **Ally PASS** (dev `0.3.55` with temporary bind-mounted `libplayos` 0.10.0; original 0.9.0 restored, hash match) — `playos deploy` 1.0.3 + `playos run --profile device`; profile transitions logged BALANCED → HIGH (PERFORMANCE, 2000 particles) → LOW (POWER_SAVE, 500 particles, 30 fps cap) → BALANCED; HUD OCR confirmed `quality: LOW profile: POWER_SAVE ... display: EDID 60.0 Hz cap 33.3 ms (30 fps, 500 particles)`; PERF windows recorded, no errors | `file`/`readelf -d` + `nm -D`, zero `-Wall -Wextra` warnings; device logs `[power] quality ...` 2026-12-30 |
| `desktop` | **OK** — glibc x86-64, host SDK libplayos 0.10.0 shim + desktop raylib framework | **started under Xvfb** (5 s bounded); logged `quality BALANCED profile BALANCED thermal NORMAL power UNKNOWN battery -1% display fallback 60.0 Hz cap 16.7 ms target 60 fps particles 1000` | `xvfb-run -a /tmp/s125-sdkref-desktop/bin/game`, 2026-12-30, zero warnings |
| `emulator` | not re-run for 1.0.3 in this session | prior 1.0.2 run **PASS** (2026-12-28) | `build-emulator.sh ../playos-samples/sdk-reference` → `emulator run PASSED`; game spawned and compositor rendered |

Ally evidence (2026-12-30, dev `0.3.55`, AC CHARGING 79%, thermal NORMAL, display EDID
60.0 Hz): `setprof` on `/run/playos/control.sock` (the Settings path) drove
Balanced→Performance→Power Save→Balanced; the sample refreshed at ≤1 Hz and logged
`quality BALANCED/HIGH/LOW/BALANCED` with caps 16.7/16.7/33.3/16.7 ms, target 60/60/30/60 fps
and particles 1000/2000/500/1000. The temporary libplayos bind-mount was unmounted and the
original 0.9.0 library verified by SHA-256 (`a4d915a6…`); a future dev image will bundle
0.10.0.

Previous `emulator` run (1.0.2, 2026-12-28; `playos.autostart=com.playos.sdk-reference`;
minimal PlayOS QEMU image):

- init: autostart requested → spawning `com.playos.sdk-reference/bin/game` under the
  Sprint 12 sandbox.
- game: `sdk-reference 1.0.2 starting (libplayos 1, os unknown)`; saves path per profile;
  raylib `Platform backend: PLAYOS (Wayland + EGL/GLES2)`; lifecycle `FOREGROUND`.
- runner: `[ok] device artifact passed manifest/exec/sandbox checks` and
  `[ok] compositor rendered the game (1 commits/s)` → **emulator run PASSED**.

## Assets and localization

- `assets/icon.png` — square PNG icon referenced by the manifest.
- `assets/locales/en.json` — minimal flat locale file (`{"key": "text"}`) following the
  `assets/locales/<locale>.json` convention (`en.json` is the required baseline).
- Validate all content with `"$PLAYOS_SDK/bin/playos" asset check .` (schema
  `playos-asset-check-v1`; see `playos-tools/docs/assets.md`).

## Notes

- **`os unknown` on the emulator** is what `playos_system_os_version()` returns in that
  minimal image; the HUD prints it verbatim. The API call itself works.
- **The run counter is not visible in the emulator run** because QEMU is killed on the
  timeout, so no `SUSPEND`/`TERMINATE` arrives and the save is never written; storage read
  paths (`0 previous run(s)`, free bytes) are exercised.
- **The desktop window needs a display** (or `xvfb-run` for a bounded headless smoke); the
  PlayOS desktop shim stubs lifecycle/storage/input. Power/display reads host sysfs/DRM
  when present and otherwise falls back to `BALANCED` + 60 Hz. A device build/run is the
  hardware evidence; see `docs/cookbook.md` and `docs/quickstart.md`.
- **Quality adaptation (Sprint 125):** power/display are polled at ≤1 Hz (display info is
  cached in state because `playos_display_get_info()` is uncached); `SetTargetFPS` is
  applied only when the tier/refresh cap changes; the HUD shows quality, profile, thermal,
  power, display source/refresh and cap, and particle count scales 500/1000/2000.
- **Code entry points**: `sdk/bin/playos` CLI (`new`/`validate`/`check`/`build`/`run`/
  `deploy`/`logs`/`test`/`ci init`/`pkg`) and the underlying `sdk/scripts/build-*.sh`; see
  `playos-tools/docs/sdk.md`, `docs/cookbook.md`, `docs/api-reference.md`.
