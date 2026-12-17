# GL WSI Demo

Raw PlayOS reference client using only `libplayos` + standard Wayland/EGL/OpenGL — no raylib.
It follows `playos-spec/src/game-window-contract.md`: fullscreen `xdg_toplevel`, configure-driven
size, first-frame commit, libplayos lifecycle/input/storage/logging.

## Build

- Device (Buildroot/SDK): CMake with `PLAYOS_GL_API=gles3` (default) or `PLAYOS_GL_API=gl46`.
  The Buildroot `playos-samples` package builds the GLES3 binary; the GL46 binary is built for
  device verification with the same source and `-DPLAYOS_GL_API=gl46`, then installed as a
  temporary manifest.
- Runtime resources are loaded from `resources/` relative to the game directory.

## Behaviour

- Prints `WINDOW: API=GLES3|GL46 VERSION=... RENDERER=...` at startup.
- Pumps Wayland non-blockingly, polls `playos_lifecycle_poll()` each frame, handles
  `BACKGROUND`/`FOREGROUND`/`TERMINATE`, and uses `playos_input_get_controller_state()`:
  A toggles tint, B exits cleanly.
- Requires the PlayOS image graphics stack (EGL/GLVND; `LIBGLVND`/`OPENGL_GLX` for GL46) and
  the Landlock allowlist entries for `/usr/share/glvnd`/`/usr/share/vulkan/icd.d` (S55).

## API surface used

`playos_lifecycle_poll`, `playos_lifecycle_fd`, `playos_input_controller_connected`,
`playos_input_get_controller_state`, `playos_log`/`PLAYOS_LOG_*`.
