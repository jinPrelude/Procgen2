## miner — medium — ~2.5–3.5 days — template: maze

- **genre:** Grid / tilemap dig-and-collect (Boulderdash / "Boulder Dash"-style), discrete single-tile movement.

- **original_loc:** 327 lines (`other_resources/procgen/procgen/src/games/miner.cpp`).

- **summary:** The agent (a green driving robot) digs through a grid of dirt to collect every blue gem (diamond), then reaches an exit window to finish the level. Dirt supports gems and stones; once dirt is dug away, unsupported gems and stones **fall straight down** and **roll off** rounded objects, and a *falling* stone or gem that lands on the agent's head crushes it (episode ends). The level is complete only when all gems are collected and the agent touches the exit.

- **core_mechanics:**
  - **Dig (tile mutation on move):** after the base step moves the agent, `game_step` reads the tile at the agent's new cell (`miner.cpp:257`). If it is `DIAMOND`, `+1` reward (`:259-261`); if it is `DIRT` or `DIAMOND`, the tile is set to `SPACE` (`:263-265`). Dirt and diamonds are *not* blocking, so the agent walks into them to dig/collect; boulders and the OOB wall *are* blocking (`is_blocked`, `:58-65`).
  - **Boulder push:** `handle_push` (`:232-245`) runs before the dig read. If the move is purely horizontal (`action_vx==1/-1`), the agent's own velocity is zero, there are ≥2 cells of room, the adjacent cell is a `BOULDER`, and the cell beyond it is `SPACE`, then the boulder is shoved one cell and the agent advances one cell. Only horizontal pushing; only single boulders (not stacks); only into empty space.
  - **Falling-object grid physics (the net-new mechanic)** — a single bottom-to-top sweep over every grid cell each step (`:271-303`). Update order and rules are exact below.
  - **Crush death:** a *moving* boulder/diamond directly above the agent's cell kills (`step_data.done = true`, `:291-292`). A *stationary* boulder above the agent is safe — you may stand under a resting stone; only one that is already in motion crushes.
  - **Gem quota + exit gate:** `diamonds_remaining` is recomputed every step by counting all `DIAMOND`/`MOVING_DIAMOND` cells (`:269-281, :305`). Touching the `EXIT` entity completes the level only when `diamonds_remaining == 0`, awarding the completion bonus (`handle_agent_collision`, `:76-82`).

  **Falling-object update order & rolling rules (precise):**
  - The grid is y-**up**: `idx = y*main_width + x`, so `below_idx = idx - main_width` (`:284`) is the cell one row lower in world-y. The sweep runs `idx = 0 … main_area-1`, i.e. **bottom row first, upward** — this is what limits objects to falling exactly one cell per step (a vacated cell below has already been visited), producing the visible fall.
  - For each cell holding `BOULDER|MOVING_BOULDER|DIAMOND|MOVING_DIAMOND` (`:283`), in priority order:
    1. **Fall straight down** (`:288-290`): if the cell below is `SPACE` **and** the agent is not in it → clear this cell, write `get_moving_type(obj)` (BOULDER→MOVING_BOULDER, DIAMOND→MOVING_DIAMOND) into the cell below. The object is now flagged "moving".
    2. **Crush** (`:291-292`): else if the agent occupies the cell below **and** this object `is_moving` → `done = true`. (A stationary object here falls through to rule 5 and simply rests.)
    3. **Roll left** (`:293-295`): else if the cell below `is_round` (a boulder/diamond, moving or not), `obj_x > 0`, and **both** the left cell (`idx-1`) and the below-left cell (`idx-main_width-1`) are *free* → clear this cell, write the **stationary** type into `idx-1`.
    4. **Roll right** (`:296-298`): else if below `is_round`, `obj_x < main_width-1`, and **both** the right cell (`idx+1`) and below-right cell (`idx-main_width+1`) are *free* → clear this cell, write the **stationary** type into `idx+1`.
    5. **Come to rest** (`:299-301`): else write the **stationary** type back into this cell (converts MOVING → stationary).
  - `is_free(idx)` = tile is `SPACE` **and** not the agent's cell (`:224-226`). `is_round(t)` = boulder or diamond, moving or not (`:228-230`). Rolling deposits a *stationary* object at the side, so it will only fall on the *next* step (natural one-cell cascade). Rolling requires the diagonal-below cell free as well, so the object rolls into a spot from which it can then fall.
  - Timing consequence (classic Boulderdash): a stone becomes `MOVING_*` the step it drops into the cell directly above the agent; the *following* step (if the agent hasn't moved away) rule 2 fires and crushes. Standing under a stone that has always been at rest is safe.

- **entities:**
  - **PLAYER / agent** — the green robot (`robot_greenDrive1.png`); the only mob. Discrete one-tile movement, `rx=ry=.5`, `grid_step=true`. Reflected sprite flips with horizontal facing (`:250-253`).
  - **DIRT (9)** — fills the whole board initially; diggable, non-blocking, supports objects above (does not fall).
  - **BOULDER / MOVING_BOULDER (1/3)** — stone (`elementStone007.png`); blocks the agent, falls, rolls, crushes. `MOVING_*` is the same object flagged in-motion; renders with the stationary texture (`image_for_type`, `:85-93`).
  - **DIAMOND / MOVING_DIAMOND (2/4)** — blue gem (`gemBlue.png`); collectible (non-blocking to the agent, +1), also falls/rolls/crushes like a boulder. Counts toward the quota.
  - **EXIT (6)** — a spawned **entity** (not a grid tile) placed at a cleared cell with `render_z = -1` so it draws behind everything (`window.png`, `:196-199`). Completing touch requires `diamonds_remaining==0`.
  - **OOB_WALL (10)** — the implicit out-of-bounds border returned by `get_obj` outside the grid (`out_of_bounds_object`); rendered `tile_bricksGrey.png`; blocks the agent and stops rolls/falls at edges.
  - **ENEMY (5)** — *defined but never spawned.* Constants, `will_reflect` (`:67-69`), `handle_agent_collision` death branch (`:74-75`), `choose_new_vel` (`:105-115`), and the per-step enemy-velocity randomizer (`:307-313`) all exist, but `game_reset` never calls `add_entity(...ENEMY...)`, and `asset_for_type` has no ENEMY case. **Vestigial in miner — do not port.**

- **level_generation:** Bespoke; **does not use `Maze_Generator`** (`game_reset`, `:132-200`).
  1. `grid_size = main_width*main_height` (set by base). `diamond_pct = 12/400`, `boulder_pct = 80/400` (`:143-144`); `num_diamonds = diamond_pct*grid_size`, `num_boulders = boulder_pct*grid_size` (`:146-147`). By mode: **easy 10×10** → 3 gems / 20 stones; **hard 20×20** → 12 gems / 80 stones; **memory 35×35** → 36 gems / 245 stones.
  2. `rand_gen.simple_choose(main_area, num_diamonds+num_boulders+1)` picks that many **distinct** cell indices (`:149`; `simple_choose` = rejection-sampled `randn` draws, no replacement). `obj_idxs[0]` is the agent cell; the next `num_diamonds` are gems; the rest are boulders (`:151-169`).
  3. Whole board filled with `DIRT` first (`:157-159`), then gems and boulders overwrite their chosen cells.
  4. Agent cell cleared to `SPACE` (`:173`); every `BOULDER` in the 3×3 around the agent is downgraded to `DIRT` so the agent isn't trapped/crushed at spawn (`:175-183`).
  5. **Exit placement:** from the dirt cells, keep those whose cell **above** (`cell + main_width`, i.e. higher world-y) is `DIRT` or the OOB wall (`:187-192`); `fassert` at least one exists (`:194`); pick one with `randn` (`:196`), clear it to `SPACE`, spawn the EXIT entity there (`:197-199`).
  - **RNG call order:** one `simple_choose` (many `randn`), then one `randn` for the exit. (Base `game_step` also draws `step_rand_int` each step; the unused enemy loop would draw `randn(6)` per enemy but there are none.)
  - **Y-flip note:** the original stores y-**up** and flips only at render (`get_screen_rect` uses `view_dim - y`, base `:800`). Procgen2's tilemap instead stores and flips with `map_height-1-y` at render/collision. The exit "cell above" test and the `below_idx = idx-main_width` gravity direction must be kept consistent with whichever convention the port stores in — get this wrong and gravity/exit-placement invert.

- **reward_structure:** `DIAMOND_REWARD = 1.0` but declared `const int` → effectively **+1 per gem** (`:9`, awarded at `:260`). `COMPLETION_BONUS = 10.0` → **+10 on exit** when the quota is met (`:8`, `:78`). **No penalties** (crush/enemy death just ends the episode with `done=true`; no negative reward). Per-level max reward = `num_diamonds*1 + 10` → **easy 13, hard 22, memory 46**.

- **action_semantics:** cenv exposes 15 discrete actions. Base decode (`basic-abstract-game.cpp:686-705`): `move_action = action % 9`; actions **9–14 are special actions forced to stand-still** (`move_action=4`) and miner defines no special behavior, so **9–14 are no-ops**. For `0–8`: `action_vx = move_action/3 - 1`, `action_vy = move_action%3 - 1` (a 3×3 grid). Miner's `set_action_xy` override (`:99-103`) zeroes `action_vy` whenever `action_vx != 0`, collapsing diagonals to horizontal. Net effect — effectively **4-directional + no-op**: 1/2 = left, 7/6 = right, 3 = down, 5 = up, 4 = stay, diagonals (0,2,6,8) → pure left/right, 9–14 → no-op. `grid_step=true` sets `agent->vx/vy` directly to ±1/0 → one tile per step. (Maze's `System_Agent::update` already implements this exact "horizontal wins, else vertical" discrete rule — direct reuse.)

