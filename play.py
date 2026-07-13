#!/usr/bin/env python3
"""
Procgen2 human play script.

Play any of the built Procgen2 games directly with the keyboard through a
pygame window. The C++ game libraries render to an in-memory buffer (SDL3);
pygame (SDL2) is only used here to open a window, show that buffer, and read
the keyboard.

Usage:
    conda activate procgen
    python play.py                 # defaults to coinrun
    python play.py --game maze
    python play.py --game bossfight --size 768 --fps 15

Controls (shown on screen too):
    Arrow keys / WASD  move  (Up / W = jump in platformers)
    Space              fire / special action  (shooter games)
    R                  reset the level
    O                  toggle the 64x64 agent observation view
    1..9, 0            switch game
    Q / Esc            quit

All Procgen2 games use the standard 15-action Procgen layout. Movement maps to
a 3x3 grid (horizontal x vertical); action 9 is the special "fire" action.
"""

import argparse
import os
import sys

import numpy as np

# --- Make the script runnable from anywhere ---------------------------------
# Asset paths inside the C++ libs are relative to the repo root ("assets/..."),
# and the `cenv` package lives at the repo root, so anchor both here.
REPO_ROOT = os.path.dirname(os.path.abspath(__file__))
os.chdir(REPO_ROOT)
if REPO_ROOT not in sys.path:
    sys.path.insert(0, REPO_ROOT)

import pygame  # noqa: E402  (imported after sys.path setup)
import pygame.surfarray  # noqa: E402
from cenv.cenv import CEnv  # noqa: E402

# --- Games ------------------------------------------------------------------
# name -> shared-library basename (without platform extension)
GAMES = {
    "coinrun": "CoinRun",
    "climber": "Climber",
    "jumper": "Jumper",
    "maze": "Maze",
    "chaser": "Chaser",
    "caveflyer": "CaveFlyer",
    "bossfight": "BossFight",
    "bigfish": "BigFish",
    "heist": "Heist",
    "miner": "Miner",
    "dodgeball": "Dodgeball",
    "plunder": "Plunder",
    "fruitbot": "FruitBot",
    "ninja": "Ninja",
    "leaper": "Leaper",
    "starpilot": "StarPilot",
}
# index 0..9 map to number keys 1..9,0; any game past the 10th is CLI-only
# (--game <name>) since there are no more number keys to bind.
GAME_ORDER = list(GAMES.keys())


def _lib_ext() -> str:
    if sys.platform == "darwin":
        return ".dylib"
    if sys.platform.startswith("win"):
        return ".dll"
    return ".so"


def lib_path(game: str) -> str:
    return os.path.join("build", "games", game, f"lib{GAMES[game]}{_lib_ext()}")


# --- Action mapping ---------------------------------------------------------
# Standard Procgen 15-action space. Movement is a 3x3 grid:
#            v=down(-1)  v=none(0)  v=up(+1)
#   h=left    0           1          2
#   h=none    3           4          5   (4 = no-op)
#   h=right   6           7          8
# => action = (h+1)*3 + (v+1)
# Action 9 is the special/"fire" action used by shooter-style games.
FIRE_ACTION = 9


def compute_action(keys) -> int:
    if keys[pygame.K_SPACE]:
        return FIRE_ACTION

    left = keys[pygame.K_LEFT] or keys[pygame.K_a]
    right = keys[pygame.K_RIGHT] or keys[pygame.K_d]
    up = keys[pygame.K_UP] or keys[pygame.K_w]
    down = keys[pygame.K_DOWN] or keys[pygame.K_s]

    h = (1 if right else 0) - (1 if left else 0)
    v = (1 if up else 0) - (1 if down else 0)
    return (h + 1) * 3 + (v + 1)


# --- Environment wrapper ----------------------------------------------------
def make_env(game: str, size: int) -> CEnv:
    path = lib_path(game)
    if not os.path.exists(path):
        raise FileNotFoundError(
            f"'{path}' not found. Build the games first (see build_games.sh)."
        )
    return CEnv(path, options={"width": size, "height": size})


def frame_to_surface(frame: np.ndarray) -> pygame.Surface:
    # frame is (H, W, 3); pygame wants (W, H, 3)
    return pygame.surfarray.make_surface(np.swapaxes(frame, 0, 1))


