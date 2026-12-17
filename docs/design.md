# Bustin' Balls — Design Notes

Working title. A single-player incremental ("idle") brick-breaker for retro hardware, inspired by the genre of modern idle ball-breaker games but redesigned around 8/16-bit constraints.

- **Primary target:** Sega Master System. **NTSC (60 Hz) is the reference** for timing and frame budgets everywhere, so behaviour is consistent. PAL is detected at boot and keeps the same game speed (§5). Runs in emulators; real hardware not required.
- **Later target:** Amiga 1200 (AGA). No Amiga work until the game is proven on SMS.
- **Dev target:** PC (Windows), for tests, simulation and balancing.

Status labels used below: **Decided** (build on it), **Provisional** (default until playtesting says otherwise), **Open** (needs an answer), **Parked** (interesting, not in scope).

---

## 1. Core loop — Decided

1. Balls bounce around automatically and damage bricks.
2. Destroying bricks earns **run currency**.
3. Spend run currency on: **buy another ball**, **upgrade a ball type's speed**, **upgrade a ball type's power**.
4. Clear stages; bricks get tougher. Progress eventually slows to a crawl.
   - **A stage is cleared when every brick is destroyed** — Decided. There's no separate idle advancement; leaving it running just means the balls keep working through stages.
   - Risk to playtest: the classic breakout end-game, where balls take ages to find the last one or two bricks. Seeking balls help. If that's not enough, all balls could get a slight pull toward the remaining bricks once only a few are left.
     **Measured (Phase 2 sim, test layout):** the last 5 bricks (about 6% of a stage) take about **17% of play time**, whatever the ball count. Real but moderate. Revisit when tuning the economy.
5. **Prestige**: reset the run, earn **prestige currency** based on progress.
6. Spend prestige currency on permanent upgrades. Start again, stronger.

Not in the game: online anything, competition, real money, ads, daily events.

Every run starts with **one free Basic ball**.

### Three currencies, two permanent shops — Decided
| Currency | Earned by | Spent on | Survives prestige |
|---|---|---|---|
| Run currency | Destroying bricks (cash bricks give more) | Balls, speed/power upgrades | No |
| Prestige currency | Prestiging | **Prestige shop:** global upgrades (multipliers, ball capacity, purchase quantities, unlocks) | Yes |
| Diamonds | Destroying diamond bricks | **Diamond shop:** per-ball-type **stars**, i.e. the permanent `Multiplier` in the ball definition | Yes |

Prestige answers "how strong is my run?"; diamonds answer "which ball types am I specialising in?". What exactly each shop sells and costs is still to be designed (Phase 5).

### Upgrades apply to the ball *type* — Decided
Upgrading Basic speed improves every Basic ball, including ones bought later. Buying balls vs. upgrading types are competing uses of currency. Rough priority players expect in the genre: **speed > quantity > power**.

### Purchase quantity — Provisional
×1 at start; ×10, ×20, MAX unlocked through prestige. Bulk price must equal the sum of individual prices (geometric series), never `price × k`. Implemented as repeated single purchases (`econ_buy_*_n`), so this holds by construction.

### Prestige — Decided (Phase 5, `src/core/prestige.c`; numbers are placeholders)
- **When:** from stage 25. **PP = 1.1^(stage − 25)** (fixed point; stage 100 gives about 1,280 PP).
  - Exponential on purpose. A quadratic formula (first try) made very short runs optimal: the bot prestiged every minute ("prestige spam").
  - With ×1.1 per stage, PP per minute peaks when one stage takes about 9.5% of the run so far, which puts the natural prestige point at the wall.
  - The peak is very flat: a player who prestiges anywhere from about 8 minutes to 2 hours into run 1 loses little.
- **Prestige shop** (PP; price growth per level in brackets):

  | Item | Effect | Price |
  |---|---|---|
  | Damage | ×1.25 all damage per level | 1 (×1.6) |
  | Cash | ×1.25 cash per level | 1 (×1.6) |
  | Head start | start at stage 1 + 5 per level, max 20 levels | 5 (×2) |
  | Starting balls | +2 free Basic balls per level, max 20 | 2 (×1.8) |
  | Ball capacity | cap **starts at 50**, +25 per level, up to 256 | 3 (×2) |
  | Bulk buying | ×10, ×20, MAX (3 levels) | 5 (×5) |

- **Diamond shop:** diamonds come from diamond bricks and are **banked immediately** (never lost on prestige).
  - Heavy, Poison and Seeking **start locked** and are unlocked for 25 / 75 / 150 diamonds. The bot gets them after runs 1, 2 and 3–4.
  - **Stars:** ×1.5 damage per star for one type; first star costs 25, ×1.5 per star.
