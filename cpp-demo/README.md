# C++ Raylib Demo

C++17 sample using the PlayOS SDK raylib 6.0 framework and the public `libplayos`
C ABI (`playos_lifecycle_poll`, controller state, logging). Builds for device
(musl), desktop and emulator from one CMake project.

## Build

```sh
export PLAYOS_SDK=/path/to/playos-tools/sdk
$PLAYOS_SDK/scripts/build-device.sh . build-device
$PLAYOS_SDK/scripts/build-device.sh . build-gl43 -DPLAYOS_RAYLIB_VARIANT=gl43
$PLAYOS_SDK/scripts/build-desktop.sh . build-desktop
```

Or through the CLI:

```sh
"$PLAYOS_SDK/bin/playos" validate .
"$PLAYOS_SDK/bin/playos" build . --profile device
"$PLAYOS_SDK/bin/playos" build . --profile desktop
```

## API surface

- `playos_lifecycle_poll` — foreground/background/suspend/resume/terminate
- `playos_input_controller_connected`, `playos_input_get_controller_state`,
  `playos_input_button_down` — A toggles accent, B exits
- `PLAYOS_LOG_I/E` — structured logging

A toggles the accent; B/TERMINATE/SIGTERM exits cleanly.
