"""Round-robin + Elo ratings for a pool of trained checkpoints.

Every entry is declared with the side it plays (red / blue). Matches are played
between entries of opposite sides (red net vs blue net, both deterministic
argmax), then Elo ratings are fitted over the match results. Each entry is also
evaluated against the built-in heuristic baseline for reference.

    python -m mutiny_rl.elo \
        --red "v4=runs/ppo_v4/policy.pt,league_red=runs/league/red/policy.pt,v6_red=runs/ppo_v6_red/policy.pt" \
        --blue "v5=runs/ppo_v5_blue/policy.pt,league_blue=runs/league/blue/policy.pt,v6_blue=runs/ppo_v6_blue/policy.pt" \
        --games 100
"""

import argparse
import itertools

from . import duel, eval as eval_mod


def fit_elo(results, k=24.0, sweeps=300, base=1500.0):
    """results: list of (name_red, name_blue, red_wins, blue_wins, draws, games)."""
    names = sorted({r[0] for r in results} | {r[1] for r in results})
    rating = {n: base for n in names}
    for _ in range(sweeps):
        for nr, nb, rw, bw, dr, g in results:
            if g <= 0:
                continue
            score_r = (rw + 0.5 * dr) / float(g)
            exp_r = 1.0 / (1.0 + 10.0 ** ((rating[nb] - rating[nr]) / 400.0))
            delta = k * (score_r - exp_r)
            rating[nr] += delta
            rating[nb] -= delta
    # re-centre so the pool average stays at 1500
    mean = sum(rating.values()) / max(1, len(rating))
    return {n: v - mean + base for n, v in rating.items()}


def parse_pool(spec):
    out = []
    for item in [x.strip() for x in spec.split(",") if x.strip()]:
        name, _, path = item.partition("=")
        if not path:
            name, path = item, item
        out.append((name, path))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--red", default="", help="name=path,... 执红的候选")
    ap.add_argument("--blue", default="", help="name=path,... 执蓝的候选")
    ap.add_argument("--games", type=int, default=100, help="每对选手的对局数")
    ap.add_argument("--workers", type=int, default=10)
    ap.add_argument("--seed-base", type=int, default=800000)
    ap.add_argument("--max-steps", type=int, default=3000)
    ap.add_argument("--map", type=int, default=0)
    ap.add_argument("--team-size", type=int, default=3)
    args = ap.parse_args()

    reds = parse_pool(args.red)
    blues = parse_pool(args.blue)
    if not reds or not blues:
        raise SystemExit("need at least one --red and one --blue entry")

    results = []
    print("round robin: %d red x %d blue, %d games each" % (len(reds), len(blues), args.games), flush=True)
    for (rn, rp), (bn, bp) in itertools.product(reds, blues):
        d = duel.run(rp, bp, args.games, args.seed_base, args.workers, args.max_steps,
                     args.map, args.team_size, quiet=True)
        results.append((rn, bn, d["red"], d["blue"], d["draw"] + d["stall"], args.games))
        print("  %-12s (red) %3d : %-3d %-12s (blue)   draws/stall=%d  avg turns=%.1f"
              % (rn, d["red"], d["blue"], bn, d["draw"] + d["stall"], d["avg_turns"]), flush=True)

    rating = fit_elo(results)

    heur = {}
    for side, entries in (("red", reds), ("blue", blues)):
        for name, path in entries:
            r = eval_mod.run(path, args.games, 500000, args.workers, args.max_steps, side,
                             args.map, args.team_size, quiet=True)
            heur[name] = r["win_rate"]
            print("  vs heuristic: %-12s (%s) %.3f" % (name, side, r["win_rate"]), flush=True)

    print("\n=== Elo (bipartite red/blue pool; re-centred to 1500 avg) ===")
    for name, r in sorted(rating.items(), key=lambda kv: -kv[1]):
        side = "red" if any(n == name for n, _ in reds) else "blue"
        print("  %-14s %-4s  Elo %7.1f   vs heuristic %.3f" % (name, side, r, heur.get(name, 0.0)))


if __name__ == "__main__":
    main()
