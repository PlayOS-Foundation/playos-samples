# cloud-demo

Reference for the PlayOSUniverse cloud services (Sprint 112 + Sprint 127; built against
`libplayos` 0.12.0 / `PLAYOS_API_VERSION 1`; last verified 2026-12-31):

- leaderboards (`playos_leaderboard_submit`, `playos_leaderboard_get`) and achievements
  (`playos_achievement_progress`, `playos_achievement_unlock`, `playos_achievement_list`);
- versioned cloud saves (`playos_cloud_save_upload`, `playos_cloud_save_list`,
  `playos_cloud_save_download`, `playos_cloud_save_delete`, `playos_cloud_save_sync`):
  uploads the `autosave` slot (payload `demo-save-v1`, local-first under
  `saves/.playos/cloud/saves/`), lists with prefix `auto`, downloads it back, flushes the
  queue with `sync` and deletes it. A stale `base_version` returns `-EEXIST` with conflict
  JSON while keeping the local payload; offline/unlinked calls return queued/offline JSON.

The manifest declares two boards (`high`, higher wins; `fast`, lower wins) and two
achievements (no manifest schema change is needed for save slots). All calls are
local-first: state is written atomically under `saves/.playos/cloud/` and returned as
offline JSON when unlinked; the next online call syncs pending state using a
daemon-issued ticket (`service="saves"` for save slots). No credentials or cloud origin
are visible to the game.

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

On the device, deploy it with `playos deploy ../playos-samples/cloud-demo --host <ally>`
(it is not built into the image `playos-samples` package) and launch
`com.example.cloud-demo`; the account daemon supplies tickets when
the active profile is linked and the calls fall back locally otherwise. See
`playos-tools/docs/cloud-services.md` and `docs/cookbook.md` for the current API and
offline/local-first contract.
