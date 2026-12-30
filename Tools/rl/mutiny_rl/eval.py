"""Evaluate a trained policy against the built-in heuristic opponent.

Example (from Tools/rl):
    python -m mutiny_rl.eval --ckpt runs/ppo_v2/policy.pt --games 200 --workers 10

Outcome convention (mu_winner):
    0 = Red wins, 1 = Blue wins, 2 = draw, 3 = stall loss at turn limit (both lose).
Stalemate guard: a game not finished within --max-steps decisions is counted as a draw.
"""

import argparse
import multiprocessing as mp

import numpy as np
import torch

from .env import MutinyEnv, WINNER_STALL_LOSS
from .net import make_policy

_ENV = None
_POLICY = None
_MAX_STEPS = 3000
_LEARNER_SIDE = 0
_MAP_ID = 0
_TEAM_SIZE = 3


def _init(ckpt_path, max_steps, learner_side, map_id=0, team_size=3):
    global _ENV, _POLICY, _MAX_STEPS, _LEARNER_SIDE, _MAP_ID, _TEAM_SIZE
    torch.set_num_threads(1)
    torch.set_grad_enabled(False)
    ck = torch.load(ckpt_path, map_location="cpu")
    _POLICY = make_policy(ck["arch"], ck["state_dict"], device="cpu")
    _ENV = MutinyEnv()
    _MAX_STEPS = max_steps
    _LEARNER_SIDE = learner_side
    _MAP_ID = map_id
    _TEAM_SIZE = team_size


def _play(seed):
    env = _ENV
    env.reset((seed % 3) if _MAP_ID < 0 else _MAP_ID, _TEAM_SIZE, seed)
    # default _LEARNER_SIDE == 0: policy plays Red, Blue is always the baseline (heuristic) AI
    learner = (seed % 2) if _LEARNER_SIDE == 2 else _LEARNER_SIDE
    total_r = 0.0
    steps = 0
    while not env.is_done() and steps < _MAX_STEPS:
        steps += 1
        if env.decision_team() == learner:
            feats = env.candidates()
            obs = env.obs(perspective=learner)
            a, _, _ = _POLICY.act(obs, feats, deterministic=True)
            if not env.apply(a):
                env.apply(env.heuristic_pick())
            total_r += env.reward(learner)
        else:
            env.apply(env.heuristic_pick())
            total_r += env.reward(learner)
    done = env.is_done()
    w = env.winner() if done else -1
    if not done:
        won = 0.5                      # hit --max-steps guard
    elif w == learner:
        won = 1.0
    elif w == 1 - learner:
        won = 0.0
    elif w == WINNER_STALL_LOSS:
        won = 0.0                      # 第 80 回合僵局判负：双方都算负
    else:
        won = 0.5                      # 真平局
    return (int(seed), int(learner), float(won), env.turn_number(), float(total_r),
            steps, int(done), int(w))


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--ckpt", type=str, required=True)
    p.add_argument("--games", type=int, default=200)
    p.add_argument("--seed-base", type=int, default=500000)
    p.add_argument("--workers", type=int, default=10)
    p.add_argument("--max-steps", type=int, default=4000,
                   help="decision steps before a game is counted as a draw (stalemate guard)")
    p.add_argument("--learner-side", type=str, default="red", choices=["red", "blue", "alternate"],
                   help="哪一方由策略控制（默认 red：红方=策略，蓝方=基线启发式 AI）")
    p.add_argument("--map", type=int, default=0, help="0=Docks 1=Archipelago 2=Flagship; -1 = 三张图轮流")
    p.add_argument("--team-size", type=int, default=3)
    args = p.parse_args()
    run(args.ckpt, args.games, args.seed_base, args.workers, args.max_steps, args.learner_side,
        args.map, args.team_size)


def run(ckpt_path, games=200, seed_base=500000, workers=10, max_steps=3000,
        learner_side="red", map_id=0, team_size=3, quiet=False):
    """Evaluate a checkpoint against the built-in heuristic baseline; returns a stats dict."""
    side = ({"red": 0, "blue": 1, "alternate": 2}[learner_side]
            if isinstance(learner_side, str) else learner_side)
    ctx = mp.get_context("spawn")
    seeds = [seed_base + i for i in range(games)]
    with ctx.Pool(workers, initializer=_init,
                  initargs=(ckpt_path, max_steps, side, map_id, team_size)) as pool:
        res = pool.map(_play, seeds)

    won = np.array([r[2] for r in res])
    sides = np.array([r[1] for r in res])
    turns = np.array([r[3] for r in res])
    done = np.array([r[6] for r in res])
    w = np.array([r[7] for r in res])
    stall = ((w == WINNER_STALL_LOSS)).sum()
    out = dict(games=len(res), win_rate=float(won.mean()), avg_turns=float(turns.mean()),
               finished=int(done.sum()), stall=int(stall),
               wins=int((won == 1).sum()), draws=float((won == 0.5).sum()),
               losses=float((won == 0).sum()))
    if not quiet:
        print("games: %d | win rate: %.3f | avg turns: %.1f | finished: %d/%d | stall-loss(turn limit): %d"
              % (len(res), won.mean(), turns.mean(), int(done.sum()), len(res), int(stall)))
        for sidx, name in ((0, "as Red"), (1, "as Blue")):
            m = sides == sidx
            if m.any():
                print("  %s: n=%d win=%.3f" % (name, int(m.sum()), won[m].mean()))
        print("  wins=%d draws=%.1f losses=%.1f (unfinished counted as draw: %d)"
              % (out["wins"], out["draws"], out["losses"], int((~done.astype(bool)).sum())))
    return out


if __name__ == "__main__":
    main()