- **special_rendering:**
  - **Backgrounds:** `platform_backgrounds` (`load_background_images`, `:38-40`) — one chosen per episode. (Note: maze uses `topdown_backgrounds`; miner must switch the background list.)
  - **Sprites:** player `misc_assets/robot_greenDrive1.png`; boulder `elementStone007.png`; diamond `gemBlue.png`; exit `misc_assets/window.png` (drawn behind, `render_z=-1`); dirt `misc_assets/dirt.png`; border wall `misc_assets/tile_bricksGrey.png`. `MOVING_*` variants reuse the stationary texture (`image_for_type`). Player sprite is horizontally flipped by facing.
  - **HUD:** **none.** There is no on-screen gem counter — `diamonds_remaining` is internal only. (No HUD primitive needed for parity; an optional counter would be a non-parity nicety.)
  - **Camera:** `center_agent` only in memory mode (`:140`); `visibility=8` (constructor). Base view logic (`basic-abstract-game.cpp:823-826`): centered → 8-tile agent-following view; not centered → `visibility = max(main_width,main_height)`, i.e. **full board** for easy(10)/hard(20). Maps cleanly onto Procgen2 maze's `visible_width`/`center_agent` scheme (full-board hard, 8-tile centered memory).

- **reusable_procgen2_systems (from the maze template, mostly as-is):**
  - **`System_Tilemap`** (`games/maze/tilemap.{h,cpp}`): `set/get/set_area`, column-major `tile_ids[y+x*map_height]`, `map_height-1-y` Y-flip render loop, per-`Tile_ID` texture table. This is the storage + render substrate for dirt/boulder/diamond — reuse the scaffold, replace the `Tile_ID` enum and `regenerate`.
  - **`System_Sprite_Render`** + `Component_Sprite`/`Component_Transform`/`Component_Animation` (`common_systems.*`, `common_components.h`): unchanged; used for the EXIT entity (negative-z, behind tiles) and the agent.
  - **`System_Goal`** + `Component_Goal` (collector idiom): reuse for the EXIT — same "touch a goal entity" pattern as maze's cheese, with the quota gate added.
  - **`System_Agent`** + `Component_Agent`: the discrete "horizontal-priority" one-tile move (`common_systems.cpp:88-101`) already matches miner's action semantics; walkability check and dig/push/crush logic layer on top.
  - **cenv scaffold** (globals, `cenv_make/reset/step/render/close`, transposed obs copy, SDL surfaces, background draw, camera), and the `Distribution_Mode` config path (`maze.cpp`) — reuse wholesale.
  - **Note:** `maze_generator.{h,cpp}` is **not** used by miner — drop it from the copied game's CMake sources.

