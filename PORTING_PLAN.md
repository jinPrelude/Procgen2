# Procgen2 — Master Roadmap: Porting the 9 Remaining Games

> Generated 2026-07-13 via a 15-agent analysis workflow (14 succeeded; `miner` analysis failed mid-run and is scheduled as an M0 spike). All architectural claims below were verified against the codebase (`randgen.cpp` portable mappings; `tilemap.h:13` `{easy,hard,memory}` enum; `ecs.h:18` `max_entities=1000`; bossfight pooled `Bullet`/`Explosion` structs; `common_components.h` scalar `scale`; bossfight `sub_steps=4`, no truncation counter).

**Scope:** Port `ninja, heist, leaper, miner, bigfish, dodgeball, starpilot, plunder, fruitbot` from OpenAI Procgen into the Procgen2 ECS/cenv engine. Templates already in-tree: `coinrun, jumper, chaser, caveflyer, bossfight, maze, climber`. Root CMake wires games at lines 5–11; the test harness (`game_test.py`, `difference_viewer.py`, `play.py`, `interactive_viewer.py`, `cenv/test_env.py`) lives at repo root.

---

## 1. Executive Summary

**Strategy in one sentence:** treat the 9 games as **four archetype pipelines** (platformer, grid/tilemap, free-movement, shooter), stand up each pipeline once with its cheapest representative, and front-load the two pieces of net-new machinery that recur across games — a **pooled projectile/lifetime/FX subsystem** (5 games) and a **free-entity arena base with a truncation counter + ballistic spawner** (6 games) — so later ports are assembly, not invention.

**The core architectural constraint that shapes everything:** Procgen2 has **no shared engine library** — every game dir vendors byte-similar copies of `ecs/renderer/helpers/common_*`. "Build shared infrastructure once" therefore cannot mean a linked library; it means **a canonical *core* of each new system, plus per-game copies that are expected to diverge** (see Section 2.0). We do **not** enforce byte-equality across copies — that would fight the design.

### Three decisions to ratify at M0 kickoff (each gates a whole cluster)

1. **Bullet representation — pooled struct vs ECS entity.** The bossfight template (the free-entity base for all 5 shooters) already stores bullets and explosions as **fixed-capacity pooled structs** (`common_systems.h:51/58/70`, `frame==-1` dead-flag), *not* ECS entities, and the plunder/starpilot inputs assume that model. **Recommendation: keep the pooled model** as canonical for bullets/explosions/dust/keys/short-lived FX. It matches the template and the per-game inputs, and — critically — pooled structs are inherently bounded, whereas minting an ECS entity per star/key/bullet/explosion over 500–6000-step episodes with per-step spawning is exactly what pushes the **1000-entity cap** (`ecs.h:18`). ECS entities remain for durable objects (enemies, ships, fish, collectibles). This must be decided before any shooter is built.
2. **RNG — behavioral parity vs a golden oracle.** The original RNG (`other_resources/procgen/procgen/src/randgen.cpp`) is portable and reproducible (see Section 5); porting its ~40 core lines makes **seed-identical levels achievable** and yields a **free frame-for-frame golden-reference oracle**. **Recommendation: port `RandGen` into `_common`** as the shared RNG for the new games (a deliberate, documented divergence from the 7 existing `uniform_*_distribution` ports).
3. **Distribution_Mode enum extension.** The in-tree enum has only 3 values and no `extreme_mode`; leaper/dodgeball/starpilot/fruitbot need a 4-mode space. The enum must be extended **before** the shared difficulty parser is meaningful (Section 2.5).

**Effort estimate:**

| Bucket | Engineer-days |
|---|---|
| Milestone 0 — shared scaffolding, 3 M0 decisions, test harness, config plumbing | 3–4 |
| `miner` analysis spike (missing from inputs) | 0.5 |
| 9 game ports (sum of ranges) | ~19–28 |
| Integration/parity/testing overhead (~15%) | 3–5 |
| **Total** | **~26–38 engineer-days (≈ 6–8 solo weeks)** |

**Parallelism is real but bounded.** Games are independent shared libraries with independent `CMakeLists.txt`, so branches like heist, miner, leaper, and bigfish overlap freely. But the **projectile chain is serial**: `M0 → dodgeball (builds the projectile/FX core) → plunder → fruitbot → ninja → starpilot` cannot be parallelized, and the screen-space HUD/tiled-render primitives are consumed by many games. With 2–3 engineers, realistic wall-clock is **~4–5 weeks**, not 3–4 — the serial infra critical path, not headcount, sets the floor.

**Difficulty distribution (9 games):** 1 easy (bigfish), **6 medium** (ninja, heist, leaper, dodgeball, plunder, fruitbot), 1 hard (starpilot), 1 unknown-pending-spike (miner, expected medium).

**Art risk — low, near-zero for the 8 analyzed games.** The asset audit confirmed 56/56 sprites + all backgrounds ship in `assets/` for the 8 games with per-game analysis; that work is pure *transcription* (writing `background_names`/theme-string vectors), never sourcing. **`miner` is the exception:** its asset list is *inferred* from an assumed Boulderdash design and is **unverified until the spike lands** — treat miner's art as "expected present, confirm in spike," not certain.

---

## 2. Shared-Infrastructure Work (highest-leverage section)

Reuse in this codebase is **by vetted source copy that is allowed to diverge**, not by linking or byte-equality. Build each item below **once**, in the first game that needs it, land the *core* in `games/_common/`, and copy it forward — then let each game specialize.

