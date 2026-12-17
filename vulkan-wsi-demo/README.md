# Vulkan WSI Demo

Raw PlayOS reference client using `libplayos` + Vulkan 1.3 (`VK_KHR_wayland_surface`) — no
raylib. It follows `playos-spec/src/game-window-contract.md`.

## Shaders

`shaders/tri.vert` / `shaders/tri.frag` are compiled to `resources/*.spv` on the host with:

```sh
glslangValidator -V --target-env vulkan1.3 -o resources/tri.vert.spv shaders/tri.vert
glslangValidator -V --target-env vulkan1.3 -o resources/tri.frag.spv shaders/tri.frag
```

The target loads the committed `.spv` files from `resources/`; no shader compiler is shipped
on the device.

## Build and behaviour

- Built for the device profile (musl) and packaged by `playos-samples` when
  `BR2_PACKAGE_VULKAN_LOADER=y`; links `libvulkan`, `libwayland-client`, `libplayos`.
- Prints `WINDOW: API=VULKAN VERSION=<device apiVersion> RENDERER=<deviceName>`.
- Pumps Wayland non-blockingly, polls `playos_lifecycle_poll()` each frame, handles
  `BACKGROUND`/`FOREGROUND`/`TERMINATE`; `playos_input_get_controller_state()` A toggles tint,
  B exits cleanly.
- Negotiates swapchain format/present mode from the Wayland surface and recreates the
  swapchain on configure/out-of-date.

## API surface used

`playos_lifecycle_poll`, `playos_lifecycle_fd`, `playos_input_controller_connected`,
`playos_input_get_controller_state`, `playos_log`/`PLAYOS_LOG_*`.
