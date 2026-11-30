# BossBar

Boss health bars at the top of the screen, for any mod to use. On its own it shows nothing: other mods put up the bars.

## Features

- **Boss bar:** a named bar at the top middle of the screen, drawn like your own life bar.
- **Fill-up:** a new bar fills from empty when it appears.
- **Several at once:** up to 8 bars show, one under another.
- **Test bar:** `bossbar:test` in the console shows a sample bar, and `bossbar:clear` takes every bar down.

## Options

| Option | Default | What it does |
|---|---|---|
| `length` | `2.5` | Length of a bar, in lengths of your own life bar (1 to 6) |
| `name_size` | `0.6` | Size of the name, against the banner that shows a region's name (0.2 to 2) |
| `top_percent` | `2` | Distance from the top of the window to the first bar, in percent of its height (0 to 50) |
| `debug` | `false` | Writes notes about the bars to the log |

Set them in the console, for example `config bossbar length 3`, or in `kyubu\config\bossbar.toml`.

## Multiplayer

Client-Only

## Requirements

- [Kyubu](https://github.com/kyubumods/kyubu) 1.1.0 or newer

## Getting it

Players install it in the game: choose **Mods** on the title menu (ModManager, which the Kyubu installer adds)
and pick it from the catalog.

## Building

This repository builds against a checkout of the Kyubu repository, with the toolchain Kyubu's
`docs/building.md` describes (MinGW-w64 i686 or MSVC Win32):

```bash
cmake -S <kyubu checkout> -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DKYUBU_MODS=<this folder>
cmake --build build --target bossbar
```

The built mod is in `build/gameplay-mods/bossbar/`, ready to copy into the game's `mods/`.

With `-DKYUBU_BUILD_TESTS=ON` the target `bossbar_tests` builds its unit tests (`ctest --test-dir build -R bossbar`).

## Licence

MIT, in [LICENSE](LICENSE).
