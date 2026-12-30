"""Placement quality report: how tightly does a policy pack its own pirates?

Plays N episodes, stops right after the placement phase (at the first battle
decision) and measures the learner's formation:

    tight_pairs  : number of own pirate pairs closer than 200 px (=one enemy
                   blast of dynamite/anchor/parachute scale can hit both)
    vuln         : sum over pairs of (200 - d) / 200   (the reward-v5 metric)
    min_dist     : closest pair distance
    nn_dist      : mean nearest-neighbour distance

    python -m mutiny_rl.placement_report --ckpt runs/ppo_v8_blue/policy.pt --side blue --map 2 --team-size 10
"""

import argparse

import numpy as np
import torch

from .env import MutinyEnv
from .net import make_policy

CLUSTER_R = 200.0


def formation_metrics(env, team):
    n = env.lib.mu_num_pirates() if hasattr(env.lib, "mu_num_pirates") else 0
    return n


def format_metrics(positions):
    n = len(positions)
    if n < 2:
        return dict(tight=0, vuln=0.0, min_dist=0.0, nn=0.0, n=n)
    tight = 0
    vuln = 0.0
    dmin = 1e9
    nn_sum = 0.0
    for i in range(n):
        best = 1e9
        for j in range(n):
            if i == j:
                continue
            d = float(np.hypot(positions[i][0] - positions[j][0], positions[i][1] - positions[j][1]))
            best = min(best, d)
            if j > i:
                dmin = min(dmin, d)
                if d < CLUSTER_R:
                    tight += 1
                    vuln += (CLUSTER_R - d) / CLUSTER_R
        nn_sum += best
    return dict(tight=tight, vuln=vuln, min_dist=dmin, nn=nn_sum / n, n=n)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--ckpt", default="", help="policy checkpoint; empty = heuristic baseline")
    p.add_argument("--side", default="red", choices=["red", "blue"])
    p.add_argument("--games", type=int, default=20)
    p.add_argument("--map", type=int, default=2)
    p.add_argument("--team-size", type=int, default=10)
    p.add_argument("--seed-base", type=int, default=910000)
    args = p.parse_args()

    torch.set_num_threads(1)
    torch.set_grad_enabled(False)
    policy = None
    if args.ckpt:
        ck = torch.load(args.ckpt, map_location="cpu")
        policy = make_policy(ck["arch"], ck["state_dict"], device="cpu").eval()
    learner = 0 if args.side == "red" else 1

    env = MutinyEnv()
    rows = []
    for g in range(args.games):
        env.reset(args.map, args.team_size, args.seed_base + g)
        # play only the placement phase
        guard = 0
        while not env.is_done() and guard < 500:
            guard += 1
            team = env.decision_team()
            if team == learner and policy is not None:
                feats = env.candidates()
                if feats.shape[0] == 0:
                    break
                a, _, _ = policy.act(env.obs(perspective=team), feats, deterministic=True)
            else:
                a = env.heuristic_pick()
            if not env.apply(a):
                env.apply(env.heuristic_pick())
            if env.phase() != 0:  # left the placement phase
                break
        pos = env.team_positions(learner)
        rows.append(format_metrics(pos))

    def mean(key):
        return float(np.mean([r[key] for r in rows]))

    print("placement report: %s side=%s map=%d team=%d games=%d" % (
        args.ckpt or "heuristic", args.side, args.map, args.team_size, args.games))
    print("  pirates placed : %.1f" % mean("n"))
    print("  tight pairs <200px: %.2f  (vuln=%.2f)" % (mean("tight"), mean("vuln")))
    print("  min pair dist  : %.1f px" % mean("min_dist"))
    print("  mean nn dist   : %.1f px" % mean("nn"))


if __name__ == "__main__":
    main()
