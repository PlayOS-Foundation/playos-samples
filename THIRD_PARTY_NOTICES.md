# Third-party notices — playos-samples

`playos-samples` is MIT-licensed PlayOS sample code (see `LICENSE` and
`NOTICE`), with the documented exception of `metracker/` (GPL-2.0-or-later; see
`metracker/LICENSE`). The following third-party material is bundled or adapted;
each item remains under the listed license.

## Upstream raylib examples (code adaptations)

Several samples are PlayOS ports of raylib's official examples
(https://github.com/raysan5/raylib/tree/master/examples); raylib is distributed
under the zlib/libpng license (`Copyright (c) 2013-2026 Ramon Santamaria`).
PlayOS-specific adaptations are MIT; the upstream example ideas/code remain
under raylib's zlib license. `cel-shading/src/rlights.h` and
`fog/src/rlights.h` are raylib's `rlights.h` helper (zlib/libpng; header retains
the license notice).

## Bundled assets

| Path | Author / source | License |
|---|---|---|
| `bunnymark/resources/raybunny.png` | VoidSrc — raylib examples (`examples/textures/resources/raybunny.png`) | CC0 1.0 |
| `background-scrolling/resources/cyberpunk_street_{background,midground,foreground}.png` | Luis Zuno (ansimuz) — "Cyberpunk Street Environment", via raylib examples | CC BY 3.0 (attribution required; see `background-scrolling/README.md`) |
| `spotlight/resources/raysan.png` | @raysan5 — raylib examples | CC0 1.0 |
| `fog/resources/texel_checker.png` | @raysan5 — raylib examples | CC0 1.0 |
| `cel-shading/resources/playos_car.glb` | Original PlayOS-generated low-poly car (Sprint 154) | MIT |
| `audio-module/resources/demo.mod` | Original 3-pattern demo module generated for PlayOS (`metracker/resources/mods/demo.mod`) | MIT |
| `metracker/resources/mods/demo.mod` | Original 3-pattern demo module generated for PlayOS | MIT |
| `*/assets/icon.png` | PlayOS-generated sample icons | MIT |

No commercial game art, commercial music modules or Mod Archive downloads are
bundled. The former `mini1111.xm`, `axelf.mod`, `the_cure_for_sanity.mod` and
`old_car_new.glb` assets were removed in Sprint 154 because their third-party
redistribution terms were incompatible with bundling; `galaga-psp/` is a
local-only, untracked experiment and is not part of this repository.

## Vendored audio headers (`metracker/vendor/`)

- `jar_mod.h` — public domain / CC0, Joshua Reisenauer (notice in the header).
- `jar_xm.h` — libXM original WTFPL, repackaged by Joshua Reisenauer (notice in
  the header).

## `metracker/`

`metracker/src/main.c` is **GPL-2.0-or-later** (explicit exception to the
repository MIT license); see `metracker/LICENSE`. The sample exposes PlayOS
raylib's module playback; no third-party modules are bundled.
