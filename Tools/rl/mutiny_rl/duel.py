"""Head-to-head match between two trained policies (red policy vs blue policy).

Both sides play deterministically (argmax). Useful to compare the final red
checkpoint against the final blue checkpoint, and to track league rounds.

    python -m mutiny_rl.duel --red runs/ppo_v4/policy.pt --blue runs/ppo_v5_blue/policy.pt --games 200
"""

import argparse
import multiprocessing as mp

import numpy as np
import torch

from .env import MutinyEnv, WINNER_STALL_LOSS
from .net import make_policy

_ENV = None
_RED = None
_BLUE = None
_MAX_STEPS = 3000
_MAP_ID = 0
_TEAM_SIZE = 3


def _init(red_ckpt, blue_ckpt, max_steps, map_id=0, team_size=3):
    global _ENV, _RED, _BLUE, _MAX_STEPS, _MAP_ID, _TEAM_SIZE
    torch.set_num_threads(1)
    torch.set_grad_enabled(False)
    rk = torch.load(red_ckpt, map_location="cpu")
    bk = torch.load(blue_ckpt, map_location="cpu")
    _RED = make_policy(rk["arch"], rk["state_dict"], device="cpu").eval()
    _BLUE = make_policy(bk["arch"], bk["state_dict"], device="cpu").eval()
    _ENV = MutinyEnv()
    _MAX_STEPS = max_steps
    _MAP_ID = map_id
    _TEAM_SIZE = team_size


def _play(seed):
    env = _ENV
    env.reset((seed % 3) if _MAP_ID < 0 else _MAP_ID, _TEAM_SIZE, seed)
    steps = 0
    while not env.is_done() and steps < _MAX_STEPS:
        team = env.decision_team()
        feats = env.candidates()
        if feats.shape[0] == 0:
            break
        net = _RED if team == 0 else _BLUE
        a, _, _ = net.act(env.obs(perspective=team), feats, deterministic=True)
        if not env.apply(a):
            env.apply(env.heuristic_pick())
        steps += 1
    done = env.is_done()
    w = env.winner() if done else -1
    return int(seed), int(w), int(env.turn_number()), steps, int(done)


def run(red_ckpt, blue_ckpt, games=200, seed_base=700000, workers=10, max_steps=3000,
        map_id=0, team_size=3, quiet=False):
    ctx = mp.get_context("spawn")
    seeds = [seed_base + i for i in range(games)]
    with ctx.Pool(workers, initializer=_init,
                  initargs=(red_ckpt, blue_ckpt, max_steps, map_id, team_size)) as pool:
        res = pool.map(_play, seeds)

    w = np.array([r[1] for r in res])
    turns = np.array([r[2] for r in res])
    done = np.array([r[4] for r in res])
    red = int((w == 0).sum())
    blue = int((w == 1).sum())
    draw = int((w == 2).sum()) + int((~done.astype(bool)).sum())
    stall = int((w == WINNER_STALL_LOSS).sum())
    out = dict(games=games, red=red, blue=blue, draw=draw, stall=stall,
               red_rate=red / float(games), blue_rate=blue / float(games),
               avg_turns=float(turns.mean()))
    if not quiet:
        print("duel: %s (red) vs %s (blue)" % (red_ckpt, blue_ckpt))
        print("  games=%d | red wins=%d (%.3f) | blue wins=%d (%.3f) | draws=%d | stall-loss=%d | avg turns=%.1f"
              % (games, red, out["red_rate"], blue, out["blue_rate"], out["draw"], stall, out["avg_turns"]))
    return out


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--red", default="runs/ppo_v4/policy.pt")
    p.add_argument("--blue", default="runs/ppo_v5_blue/policy.pt")
    p.add_argument("--games", type=int, default=200)
    p.add_argument("--seed-base", type=int, default=700000)
    p.add_argument("--workers", type=int, default=10)
    p.add_argument("--max-steps", type=int, default=4000)
    p.add_argument("--map", type=int, default=0, help="0=Docks 1=Archipelago 2=Flagship; -1 = 三张图轮流")
    p.add_argument("--team-size", type=int, default=3)
    args = p.parse_args()
    run(args.red, args.blue, args.games, args.seed_base, args.workers, args.max_steps,
        args.map, args.team_size)


if __name__ == "__main__":
    main()
