# Bustin' Balls

An incremental (idle) brick-breaker for the **Sega Master System**, with an Amiga 1200 version planned for later. The game rules are portable C shared by every platform; each platform adds its own renderer and input on top.

- Design: [docs/design.md](docs/design.md)
- Roadmap: [docs/phases.md](docs/phases.md)

## Toolchain (Windows)

| Tool | Used for | Install |
|---|---|---|
| MSYS2 (`C:\msys64`) | `gcc`, `make`, `sh` | [msys2.org](https://www.msys2.org/), then in the UCRT64 shell: `pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-gdb make` |
| SDCC ≥ 4.2 (tested 4.5) | Z80 C compiler, `ucsim_z80` simulator | [sdcc.sourceforge.net](https://sdcc.sourceforge.net/) |
| devkitSMS | SMSlib, crt0, `makesms` | git submodule at `third_party/devkitSMS` |
| Emulicious | Emulator + debugger | [emulicious.net](https://emulicious.net/) (the download that includes Java) |

PATH order matters:
1. `C:\msys64\ucrt64\bin` must come **before** `C:\Program Files\SDCC\bin`. SDCC ships older `libgcc`/`libwinpthread` DLLs, and if gcc's `cc1.exe` finds those first it crashes without an error message.
2. `C:\msys64\usr\bin` (make, sh) goes **at the end**, so Windows' own `find`/`sort` still take priority.

```sh
git clone --recursive <repo>      # or: git submodule update --init
cp local.mk.example local.mk      # set the EMULICIOUS path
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
| `make levels` | Recompiles `levels/*.txt` into `src/core/level_data.c` (also automatic whenever a level changes) |
| `make sms` | ROM: `build/sms/bustinballs.sms` |
| `make run` | Build the ROM and open it in Emulicious (NTSC; `make run TV=pal` for PAL) |
| `make run EMU=mesen` | The same in Mesen 2 (path in `local.mk`, see `local.mk.example`) |
| `make run DEBUG=1` | The debug ROM (`build/sms-debug/`): DEBUG page with profiler, auto-buy and cheats |

VS Code: `Ctrl+Shift+B` builds; tasks are in `.vscode/tasks.json`.

Emulicious keys (defaults on this setup): **A** = Button 1, **S** = Button 2, arrow keys = D-pad.

Current ROM controls:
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
tools/      level editor (level-editor.html: open in Chrome/Edge), level compiler, stage-table generator, build checks
third_party/devkitSMS   submodule (SMSlib is built from source into build/smslib)
```

## Determinism contract

`tests/test_main.c` contains golden values (e.g. `core_checksum(1, 1000) == 0x3930`). They must pass on **both** gcc and the Z80. If a change makes the two builds disagree, that's a portability bug in the core, usually integer promotion or width.
