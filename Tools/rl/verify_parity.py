"""Cross-check the game-side C++ RL inference against the training policy.

Runs the same decision loop as `Mutiny.Sim.RlPolicyParity` (Red = trained policy
argmax, Blue = heuristic baseline) through the headless DLL + PyTorch and prints
the identical PARITY / PARITY_RESULT trace lines, so the two outputs can be diffed:

    python verify_parity.py > parity_py.txt
    # then, from the UE side:
    UnrealEditor-Cmd.exe ... -ExecCmds="Automation RunTests Mutiny.Sim.RlPolicyParity; Quit" -log -stdout > parity_ue.txt
    # grep PARITY parity_ue.txt | diff - parity_py.txt
"""

import argparse

import numpy as np
import torch

from mutiny_rl.env import MutinyEnv
from mutiny_rl.net import make_policy

SEEDS = [7, 11, 23, 101, 202, 303, 404, 505]
MAX_STEPS = 3000


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ckpt", default="runs/ppo_v4/policy.pt")
    ap.add_argument("--side", default="red", choices=["red", "blue"],
                    help="learner side: red = policy plays Red (vs heuristic Blue), blue = policy plays Blue")
    ap.add_argument("--trace-steps", type=int, default=40)
    args = ap.parse_args()
    learner = 0 if args.side == "red" else 1
    tag = "PARITY" if args.side == "red" else "PARITYB"

    torch.set_num_threads(1)
    torch.set_grad_enabled(False)
    ck = torch.load(args.ckpt, map_location="cpu")
    policy = make_policy(ck["arch"], ck["state_dict"], device="cpu")
    env = MutinyEnv()

    wins = 0
    for seed in SEEDS:
        env.reset(0, 3, seed)
        step = 0
        while not env.is_done() and step < MAX_STEPS:
            dec = env.decision_type()
            team = env.decision_team()
            feats = env.candidates()
            n = feats.shape[0]
            if n == 0:
                break
            if team == learner:
                obs = env.obs(perspective=learner)
                a, _, _ = policy.act(obs, feats, deterministic=True)
            else:
                a = env.heuristic_pick()

            # candidate_info() must be read before apply(): applying invalidates the candidate list.
            if step < args.trace_steps:
                info = env.candidate_info(a)
                print(tag + " seed=%d step=%d dec=%d team=%d ncand=%d idx=%d weapon=%d actor=%d target=%d "
                      "end=%d noop=%d mode=%d vx=%d vy=%d px=%d py=%d param=%d" % (
                          seed, step, dec, team, n, a, info["weapon"], info["actor"], info["target"],
                          int(info["is_end"]), int(info["is_noop"]), int(info["is_mode_switch"]),
                          info["vel"][0], info["vel"][1], info["pos"][0], info["pos"][1],
                          int(round(info["param"] * 1000))))

            if not env.apply(a):
                a2 = env.heuristic_pick()
                env.apply(a2)
            step += 1

        w = env.winner() if env.is_done() else -1
        print(tag + "_RESULT seed=%d done=%d winner=%d turns=%d steps=%d" % (
            seed, int(env.is_done()), w, env.turn_number(), step))
        if env.is_done() and w == learner:
            wins += 1

    print("# wins %d/%d (side=%s)" % (wins, len(SEEDS), args.side))


if __name__ == "__main__":
    main()
