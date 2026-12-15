# METracker

A PlayOS module tracker player: a port of the PSP METracker player UI to the
PlayOS Platform API and raylib. It plays FastTracker II `.xm` and ProTracker
`.mod` modules through raylib's audio stream, and shows the current pattern,
channel volumes, oscilloscope, 16-band spectrum and 3D waterfall at a native
1920×1080 layout.

## Controls

| Input | Action |
|---|---|
| D-pad up/down | Move the file selection (File tab) |
| A (Cross) | Open the tab panel / enter a directory / load a file |
| B (Circle) | Back in a panel, or stop playback on the main screen |
| LB / RB | Previous / next tab (File, Song, Status, Help) |
| Start | Start playback of the loaded module |

Quit from the PlayOS overlay menu (it sends the lifecycle `TERMINATE` event).
The app does not quit on a controller button.

## Files

The File tab has two roots:

- `Bundled/` — the read-only `resources/mods/` directory shipped with the sample
  (starts with the bundled `demo.mod`).
- `Saves/` — the game's per-profile `<saves>/mods/` directory. Copy `.xm`/`.mod`
  files there to make them available to the browser.

Only `.xm` and `.mod` files are listed.

## Audio notes

- XM playback uses raylib's vendored `jar_xm.h` (WTFPL) and exposes full
  pattern cells, song metadata, position, BPM/speed and channel volumes.
- MOD playback uses raylib's vendored `jar_mod.h` (WTFPL); pattern cells, song
  info, position, channel meters and visualizers are all available from its
  tracker context. The layout shows the first 4 channels of the module.
- The audio stream is 44.1 kHz stereo s16; lifecycle BACKGROUND/SUSPEND pauses
  it and FOREGROUND/RESUME resumes it.
- With no audio device the tracker still renders and accepts input, showing
  `audio unavailable`.

## API surface used

- `playos_lifecycle_poll()` / `playos_lifecycle_wait()` — main loop, pause/resume
  and `TERMINATE` exit.
- `playos_storage_get_install_path()` / `playos_storage_get_saves_path()` —
  bundled/module browser roots.
- `playos_log()` via `PLAYOS_LOG_*` — startup, lifecycle and periodic FPS/status
  logs.
- raylib 2D drawing, gamepad input and audio streams (`LoadAudioStream`,
  `UpdateAudioStream`, `PlayAudioStream`, `PauseAudioStream`,
  `ResumeAudioStream`, `StopAudioStream`).

## Embedding the module data

`jar_xm.h` and `jar_mod.h` are copies of the headers vendored in PlayOS
raylib, retained under their WTFPL notices in `vendor/`.

Bundled modules:

- `resources/mods/demo.mod` — original 3-pattern demo module generated for this
  sample (no third-party samples or assets).
- `resources/mods/the_cure_for_sanity.mod` — "THE CURE FOR SANITY" (Protracker
  M.K. 4-channel MOD, 151 KB), downloaded from The Mod Archive module 90739:
  `https://modarchive.org/index.php?request=view_player&query=90739`
  (`https://modarchive.org/data/downloads.php?moduleid=90739`).
- `resources/mods/axelf.mod` — "datafetch3" / `axelf.mod` (15-sample 4-channel
  MOD, 113 KB), downloaded from The Mod Archive module 215379:
  `https://modarchive.org/index.php?request=view_player&query=215379`
  (`https://modarchive.org/data/downloads.php?moduleid=215379`).

## Build

The same source builds with the PlayOS SDK for device and desktop:

```sh
export PLAYOS_SDK=/home/nikmes/playos/playos-tools/sdk
"$PLAYOS_SDK/scripts/build-device.sh"  . build-device
"$PLAYOS_SDK/scripts/build-desktop.sh" . build-desktop
```

Run the desktop binary from the sample directory so the relative
`resources/mods/` fallback resolves:

```sh
./build-desktop/bin/game
```
