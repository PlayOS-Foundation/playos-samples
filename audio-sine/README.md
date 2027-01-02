# com.playos.sample-audio

PlayOS audio sample placeholder. Reports current audio device state; sine-tone
playback is wired in Sprint 8.

## Lifecycle and suspend

`BACKGROUND` pauses the stream; `FOREGROUND` resumes it. On real suspend
(`SUSPEND`/`RESUME`) the sample also closes and reopens the raylib audio
device on resume: s2idle resets the Ally's HDA/CS35L41 hardware on wake, so an
already-open PCM stream goes silent. Games and apps that keep audio open must
do the same reopen on `PLAYOS_LIFECYCLE_RESUME`.

## API surface used

- `playos_audio_get_info()`
- `playos_lifecycle_wait()` / `playos_lifecycle_poll()`
- `playos_log()` (via `PLAYOS_LOG_*` macros)

## Build

```sh
cmake -B build
cmake --build build
```

## Run

```sh
./build/bin/game
```