- **new_systems_or_components_needed (the net-new work):**
  - **`System_Falling` (falling-object grid physics) — the only genuinely net-new mechanic among the 9 games.** A per-step system that owns the bottom-to-top sweep over `System_Tilemap`'s `tile_ids` and mutates them in place (rules 1–5 above). It must read the **agent's grid cell** (from the agent entity's transform) to implement the "space below is agent" and crush cases, and it must be able to set `step_data`/terminal on a crush. Fits the ECS/tilemap model as a Signature-`{0}` system (like `System_Tilemap`) that runs once per `cenv_step` **outside** the substep loop (miner runs `sub_steps=1` conceptually — one grid update per env step; assert `sub_steps==1` to avoid the ×N cascade bug). Concretely: extend `Tile_ID` to `{empty, dirt, boulder, diamond, boulder_moving, diamond_moving, wall}`; add helpers `is_round/is_moving/moving_type/stationary_type/is_free`; render `*_moving` with the stationary texture.
  - **Dig-on-move tile mutation:** in `System_Agent::update`, after the discrete move, if the entered tile is `dirt`/`diamond` set it to `empty` (and `+1` reward for a diamond). Requires a **walkability predicate** (empty/dirt/diamond/exit walkable; boulder/wall blocking) replacing maze's "empty only" check.
  - **Horizontal boulder push:** in the agent move step, port `handle_push` — shove a single boulder into empty space and co-advance the agent.
  - **Crush death + gem-quota exit gate:** crush handled inside `System_Falling`; the exit-touch win must be gated on a live gem count. Add a small **gem-counter** (recount `diamond`+`diamond_moving` tiles each step, mirroring `:269-305`) exposed to the goal/exit check; the exit completes and awards `+10` only at zero. Store the counter on a game-level singleton or the tilemap system (analogous to `diamonds_remaining`, which miner also serializes).
  - **Terminal/reward plumbing:** two done paths (crush, and win-on-exit-with-quota-met) and two reward sources (+1 gem, +10 completion) into cenv's `step_data`.
  - No new *rendering* primitives (no HUD, no per-axis scale, no tiling) and no projectile/free-entity machinery are required.

- **assets_status:** **All required sprites verified present** in `/Users/euijinjeong/Documents/workspace/Procgen2/assets/misc_assets/` (I `ls`-checked each file):
  - `robot_greenDrive1.png` (player) ✓
  - `elementStone007.png` (boulder/stone) ✓
  - `gemBlue.png` (diamond/gem) ✓
  - `window.png` (exit) ✓
  - `dirt.png` (dirt) ✓
  - `tile_bricksGrey.png` (OOB/border wall) ✓
  These are exactly the six paths `asset_for_type` requests (`miner.cpp:42-56`), same relative names as the original — pure transcription, **nothing missing**. **Backgrounds:** miner uses `platform_backgrounds`; `/assets/platform_backgrounds/` holds **37 files**, matching the **37** `platform_backgrounds/…png` entries in the original `src/resources.cpp` (verified counts) — the full group is present; just transcribe the list into a `background_names` vector (maze currently points at `topdown_backgrounds`). **No enemy sprite needed** (enemies never spawn). **Verified vs inferred:** sprite existence and background count/parity were *verified* by directory listing and grep against the original `resources.cpp`; visual suitability (exact art matching the original look) is *inferred* from identical filenames. This corrects the roadmap's provisional "assets inferred, unverified" note for miner — **art risk is now near-zero.**

- **difficulty:** **medium.** Rationale: the *scaffolding* is a near-free reuse of the maze template (grid tilemap, discrete horizontal-priority movement, goal-collector, cenv scaffold, camera modes, distribution modes — all already match). The medium rating comes entirely from the **one net-new subsystem**, `System_Falling`: the bottom-up sweep, the moving/stationary tile duality, the two rolling directions with their diagonal-free preconditions, and the "only a *moving* object crushes" timing are individually simple but collectively subtle and easy to get wrong (off-by-one on `below_idx`, wrong sweep direction, rolling into occupied cells, crushing under resting stones). Solvability of the gem-quota-plus-reachable-exit is a real but bounded concern. Not "hard" — there is no projectile/free-entity/HUD/parallax machinery.

- **estimated_effort_days:** **~2.5–3.5 days** (spike-refined; roadmap provisional was ~3 d). Copy/scaffold ~0.5 d; bespoke generator + dig/push ~0.5 d; `System_Falling` + crush + gem-quota exit ~1–1.5 d (the bulk); CMake/root wiring + solvability sweep + forced-scenario tests ~0.5–1 d.

- **key_risks:**
  - **Falling-physics update order.** Must sweep **bottom-to-top** so objects fall exactly one cell/step; reversing it makes stones teleport down a whole column or stutter. Keep the moving-flag transitions exact (fall→`MOVING_*`; roll/rest→stationary), or the crush-timing and animation both break.
  - **Boulder rolling.** Both diagonal-below **and** the side cell must be free (`is_free` = SPACE *and* not the agent's cell); left is tried before right. Missing the diagonal check lets stones roll into walls/agents or clip.
  - **Crush semantics.** Only `is_moving` objects crush; a stationary stone above the agent must be safe (rule 2 vs rule 5). Getting this wrong makes the game unfairly lethal or removes the core threat.
  - **Solvability.** Every gem must be reachable and the exit attainable after the quota — the original leans on the 3×3 spawn-clear + exit-above-is-solid heuristic (`:175-192`), not a full reachability proof; still, boulders can bury gems or seal the exit. Run an automated reachability/solvability sweep across seeds and modes (acceptance gate).
  - **Y-flip.** `below_idx = idx - main_width` (gravity toward lower world-y) and the exit "cell above" test must agree with Procgen2's `map_height-1-y` storage/flip. A sign error silently inverts gravity or spawns exits under falling columns.
  - **Sub-step timing.** Grid physics must run **once per `cenv_step`** (assert `sub_steps==1`); running it inside a multi-substep loop multiplies fall/roll speed.
  - **`diamonds_remaining` recount** must happen every step (gems can be crushed/relocated but not destroyed) so the exit gate is accurate.

- **task_breakdown (ordered):**
  1. **Copy the maze template** into `games/miner/`; drop `maze_generator.{h,cpp}` from sources; rename target to `Miner`; add the game to root `CMakeLists.txt`.
  2. **Redefine `Tile_ID`** → `{empty, dirt, boulder, diamond, boulder_moving, diamond_moving, wall}`; load the six textures (dirt/boulder/gem/wall + player/exit); switch `background_names` to the 37-file `platform_backgrounds` list.
  3. **Bespoke `System_Tilemap::regenerate`** (replace maze gen): fill dirt, `simple_choose`/RNG-select distinct agent+gem+boulder cells, clear agent cell, downgrade 3×3 boulders→dirt, pick an exit cell (above-is-solid rule) and spawn the EXIT entity (`Component_Goal`, negative z). Set world dims per mode (10/20/35) and `center_agent` in memory mode.
  4. **Dig-on-move tile mutation** in `System_Agent`: add the walkability predicate (empty/dirt/diamond/exit walkable), and on entering dirt/diamond set the tile empty (+1 reward for a gem).
  5. **`System_Falling`** (net-new): implement the bottom-to-top sweep with fall / crush / roll-left / roll-right / rest rules, moving/stationary tile duality, and `is_round/is_free/is_moving` helpers; read the agent's grid cell; run once per env step (`sub_steps==1` assert).
  6. **Crush death** wired from `System_Falling` into the terminal path.
  7. **Gem quota + exit gate:** per-step recount of `diamond`+`diamond_moving`; make the exit-touch completion (via `System_Goal`) fire (+10, done) only when the count is zero.
  8. **Boulder push** (horizontal single-boulder shove into empty space).
  9. **cenv reward/terminal plumbing** (+1 gem, +10 completion, crush-done).
  10. **CMake wiring + smoke test** (`cenv/test_env.py`, `game_test.py` obs-shape/determinism/leak asserts).
  11. **Solvability sweep + forced-scenario tests:** drop-a-boulder-on-the-agent crush, roll-left/right, dig-collect-all-then-exit, push-into-space — deterministic acceptance gates across seeds and all three modes.