### 2.0 The `games/_common/` reference directory + divergence tracking (M0, first task)
- A **non-compiled** directory holding the canonical *core* of every new reusable unit: the pooled `Projectile`/`Lifetime`/`Explosion` system, the renderer HUD/tiled/rotated/per-axis-scale extensions, the free-entity arena base (with truncation counter), the `distribution_mode`→`Config` parser, the collector-system idiom, the ported `RandGen`, and the debug/forced-spawn hook convention.
- **Copies are expected to diverge — and this is correct.** ninja's renderer gains `fill_rect`; bigfish's does not. plunder's projectile is single-pool/per-step; starpilot's is two-pool. Several games trim components differently. An md5 "no silent drift" gate would fire continuously on legitimate, intended divergence, so **we do not use one.**
- **Instead:** track divergence with `_common/OWNERSHIP.md` — a per-file table listing (canonical owner, which games copy it, known intentional divergences) — plus a short changelog. **Discipline:** when you fix a bug in a shared *core* file, `grep` the consumer list and reconcile each copy by hand. The manifest is the cheap insurance; byte-equality is not.

### 2.1 Pooled projectile + lifetime + FX subsystem — **5 games** (ninja, dodgeball, starpilot, plunder, fruitbot)
The single highest-leverage build, and the one most prone to over-promising. Scope the **genuinely shared** part narrowly:
- A **fixed-capacity pool** (extending bossfight's `struct Bullet`/`struct Explosion` model) with the shared **integrate → decrement-lifetime → expire → cull** core, driven by `dt` **countdown timers** (never per-step integer counters — see origin note below).
- The **only per-game part** is (a) the **on-hit callback** — destroy self, damage/kill a target, **mutate a tile** (ninja star → clear BOMB), or match a lock (fruitbot key → open door where `|door.y−lock.y|<1`) — and (b) the **spawn logic**. Expect **substantial per-game spawn/collision code**; do not promise a byte-identical file across the five.
- **Build order (corrected):** author the core in **dodgeball**, *not* plunder. plunder is the one shooter running `sub_steps=1/dt=1.0`, so authoring there would bake per-step integer timing (`expire_time=50` steps, 3-step cooldown) into the canonical copy and break it under `sub_steps=4` in dodgeball/starpilot. Building first in **dodgeball (`sub_steps=4`)** exercises the `dt`-countdown model and the two-directional (player + enemy) case from the start; **plunder then simplifies** to a single up-only pool; fruitbot/ninja/starpilot reuse the core with their own callbacks. This matches R5's "extract only proven-shared parts."

### 2.2 Free-entity arena base + truncation counter — **5 games** (bigfish, dodgeball, starpilot, plunder, fruitbot)
Extract from `bossfight` (verified: the only in-tree game shipping **no** `tilemap.*`) into `_common` as a documented base:
- The cenv scaffold (globals, functions, transposed pixel-copy loops, SDL surfaces), centered-camera background draw, agent screen-edge clamp, and the `System_Hazard` collector.
- **New shared deliverable:** the bossfight scaffold has **no step counter / truncation** (confirmed — `truncated` is hard-`false`). All five free-entity games need one at **different limits** (bigfish 6000, plunder 4000, dodgeball/starpilot/fruitbot 1000). Add a **parameterized truncation counter to the base in M0**, so it is not rediscovered per game.
- **Deliverable:** a "free-movement starter" that bigfish validates first (no projectiles), then every shooter inherits.

### 2.3 Ballistic spawner / mover pattern — **6 games** (leaper, bigfish, dodgeball, starpilot, plunder, fruitbot)
A reusable idiom (not one class): **probabilistic spawn → integrate `pos += vel*dt` → auto-erase off-screen**. Includes the **mandatory off-screen destroy** that keeps entity/pool count under the 1000 cap. Validate in **bigfish** (fish), reuse in **leaper** (traffic), then the shooter enemy managers.

### 2.4 Renderer extensions — **7+ games** — **all authored in M0**
Add **once** to the vendored `renderer.{h,cpp}` in `_common` (this deliberately diverges the `_common` renderer from the pristine engine copy — logged in `OWNERSHIP.md`):
- **`fill_rect(SDL_FRect, Color)`** — screen-space, camera-bypass. HUD bars: ninja charge, plunder juice+progress.
- **`draw_texture_screen_space(...)`** — inverse-camera-transform HUD icons: heist key-ring, plunder legend. (Invert with `pos = camera_position + (screen_target − camera_size*0.5)/camera_scale`.) **Note:** the screen-space HUD is *two distinct primitives* — `fill_rect` (solid bars) and `draw_texture_screen_space` (icons). **Both land in M0**, not partly in heist.
- **`render_texture_tiled(tex, rect, aspect)`** — repeat a texture across an entity extent instead of stretching. **Authored in M0** (its earliest consumer in the committed order is dodgeball's lava walls at Wave-2 position #4, which precedes fruitbot and leaper — so it cannot be "first built in fruitbot/leaper"). Consumers: dodgeball lava walls, fruitbot barriers/doors/presents, leaper road/water rows.
- **Per-axis (anisotropic) scale** — new gap. `Component_Transform`/`Component_Sprite` expose a single scalar `scale` (`common_components.h:10/27`) and `render_texture` takes one scale, but several games need non-square, non-tiled sprites: leaper's **1.55×-tall frog** and **full-width finish line** (`rx = main_width/2`), dodgeball's **thin lava walls**, leaper's **4:1 cars**. Add a `Vector2 scale` (or an `sx/sy` `draw_texture` overload) to the `_common` renderer + components in M0. Tiled render covers *repeated* textures; this covers *stretched non-square single* sprites.
- **`render_texture_rotated`** already exists (used by bossfight); reused by starpilot/plunder/dodgeball/leaper.

### 2.5 Distribution_Mode enum extension + `distribution_mode`→`Config` plumbing — **all 9 games**
Two steps, in order:
- **First, extend the enum.** The in-tree `Distribution_Mode` (`tilemap.h:13`) is `{easy_mode=0, hard_mode=1, memory_mode=2}` — **no `extreme_mode`**, and `memory` is index 2 (not the original procgen's 10). leaper/dodgeball/starpilot/fruitbot all reference an **extreme** mode with distinct parameter tables that has no representation today. **Append `extreme_mode`** while **preserving `easy=0/hard=1/memory=2`** (changing `memory`'s index would break the 7 shipped games). The parser then maps the external `distribution_mode` cenv option to this enum via an explicitly documented code table — no magic numbers baked into game logic.
- **Then, one shared parser** in `_common`, landed in M0; each game fills its own `Config` fields. This closes the gap every analysis flags (`tilemap_config` is currently default-constructed, so easy/hard/memory/extreme differences are inert).

### 2.6 Collector-system idiom — **all 9 games**
Standardize the "Signature-only system exposing `get_entities()`" pattern (already in coinrun `System_Goal/Hazard`) as a documented mini-template so heist (`System_Key`), leaper (`System_Traffic`), dodgeball (`System_Wall/Door`), fruitbot (`System_Collectible/Goal/Lock`), plunder (`System_Panel`) stamp it out identically.

### 2.7 Canonical tilemap — **4 games** (ninja, heist, leaper, miner)
The `tilemap.{h,cpp}` scaffold (`set/get/set_area/set_area_with_top/get_collision`, **column-major `tile_ids[y+x*map_height]` with the `map_height-1-y` Y-flip**, themed render loop). coinrun (platformer collision) and maze (grid) already hold the two variants; the `_common` note just documents which to start from.

### 2.8 Ported `RandGen` (test-oracle enabler) — **all 9 games (recommended)**
Port `randgen.cpp`'s ~40 core lines into `_common` (see Section 5 for the full rationale). Cheap, strictly better for cross-platform determinism than `uniform_*_distribution`, and it unlocks the golden-reference oracle. If ratified, each port uses `RandGen` and preserves generator call order.

### 2.9 Small shared helpers — **all games**
`bounds_from_radius(rx,ry) -> Rectangle{-rx,-ry,2rx,2ry}` (center-radius→corner-bounds, a recurring silent-bug source) and `fit_units_in_obs(world_units) -> game_zoom` (fixed-camera calibration for bigfish/dodgeball/plunder/starpilot).

### 2.10 Debug / forced-spawn hook convention — **all games** (testing enabler)
A compile-time/env-gated hook in each spawner and mechanic system to **deterministically force** a scenario: spawn a fish adjacent, align a bullet with a target, drop a boulder above the player, place a bomb under a star's path. This is what makes the per-game acceptance gates achievable in CI (Section 5) — you cannot reliably force a fish-eat or a bomb detonation from a seed alone.

---

## 3. Recommended Porting Order

### Weighing the two strategies
- **Easiest-first (momentum):** bigfish → mediums → starpilot last. Pro: fast first green build, early validation of the free-entity path. Con: building projectile code "easiest-first" risks throwaway abstraction before the seam is clear.
- **Shared-infra-first (reuse):** build projectile/spawner/FX up front. Pro: later games become assembly. Con: speculative abstraction with no consumer wastes time.

### Committed sequence — a hybrid, with the two uncertainty items de-risked early
**Momentum on the archetypes; infra built on its *first sub_steps=4 consumer*; the two highest-uncertainty items (starpilot-hard, miner-unknown) split apart so a bad surprise never collides with the capstone.**

**Milestone 0 — Foundation (no game shipped).** Ratify the **3 M0 decisions** (bullet pool vs entity → pooled; RNG → port `RandGen`; extend `Distribution_Mode`). Stand up `games/_common/` + `OWNERSHIP.md`; extract the free-entity base **and add the truncation counter**; author renderer extensions (`fill_rect` + `draw_texture_screen_space` + `render_texture_tiled` + **per-axis scale**); `distribution_mode`→Config parser; collector idiom; `RandGen` port; `bounds_from_radius`/`fit_units_in_obs`; debug/forced-spawn hook convention; wire the harness so it is green on coinrun before game 1. **`miner` analysis spike runs here in parallel** — its result de-risks scheduling *before* M1.

**Wave 1 — De-risk both families *and* the unknown.**
1. **bigfish** (easy, free-entity) — validates the free-entity base + **truncation counter** + ballistic spawner + fixed-camera calibration + reward plumbing. The momentum win.
2. **heist** (medium, grid) — validates grid/tilemap-with-entities by *extending the maze template's* `maze_generator` (BFS keyed doors) + the first HUD **icon** consumer (key-ring, via `draw_texture_screen_space` built in M0).
3. **miner** (medium, pending spike → scheduled once M0 spike lands) — grid + **net-new falling-object physics**, pulled early so its uncertainty does not land next to starpilot.

**Wave 2 — Shooter cluster; build & mature the pooled projectile/FX core here.**
4. **dodgeball** (medium) — **builds** the pooled `Projectile`+`Lifetime`+explosion/dust FX core with `dt`-countdown timers (correct origin: `sub_steps=4`), including **enemy bullets**; adds multi-enemy AI (bounce/aimed-fire) + recursive room-split gen + `render_texture_tiled` lava walls.
5. **plunder** (medium) — **simplifies** the core to one up-only pool (`sub_steps=1/dt=1.0`); adds `System_Ship` (5-lane target/decoy) + **two `fill_rect` HUD bars + rotated legend**.
6. **fruitbot** (medium) — **reuses** the core with a key→lock callback + tiled-block render + vertical follow-camera.

**Wave 3 — Reuse mature infra: platformer, crossing, and the hard capstone.**
7. **ninja** (medium) — platformer (coinrun template) that **reuses** the pooled projectile/FX (star callback mutates the tilemap) + charge-jump + `fill_rect` charge HUD.
8. **leaper** (medium) — chaser template; **reuses** the ballistic-spawner pattern for lane traffic + **per-axis scale** for the tall frog and full-width finish line.
9. **starpilot** (hard) — done last, *alone*: it consumes **everything** (two projectile pools, weighted spawn schedule, heterogeneous enemies, scrolling parallax). By now the projectile/FX/spawner core is battle-tested on 3 shooters, and miner's risk is already behind us.

### Key inter-game dependencies
- **pooled projectile/lifetime/FX:** built in **dodgeball**, simplified in **plunder**, reused by fruitbot → ninja → starpilot.
- **free-entity base + truncation counter:** extracted in M0 from bossfight, validated in **bigfish**, reused by all shooters.
- **ballistic spawner:** validated in **bigfish**, reused by leaper + all shooter enemy managers.
- **grid + maze_generator BFS:** heist extends maze; miner extends maze (falling physics added).
- **screen-space HUD (both primitives) + tiled render + per-axis scale:** all authored in **M0**; consumed by heist/plunder/ninja (HUD), dodgeball/fruitbot/leaper (tiled), leaper (per-axis).

---

## 4. Per-Game Plan Cards (grouped by genre cluster)

Legend — **R** = reused, **N** = net-new. Effort is incremental (assumes Section 2 infra exists when the game runs in its wave).

### Cluster A — Platformer

#### ninja — medium — 2–3 d — template: **coinrun**
- **R:** coinrun platformer physics + `get_collision` resolver, camera-follow, `System_Goal`/`System_Hazard`, sprite render, full cenv scaffold; **pooled `Projectile`+`Lifetime`+FX core from dodgeball**; renderer `fill_rect` (charge bar).
- **N:** charge-jump (accumulate-on-hold / release-to-leap; **per-step, not per-substep**); star-throw wired to the pooled projectile's **on-hit callback that clears BOMB tiles + spawns an explosion FX**; new `Tile_ID{empty,wall_mid,bomb,fire}`; fire-floor death; bespoke `generate_coin_to_the_right` (~110 lines) with Y-flip.
- **Key risks:** per-step vs per-substep (charge/fire cooldown must fire once per `cenv_step`, not ×4); Y-flip in the dense generator; ninja's `mixrate=0.5`/terminal-vel 2.0 differ from coinrun; explosion must reliably expire (a leaked explosion = permanent lethal zone — the pooled `frame`/lifetime model handles this if wired correctly).
- **Tasks:** copy coinrun → rewrite `Tile_ID`+tilemap init/render → port generator (Y-flip) → extend `Component_Agent` (jump_charge, last_fire, facing) → rewrite jump branch + bomb/fire death + charge HUD → wire star on-hit callback (clear bomb, spawn FX) → CMake + root subdir → smoke-test all death/win/throw paths + forced-detonation scenario.

### Cluster B — Grid / Tilemap

#### heist — medium — 2–3 d — template: **maze**
- **R:** maze `Maze_Generator::generate_maze` (Kruskal), distribution modes (world_dim 9/13/23) + memory-mode camera, `System_Goal`, topdown backgrounds, discrete grid movement; `draw_texture_screen_space` HUD primitive (M0).
- **N:** `generate_maze_with_doors` + BFS dependency-ordering (~100 LOC, guarantees solvability), `Component_Key`+`System_Key`, door tiles (`door_blue/green/red`) opened only with matching held key, key-ring HUD.
- **Key risks:** BFS door-ordering bug → **unsolvable levels** (highest-risk item; validate solvability across many seeds/modes); `num_keys==0` path must not crash; Y-flip on entity spawns; HUD must stay pinned under the memory-mode agent-following camera.
- **Tasks:** copy maze → extend generator with keyed-door BFS → door `Tile_ID`s + key/exit/agent spawns → `Component_Key`/`System_Key` → door-aware discrete movement (block unless `has_keys[color]`; open→set tile empty) → key-ring HUD via inverse-camera transform → CMake/root → **solvability sweep** + reward/win test.

#### miner — medium (est.) — ~3 d — template: **maze** — ⚠️ **NEEDS ANALYSIS SPIKE (runs in M0, before scheduling)**
- **No per-game analysis was supplied.** Provisional (Boulderdash-style): dig dirt on a grid; gems and boulders **fall** when unsupported and crush the player; collect a gem quota, then reach the exit; +reward per gem, +10 completion. **All specifics below are provisional until the spike.**
- **R (expected):** maze grid tilemap + discrete movement + `System_Goal` + distribution modes.
- **N (expected):** **falling-object grid physics** (the only true grid-dig mechanic in the 9 — *not* shared with any other game), dig-on-move tile mutation, boulder-vs-player crush death, gem counter. **Assets inferred, not verified** (`dirt, elementStone007, gemBlue, robot_greenDrive1, tile_bricksGrey, window`; platform_backgrounds) — confirm in the spike.
- **Key risks:** falling-physics update order (resolve gravity column-wise each step; rolling boulders) is subtle and unique; solvability (reachable gem quota + exit); Y-flip.
- **Tasks:** **0.5-day spike** (read original `miner.cpp`; enumerate mechanics/RNG/rewards/assets → produce a full analysis card matching the other 8) → then: copy maze → dig tile mutation → falling-object system → crush death + gem quota + exit gate → CMake/root → solvability sweep.

#### leaper — medium — 2–3 d — template: **chaser**
- **R:** chaser top-down + fixed camera + topdown backgrounds + moving-sprite render + cenv scaffold; **ballistic-spawner pattern (bigfish)**; **`render_texture_tiled` (M0)** for road/water rows; **per-axis scale (M0)** for the tall frog and full-width finish.
- **N:** lane generator (row fills, no maze_gen — **delete `maze_generator`**), `System_Traffic` (per-lane probabilistic car/log spawn, auto-erase), leap state machine (impulse+decay, direction-lock, 5-frame timing), log-ride/drown/finish ordering, tall+rotated frog render, full-width finish entity (`rx = main_width/2`, needs per-axis scale).
- **Key risks:** **`sub_steps=1`, not chaser's 4** (else hop/traffic run ×4 fast) — assert it (Section 5 DoD); Y-flip (start bottom, goal top); win/drown only when at rest — evaluate after motion settles and check log-overlap *before* drowning; reset-time pre-population loop so lanes start full; off-screen cull for cars/logs; road/water must be **non-blocking**.
- **Tasks:** copy chaser, delete `maze_generator` → `Tile_ID{road,water}` + lane metadata → port lane algorithm (Y-flip) → `System_Traffic` spawn/move/cull → rewrite `System_Agent` leap+death+win+log-carry → full-width finish entity (per-axis scale) → **set `sub_steps=1`** + pre-populate lanes in reset → CMake/root → drive all hop/die/ride/win paths.

### Cluster C — Free-movement

#### bigfish — easy — 1–1.5 d — template: **bossfight**
- **R:** the entire free-entity base (bossfight scaffold, centered camera, agent clamp, `System_Hazard`, sprite render) + **truncation counter (M0)**. This port is a **reduction** of bossfight (delete boss phases, bullet pool) plus one small spawner.
- **N:** `System_Fish` (prob-1/10 spawn, ballistic, off-screen cull, 3 themes), size-based eat/die rule (`fish.rx > agent.rx` → die; else +1, grow `rx/ry`, `fish_eaten++`), 30-fish win (+10), 6000-step truncation.
- **Key risks:** camera/zoom to show the full ~20-unit arena with `center_agent=false` (`game_zoom≈0.2`); Y-orientation; movement-speed tuning vs fish speeds under `sub_steps=4`; **grow bookkeeping updates BOTH `Collision.bounds` and `Sprite.scale`** (scalar scale is fine here — fish grow uniformly); fish lifecycle leaks over 6000 steps.
- **Tasks:** copy bossfight, drop boss/bullets → `Component_Fish`+`System_Fish` → rewrite agent hazard loop to eat/die/grow/win → calibrate zoom + water backgrounds + wire truncation counter → CMake/root → verify eat/grow/die/win/truncate + forced-adjacent-fish scenario.

### Cluster D — Shooter

#### dodgeball — medium — 2–3 d — template: **bossfight** — ⭐ **builds the pooled projectile/FX core**
- **R:** free-entity base + truncation counter; sprite render; hazard-collector; topdown backgrounds (from chaser); **`render_texture_tiled` (M0)** for lava walls.
- **N (much lands in `_common`):** the canonical **pooled `Projectile`+`Lifetime`+explosion/dust FX** with `dt`-countdown timers (**built here on purpose — `sub_steps=4` exercises the countdown model**), including **enemy bullets** (two-directional case); multi-enemy `System_Enemy` (axis wander, wall/border bounce, aligned-fire); recursive room-split lava-wall generator; door win-gate (opens at `num_enemies==0`); continuous low-pass agent + hazard-death.
- **Key risks:** enemy wall-bounce without tunneling thin walls (snap on overlap); **step-unit cooldowns/timers under `sub_steps=4` → convert to `dt` countdowns** (this is why the projectile core is born here); rectangle→corner-bounds for thin walls (per-axis scale + `bounds_from_radius`); camera fit for 20×20 (and 40×40 agent-centered memory mode); Y-flip in the generator.
- **Tasks:** copy bossfight → enemy/ball/wall/door components → **author pooled `Projectile`+`Lifetime`+FX core (dt-countdown) → land in `_common`** → port room-split gen (corner-bounds lava walls) → extend projectile for enemy balls → `System_Enemy` (wander/bounce/aimed-fire/death→+2+dust) → agent move+fire+death+door-win → tiled wall/door render → CMake/root → verify kill/open-door/win + all death sources + forced-hit scenario.

#### plunder — medium — 2–3 d — template: **bossfight**
- **R:** free-entity base + truncation counter; sprite render; hazard-collector; **pooled projectile/FX core from dodgeball**; `fill_rect` + `draw_texture_screen_space` (M0).
- **N:** **simplify** the pooled projectile to **one up-only pool, per-step** (`sub_steps=1/dt=1.0`); `System_Ship` (5-lane prob spawn, target/decoy discrimination via a 6-type permutation); juice-meter accounting; **two `fill_rect` HUD bars + rotated legend overlay**; `Component_Panel` blocker.
- **Key risks:** Y-flip (agent bottom, ships top, bullets travel −y); **`sub_steps=1, dt=1.0`** — assert it (DoD); when simplifying the core, keep the callback/spawn seam intact so dodgeball/starpilot copies are unaffected; reward/done spans mid-update hits + end-of-step juice/quota checks; ships are many entities — **don't copy bossfight's single-boss `assert(size==1)`**; destroy safely mid-iteration.
- **Tasks:** copy bossfight → `Component_Ship/Panel` → adapt pooled projectile to single up-only pool + per-step → `System_Ship` (permutation/target/lanes/spawn/cull) → agent 1D move + fire + bullet-vs-ship/panel resolution + juice/quota → HUD bars + legend + water1–4 backgrounds → **assert `sub_steps=1`** → CMake/root → verify target/decoy/juice-loss/quota-win/panels + forced target-hit scenario.

#### fruitbot — medium — 2–3 d — template: **bossfight** + coinrun-style camera
- **R:** free-entity base + truncation counter; sprite render; **pooled projectile/lifetime core (dodgeball)** with a key→lock callback; **`render_texture_tiled` (M0)**; coinrun's tile-unit/follow-camera convention.
- **N:** constant upward auto-scroll + horizontal-only control; multi-type collision dispatch (fruit +1 / junk −4 / barrier+door death / present +10 win); key→lock→door matching (`|door.y−lock.y|<1`) via the projectile on-hit callback; bespoke `partition()`-based wall generator; **vertical follow-camera with `game_zoom=4/main_width`**; 1000-step truncation.
- **Key risks:** follow-camera + dynamic zoom framing (exactly `main_width` tiles fill 64px, no edge clip); tiled-block for barriers/doors (aspect 3.25)/presents; key cadence in **step units** (KEY_DURATION=8), not substeps; tall 60-tile background scroll.
- **Tasks:** copy bossfight → components (Collectible/Goal/Lock/Key + block flag) → collector systems → agent scroll+steer+dispatch+fire → reuse pooled projectile for keys (lock/door callback) → tiled render path → port `partition`/`add_walls` generator + fruit/junk rejection spawns → vertical follow-camera + dynamic zoom + truncation counter → CMake/root → verify collect/penalty/death/key-open/win + scroll framing + forced key-open scenario.

#### starpilot — **hard** — 3–5 d — template: **bossfight** — 🏁 **capstone, reuses everything, shipped alone**
- **R:** free-entity base + truncation counter; sprite render; hazard-collector; **mature pooled projectile core (two pools) + FX + ballistic spawner** from the earlier 3 shooters.
- **N:** precomputed **weighted spawn schedule** (port `add_spawners`+`init_hps`); heterogeneous enemies (flyer/fast/turret/meteor/cloud) with per-type HP/vel/size/fire/spawn-side; **time-scrolling tiled parallax background** (new render path built on `render_texture_tiled`); finish-line completion at tick 500; incremental reward accumulator.
- **Key risks:** schedule fidelity (biggest chunk; validate behaviorally — or **bit-exactly if `RandGen` was ported**); **two-pool cross-collision ownership/lifecycle** without double-count or leak (the pooled model keeps this bounded); coordinate/zoom re-tuning (16×16 field, spawn just off right edge); integer `cur_time` `==`/`%` fire checks → **`dt`-countdown timers** under `dt=0.25`; clouds `render_z=1` draw in front of the player; **1000-entity cap over a 500-tick episode** — aggressive off-screen cull (pooled structs help).
- **Tasks:** copy bossfight → `Component_Enemy` + schedule struct → port `init_hps` difficulty tables → port `add_spawners`→`generate_spawns(rng)` → `System_Enemy` (release on tick, ballistic, aimed enemy-bullet fire via pool, off-screen destroy, finish-line at tick 500) → rework agent bullets to damage enemy entities (+1 on kill) → scrolling-tiled background render path → reward accumulator + done wiring → CMake/root → behavioral (or oracle) validation + zoom/velocity tuning.

---

## 5. Cross-Cutting Concerns

### RNG / level parity with the original — **corrected**
The original RNG is **not** a barrier. `other_resources/procgen/procgen/src/randgen.cpp` is a thin, portable wrapper over `std::mt19937` — its header literally states *"consistent behavior across platforms"* — using trivial, reproducible mappings (`randn(high)=x%high`; `rand01()=(double)x/(max()+1)`; `randint(low,high)=low+x%(high−low)`; `partition`/`choose_n`/`simple_choose` all built on `randn`), and it even **serializes full generator state**.

- **Seed-identical levels ARE achievable and portable** by porting those ~40 lines and preserving generator call order. So this is **not** a hard limit — it is a **choice**.
- **The draft's prescribed `randn(n)→uniform_int_distribution(0,n-1)` translation is actively inferior:** `uniform_int/real_distribution` consume an implementation-defined, *variable* number of generator draws and are **not reproducible across libstdc++/libc++** — it *degrades* cross-platform determinism relative to the original `x%n`.
- **Two options, decided at M0:**
  1. **Port `RandGen` into `_common` (recommended).** ~40 lines; strictly better cross-platform determinism; and — because levels become seed-identical — it yields a **free golden-reference oracle**: diff a ported game frame-for-frame against the original. This transforms the testing story (Section 5 below). Cost: each port must preserve generator call order, a modest per-game discipline. It is a **deliberate, documented divergence** from the 7 existing `uniform_*_distribution` ports.
  2. **Follow house style (`uniform_*_distribution`).** Matches the 7 shipped ports; accept **behavioral parity** (not seed-identity) and no oracle. If chosen, keep the mechanical translation rules but *own the caveat*: it is a precedent-matching choice, **not** "parity is impossible."
- **Either way, preserve within-port determinism** (same seed → same trajectory *inside* the Procgen2 port). This is testable and required.
- **What "parity" targets regardless of option:** port the generation *algorithm*, difficulty branching, tile constants, radii, and **exact reward magnitudes** (10 goal, +1 fish/fruit/kill-in-plunder, −4 junk, +2 dodgeball kill, etc.). Reimplement `partition`/`choose_n`/`choose_one` explicitly where used (fruitbot, heist, plunder, starpilot) — trivially, if `RandGen` is ported, since those functions *are* `RandGen`.

### Asset gaps
- **Near-zero, with one caveat.** 56/56 sprites + all backgrounds present and verified **for the 8 analyzed games** — that work is transcription only. **`miner` is unverified** (no analysis; assets inferred) — confirm in the M0 spike before claiming zero risk. Three background special cases: `water_surface_backgrounds` = **water1–4 only** (plunder); `topdown_simple_backgrounds` = floortiles only; `space_backgrounds` appended onto `platform_backgrounds`. Copy the correct group's file list from `other_resources/procgen/.../src/resources.cpp`.

### Testing strategy — **deterministic mechanic-level tests, not seed-roulette**
Random-seed sweeps **cannot** reliably force a fish-eat, a bullet-vs-target hit, a drown, or a bomb detonation in a procedural env — so the acceptance gates below cannot rest on human play. The plan:
- **Debug / forced-spawn hooks (Section 2.10) + scripted deterministic scenarios** are the **primary functional gate**, repeatable in CI: each scenario places the exact state (fish adjacent, boulder above player, bullet aligned with target, key under a matching lock), drives a fixed action sequence, and asserts the outcome (reward magnitude, terminal condition, tile mutation).
- **`game_test.py`** — per-game smoke/regression across N seeds (env constructs; `reset`/`step`/`render` return; obs shape 64×64×3), **plus a determinism assert** (same seed → identical obs sequence) and an **entity/pool-leak assert** (long headless episode; count stays bounded < 1000 — catches missing off-screen culls in every spawner game).
- **Golden-oracle diff (if `RandGen` ported)** — run the ported game and the original from the same seed; assert frame-for-frame (or level-structure) equivalence. This is the strongest gate and is *only* available under RNG option 1.
- **`difference_viewer.py`** — side-by-side vs the original for **structural/visual sanity** (orientation, sprite themes, camera framing, HUD placement). Its main value: catching **Y-flip inversions** and camera/zoom mis-framing at a glance. (Pixel-exact only under the oracle path; otherwise structural.)
- **`play.py` / `interactive_viewer.py`** — **exploratory/visual gate**, not the primary one: human-drive to sanity-check feel and spot anything the scripted scenarios missed.
- **`cenv/test_env.py`** — validates the C-ABI contract after each new game's `cenv_make/reset/step/render/close` compiles.

### Acceptance gate per game (Definition of Done)
1. **Reward magnitudes** fire exactly (assert numeric constants — via forced scenarios).
2. **Every terminal condition** triggers (each death source, each win/level_complete path — via forced scenarios).
3. **Difficulty scaling** monotonic across distribution modes (Config wired; enum extended — Section 2.5).
4. **Action semantics** map correctly (drive each action; verify no-op high actions).
5. **`sub_steps` assertion** — the game asserts its intended `sub_steps` at construction (**leaper=1, plunder=1, all others=4**); this catches the silent ×4 spawn/cooldown/decay bug on copy from a `sub_steps=4` template.
6. **Robustness:** N=1000 seeds × a few hundred steps, no crash/hang; entity/pool count bounded.
7. **Solvability** where relevant (heist keyed doors, miner gem quota) — automated reachability sweep.
8. **Visual feel** parity via `difference_viewer.py` (orientation, scale, theming).

---

## 6. Risk Register (whole-effort)

| # | Risk | Impact | Mitigation |
|---|---|---|---|
| R1 | **Y-axis flip** silent bugs (`map_height-1-y`) in every generator/spawn | Inverted/broken levels that still "run" | Shared flip discipline; per-game coordinate-sanity check via `difference_viewer`; author free-entity games natively y-down |
| R2 | **Sub-step timing** mismatch — per-step discrete events run ×4 under `sub_steps=4` | 4× fast fire/spawn/decay; unwinnable or trivial | Canonical rule: discrete events **once per `cenv_step`, outside** the substep loop; convert integer `==`/`%` timers to **`dt` countdowns**; **per-game `sub_steps` assertion in DoD** (leaper=1, plunder=1, else 4); projectile core born in `sub_steps=4` dodgeball so countdowns are exercised first |
| R3 | **Entity/pool leaks** — spawners without off-screen cull hit the 1000-entity cap | Crash/slowdown in long episodes | Pooled (bounded) bullet/FX model per M0 decision; off-screen destroy baked into the shared ballistic mover (2.3); entity/pool-leak assert in `game_test.py` |
| R4 | **Vendored-copy divergence** — a fix in one copy not propagated | A fix works in one game, silently broken in another | `_common/OWNERSHIP.md` per-file ownership + changelog + grep-and-reconcile-on-core-change. **No md5 gate** — copies are *meant* to diverge, so byte-equality would fire on legitimate changes |
| R5 | **Projectile over/under-abstraction** | Rework or leaky abstraction | Scope the shared unit to **integrate+expire+cull core + per-game on-hit callback**; build in dodgeball, simplify for plunder; expect substantial per-game spawn/collision code; **do not promise a byte-identical file** |
| R6 | **Camera/zoom calibration** for fixed-camera games | Cropped/mis-scaled scenes | `fit_units_in_obs` helper (2.9) + `difference_viewer` framing check |
| R7 | **`miner` unspecified** (no analysis; assets inferred) | Cannot scope/schedule; art risk unquantified | 0.5-day spike **in M0** before scheduling; miner **pulled to Wave 1** so its surprise never collides with the capstone; provisional card marked pending |
| R8 | **Bullet representation fork left implicit** | Determines whether `System_Projectile` is shareable *and* drives the 1000-cap | **Decide in M0 → pooled structs** (matches template + inputs; inherently bounded); ECS entities reserved for durable objects |
| R9 | **Anisotropic sprites** — single scalar `scale` can't do tall frog / full-width finish / thin walls / 4:1 cars | Squashed/wrong-extent sprites & collision | Add **per-axis scale** to `_common` renderer+components in M0 (2.4); tiled path for repeated textures |
| R10 | **BFS solvability** (heist keyed doors, miner quota) | Unsolvable levels | Automated solvability sweep across seeds/modes as an acceptance gate |
| R11 | **RNG guidance** — `uniform_dist` degrades cross-platform determinism; oracle opportunity missed | Non-reproducible levels; weaker testing | Decide in M0: **port `RandGen`** (recommended → seed-identity + golden oracle) or knowingly accept house-style behavioral parity |
| R12 | **Config/distribution_mode not wired**; enum lacks `extreme` | Missing easy/hard/extreme/memory behavior | **Extend enum (append `extreme_mode`, preserve memory=2)** then shared parser in M0 (2.5); Config wiring in each game's DoD |
| R13 | **Serial infra critical path underestimated** | Wall-clock optimism | Plan for `M0→dodgeball→plunder→fruitbot→ninja→starpilot` as serial; parallelize only the off-chain games (heist, miner, leaper, bigfish); budget ~4–5 weeks at 2–3 engineers |

---

## 7. Milestone Timeline

| Milestone | Focus | Games | Shared infra delivered (→ `_common`) | Est. days | Exit criteria |
|---|---|---|---|---|---|
| **M0** | Foundation + 3 decisions | — (+ miner spike) | `_common/` + `OWNERSHIP.md` (no md5); **bullet fork → pooled**; **`RandGen` port + oracle decision**; **`Distribution_Mode` extended (append `extreme`)** + parser; free-entity base **+ truncation counter**; renderer `fill_rect` + `draw_texture_screen_space` + `render_texture_tiled` + **per-axis scale**; collector idiom; forced-spawn hook; `bounds_from_radius`/`fit_units_in_obs` | 3–4 | Harness green on coinrun; `_common` compiles into a scratch game; **miner analysis card produced**; 3 M0 decisions ratified & documented |
| **M1** | De-risk families + the unknown | bigfish, heist, **miner** | Ballistic spawner + truncation validated (bigfish); grid+keyed-door BFS + HUD-icon consumer (heist); falling-object grid physics (miner) | 6–7 | bigfish + heist + miner pass DoD; heist & miner solvability sweeps green; forced-scenario tests wired |
| **M2** | Shooter infra + cluster | dodgeball, plunder, fruitbot | **Pooled `Projectile`+`Lifetime`+FX core (dt-countdown, dodgeball)** + enemy bullets + room-split; single-pool per-step simplification + HUD bars/legend (plunder); key/lock callback + tiled render + vertical camera (fruitbot) | 7–9 | 3 shooters pass DoD; projectile core stable across all 3 copies (reconciled via `OWNERSHIP.md`); `sub_steps` assertions in place |
| **M3** | Reuse + capstone | ninja, leaper, starpilot | Projectile reuse (tile-mutating star callback); traffic spawner reuse + per-axis frog/finish (leaper); scrolling parallax + two-pool aimed fire (starpilot) | 8–11 | All 9 pass DoD; 1000-seed robustness + entity/pool-leak asserts green; `difference_viewer` framing signed off; oracle diff green (if `RandGen` ported) |
| **Buffer** | Integration/parity/polish | all | — | 3–5 | Config wiring on all 9; `OWNERSHIP.md` reconciled; docs updated |

**Total: ~26–38 engineer-days; ~4–5 weeks wall-clock at 2–3 engineers** (the serial projectile chain, not headcount, sets the floor).

**Start point for an engineer today: Milestone 0.** Ratify the three decisions (pooled bullets, port `RandGen`, extend `Distribution_Mode`), stand up `games/_common/` with `OWNERSHIP.md`, extract the bossfight free-entity base **and add the truncation counter**, author the renderer extensions (`fill_rect` + `draw_texture_screen_space` + `render_texture_tiled` + **per-axis scale**), wire the `distribution_mode` parser, then confirm `game_test.py`/`difference_viewer.py` run green against `coinrun` before touching game 1 (bigfish).

**Immediate blockers to clear:** (1) run the `miner` spike (no input analysis exists — also confirms miner's art); (2) ratify the **bullet-representation** fork (pooled recommended); (3) ratify the **RNG** decision (port `RandGen` recommended — it converts testing from seed-roulette to a golden oracle); (4) extend the **`Distribution_Mode`** enum; (5) lock the **`sub_steps`** convention (leaper=1, plunder=1, else 4) as a DoD assertion.