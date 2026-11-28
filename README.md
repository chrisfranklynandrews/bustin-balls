# Bustin' Balls

An incremental (idle) brick-breaker for the **Sega Master System**, with an Amiga 1200 version planned for later. The game rules are portable C shared by every platform; each platform adds its own renderer and input on top.

- Play: [chrisfranklyn.itch.io/bustin-balls](https://chrisfranklyn.itch.io/bustin-balls)
- Design: [docs/design.md](docs/design.md)
- Roadmap: [docs/phases.md](docs/phases.md)

## Playing

Version 1.0 is on [itch.io](https://chrisfranklyn.itch.io/bustin-balls) as a `.sms` ROM for any Master System emulator or a flash cart. The player's guide (the concept, features, controls and every pause-menu page) is the itch page text, kept in [itchio.html](itchio.html), and the game opens on its own HELP page at every boot.

## Toolchain (Windows)

| Tool | Used for | Install |
|---|---|---|
| MSYS2 (`C:\msys64`) | `gcc`, `make`, `sh` | [msys2.org](https://www.msys2.org/), then in the UCRT64 shell: `pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-gdb make` |
| SDCC 4.6.0 | Z80 C compiler, `ucsim_z80` simulator | [sdcc.sourceforge.net](https://sdcc.sourceforge.net/) |
| devkitSMS | SMSlib, crt0, `makesms` | git submodule at `third_party/devkitSMS` |
| Emulicious | Emulator + debugger (`make run`) | [emulicious.net](https://emulicious.net/) (the download that includes Java) |
| Mesen 2 | Second emulator; runs `make timing` and `make shots` headless | [mesen.ca](https://www.mesen.ca/) |
| Python 3 | `make shots` (PNG output) | MSYS2: `pacman -S python` |

Use SDCC 4.6.0 exactly: the build works around its known miscompiles ([docs/sdcc-bugs/](docs/sdcc-bugs/README.md)), and the hand-written Z80 assembly follows its calling convention (`sdcccall(1)`).

PATH order matters:
1. `C:\msys64\ucrt64\bin` must come **before** `C:\Program Files\SDCC\bin`. SDCC ships older `libgcc`/`libwinpthread` DLLs, and if gcc's `cc1.exe` finds those first it crashes without an error message.
2. `C:\msys64\usr\bin` (make, sh) goes **at the end**, so Windows' own `find`/`sort` still take priority.

```sh
git clone --recursive https://github.com/chrisfranklynandrews/sms-ball-game.git
                                  # (already cloned: git submodule update --init)
cp local.mk.example local.mk      # set the EMULICIOUS and MESEN paths
make -j8                          # lint + tests (PC and Z80) + sim + ROM
```

## Build targets

| Target | What it does |
|---|---|
| `make` | Everything except `run` |
| `make test` | `lint` + `pc-test` + `z80-test` |
| `make lint` | Portability rules for `src/core` (no plain `int`/`long`, no floats, no heap) |
| `make pc-test` | Core tests built with gcc |
| `make z80-test` | **The same tests** built with SDCC, run on an emulated Z80 (`ucsim_z80`) |
| `make z80-bench` | Z80 cycle counts for core operations (slow) |
| `make pc-sim` | Headless simulator: `build/pc/bustinballs-sim.exe [seed] [steps]` |
| `make pc-bot` | A greedy bot plays whole runs (economy balancing) |
| `make pc-levels` | Level balance report (the scales it writes into `src/core/level_balance.c`) |
| `make levels` | Recompiles `levels/*.txt` into `src/core/level_data.c` (also automatic whenever a level changes) |
| `make sms` | ROM: `build/sms/bustinballs.sms` |
| `make run` | Build the ROM and open it in Emulicious (NTSC; `make run TV=pal` for PAL) |
| `make run EMU=mesen` | The same in Mesen 2 (path in `local.mk`, see `local.mk.example`) |
| `make sms DEBUG=1`, `make run DEBUG=1` | The debug ROM (`build/sms-debug/`): DEBUG page with profiler, auto-buy and cheats |
| `make timing` | Frame timing of the debug ROM in Mesen, headless: `STAGE=n BALLS=n TV=pal` (default stage 90, 255 balls, NTSC). About two minutes |
| `make shots` | Screenshots of the debug ROM in Mesen, headless, into `build/shots/` (1x and 3x PNGs); same options as `timing` |
| `make clean` | Deletes `build/`, except the `.sav` files Emulicious keeps next to the ROMs |

VS Code: `Ctrl+Shift+B` builds; tasks are in `.vscode/tasks.json`.

Emulicious keys (defaults on this setup): **A** = Button 1, **S** = Button 2, arrow keys = D-pad.

ROM controls (the player's version is in [itchio.html](itchio.html)):
- **Run shop (side panel):** Up/Down picks a ball type, Left/Right picks BALL+ / SPD / POW / BALL− (BALL− last, so it is hard to land on by accident), Button 1 buys or sells (hold to repeat), Button 2 cycles the bulk amount (once unlocked).
- **Pause:** opens or closes the menu. Left/Right changes page (PRESTIGE, UPGRADES, DIAMONDS, OPTIONS, GLOSSARY, HELP, and DEBUG in the debug ROM), Up/Down picks an item, Button 1 buys or confirms, and Button 2 closes. The game keeps running underneath. Every boot opens the menu on HELP.
- **DEBUG page:** auto-buy bot (not a game feature), CPU profiler band (blue = simulation, red = drawing; a band at the top of the screen means the work ran past vblank), and +10 free balls.

## Layout

```
src/core/   shared game logic, portable C (PC, Z80, later 68k)
src/pc/     PC tools: headless simulator, balancing bot, level balance (writes src/core/level_balance.c)
src/sms/    Master System front-end
tests/      core tests; support_pc.c / support_z80.c adapt them to each platform
docs/       design notes and roadmap
levels/     hand-made levels, one text grid per file (format in tools/levelc.c)
tools/      level editor (level-editor.html: open in Chrome/Edge), level compiler, image and tile converters, stage-table generator, build checks
tools/mesen/  Mesen Lua scripts for make timing and make shots
assets/     the loading-screen image (title.png); assets/itch/ has the itch page screenshots
third_party/devkitSMS   submodule (SMSlib is built from source into build/smslib)
```

## Determinism contract

`tests/test_core.c` (and the other test files) contain golden values (e.g. `core_checksum(1, 1000) == 0x3930`). They must pass on **both** gcc and the Z80. If a change makes the two builds disagree, that's a portability bug in the core, usually integer promotion or width.

## Releasing

1. Set the version in the ROM header: `SMS_EMBED_SDSC_HEADER_AUTO_DATE(major, minor, ...)` in `src/sms/main.c` (the date fills itself in).
2. Merge to `main`, then from `main`: `make -j8 test` and `make -j8 sms`.
3. Upload `build/sms/bustinballs.sms` (the release ROM, never the one in `build/sms-debug/`), named with the version, e.g. `bustinballs-v1.0.sms`. Keep a copy outside `build/`: `make clean` deletes it.
4. Update [itchio.html](itchio.html) if anything the player sees has changed.

## License

The code is under the [MIT License](LICENSE). The artwork, levels and itch page text are under [CC BY-NC 4.0](LICENSE-ASSETS), which allows non-commercial use with credit. Third-party code in `third_party/` keeps its own license.
