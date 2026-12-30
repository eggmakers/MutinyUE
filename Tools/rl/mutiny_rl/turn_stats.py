"""How many turns does a 10v10 (or any) game actually need to finish?

Runs matches with the stall judge switched off (mu_set_turn_limit(0)) and reports
the distribution of game lengths, so the turn limit can be chosen from data.

    python -m mutiny_rl.turn_stats --map 2 --team-size 10 --games 40
    python -m mutiny_rl.turn_stats --map 2 --team-size 10 --games 40 \
        --red runs/ppo_v7_red/policy.pt --blue runs/ppo_v11_blue/policy.pt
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
_MAX_STEPS = 40000
_MAP = 2
_TEAM = 10


def _init(red_ckpt, blue_ckpt, map_id, team_size, max_steps):
    global _ENV, _RED, _BLUE, _MAX_STEPS, _MAP, _TEAM
    torch.set_num_threads(1)
    torch.set_grad_enabled(False)
    _RED = _BLUE = None
    if red_ckpt:
        ck = torch.load(red_ckpt, map_location="cpu")
        _RED = make_policy(ck["arch"], ck["state_dict"], device="cpu").eval()
    if blue_ckpt:
        ck = torch.load(blue_ckpt, map_location="cpu")
        _BLUE = make_policy(ck["arch"], ck["state_dict"], device="cpu").eval()
    _ENV = MutinyEnv()
    _MAX_STEPS = max_steps
    _MAP = map_id
    _TEAM = team_size


def _play2(seed):
    """Single implementation of one ep: red/blue nets are optional (None = heuristic)."""
    env = _ENV
    env.reset(_MAP, _TEAM, seed)
    env.set_turn_limit(0)
    steps = 0
    while not env.is_done() and steps < _MAX_STEPS:
        team = env.decision_team()
        feats = env.candidates()
        if feats.shape[0] == 0:
            break
        net = _RED if team == 0 else _BLUE
        if net is None:
            a = env.heuristic_pick()
            env.apply(a)
        else:
            a, _, _ = net.act(env.obs(perspective=team), feats, deterministic=True)
            if not env.apply(a):
                env.apply(env.heuristic_pick())
        steps += 1
    return int(env.turn_number()), int(env.winner()), int(env.is_done()), steps


def run(label, red_ckpt, blue_ckpt, games, seed_base, workers, map_id, team_size, max_steps=40000):
    ctx = mp.get_context("spawn")
    seeds = [seed_base + i for i in range(games)]
    with ctx.Pool(workers, initializer=_init, initargs=(red_ckpt, blue_ckpt, map_id, team_size, max_steps)) as pool:
        res = pool.map(_play2, seeds)
    turns = np.array([r[0] for r in res], dtype=np.float64)
    winners = np.array([r[1] for r in res])
    done = np.array([r[2] for r in res])
    steps = np.array([r[3] for r in res])
    print("\n== %s ==" % label)
    print("  games=%d  finished=%d  (red=%d blue=%d draw/stall=%d)  max_steps_hit=%d"
          % (games, int(done.sum()), int((winners == 0).sum()), int((winners == 1).sum()),
             int(((winners == 2) | (winners == WINNER_STALL_LOSS)).sum()), int((steps >= max_steps).sum())))
    # only games that really produced a winner count towards "turns needed"
    decided = (winners == 0) | (winners == 1)
    d_turns = turns[decided]
    if len(d_turns):
        print("  winning games: %d, turns: min=%d  median=%d  p75=%d  p90=%d  p95=%d  max=%d"
              % (len(d_turns), int(d_turns.min()), int(np.percentile(d_turns, 50)),
                 int(np.percentile(d_turns, 75)), int(np.percentile(d_turns, 90)),
                 int(np.percentile(d_turns, 95)), int(d_turns.max())))
    print("  " + "  ".join("%d:%.0f%%" % (lim, 100.0 * float((d_turns <= lim).mean()) if len(d_turns) else 0.0)
                            for lim in (123, 200, 230, 300, 400, 500, 750, 1000, 1500)))
    print("    ^ 上行 = 在第 N 回合之前已分出胜负的对局占比（只统计真正出现胜负的对局）")
    return turns


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--games", type=int, default=40)
    ap.add_argument("--workers", type=int, default=10)
    ap.add_argument("--seed-base", type=int, default=930000)
    ap.add_argument("--map", type=int, default=2)
    ap.add_argument("--team-size", type=int, default=10)
    ap.add_argument("--red", default="")
    ap.add_argument("--blue", default="")
    ap.add_argument("--all", action="store_true",
                    help="run the 4 matchups: heuristic/heuristic, red-policy vs heur, heur vs blue-policy, policy vs policy")
    args = ap.parse_args()

    if args.all:
        r, b = args.red, args.blue
        run("heuristic vs heuristic", "", "", args.games, args.seed_base, args.workers, args.map, args.team_size)
        if r:
            run("%s (red) vs heuristic" % r, r, "", args.games, args.seed_base, args.workers, args.map, args.team_size)
        if b:
            run("heuristic vs %s (blue)" % b, "", b, args.games, args.seed_base, args.workers, args.map, args.team_size)
        if r and b:
            run("%s (red) vs %s (blue)" % (r, b), r, b, args.games, args.seed_base, args.workers, args.map, args.team_size)
        return

    label = "%s (red) vs %s (blue)" % (args.red or "heuristic", args.blue or "heuristic")
    run(label, args.red, args.blue, args.games, args.seed_base, args.workers, args.map, args.team_size)


if __name__ == "__main__":
    main()
