# cloud-demo

Reference for the PlayOSUniverse cloud services (Sprint 112; built against `libplayos`
0.11.0 / `PLAYOS_API_VERSION 1`; last verified 2026-12-30): leaderboard submissions
(`playos_leaderboard_submit`, `playos_leaderboard_get`) and achievements
(`playos_achievement_progress`, `playos_achievement_unlock`, `playos_achievement_list`).

The manifest declares two boards (`high`, higher wins; `fast`, lower wins) and two
achievements. All calls are local-first: state is written atomically under
`saves/.playos/cloud/` and returned as offline JSON when unlinked; the next online call
syncs the pending score/achievement using a daemon-issued ticket. No credentials or
cloud origin are visible to the game.

## Build

```sh
export PLAYOS_SDK=/path/to/playos-tools/sdk
"$PLAYOS_SDK/scripts/build-device.sh"  . build-device
"$PLAYOS_SDK/scripts/build-desktop.sh" . build-desktop
"$PLAYOS_SDK/scripts/build-emulator.sh" . build-emulator
```

## Run (desktop)

```sh
export XDG_DATA_HOME=/tmp/playos-cloud-demo
export PLAYOS_GAME_ID=com.example.cloud-demo
mkdir -p "$XDG_DATA_HOME/playos/games/com.example.cloud-demo"
cp manifest.json "$XDG_DATA_HOME/playos/games/com.example.cloud-demo/"
./build-desktop/bin/game
```

On the device, install the sample under `/data/games/com.example.cloud-demo` (or launch
with `playos.autostart=com.example.cloud-demo`); the account daemon supplies tickets when
the active profile is linked and the calls fall back locally otherwise. See
`playos-tools/docs/cloud-services.md` and `docs/cookbook.md` for the current API and
offline/local-first contract.