def main():
    parser = argparse.ArgumentParser(description="Play Procgen2 games with the keyboard.")
    parser.add_argument("--game", default="coinrun", choices=list(GAMES.keys()))
    parser.add_argument("--size", type=int, default=512, help="render/window size in px")
    parser.add_argument("--fps", type=int, default=15, help="steps per second")
    args = parser.parse_args()

    banner = f"""
Procgen2 플레이  —  게임: {args.game}
--------------------------------------------------
  이동      : 방향키 / WASD   (Up·W = 점프)
  발사/특수 : Space            (슈팅 게임)
  리셋      : R
  관찰뷰    : O   (에이전트가 보는 64x64 화면 토글)
  게임 전환 : 1~9,0  {list(enumerate(GAME_ORDER, 1))}
  종료      : Q / Esc
--------------------------------------------------
"""
    print(banner)

    pygame.init()
    pygame.display.set_caption(f"Procgen2 — {args.game}")
    screen = pygame.display.set_mode((args.size, args.size))
    clock = pygame.time.Clock()
    font = pygame.font.SysFont("menlo,consolas,monospace", 16)
    big_font = pygame.font.SysFont("menlo,consolas,monospace", 40, bold=True)

    game = args.game
    env = make_env(game, args.size)
    obs, info = env.reset()

    show_obs = False
    ep_reward = 0.0
    ep_steps = 0
    episodes = 0
    last_result = ""          # "SUCCESS" / "DONE"
    result_timer = 0          # frames to keep the banner up
    prev_keys = pygame.key.get_pressed()

    def hud_lines():
        return [
            f"{game}   fps:{clock.get_fps():4.1f}",
            f"episode:{episodes}  step:{ep_steps}  reward:{ep_reward:.1f}",
            "arrows/WASD move  Space fire  R reset  O obs  1-9,0 game  Q quit",
        ]

    running = True
    while running:
        # ---- input events (edge-triggered keys) ----
        for event in pygame.event.get():
            if event.type == pygame.QUIT:
                running = False
            elif event.type == pygame.KEYDOWN:
                if event.key in (pygame.K_q, pygame.K_ESCAPE):
                    running = False
                elif event.key == pygame.K_o:
                    show_obs = not show_obs
                elif event.key == pygame.K_r:
                    obs, info = env.reset()
                    ep_reward, ep_steps = 0.0, 0
                elif pygame.K_1 <= event.key <= pygame.K_9 or event.key == pygame.K_0:
                    idx = 9 if event.key == pygame.K_0 else event.key - pygame.K_1
                    if idx >= len(GAME_ORDER):
                        continue
                    new_game = GAME_ORDER[idx]
                    if new_game != game:
                        env.close()
                        game = new_game
                        pygame.display.set_caption(f"Procgen2 — {game}")
                        env = make_env(game, args.size)
                        obs, info = env.reset()
                        ep_reward, ep_steps, episodes = 0.0, 0, 0
                        last_result, result_timer = "", 0

        if not running:
            break

        # ---- step the environment ----
        keys = pygame.key.get_pressed()
        action = compute_action(keys)
        obs, reward, terminated, truncated, info = env.step(action)
        ep_reward += reward
        ep_steps += 1

        if terminated or truncated:
            last_result = "SUCCESS" if ep_reward > 0 else "DONE"
            result_timer = args.fps  # ~1 second
            episodes += 1
            obs, info = env.reset()
            ep_reward, ep_steps = 0.0, 0

        # ---- draw ----
        if show_obs:
            img = obs["screen"].reshape((64, 64, 3)).astype(np.uint8)
            surf = frame_to_surface(img)
            surf = pygame.transform.scale(surf, (args.size, args.size))
        else:
            surf = frame_to_surface(env.render())
        screen.blit(surf, (0, 0))

        # HUD
        y = 6
        for line in hud_lines():
            shadow = font.render(line, True, (0, 0, 0))
            text = font.render(line, True, (255, 255, 255))
            screen.blit(shadow, (9, y + 1))
            screen.blit(text, (8, y))
            y += 20
        if show_obs:
            tag = font.render("OBS VIEW (64x64)", True, (255, 230, 90))
            screen.blit(tag, (8, args.size - 24))

        # transient result banner
        if result_timer > 0:
            color = (90, 230, 120) if last_result == "SUCCESS" else (240, 200, 90)
            msg = big_font.render(last_result, True, color)
            rect = msg.get_rect(center=(args.size // 2, args.size // 2))
            screen.blit(msg, rect)
            result_timer -= 1

        pygame.display.flip()
        clock.tick(args.fps)
        prev_keys = keys

    env.close()
    pygame.quit()


if __name__ == "__main__":
    main()