- **Shopping happens between runs (Phase 7).** `meta_end_run()` ends the run and banks PP. The player then spends PP and diamonds, and `meta_start_run()` starts the next run with everything just bought, including head start and starting balls. Before this, the shop ran after the new run had started, so those two purchases only took effect a run later; the bot had the same flaw. With the fix, runs start higher (the stuck-60 s player's run 2 starts at stage 11 instead of 1) and end at about the same stages.
- **Auto-buy is not a game feature** (user decision). The greedy bot is a dev and balancing tool only.
- **Short optimal runs — Decided: leave uncapped.** A PP-optimising player ends up prestiging every 1–3 minutes once the head start is large, because runs start close to the wall. Players who prestige when they feel stuck aren't affected. No cap on head start or PP for now.
- **Parked idea (user): a badge system** (or similar) that rewards longer runs, e.g. badges for milestones within a single run. Would also counter the short-run optimum above.

### Economy mechanics — Decided (Phase 4, `src/core/economy.c`)
- **Ball prices grow with every ball of that type bought — Decided (user, Phase 7 playtest).**
- **Selling balls — Decided (user, Phase 7 playtest):** a BALL− action in the run shop sells one ball of the selected type, for when the cap is full and better types are affordable. It refunds **half of what the last ball of that type cost**, and that type's price steps back to that amount, so buying and selling always loses money. Free balls (the starting Basics) are sold after the bought ones and refund nothing. A run always keeps at least one ball. Rejected: a long press on Button 2 (it already cycles the bulk amount), and replacing the weakest ball automatically when buying at FULL (players have favourite balls).
  - **How the price steps back:** prices are defined step by step, so stepping back needs the earlier price. The run caches the price after every 16th purchase (`price_ckpt`, about 400 bytes) and the price of the last ball bought (`last_paid`). A sale restores the price from `last_paid` and then rebuilds `last_paid` from the checkpoint below it in at most 15 multiplies (up to about 200k T, a hitch of 1–3 frames on a sale). Prices stay bit-identical to a from-scratch recompute, so no golden values changed. A test buys and sells across checkpoints and compares against a recompute at every step (PC == Z80).
- **Step-by-step prices:** `price(n+1) = price(n) × growth`, truncated. Cached prices updated after each purchase are bit-identical to a from-scratch recompute (after loading a save, or on the other platform). A test checks this.
- **Fixed point:** every economy big number carries 16 fraction bits. Without them, small values never grow (a reward of 1 × 1.12 truncates back to 1 every stage); that was a real bug that created a fake wall in the first bot run.
- **Per hit:** big-number power is converted into 16-bit "HP fraction per hit" only on stage change or upgrade.
- **Rewards** are banked 5× per second from the kill counters (one big-number multiply per brick size).
- **Speed upgrades** add 12.5% of base speed per level and max out at the physical cap (255 units per tick); Basic maxes at level 14. **Decided:** once a type's speed is capped, its speed upgrade can't be bought any more.
- **Power** = base × (level + 1) × 2^(level/10): linear, doubling every 10 levels.
- **Pacing target — Decided:** the first natural prestige point (the wall) at **15–30 minutes** into a run. Current curve: about 2 min per stage at 20 min, 3–4 min per stage at 30 min.
- **Stage 1 layout — Decided:** a small first layout so the single starting ball clears it quickly and reliably: two full-width rows placed low (`level_load_stage`). Measured: compact central blocks and high rows are *slower* for one ball; width and short travel are what count. All 8 bot seeds clear stage 1 in under a minute.
- **All numbers are placeholders** in one table at the top of `economy.c`. Tune them with `make pc-bot`: a greedy bot buys the cheapest affordable thing every second and prints stage, cash, balls and levels over hours of play.

---

## 2. Balls

### Ball definition — Decided (data-driven)
```
BallType: Name, Ability, BaseSpeed, BasePower, BasePrice, PriceGrowth
```
Progression lives separately from the definition:
- **Run upgrades** (speed level, power level per type) — reset on prestige.
- **Multiplier** ("stars"/badges) — permanent, from prestige.

`EffectivePower = BasePower × run power upgrades × permanent multipliers` (same shape for speed).

### Starting types — Provisional
HUD short names: **BAS**, **HVY**, **PSN**, **SEK**. The side HUD has room for a fifth type if the design calls for one. The limits on more types are elsewhere: each type gets at least one of the 12 real balls, and each needs a core colour in the sprite palette (§7 "Balls"; palette 1 has room).

| Type | Ability | Notes |
|---|---|---|
| Basic | None | Free first ball. Cheap. |
| Heavy | High power, slower | |
| Poison | **Weakens** the brick: later hits from *any* ball do more damage. The brick gets a green outline. | **Not** damage-over-time (DoT feels bad when screens clear fast). Just a flag/counter on the brick. |
| Seeking | Steers toward bricks | **Built (Phase 7), see "Seeking rule" below.** |

### Seeking rule — Built (Phase 7, `src/core/seek.c`)
Each Seeking ball has a target brick: a random live one, kept until it breaks. On every wall bounce, and every `SEEK_PERIOD` (64) ticks in flight, it turns to whichever of its 8 angles points closest at the target's centre: a binary search against the tangents of the halfway angles, 3 multiplies. Its speed doesn't change. On a wall bounce it keeps the reflection on the axis that hit the wall (otherwise a target between the ball and the wall pins it there), and it gets the same occasional random angle nudge as other balls, which breaks repeating paths; the next re-aim corrects it. The periodic re-aims are staggered by pool slot, so at most one ball re-aims per tick, checked once per tick. On SMS the code lives in bank 1. **Measured** (`make z80-bench`): 9,435 T per re-aim, 10,563 T when it also picks a new target. The first version's search (16 multiplies) cost 23,684 T; the estimate of about 4k T had been wrong.

**Fixed in review (Phase 7):** a ball whose step would cross a wall now checks the brick in the edge column or row first. A fast ball (more than 192 units per tick) could bounce off the wall from a cell away, skipping a brick in the edge column; combined with Seeking re-aiming it back at the wall, a last brick there could never be hit. Seeking strength and Basic are unchanged by the fix (7.0 hits/s for 4 Seeking balls, longest stage over 16 seeds 117 s). Ball target (`tgt`) is now part of `world_checksum`. Cost of all this: 12 real balls 34,700 T per tick (was 34,300).

Measured with `bustinballs-sim`, 16 seeds × 600 s, 4 balls of one type, equal damage per hit:

| Rule | Hits/s per ball | vs Basic | Last 5 bricks' share of time |
|---|---|---|---|
| Basic | 0.75 | 1.0× | 14% |
| Old rule (flip signs toward a random brick on wall bounces) | 0.78 | 1.0× | 27% |
| Re-aim on wall bounces only | 1.30 | 1.7× | 11% |
| **+ every 64 ticks (chosen)** | **1.78** | **2.4×** | **10%** |
| + every 16 ticks | 4.23 | 5.6× | 10% |

Short periods turn the ball into a drill: it bounces off a brick, re-aims straight back, and hits it again. 64 ticks makes Seeking the strongest ball per ball (about 8.9 damage/s against Heavy's ~6 and Basic's 3, base power × hits), in line with being the dearest to buy (800) and unlock (150 diamonds). It also fixes the last-brick problem for players who own Seeking balls. The multi-run bot barely changes (stage 190 after 10 runs, was 186), because the greedy bot buys few Seeking balls at 800. **To check in play:** whether Seeking at 64 feels right for its price. `SEEK_PERIOD` (`world.h`) and `ball_price0` (`economy.c`) are the knobs.

### Ball count cap — Decided
At most **256 owned balls in total** (probably fewer — the incremental curve should push players to prestige well before then). Counts fit in a byte or two per type.

### Owned vs. simulated vs. visible — Decided (core architectural principle)
**How many balls the player owns has nothing to do with how many the hardware moves or draws.**
- **Owned:** a count per type. This is what the HUD shows.
- **Simulated:** a fixed pool of real moving balls (size set per platform by measurement).
- **Aggregate:** owned balls not in the pool add damage as "hidden hits" (see below).
- **Visible:** whatever the renderer can afford. Special/rare types get priority.

The display **does not need to be real time**: skipping frames, updating balls in turns across frames, and flicker are all acceptable on SMS. (Amiga players will expect less flicker.)

### How hidden balls work — Decided (Phase 3, `src/core/world.c`)
- **Pool:** 12 real (visible) balls on SMS (`MAX_BALLS`). With 12 or fewer owned, every ball is real. Above that, every owned type gets at least one real ball and the rest of the pool is shared in proportion (largest remainder).
- **Hidden hits are earned by real hits.** Each hit by a real ball of type *t* earns `hidden / real × gain` hidden hits for that type. So hidden balls automatically slow down when the real ones do (sparse field, last bricks, awkward layout).
- **Targeting:** a hidden hit casts a ray from a random edge along a random row or column and hits the first brick, so hidden balls wear down *exposed* bricks the way real balls do, rather than punching holes in the middle. Rays only use lanes that contain bricks, so they never miss. Consecutive hidden hits of a type keep hitting that brick until it breaks (a **burst**), which saves the ray cost.
- **Gain 1.4375** (`AGG_GAIN` 368). Hidden hits clear exactly the exposed bricks real balls would hit next, so the real balls earn fewer hidden hits than an all-real swarm would. Without gain the pool delivered 0.67–0.83 of a full simulation. The 32×20 field needed 1.625; the 24×24 field needs less.
- **Calibration** (`make pc-calib`: the same scenarios fully simulated vs. the 12-ball pool + hidden hits, 5 seeds × 30 min): **0.90–1.06** for 16–255 owned and mixed types on the 24×24 field. With only 5 seeds the results are noisy: neighbouring gains (1.47, 1.5) were not monotonically better or worse. Re-run it whenever ball speeds, layouts or hit rules change.
- **Bugs found along the way:**
  - Balls bought together all spawned at one point and travelled in clumps; they now spawn at random positions along the bottom.
  - A new stage loaded on top of the balls, and balls stuck inside bricks hit every tick; `world_new_stage()` now moves them back to the bottom.
- **Z80 cost:** 12 real balls about 33,300 T per tick (56% of an NTSC frame); hidden hits about 1,850 T each (typically about 3 per tick at 255 owned, at most 8 per type). Worst case measured: 51,100 T (86%) before drawing. Calibration with a 12-ball pool: 0.90–1.06 of a full simulation, same gain.

### Merging — Parked
Started as an engine optimisation, not a game mechanic. The player-facing game has no merging. Revisit only if playtesting shows a fixed inventory would add interesting choices.

---

## 3. Bricks

### Fixed grid — Decided
Bricks occupy whole cells of a fixed logical grid. Each platform maps logical cells to pixels.

### Size = colour = toughness = reward — Decided
| Size | Shape | Toughness | Reward | Colour |
|---|---|---|---|---|
| 2×2 | Large square | Easy | Low | One fixed colour family (e.g. red) |
| 2×1 | Rectangle | Medium | Medium | One fixed colour family (e.g. blue) |
| 1×1 | Small square | Hard | High | One fixed colour family (e.g. white) |

A given brick size is **always the same colour**, in every stage and every run. Size and colour both say how tough the brick is, so players can read a level at a glance with no HP numbers. Small bricks are also the hardest to hit, which fits with them paying the most. The exact colours depend on the SMS palette; they mustn't clash with the green (poison) and gold (cash) outlines.

### Visual language — Provisional
- **No HP numbers on bricks.**
- **Fill — Decided (Phase 7, user, from the brick-art mockup): bevel + cracks.** Each size has a colour family of 3 shades: a highlight on the top and left edges, a body, and a shadow on the bottom and right edges. The family never changes with damage. Damage shows as black cracks, more per damage level (4 states). This keeps size = colour readable at all times, and needs 13 of the 16 brick colours (black, 3 × 3 family shades, with the steel highlight doubling as white, plus green, gold and the diamond's cyan), leaving 3 spare. Colour set: red / blue / steel for large / rect / small (to be confirmed on hardware). The rejected styles were darkening shades (a battered brick of any size ends up near-black) and a fill that drains like a health bar.
- **Outline = status / property:**
  - **Green = poisoned** — Decided. Not a brick type set by the level designer: a *status* that appears when a poison ball hits a brick, showing it has been weakened.
  - **Gold = cash brick**: pays extra run currency. Set by the level.
  - **Both** = poisoned cash brick (split edges: sides one colour, top/bottom the other).
- **Diamond:** diamond symbol inside the brick; destroying it gives **diamonds** (persistent currency, see §1).
- **Feedback — Built (Phase 7):** all states are pre-rendered at boot (`src/sms/tiles.c`, banked); at runtime we only choose which tile to show.
  - **Hit flash:** the brick turns white for 3 frames when a new crack appears or it gets poisoned. The core queues a brick for redraw only when its look changes, so the flash marks progress rather than every hit. Flashing on every hit would leave whole rows white at 200+ balls, and would need the core to queue every hit.
  - **Break debris:** a destroyed brick shows scattered pixels in its highlight and body colours, two frames of 4 frames each, then goes blank.
  - Up to 12 bricks can be mid-effect at once; any more are drawn without the effect.
  - **Diamond:** a small steel brick with a cyan gem and a white glint; it cracks and takes outlines like any brick.
  - Tiles: 112 brick, 7 flash, 14 debris, 16 diamond (tiles 96–244).

> *The body tells you how hard it is to destroy; the border tells you what's happening to it or why you'd want to.*

### Levels — Decided (Phase 9; content provisional)
Data-driven grids. Mix of abstract patterns (diamonds, spirals, checkerboards, corridors) and occasional recognisable silhouettes (car, ship, alien, skull); gameplay meaning (e.g. a diamond core) can come later. Hand-made levels alongside procedural ones.

- **Source: text files** in `levels/`, one 24x24 grid per file (`.` empty, `L`/`R`/`S` large/rect/small, `l`/`r`/`s` cash versions, `D` diamond; full format in `tools/levelc.c`). The bottom 2 rows must stay empty (balls spawn there). Text stays the saved format so levels diff well in git.
- **Visual editor (user decision: text alone won't do):** a browser page, `tools/level-editor.html`, that opens and saves those text files. Open it from disk in Chrome or Edge and pick `levels/` (File System Access API; other browsers upload and download instead). It draws bricks as the game does, paints with optional left/right and top/bottom mirroring, snap and Shift+drag box fill, has undo, whole-level shift and flip, and a trace image (overlay, or fill cells from an image's dark, light or opaque areas, merged into large and rect bricks). It applies levelc's rules as you paint, and won't save an empty level, so a level it saves always builds.
- **Build:** `tools/levelc.c` checks every file (whole shapes, no overlaps, bounds, empty bottom rows, at most 255 bricks) and writes `src/core/level_data.c` with the levels as 2 bytes per brick and their loader. `make` reruns it whenever a level is added, removed, renamed or changed; the output is checked in. On SMS it's ROM bank 3: 16KB at 3 + 2 per brick bytes a level, about 85 more levels of 90 bricks (31 full ones). At most 254 levels (the pool count is a byte). Past one bank, levelc would split levels over more banks and the ROM grows; not needed yet.
- **Stage order:** stage 1 keeps its bot-tuned layout. Later stages go through a pool (the hand-made levels plus the procedural test layout) in cycles: each cycle plays every layout once, in a shuffle seeded by the cycle number, so a stage always gets the same layout but the order isn't obvious; a cycle never starts with the layout the previous one ended on. The shuffle uses 8x8-bit multiplies (no 32-bit maths per stage). Tests link fixed fixture levels (`tests/levels/`, with their own generated balance), not `levels/`, on PC and Z80: goldens never change when levels are edited, and the 64KB Z80 test programs don't grow with content. levelc writes a checksum the tests compare the built levels against; the order is checked structurally and pinned by goldens at fixed pool sizes. The real levels are validated by levelc and played by the bot.
- **Balance — Decided (automatic):** hand-made levels differ a lot. Before balancing, one paid a quarter of another per stage and clear times ran from 0.3x to 3.9x the procedural layout's. The bot showed the cost: the game ran about 1.5x richer than tuned, and a long layout near the wall passed for the wall (run 1 prestiged at 10 min instead of about 20).
  - `src/pc/levels_main.c` gives each hand-made level two scales relative to the procedural layout (the one the economy is tuned on). An **HP scale** (1/4..4) makes fixed loadouts clear it in about the same time (geometric mean over 5 loadouts, from 3 one-hit balls to 160 balls needing 40 hits). A **pay scale** then makes it pay the same per second of clearing.
  - They're written to `src/core/level_balance.c` (checked in, bank 3), which make regenerates whenever the levels or the core change (it takes under a second); `make pc-levels` prints the report. The run applies them on stage change (`Run.hp_level`, `pay_scale`; derived, not saved): a few big-number multiplies per stage.
  - Size = toughness still holds within a level; across levels a brick's HP varies, which no HP numbers on screen reveal.
  - **What's left:** a level whose bricks a few one-hit balls must find one by one can't be fixed by HP. Checker is still 1.8x for 3 one-hit balls but 0.6x for big loadouts, and most levels sit within 0.8–1.2x.
  - **Measured with the bot (seeds 1–4):** the first-run curve matches the pre-levels baseline from minute 5 on (stage 81 at 20 min, 95 at 60). The first minutes run a little hotter (stage 30 at 2 min, against 24). Prestiging when stuck for 60 s, run 1 ends 1–2 stages further in 12–13 min (14–15 before). The PP-optimal rule's run 1 is shorter (12–19 min, against 17–26), because it sits on a knife edge where stage time slowly crosses 9.5% of the run, and any variance tips it earlier. Long-term progress is the same or slightly faster. No economy retune.
- **First levels** (hand-typed, to prove the pipeline): Pyramid, Columns, Checker, Diamond Core.
- **Phase 10: 20 hand-made levels** (the user's, from the editor), all within 0.6-1.8x of the procedural layout's clear time after balancing (`make pc-levels`). Bank 3 has about 860 bytes left, room for about 4 more levels before a bank 4 is needed.

---

## 4. Numbers — Decided

### Big-number format (`src/core/bignum.h`)
`value = m × 2^e`, with `m` a `uint32_t` and `e` a `uint16_t` (6 bytes).
- **Exact below 2³²** (about 4.29 billion): stored as a plain integer. The early game has no rounding at all.
- Above that, 32 significant bits (about 9.6 decimal digits). Maximum about **4.3 × 10^19737**: effectively unlimited.
- **Unsigned, saturating, always truncates.** Never wraps; subtracting below zero gives zero; the HUD never shows more than you actually have.
- Display (core today): plain integer below 1,000,000, otherwise `1.234e56` (4 truncated significant digits). `bn_to_sci()` provides the digits for any format.
- **HUD format — Decided (Phase 7), `bn_format_hud()` / `econ_format_hud()`:** the full number below 10,000. Above that, 4 significant digits with a suffix: **K** 10³, **M** 10⁶, **B** 10⁹, **T** 10¹², **q** 10¹⁵, **Q** 10¹⁸, **s** 10²¹, **S** 10²⁴. Examples: `12.34K`, `1.234M`, `999.9S`, at most 6 characters. From 10²⁷ upwards, past S, it falls back to e-notation with 3 significant digits (`1.23e27`, at most 8 characters, which fits the side panel). Lower-case q/s versus upper-case Q/S needs checking for legibility in the 8×8 font.
- Verified by a 200,000-case PC fuzz test against exact 128-bit arithmetic, and by a cross-check checksum over 2,400 random operations that the PC and Z80 builds must match exactly.

### Where big numbers are used (and where they are not)
- **Economy only:** currency, prices, diamonds, prestige points, stage HP scaling, ball damage *stats*.
- **Not per hit.** Each brick stores its HP as a **16-bit fraction of its stage's maximum HP**. Whenever the stage changes or an upgrade is bought, each ball type's damage is converted once into "HP fraction per hit". A hit is then a 16-bit subtraction (~140 T-states) instead of a bignum subtraction (~3,800). If a hit would be less than one unit, round it up to one unit (slightly generous to the player, and it guarantees progress). Built in Phase 2.

### Measured costs on the Z80 (`make z80-bench`)
ucsim ticks ≈ Z80 T-states. One NTSC frame is about **59,700 T** (3.58 MHz / 60). Numbers to be checked against the Emulicious profiler later.

| Operation | T-states | % of NTSC frame |
|---|---:|---:|
| 16-bit subtract | 142 | 0.2% |
| `rng_next` | 315 | 0.5% |
| 32-bit add | 220 | 0.4% |
| 16×16→32 multiply | 1,186 | 2.0% |
| 32-bit multiply | 3,975 | 6.7% |
| 32-bit divide (SDCC library) | ~8,000 | ~13% |
| `bn_cmp` | 685 | 1.1% |
| `bn_add` / `bn_sub` | ~3,800–4,400 | ~7% |
| `bn_mul_u16` | 12,700 | 21% |
| `bn_mul` | 17,700 | 30% |
| `bn_format` (below 2³²), Phase 2 / Phase 10 | ~18,700 / 9,700 | 31% / 16% |
| `bn_format` (large), Phase 2 / Phase 10 | ~100,000 / 17,100 | 168% / 29% |
| `bn_format_hud` (1.4e23 / 1e75), Phase 10 | 16,200 / 17,600 | 27% / 29% |
| `bn_pow10(250)` | ~90,000 | 150% |
| **One ball step** (`world_step` ÷ balls), C (Phase 2-9) | **~2,500-2,800** | **4.2-4.7%** |
| **One ball step**, asm `step_ball` (Phase 10) | **~1,300** | **2.2%** |
| `world_step`, 12 real balls (Phase 7, C) | 34,700 | 58% |
| `world_step`, 12 real + hidden hits to 255 owned (Phase 7, C) | 51,150 | 86% |
| `world_step`, 12 real balls (Phase 10, asm `step_ball`) | 15,630 | 26% |
| `world_step`, 12 real + hidden hits to 255 owned (Phase 10, asm) | 34,127 | 57% |
| `world_seek` re-aim / with a new target | 9,435 / 10,563 | 16% / 18% |
| `save_unpack`, late game (stage 150, 250 balls bought) | 1,143,672 | about 0.3 s |
| `save_pack`, same game (into RAM; the SRAM copy adds ~16,000) | 228,670 | 383%: about 3.8 frames |
| Starting a run at a stage-96 head start (`econ_new_run`) | 1,026,857 (was 8,350,088) | about 0.29 s (was 2.3 s) |
| `meta_reapply`, late game (menu closed after a prestige/star purchase mid-run) | 316,459 (was 20,549,362) | about 0.09 s (was 5.7 s) |
| `meta_mods`, damage and cash level 100, 50 stars per type | 74,689 (was 5,552,599) | 1.3 frames (was 1.5 s) |
| PP for prestiging at stage 300 | cached in `Run.pp_gain` (was 3,762,217, 1.0 s) | one multiply per stage clear |

**Ball budget:** at about 2,500 T per ball, simulation alone fits about **20 balls per NTSC frame**, before rendering. Measured with and without bricks, the cost is almost the same: it's SDCC's code quality on the movement path itself, not the collisions. A hand-written Z80 `step_ball` is the obvious first optimisation (likely 3–5× faster). Updating balls in turns across frames (Phase 3) is the other lever.

### Frame timing — measured in Mesen (Phase 10)
`make timing` (TV=pal, STAGE=n, BALLS=n; `tools/mesen/`) runs the debug ROM headless in Mesen 2: a Lua script plays the pad from a new game (NEXT STAGE to stage 90, 255 free balls, cash) and measures every main-loop pass in CPU cycles from the VBlank that woke it to its next wait. The debug ROM writes section numbers to `prof_mark` (game.h `MK_*`), so each pass is split by section; the VBlank interrupt is charged separately. Mesen's counter is T-states: exactly 59,736 between NTSC VBlanks and 71,364 on PAL.
- **Before Phase 10's asm `step_ball`, late game was over budget (both TV systems).** Stage 90, 256 owned, 12 real: a pass with a tick costs about 60k on average against NTSC's 59,736, so **about 85% of passes overran and the game ran at about 32 passes a second, roughly half speed** (fixed: see below). PAL overruns too (40-88%): it ticks every frame. Average costs per pass: `world_step` 41.7k (33.6k for the 12 real balls, the rest hidden hits; `make z80-bench`: 51.9k with hidden balls up to 255), `draw_balls` 9.1k (about 700 T a sprite: SDCC keeps the loop's pointers in stack slots), HUD 2.1k, VBlank interrupt (sound) 1.7k, SAT copy 1.4k, the rest about 4k. Phase 3's "78% of a frame at 255 owned" was measured before Seeking, sprites, sound and the panel; nobody measured again since.
- **Stage clear hitch:** `econ_next_stage` at stage 90 cost 1.03M T (17 frames); now 0.81M (`make z80-bench` ops 26-32): `field_clear` by memset (63k -> 15k), `field_add_brick` from a cell pointer instead of 2D indexing and without queueing bricks a full redraw covers anyway (layouts 242-334k -> 136-194k), and the layout pick cached for its second call (46k -> 3k). Left: the bignum economy (12 `hp_units_per_hit` divisions 195k; `stage_step`, `calc_level`, `calc_paid` about 220k), which can't change without changing how values round (goldens, balance).
- **Fixed (Phase 10): `step_ball` in Z80 assembly** (user decision; fewer real balls was ruled out: 12 is already fewer than hoped). The common case per axis (move, wall check, cell lookup, store) is hand-written (`step_ball_z80` in world.c); bricks and walls call small C functions that do exactly what the C `step_ball` does. The C version stays as the reference for the PC and `-DBB_C_REF`; the Z80 tests run the assembly, so the PC-vs-Z80 goldens prove the two identical. `world_step` 33.6k -> 15.6k T for 12 real balls, 51.9k -> 34.1k with hidden balls (`make z80-bench`). In the game (`make timing`, stage 90, 256 owned): **NTSC 57.3 passes a second (was 32), 4-5% overrun; PAL 47.6 of 50, 5%.** The overruns left were nearly all HUD refreshes (50k T, three times a second).
- **Fixed (Phase 10): the HUD refresh, 50k -> 8k T at most.** Most of it wasn't the cash number: `panel_update` redrew the stage, the four owned counts and owned/cap every refresh, each converted with SDCC's 16-bit `/` and `%` (about 1k T a digit) and written to the VDP. Each value is now redrawn only when it changes, and `text_u16` uses repeated subtraction. Number formatting was cut too (`bn_format_hud` of a late-game cash value 82k -> 16k, `make z80-bench` ops 33-39): `bn_to_sci` caches 10^(d-6) for the last 4 exponents; it gets the first four digits with one or two divisions instead of writing all of them; and three small Z80 assembly routines in bignum.c (`div_loop`, the core of `bn_div_u32`; `divmod16`, 32-by-16 division; `digits5`, 16-bit to decimal) with their C versions as the reference (`-DBB_C_REF`). A new checksum test (`test_crosscheck_fmt`) has its golden from the C code before the change. **Late game now NTSC 59.5 passes a second, PAL 50.0 of 50, under 1% overrun** (the rest: occasional `world_step` peaks and the save, about 4 frames).
- Next candidates if needed: the hidden hits (`emit_hidden`, about 18k a tick at 255 owned), `draw_balls` (about 9k: 700 T a sprite under SDCC), the save (about 258k T: it runs at a stage clear or on a spare frame).

### Rules that follow from the numbers
1. **No bignum maths per hit or per ball.** See the HP-fraction design above.
2. **Batch the economy.** Count bricks destroyed in small integers during the frame; fold rewards into bignum currency a few times per second, not per brick.
3. **Format only on change, and cache the string.** The HUD redraws from cached strings, at most one bignum is formatted per frame, and formatting a very large number may take more than a frame, which is acceptable as long as it's spread out. Never format inside the simulation.
4. **No 32-bit division in the core.** Use subtraction, shifts or tables.
5. **Never step a growth sequence from the start at run time** (`econ_grown` over a long n costs about 14,600 T per step). Keep the value cached and step it as it changes, or read it from a ROM checkpoint table. Cached: ball and upgrade prices (Run), stage HP, rewards and PP gain (Run, stepped on each stage clear), prestige and star prices and the damage, cash and star multipliers (Meta, stepped on each purchase; `meta_refresh` is the slow recompute). Each cache has a test against its slow recompute, and saves store them as they are. Starting a run reads stage HP, rewards and PP gain from `stage_table.c`, every 4 stages up to the largest head start (stage 101), generated by `make stage-table` and checked by a test against stepping from stage 1. `meta_reapply` only recomputes what the prestige modifiers change (power, paid rewards).

Optimisation backlog, only if profiling the real game says it's needed: hand-written Z80 multiply (likely 3–5× faster `bn_mul`; would also shorten the stage-clear hitch). Formatting is done (Phase 10, "Frame timing").

### SDCC compiler bug
SDCC 4.5.24 #16497 miscompiles `x <<= 8` on a `uint32_t` stored on the stack: it drops a byte. A minimal reproduction is in `docs/sdcc-bugs/shl8_stack.c`. `bn_norm` avoids that construct. The PC-vs-Z80 cross-check test is what found it, so every new piece of core simulation code should get a cross-check test of its own.

### Rules for the shared core
- Integer / fixed-point only. **No floating point.**
- Only fixed-size types (`int16_t`, `uint8_t`, …). `int` is 16-bit under SDCC and 32-bit under GCC — never use plain `int` in the core.
- Choose widths from real value ranges; avoid 32-bit maths in hot loops.
- Deterministic: a seeded PRNG; the same seed gives the same result on PC and Z80.
- Fixed-size arrays, no dynamic allocation.

---

## 5. Time & idling

- **Simulation time is separate from display refresh.** Balls move in units per second, not per frame. **NTSC is the reference** — Decided: frame budgets are NTSC's **16.67 ms (about 59,700 T)**, and PAL has spare time per frame.
- **PAL — Built (Phase 10):** SMSlib measures the VDP frame at boot (`SMS_VDPType`, enabled with `-DVDPTYPE_DETECTION` for SMSlib and our code), and `frame_hz` (60 or 50, `src/sms/main.c`) replaces the fixed 60. Anything it can't identify stays NTSC. What follows from it:
  - **Simulation:** the same 50 ticks per second. NTSC runs 5 ticks in 6 frames; PAL one per frame. Game speed, stage times and the economy are identical.
  - **Autosave** counts seconds × `frame_hz`, the Button 1 buy repeat is set per system (about 1/3 s, then 6 a second), and the brick redraw budget is 10 a frame on PAL against 8 on NTSC: the same 480 a second, since bricks change at the same rate. HUD refresh (every 20 frames) and menu refresh (every 30) stay in frames: 3 and 2 per second on NTSC, 2.5 and 1.67 on PAL.
  - **Spare frames:** NTSC does the HUD update and the fallback autosave on the frame with no tick (1 in 6). PAL has no such frame, but every PAL frame is about 11,000 T longer than NTSC's (70,900 T at 3.55 MHz / 50), with the same tick inside it, so PAL does them on any frame. A HUD update that formats a big number can still overrun a frame there; the cost is one dropped frame (1/50 s of game time) when it happens, at high ball counts only. To check with the profiler.
  - **Sound:** effect steps are in 60 Hz frames. On PAL the VBlank player takes an extra step every 5th frame (6 steps per 5 frames), so effects keep their length. Every effect step must be at least 2 frames, or the catch-up could skip it. Pitch is about 0.9% flat on PAL (the PSG clock is 3.547 MHz, not 3.580), which nobody will hear.
  - **Visual effects** (hit flash 3 frames, debris, prestige flash) stay in frames, so they last 20% longer on PAL. Not worth converting.
  - The DEBUG page shows the detected TV system. `make run TV=pal` starts Emulicious in PAL.
- **No offline progress** — Decided. The SMS has no real-time clock, so it can't know how long it was switched off. Idling happens only while it's running. (The Amiga could do offline progress later, but it isn't a requirement.)

---

## 6. Saving — Decided

Battery-backed cartridge SRAM (supported by emulators as `.srm`/`.sav`). Persistent progress is a core requirement.

**Built (Phase 8).** The format is in the core (`src/core/save.c`), so every platform writes the same bytes; the SMS side (`src/sms/savegame.c`) only copies slots in and out of SRAM.
- **Two slots** of 768 bytes at the start of SRAM (722 used). Each holds magic, format version, a sequence number, the payload and a Fletcher-16 checksum with mod-256 sums (format version 2). Classic mod-255 Fletcher can't tell 0x00 from 0xFF, the usual way SRAM fails, and its compares cost about 400 T a byte on Z80; mod-256 catches every single-byte change at about 80 T a byte. A save always overwrites the older (or invalid) slot; loading takes the newest valid one (sequence numbers compared with wrap-around). A corrupted or half-written slot falls back to the other.
- **Byte format:** every value written byte by byte, little-endian, so PC, Z80 and later the Amiga (big-endian) agree. A golden test pins the bytes (PC == Z80).
- **Saved:** prestige state (PP, diamonds, upgrade levels, stars, unlocks, prestiges, best stage); the run (start stage, stage, cash, upgrade levels, balls bought, run diamonds, bricks destroyed); owned balls per type; whether the game was saved in the shop between runs.
- **Also saved: the cached prices, stage values (HP, rewards, PP gain) and prestige modifiers and prices (§4 rule 5).** Recomputing them steps through every purchase and stage: a late game (stage 150, 250 balls bought) took **33.9M T, over 9 s** on Z80. With the cache, loading takes **1.2M T, about 0.3 s** (`make z80-bench`). The cache is bit-identical to a recompute by design (§1 "Economy mechanics"), and a test checks a loaded game against a full recompute.
- **Between-runs saves** load a cheap placeholder run from stage 1, not the real run at the head start: that would freeze the boot (about 2.3 s at stage 96, §4) for a run nobody plays. Closing the shop starts the real run.
- **Not saved:** the current stage's bricks (a loaded game restarts the stage, so at most one stage's progress is lost) and what's cheap to recompute.
- **Autosave:** at the first stage clear after 30 s of play (the new stage hides the save's hitch), or after 2 minutes anyway when stuck on one stage; when the Pause menu closes; after every purchase in the menu (permanent progress); straight after a prestige, flagged "between runs", so a power-off in the shop reopens the shop on the next boot. Decided (user): writing a save takes about 3.5 frames (§4), so the timed save waits for a moment that hides it. The 2-minute fallback waits for a frame with no sim tick and does hitch. The timer counts main-loop passes, so it stretches when frames overrun, and restarts while the menu is open (closing it saves). A power-off loses at most about 30 s plus a stage, or 2 minutes on one stage.
- **Run-shop purchases aren't saved straight away** (my recommendation after a review, not yet confirmed by the user): they only turn cash into balls and upgrades within the run, so a power-off loses no more than the rest of the run's unsaved progress. Saving per purchase would hitch on every press of a held BUY.
- **Tuning changes:** each save stores a 16-bit fingerprint of the economy tuning and of the prestige tuning (`econ_tuning_id`, `meta_tuning_id`). If one differs at load, that side's caches are recomputed from the levels, once and slowly (up to seconds late game), so retuning reaches existing saves without a new format version.
- **Version:** a different format version counts as invalid (a new game). Only layout changes need a new version now (currently 4). Decided for development: no migration from older versions (review suggestion declined: only test saves exist). A release would need migration from then on.
- **Options** (sound on/off, volume, screen flashes) live in their own 5-byte SRAM block after the two slots ('O', 'P', flags, volume, check byte), written when changed. Separate from the saves, so RESET GAME and a new save format keep them; bad or missing data means the defaults (sound on, HIGH).
- **RESET GAME** (OPTIONS page, user request): erases both slots, starts a new game from nothing and saves it straight away; the options stay. Unlike the debug ERASE SAVES, saving carries on.
- **Debug page** (debug ROM only): +100 PP (for testing head starts and the prestige shop), SAVE NOW, CORRUPT SAVE (damages the newest slot; the next boot falls back to the other) and ERASE SAVES. After corrupt or erase, saving stops until reset (the item shows RESET), or the next save would undo it.

---

## 7. Presentation (SMS)

- 256×192 display, 32×24 tiles of 8×8. 64 possible colours and two 16-colour palettes. Sprites always use palette 1, where colour 0 is transparent. Each background tile chooses palette 0 or 1 with a bit in the name table. 64 sprites total, **8 per scanline**.
- **HUD is always visible.**

### HUD layout: side panel on the right — Decided (Phase 7, from the mockups)
The playfield is **192×192 (24×24 cells)**. The HUD is an **8-column strip on the right** (tile columns 24–31). The alternatives were a 4-row bottom HUD (256×160) and a 6-row bottom HUD (256×144).

Why the side panel:
- **Better-balanced levels.** A square field suits symmetric patterns and silhouettes.
- **Room for more data.** 24 rows × 8 columns is more space than 4 rows × 32 columns, especially once we rethink how things are shown. One example is room for a fifth ball type.
- **Potentially fewer sprites per scanline.** The field is 192 lines tall instead of 160, so the 12 balls spread over more scanlines and hit the 8-sprites-per-line limit less often. This is expected rather than measured yet.
- **Vertical screen shake for free.** The VDP can exclude columns 24–31 from vertical scrolling, which is exactly this panel. Horizontal shake would move the HUD, because only the top two rows can be locked.

Costs we accept:
- **No mid-screen palette swap.** The HUD shares every scanline with the playfield, so a line interrupt can't give it its own colours. Instead, each tile picks its palette: bricks keep **palette 0** to themselves, and HUD tiles use **palette 1**, shared with the ball sprites. Balls and text together use 7 colours (see "Balls" below), leaving 9 for the panel background, icons and effects.
- **The brick palette stays at 16 colours,** which is what any layout would have given. The placeholder shades used all 16; the bevel + cracks style (§3) uses 13, with the hit flash reusing white and the cracks reusing black.
- **Fewer cells: 576 instead of 640.** The core grid changes from 32×20 to 24×24. Golden test values, the hidden-ball calibration (`AGG_GAIN`, `make pc-calib`), stage layouts and the bot curves all need redoing.
- **8-character values.** Numbers use the suffix format in §4, which fits.

**Moving to 24×24, measured with the bot.** From about minute 10, progression is unchanged. Stage 1 now sits 11 and 8 rows above the bottom edge, as before, and takes about 28 s on average (it was 31 s; 16 seeds, all under 40 s). Stage 2, the placeholder test layout near the top, is about 6 s slower. The first wall is in the same place: the player who prestiges when stuck for 60 s ends run 1 at 14 minutes on stage 75, the same as before. The player who prestiges when stuck for 180 s ends run 1 at 32 minutes on stage 83 (it was 40 minutes and stage 87). Later runs are within a few stages of the old grid. No economy retune was needed.

**Built (Phase 7 placeholder art):** the panel shows CASH, STAGE, PP, DIA, BALLS owned/cap, one row per type (ball icon, short name, count, `--` while locked) and RUN, with a debug AUTO/MAN plus real-ball count on the last row. Font and icons are drawn with palette 1. The ball icon is the sprite tile drawn as a background tile, since background tiles can use tiles 256+. The profiler band now shows only in the playfield, which uses palette 0.
- **Controls — Decided (Phase 7, user).** Pause is a button on the console, not the pad, so the frequent purchases stay on the pad:
  - **Run shop in the side panel** (`src/sms/panel.c`): Up/Down picks a ball type (corner marks on its icon), Left/Right picks BALL+ / SPD / POW / BALL− (BALL− last, so it is hard to land on by accident), Button 1 buys or sells (hold to repeat), Button 2 cycles the bulk amount once it's unlocked. The panel shows the level and the price, greyed out when unaffordable, the refund for BALL− with a leading `+` (`+7.20K`), or LOCKED / FULL / MAX / NONE. Selling is always one ball at a time, whatever the bulk amount, so MAX can't sell a whole type by accident. Bulk buys go one purchase per frame, so a MAX buy never stalls the game. Input: `main.c` reads the pad once per loop and finds presses against its own previous read; SMSlib's `SMS_getKeysPressed()` compares VBlank to VBlank, so it drops presses whenever a frame overruns.
  - **Pause menu** (`src/sms/menu.c`) over the playfield, with seven pages chosen by Left/Right: PRESTIGE, UPGRADES (PP shop), DIAMONDS (unlocks and stars), OPTIONS (sound on/off, volume LOW/MED/HIGH, screen flashes on/off, RESET GAME with a second press to confirm), GLOSSARY (user request, Phase 9: every abbreviation on screen, PP, DIA, BAS/HVY/PSN/SEK, SPD/POW, BALL+/BALL−, x10, and the number suffixes K M B T q Q s S and `e`), HELP (user request, Phase 10: Pause opens the menu, the game plays itself and cash is spent in the side panel, the panel controls, diamonds and prestige; every boot opens the menu on it, saved game or not (the player may not have played for a long time, or the save came with the cart), and so does RESET GAME, as nothing on screen says Pause opens the menu) and DEBUG (auto-buy, profiler, NEXT STAGE (skips to the next layout, for checking levels in the game), +10 free balls, cash ×10 (+100 so it works from zero), +100 diamonds, +100 PP, save items). Up/Down picks an item, Button 1 buys, and prestiging needs a second press to confirm. Button 2 or Pause closes the menu.
  - **The game keeps running while the menu is open** (user decision: it's an idle game), with the balls hidden. The exception is between runs: after a prestige nothing runs until the menu closes and the next run starts.
  - The menu draws 3 rows per frame and formats at most one big number per frame, so opening it never stalls the game.
- The Pause button raises an NMI; SMSlib turns it into a flag that the main loop polls, so the menu never runs inside the interrupt.
- **Balls — Decided (Phase 7, user, from the ball-art mockup):** a 4×4 grey sphere (light grey rim, dark grey shading) with a **2×2 core in the type colour**: Basic white, Heavy magenta, Poison green, Seeking yellow. Cyan was rejected for Seeking because it looks white on a moving ball; orange for Heavy sat too close to the gold cash outline. Poison's green deliberately matches the green "poisoned" outline. A fully tinted ball read best but needs a dark shade per type, which would leave little palette room for a fifth or sixth type; the core design costs one colour per type and one tile per type.
- **Palette 1 budget:** black (sprite transparent / text background), white, light grey, dark grey, and one colour per type: 7 used, 9 free for the panel, effects and future types.
- **Sprite limit — Built (Phase 7):** the VDP shows 8 sprites per scanline and drops the rest, which are the ones later in the sprite table. Each frame the table starts at the next ball, so on a crowded line the drop rotates through every ball on it: they flicker rather than one ball vanishing. With 12 real balls and a 192-line field this is rare.
- **Background-tile balls** (if the tile-ball experiment is kept) are grey only, drawn with palette 1's two greys, so they read as secondary to the real balls.

### Loading screen — Built (Phase 9, user request)
`tiles_init` loads the font, palettes and two bar tiles, turns the display on and shows the title image, BUSTIN' BALLS, a progress bar and LOADING, then uploads the game's tiles and frames the title with two rows of bricks. Writes go in during active display, which SMSlib's copies allow (28 T per byte). The rest of the boot (save, run) runs behind it. `tiles_loading_end` keeps the screen up for at least **2 seconds** (`LOADING_S` in main.c, timed by a VBlank counter in the sound interrupt) with the bar filling over that time, then blanks the screen for the first full draw. No "press start".
- **Tiles drawn at build time — Built (Phase 10):** until Phase 10 the SMS drew about 160 tiles pixel by pixel at boot, which took about **12 s** (the whole boot about 14.7 s, measured in Mesen; the earlier "a second or two" was an unmeasured guess). `tools/tilec.c` now draws the brick, flash, debris and diamond tiles, ball sprites and HUD icons on the PC into `src/sms/tile_data.c` (checked in, regenerated by make, 161 tiles, 5.1KB in bank 3); a Mesen VRAM dump showed them byte-for-byte identical to the old boot-time ones. Boot to play is now about 2.8 s, 2 of which are the title hold. The colour indices in tilec.c refer to the palettes in tiles.c.
- **Title image — Built (Phase 10, user request):** `assets/title.png`, converted by `tools/imgc.c` (PNG via the vendored `third_party/stb/stb_image.h`) into `src/sms/title_image.c/.h`, checked in and regenerated by make when the PNG changes. ROM bank 3 with its loader, `title.c`.
  - **Rules for the PNG:** width and height multiples of 8, at most 256 wide and 104 high (13 tile rows; the text, bar and bricks need the 10 rows below). Colours snap to the SMS's 64; transparent pixels are black. It shares palette 1 with the loading text and bar, so it can use black, white, light grey (170), dark grey (85) and **12 more colours**.
  - **Tiles:** 268–447, so at most **180 different 8×8 tiles**; all-black tiles, repeats and mirrored or flipped repeats are free. The converter stops with a message when a rule is broken. The grey (dimmed) font lives in 352–447 during play, so it's loaded when loading ends, and "LOADING" is drawn in white; palette 1 goes back to the sprite colours at the same time.
  - **Current image** (by the user): a ball flying at a cash-framed red brick between grey bricks, 128×64, 53 tiles, 8 colours. Replace the PNG and rebuild.

### ROM layout and banked code — Decided (Phase 7)
SDCC `__banked` code, following the devkitSMS layout. Only **bank 0 (0x0000–0x3FFF) is always mapped**. Slot 1 (0x4000–0x7FFF) is paged to whichever code bank a banked call needs, by SDCC's trampoline in bank 0. Slot 2 (0x8000–0xBFFF) stays free for banked data later (fonts, tiles, levels).

| ROM bank | Contents (Makefile `SMS_BANK*_SRC`) | Used / free |
|---|---|---|
| ROM bank | Contents (Makefile `SMS_BANK*_SRC`) | Free: release / debug ROM |
|---|---|---|
| 0 (fixed) | crt0, SMSlib, the per-tick simulation (`world`, `field`, `rng`), main loop, `gfx`, `text`, `panel`, `sound` | 3.7KB / 3.5KB |
| 1 | `bignum`, `economy`, `field_build`, `levels`, `seek`; `autoplay` in the debug ROM only | 2.2KB / 1.1KB (SEGA/SDSC headers sit just below 0x8000) |
| 2 | `prestige`, `flash`, `menu`, `tiles`, `save`, `savegame` | 4.0KB / 2.8KB |
| 3 | `world_setup` (world code that runs when something changes, not per tick), `tile_data` (5.1KB of tiles), `level_data`, `level_balance`, `stage_table`, `title`, `title_image` | **0.9KB** (20 levels) |

Free space as of Phase 10 (the build prints it: `Info: [bank0 ...]`). **Bank 3 is nearly full** since the tiles moved there: more levels (about 2 bytes a brick) or a bigger title image will need a bank 4 (the ROM grows from 64KB to 128KB; SMS carts commonly are). History: the stage table moved from bank 2 to bank 3 in Phase 9 for the glossary and the loading screen. In Phase 10 bank 0 was down to 362 bytes; `world.c` was split, and its setup half (`world_init`, `world_new_stage`, ball pool and rebalance, speed/damage/owned setters, `world_checksum`) moved to bank 3 as `world_setup.c`, which freed about 3.4KB. `world_step`, its helpers and `world_set_velocity` stay in bank 0.

- **Rule:** every public function of a banked module carries `BB_BANKED` in its header and definition. It expands to `__banked` only in the SMS build, so the PC and Z80 test builds are unchanged. `make lint` fails if a banked header has a prototype without it.
- **Rule:** per-frame hot code stays in bank 0. A banked call costs a trampoline (a few hundred T-states), which is fine for the economy (5 times a second), purchases and menus, but not per ball or per brick.
- **Rule:** a banked module may pass pointers to its own constant data (strings, tables) only to bank-0 functions. A call into a *different* bank pages the caller's data out.
- `tools/check-map.sh map banked` fails the build if bank 0 goes past 0x4000 or a code bank overflows. The linker doesn't warn about either.
- Bank 0 was the tight one until Phase 10 (see above). Further candidates if it fills again: the rarely-used parts of `panel`, and `game_redraw_field`'s helpers.

### Emulators — Decided (Phase 10)
Emulicious is the reference. Mesen 2 is the second opinion: `make run EMU=mesen` (`MESEN` path in `local.mk`), `TV=pal` works for both (Mesen: `--sms.region=Pal`/`Ntsc`). Mesen randomises power-on RAM (as real hardware effectively does) and logs "Uninitialized memory read", which Emulicious doesn't; that found the sound bug above. Its headless `--testRunner script.lua rom` mode can read RAM and hook execution, for automated checks. Saves: Mesen keeps its own save files (in its own folder, not next to the ROM), so progress doesn't carry over from Emulicious.

### Debug ROM — Decided (Phase 10)
The DEBUG page doesn't ship. `make sms` / `make run` build the release ROM (`build/sms/bustinballs.sms`); `make sms DEBUG=1` / `make run DEBUG=1` build the debug ROM (`build/sms-debug/bustinballs.sms`, `-DBB_DEBUG`) with the DEBUG page: auto-buy (the greedy bot, `autoplay.c`, linked only here), profiler, NEXT STAGE, free balls, cash, diamonds, PP, the save tests and the info rows (real/owned balls, TV system). The two builds keep separate objects, so switching rebuilds nothing, and separate saves (Emulicious keeps each next to its ROM); the save format is the same, so a `.sav` can be copied across. The release ROM saves about 1.1KB in bank 1 and 1.2KB in bank 2.

### Sound — Decided (Phase 9, `src/sms/sound.c`)

- **Own effect player, not PSGlib (user decision):** each effect is a short table of steps (PSG period, per-frame pitch slide, start volume, per-frame decay, length) in C, like the generated tiles. No tracker or conversion tools; effects are tuned by listening. PSGlib stays available if music is wanted later.
- **Runs in the VBlank interrupt** (`SMS_setFrameInterruptHandler`), so sound keeps going while the main loop is busy (a save blocks it for about 4 frames). The game only posts a one-byte request per channel; only the interrupt writes to the PSG. The player and its tables are in bank 0, because the interrupt can fire with any code bank mapped (410 bytes of code). Requests are posted without a critical section (since Phase 10): if the player takes the old request between `sound_play`'s read and write, the new one is either still written or skipped for being less important than the effect that just started, which the player would refuse anyway. History: they were posted inside `__critical`. On the SMS's NMOS Z80, `ld a,i` reports interrupts off if an interrupt lands on it, so the plain `__critical` exit skipped `ei` and the game froze in `SMS_waitForVBlank` (found at stage 37 in Phase 9 play; Emulicious emulates the chip bug). SDCC's `--nmos-z80` fixed that (still in `SMS_CFLAGS`), but with it SDCC 4.6.0 miscompiled `sound_play`: the effect number was read from a register that was never loaded, so most requests were garbage (missing hit ticks, random "sirens" from step pointers into random memory). Found with Mesen 2 in Phase 10; `docs/sdcc-bugs/` #3. The player also ignores out-of-range requests now.
- **Channels:** tone 0 brick hits, tone 1 cash/diamond bricks, tone 2 interface (move, buy, sell, deny, stage clear, prestige), noise for breaks, so a brick never cuts off a purchase. Within a channel a higher-priority effect replaces a lower one; equal priority restarts.
- **Options:** SOUND ON/OFF and VOLUME LOW/MED/HIGH on the OPTIONS page (attenuation +6/+3/+0 added to every effect, about -12/-6/0 dB), saved in SRAM apart from the game (§6).
- **Effects:** hit (short tick on a new crack or poisoning), break (noise burst), cash (two-note coin), diamond (high four-note twinkle, every note fading fast), stage clear (slower, lower fanfare "ta-ta-taaa", about 0.7 s), buy (up sweep), sell (down sweep), deny (two low buzzes, only on a fresh press, not held repeats), move (quiet tick on cursor moves), prestige (two-octave arpeggio). Accepted by the user for now; tuning may follow longer play. Changed in Phase 10 (user): diamond and stage clear used to be the same rising C-E-G-C arpeggio an octave apart, and were hard to tell apart or connect to anything. A DIA label blink on a diamond was tried and removed (user: it looked like a bug).
- **Bank 0 room:** to fit the player, the field-building code (`field_build.c`) moved to bank 1 and `hp_units_per_hit` to economy.c; both run only when a stage loads or prices change.

### Screen flashes — Decided (Phase 9, `src/sms/flash.c`)

- **Stage clear: no flash (user decision after seeing it: not needed).** The stage sound is enough.
- **Prestige:** both palettes (field, sprites, menu text) fade towards white over about 0.15 s, hold, and fade back: about 0.35 s in all, with the prestige arpeggio.
- **How:** palette rewrites only, at the start of VBlank, from a RAM copy of the base palettes (no tiles, no VRAM). The code is in bank 2; bank 0 only checks `flash_active` each frame.
- **Option:** SCREEN FLASHES ON/OFF on the OPTIONS page turns the prestige fade off (stored in the options block, flag bit 1 = off, so older blocks read as on).

### Tile balls — Built (Phase 10, user design from a browser mock-up)
The balls beyond the 12 real ones have no positions (hidden hits, §2), so the field looked emptier than the ball count. Tile balls draw two things as 2x2 dots in background tiles, behind the sprites, using the brick palette's white and grey (no new colours):
- **Decoys:** they move and bounce off walls and bricks like balls but do no damage, at the real balls' speed (1.2-2.8 pixels a frame per axis, as in the mock-up), at quarter-tile (2-pixel) positions, one dot per 8x8 cell, only on empty cells. No trail (user's pick from the mock-up: 2x2 dot, no trail, every frame). They keep moving, unseen, while a new layout is drawn; only ones inside a new brick restart from the bottom rows.
- **How many:** up to one per hidden ball (32 at most), but only as many as the time allows, so the ones shown always move at full speed (user: fewer rather than slow). Every 16 frames the count is fitted to the average number moved a frame; it grows by 2 after two windows that moved them all (half a second), so it doesn't flip back and forth. Measured late game (stage 90, 256 owned): **NTSC 12-15, PAL 3-4**. PAL ticks every frame, so it has less spare time; NTSC's frames without a tick carry most of its decoys. More would need a cheaper main loop (e.g. `draw_balls` in assembly, about 9.5k T).
- **Tracers:** where hidden hits land. Each tick, each ball type that made hidden hits records where its burst comes from (`World.trace`: the empty cell in front of the brick and the direction; display only, not saved, not in the checksum, cross-checked by `test_trace_crosscheck`). The SMS shows up to 2 a frame, starting at a different ball type each frame so every type shows: a white dot there on the side facing the brick, then grey, then nothing.
- **Tiles:** 32 (16 white, 16 grey dots) at 268-299, made when loading ends (the title image used them).
- **Budget:** `tballs.c` runs last in the main loop and stops at scanline 160, or at once if a VBlank has passed since the pass began, so tile balls never drop a frame themselves. Stopping later (176) caused overruns that cost more decoys than it gained. The per-frame part is Z80 assembly (`tb_decoys`, `tb_age`, `tb_new`): SDCC's C cost 1,000-4,000 T per decoy or tracer; a decoy is now about 1,500-2,000 T (most change tile every frame: two name-table writes). A decoy moves by whole pixels once a frame, so it needs at most one brick check per axis (one-pixel sub-steps cost 2,500-3,900 T). A cell drawn on can only stay empty or lose its brick until a stage change resets everything, so blanking an old dot needs no check. Recording a trace per hidden hit instead of per type cost up to 5k T a tick in `world_step`.
- **Cost (`make timing`, stage 90, 256 owned):** NTSC 57.2 passes a second (59.5 without), 4% overrun; PAL 49.5 of 50, 1%. The overruns left are frames where the game alone was already at 96-100%.
- Bank 0: about 2KB (C setup, asm, trace code in world.c).

### Ball rendering on SMS — Provisional
| Layer | Technique |
|---|---|
| Primary | Hardware sprites, smooth motion, flicker allowed when over the limit |
| Secondary | **Tile balls**: 4×4 balls drawn into background tiles. Each 8×8 tile has 4 quadrants → 16 occupancy masks → `tile = lut[mask]`. Only changed tiles are rewritten. Update rate can be lower (10–25 Hz). |
| Aggregate | Not drawn individually; implied by hit flashes and brick damage |

Parked tech demo: greyscale fading trails on the **tile (secondary) balls only**. Their positions snap to the grid, so a fading trail (bright → mid → dark → gone) gives the background swarm an illusion of smooth, directional movement. Sprite balls don't need it. VRAM cost (extra tile patterns for the trail shades × occupancy masks) has to be measured.

---

## 8. Architecture — Decided

```
src/core/   portable C: simulation, economy, prestige, big numbers. No platform headers.
src/pc/     PC front-ends: headless simulator (later: SDL/raylib viewer)
src/sms/    SMS front-end: VDP, sprites, tiles, input, sound, SRAM
tests/      core unit tests, run on PC (gcc) AND on an emulated Z80 (SDCC + ucsim_z80)
```
Each platform has its own front-end on top of the same core. Core API shape (illustrative):
```c
void game_init(GameState *g, uint16_t seed);
void game_update(GameState *g, uint8_t ticks);
bool game_buy_ball(GameState *g, BallTypeId t, uint8_t qty);
bool game_upgrade(GameState *g, BallTypeId t, UpgradeKind k);
void game_prestige(GameState *g);
```

### Spark port — built (steps 1–6; v1 feature-complete)

A Spark front-end lives in `src/spark/` beside `src/sms/`, built with the Spark SDK's `spark-sdcc.mk` from the sibling franklyn-spark checkout (`src/spark/Makefile`, `src/spark/README.md`). Same SDCC 4.6.0 and calling convention; `src/core` carries over unchanged except banking: banked modules carry guarded `#pragma codeseg BANKk` lines active only under `-DBB_SPARK_BANKED` (SMS banks 1/2/3 are Spark banks 0/1/2; the last bank is the fixed bank on Spark, bank 0 on SMS — see `src/core/bb_types.h`). SDCC's 32-bit helpers land in `_HOME`, which Spark's crt0 does not copy to RAM, so `src/spark/src/asm/sdcc32.s` provides `__mullong`/`__divulong` in the fixed bank.

Decisions (owner, 2026-12-13): field stays **24×24**; **tile balls are dropped** on Spark (a larger real-ball pool replaces them; measure first); saves become **one slot** (Spark's save service writes one payload — the same `save.c` bytes, one 768-byte slot plus the options block, instead of two alternating slots); no Spark-only additions (music, samples, HUD changes) in v1.

Step 1 (built and verified): a headless Spark build of the core runs the seeded boot path and simulation and publishes checksums in RAM globals (`src/spark/src/c/main.c`): `core_checksum(1, 1000) == 0x3930`, `(12345, 5000) == 0xA9C0`, and the 1000-tick world/economy checksums (`0x9AFD`/`0xFAF1` after `econ_collect`) that `test_boot_golden` pins on PC and Z80 with the identical sequence — read back through the `.noi` symbols in Spark.Sre's runner, plus a save pack/unpack/repack round trip. Spark's crt0 does not clear RAM, so `main.c` zeroes `_DATA` before any core call (core statics such as the level-pick and SCI-format caches assume zero-init).

Step 2 (built and verified): the field and balls playable on the main layer — packed brick/flash/debris/diamond tiles converted from `tools/tilec.c` output (`tools/convert_spark_tiles.mjs` → `src/spark/src/c/tile_data_packed.c`, bank 2), SMS palettes mapped to Spark banks 0/1, black gradient backdrop behind colour-0-transparent cracks, sweep+dirty redraw with hit flash/debris (`src/spark/src/c/gfx.c`), ball sprites via DMA, the SMS 5-ticks-in-6 cadence with `econ_collect` 5×/s and stage advance on clear. Verified headless: stage 1 clears and stage 2 loads, zero VRAM writes dropped, VRAM work ≤47% into VBlank, CPU ~8% of a frame at 1 ball.

Step 3 (built and verified): the side panel (run shop with hold-to-repeat buying and bulk amounts) and the pause menu (PRESTIGE, UPGRADES, DIAMONDS, OPTIONS, GLOSSARY, HELP — no DEBUG page yet; the game runs on behind it, balls hidden, prestige flash included). The boot font in layer 0 does the text (white bank 15, dim bank 2); the panel sits at tile columns 28–39, the menu window is solid tiles on the main layer over the field with text/icons on the foreground layer. Because VRAM writes land only in VBlank and cost ~145 cycles a byte, the loop is restructured draws-first (panel/menu/field/balls in VBlank, then input+formatting+simulation), panel and menu code is banked (Spark bank 1, as SMS bank 2), menu rows are composed in RAM and DMA'd whole, and panel/menu/field draws carry per-frame row budgets. Sound calls were still stubs at this step. Verified headless with scripted input: menu opens on HELP at boot, panel buy/sell work, page navigation works, zero dropped VRAM writes. Review fixes: the flash's final step restores the base palette; the menu's foreground text clears after closing; the panel keeps updating beside the open menu; menu open/close VRAM work is deferred into VBlank (which is ordered port-write work first, DMA after, so late DMA never loses writes); a bulk buy in progress is cancelled when the menu opens; menu rows and field sweep rows are composed in RAM and DMA'd.

Step 4 (built and verified): saves on Spark's save service (`src/spark/src/c/savegame.c`). One 773-byte payload holds one 768-byte core slot plus the 5-byte options block; boot queries and reads only that exact length, restores a valid run or reopens the prestige shop for a between-runs save, and treats missing/corrupt data as a new game. Menu writes, permanent-purchase writes, post-prestige writes and OPTIONS persistence were already wired into the menu; the timed autosave policy from SMS is now in the main loop (first stage clear after 30 s, or the 2-minute fallback on a spare frame). The service replaces the whole payload and has no erase command, so the module keeps a shadow payload: options writes do not accidentally save the live run, and RESET GAME writes an invalid slot plus the preserved options before writing the new game. Boot storage failures are distinct from absent/corrupt data: after a retry they make the save unreadable for the session and block writes rather than risking the old payload. A failed write leaves the old stored payload intact, so the shadow stays dirty and retries about once a second on spare frames, with the state shown in the menu status row and on OPTIONS. The boot self-check reuses the shadow payload as scratch instead of a second resident 768-byte buffer. Verified headless through a file-backed save root: autosave, restart/reset persistence, the between-runs prestige round trip and injected read/write failures are covered, with zero dropped VRAM writes.

Step 5 (built and verified): sound effects via `spark/music.h` (`src/spark/src/c/sound.c`) — the ten SMS effects written as byte streams on the same channel layout and priorities. SMS volume decay becomes instrument fade (one extra level because the player fades on the note's first frame); PSG periods become equal-tempered notes (`spark_note`); the hit/buy/sell period slides become frequency-value slides; the brick-break burst uses Spark noise preset 5 (6 kHz steps). OPTIONS sound on/off and LOW/MED/HIGH map to the Flair master volume (0/4/8/15) and are synced every frame, so menu changes take effect immediately and disabling stops playing effects. `sound_init()` resets the SDK player before the options load (crt0 does not clear RAM) and `sound_update()` runs once a frame. libspark's music player adds ~3 KB to the fixed bank, which no longer fit: the step-1 boot checks and the sound module moved to Spark bank 2 and the prestige flash to bank 0 (`bootchecks.c`, `#pragma codeseg`), leaving fixed `_CODE` at 16,271 of 16,384 bytes. Verified by `make -j8 test`, `make -j8 sms`, `make spark` and the headless check (zero dropped VRAM writes).

Step 6 (built and verified): the loading-screen title (`src/spark/src/c/title.c`, Spark bank 3; the cartridge grew to 5 banks with bank 4 fixed) — the `assets/title.png` image converted by `tools/convert_spark_title.mjs` from the SMS `title_image.c` to packed tiles, an RGB565 palette (palette bank 4) and a Spark
tilemap, with BUSTIN' BALLS, a 20-cell loading bar, LOADING and two
brick rows, held for about two seconds while the boot checks run
behind it, then blanked for the first draw, as on SMS. And the real-ball pool: **32** (`MAX_BALLS` in `src/spark/Makefile`), set by measurement with `tools/pool-bench` (a crafted save owning N balls; per-frame CPU from `SparkFrameTimingSnapshot`). At 32 real balls CPU averages ~53–56% of a frame with no lost ticks over 600-frame runs; 48 averaged 68–72% and missed frames, so 32 is the largest size with comfortable headroom. Reaching it took a drawing restructure: field/panel rows and the sprite shadow table are composed in RAM in the CPU section (`gfx_prepare_*`, `panel_prepare`) and only DMA'd in VBlank — composing inside VBlank made late DMAs miss the window and silently cost simulation ticks even at 12 balls. The sprite entries are filled directly instead of via `spark_sprite_set`. One rewrite hit a new SDCC miscompile (`docs/sdcc-bugs/` #5, a string pointer in IY clobbered when addressing a pointer variable — panel labels rendered as garbage while every headless global still passed; fixed by addressing the row queue directly). There is still no DEBUG menu page on Spark. `src/spark/HANDOVER.md` has the full handover. Next is the Amiga 1200 phase.

Post-v1 palette pass (built and verified): the Spark game palettes (banks 0–3, 5 and 15) are hand-picked RGB565 instead of the SMS 64-colour set expanded by bit replication, with the same tile colour indices; the title image's bank 4 keeps the SMS palette expansion (generated by `tools/convert_spark_title.mjs`). Palette banks now: 0 bricks, 1 ball sprites, 2 dim text, 3 menu background, 4 title image, 5 HUD/menu ball icons (split from the sprites so their 2x2 cores can be brighter), 15 normal text (loaded explicitly). The prestige flash brightens banks 0–2 and 5. No tile data changed; verified by frame capture (the headless check only asserts globals).

Post-v1 polish, backdrop and balls (built and verified): the backdrop gradient is a subtle static vertical ramp generated at boot (`src/spark/src/c/gradient.c`, bank 2, loaded in 16-line segments; scrolling would need all 512 entries periodic), and the ball sprites are full-cell 8×8 shaded spheres tinted per type — light/dark shade pairs in sprite palette bank 1 entries 8–15, tiles generated by `SPARK_BALL_PX` in `tools/convert_spark_tiles.mjs`, centred with a −4 offset — instead of the SMS 4×4 art. HUD icons keep the SMS art. Removing the old zero-filled gradient table freed about 0.5KB of the fixed bank.

Post-v1 screen shake (built and verified): the main field layer shakes independently of the foreground panel/menu, which Spark's per-layer scroll makes possible. Diamond breaks use an 8-frame ±2 px decay; stage clears and post-prestige run starts use a 12-frame ±3 px decay. The CPU section decays the offset and VBlank writes the layer scroll before DMA; ball origins receive the same offset once per frame so sprites remain pixel-locked to bricks. MAIN enables X/Y wrap and clears the whole 64×64 tilemap at boot, because unwrapped out-of-range coordinates make the layer transparent and wrapped ones would otherwise expose uninitialised VRAM. Opening the menu suppresses the effect and restores scroll `(0, 0)` exactly. The accessibility option also disables shake and is labelled FLASH & SHAKE in OPTIONS rather than hiding that coupling. On positive-x frames the field and its sprites can reach a few pixels under the panel's transparent foreground cells; this cosmetic overlap is accepted deliberately because an exact gutter would mean offsetting the shared main layer (which also carries the menu background) or moving the field a whole tile column, and Spark has no per-layer horizontal clip.

Post-v1 spare-button controls (built and verified): Spark's extra buttons are shortcuts over the SMS controls rather than replacements. In the run shop, L/R duplicate Up/Down ball-type selection (aliases for the same direction move once; opposing directions cancel the movement without touching a queued purchase), and X duplicates B's bulk-amount cycle once bulk buying is unlocked. SELECT duplicates START as a menu open/close control. Y remains unassigned. The HELP page and the bulk upgrade description document the shortcuts; the headless check covers L/R selection, SELECT menu toggling and X/B bulk cycling with a crafted bulk-unlocked save.

---

## 9. Open questions (gathered)
- Contents and prices of the prestige shop and the diamond shop.
- Contents of the prestige upgrade tree; formula for prestige points.
- Exact ball-type stats, prices and growth rates (to tune with the headless sim).
- Last-brick problem: is extra end-of-stage help needed beyond Seeking balls? (Measured at about 17% of play time; see §1. Seeking now brings it to about 10% for players who own Seeking balls, §2.)
- Ball pacing: about 0.6 hits per second per ball on the test layout feels slow for an idle game. Balls spend much of their time crossing the empty lower half. Tune speeds and layouts once there's an economy.

## 10. Parked
- Badge system rewarding longer runs (see §1 Prestige).
- Player-facing merging.
- Tile balls: built in Phase 10 (§7 "Tile balls").
- Amiga 1200 port (core should compile with a 68k compiler; renderer built separately).
