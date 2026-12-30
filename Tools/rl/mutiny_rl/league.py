"""League training: the red policy and the blue policy play (and train) against each other.

Each round:
  1. red  trains K iterations vs the frozen blue checkpoint (`--opponent-ckpt`)
  2. blue trains K iterations vs the frozen (just updated) red checkpoint
  3. head-to-head duel + both checkpoints vs the heuristic baseline are recorded

    python -m mutiny_rl.league --rounds 3 --iters 30 --out runs/league
"""

import argparse
import csv
import os
import subprocess
import sys
import time

import torch

from . import duel, eval as eval_mod

TRAIN_KEYS = [
    "workers", "steps_per_worker", "minibatch", "epochs", "lr", "device",
    "anneal_frac", "max_steps", "save_every", "seed",
]


def _iter_of(path):
    try:
        return int(torch.load(path, map_location="cpu").get("iter", 0))
    except Exception:
        return 0


def _train(out_dir, resume_ckpt, target_iter, side, opponent_ckpt, hp):
    cmd = [
        sys.executable, "-m", "mutiny_rl.train",
        "--out", out_dir, "--resume", resume_ckpt, "--iters", str(target_iter),
        "--learner-side", side, "--opponent-ckpt", opponent_ckpt,
    ]
    for k, v in hp.items():
        cmd += ["--" + k.replace("_", "-"), str(v)]
    print("\n$ " + " ".join(cmd), flush=True)
    rc = subprocess.call(cmd)
    if rc != 0:
        raise SystemExit("train failed with code %d" % rc)
    return os.path.join(out_dir, "policy.pt")


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--red", default="runs/ppo_v4/policy.pt")
    p.add_argument("--blue", default="runs/ppo_v5_blue/policy.pt")
    p.add_argument("--rounds", type=int, default=3)
    p.add_argument("--iters", type=int, default=30, help="PPO iterations per side per round")
    p.add_argument("--games", type=int, default=200, help="games per duel / heuristic eval")
    p.add_argument("--seed-base", type=int, default=700000)
    p.add_argument("--workers", type=int, default=10)
    p.add_argument("--steps-per-worker", type=int, default=384)
    p.add_argument("--minibatch", type=int, default=1024)
    p.add_argument("--epochs", type=int, default=4)
    p.add_argument("--lr", type=float, default=3e-4)
    p.add_argument("--device", type=str, default="cuda")
    p.add_argument("--anneal-frac", type=float, default=0.3333)
    p.add_argument("--max-steps", type=int, default=3000)
    p.add_argument("--save-every", type=int, default=10)
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--out", type=str, default="runs/league")
    p.add_argument("--no-train", action="store_true", help="only duel the given checkpoints")
    args = p.parse_args()

    hp = dict(workers=args.workers, steps_per_worker=args.steps_per_worker,
              minibatch=args.minibatch, epochs=args.epochs, lr=args.lr, device=args.device,
              anneal_frac=args.anneal_frac, max_steps=args.max_steps,
              save_every=args.save_every, seed=args.seed)

    os.makedirs(args.out, exist_ok=True)
    csv_path = os.path.join(args.out, "league.csv")
    write_header = not os.path.exists(csv_path)

    red, blue = args.red, args.blue
    rows = []

    def record(round_idx, r, b, d, er, eb):
        row = dict(round=round_idx, red_ckpt=r, blue_ckpt=b,
                   red_wins=d["red"], blue_wins=d["blue"], draws=d["draw"], stall=d["stall"],
                   avg_turns="%.1f" % d["avg_turns"],
                   red_vs_heur="%.3f" % er["win_rate"], blue_vs_heur="%.3f" % eb["win_rate"])
        rows.append(row)
        with open(csv_path, "a", encoding="utf-8", newline="") as f:
            w = csv.DictWriter(f, fieldnames=list(row.keys()))
            if write_header:
                w.writeheader()
            w.writerow(row)

    if args.no_train:
        d = duel.run(red, blue, args.games, args.seed_base, args.workers, args.max_steps)
        record(0, red, blue, d, dict(win_rate=0), dict(win_rate=0))
        return

    t0 = time.time()
    for rnd in range(1, args.rounds + 1):
        print("\n=== league round %d/%d ===" % (rnd, args.rounds), flush=True)
        red_out = os.path.join(args.out, "red")
        blue_out = os.path.join(args.out, "blue")

        red = _train(red_out, red, _iter_of(red) + args.iters, "red", blue, hp)
        blue = _train(blue_out, blue, _iter_of(blue) + args.iters, "blue", red, hp)

        d = duel.run(red, blue, args.games, args.seed_base, args.workers, args.max_steps)
        er = eval_mod.run(red, args.games, 500000, args.workers, args.max_steps, "red")
        eb = eval_mod.run(blue, args.games, 500000, args.workers, args.max_steps, "blue")
        print("  round %d: red %.1f%% vs heuristic | blue %.1f%% vs heuristic"
              % (rnd, er["win_rate"] * 100, eb["win_rate"] * 100), flush=True)
        record(rnd, red, blue, d, er, eb)

    print("\n=== league summary (%.0fs) ===" % (time.time() - t0))
    for row in rows:
        print("  round %s: duel red %s : %s blue (draw %s, stall %s) | red %.0f%% / blue %.0f%% vs heuristic"
              % (row["round"], row["red_wins"], row["blue_wins"], row["draws"], row["stall"],
                 100 * float(row["red_vs_heur"]), 100 * float(row["blue_vs_heur"])))
    print("final red : %s" % red)
    print("final blue: %s" % blue)


if __name__ == "__main__":
    main()
