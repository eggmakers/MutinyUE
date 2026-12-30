"""PPO training entry point for MutinyUE.

Examples (from Tools/rl):
    python -m mutiny_rl.train --iters 50 --workers 10 --steps-per-worker 256 --device cuda
    python -m mutiny_rl.train --out runs/ppo_v2 --iters 150 --resume auto   # 关闭后继续训练

Resume semantics
----------------
* 每轮迭代都会原子写入 ``<out>/policy.pt``（含 ``iter`` / ``total_steps`` / ``arch``），
  所以无论 Ctrl+C、关窗口还是杀进程，重启时最多只丢当前这一轮。
* ``--resume auto`` 会自动读取 ``<out>/policy.pt`` 并从下一轮继续（迭代编号、日志、采样种子
  都接着往下走，不会从头开始）。
* ``--resume <path>`` 可指定任意 checkpoint 文件；``--iters`` 始终表示"训练到第 N 轮"（全局编号）。
* 收到 Ctrl+C / SIGTERM 时先保存再退出。
"""

import argparse
import json
import os
import signal
import sys
import time

import numpy as np
import torch

from .net import CandidatePolicy, make_policy
from .ppo import build_batch, ppo_update
from .vec_env import RolloutPool
from .env import NUM_FEATURES, OBS_DIM

LOG_HEADER = (
    "iter,learner_steps,episodes,win_rate,avg_return,avg_turns,"
    "policy_loss,value_loss,entropy,approx_kl,sec,steps_per_sec\n"
)


def parse_args():
    p = argparse.ArgumentParser()
    p.add_argument("--iters", type=int, default=50,
                   help="train until this global iteration number (inclusive)")
    p.add_argument("--workers", type=int, default=10)
    p.add_argument("--steps-per-worker", type=int, default=256,
                   help="learner decision steps collected per worker per iteration")
    p.add_argument("--epochs", type=int, default=4)
    p.add_argument("--minibatch", type=int, default=512)
    p.add_argument("--lr", type=float, default=3e-4)
    p.add_argument("--lr-fixed", action="store_true",
                   help="常定学习率（不按 frac 衰减），用于已训练模型的细调")
    p.add_argument("--gamma", type=float, default=0.995)
    p.add_argument("--lam", type=float, default=0.95)
    p.add_argument("--clip", type=float, default=0.2)
    p.add_argument("--ent-coef", type=float, default=0.01)
    p.add_argument("--vf-coef", type=float, default=0.5)
    p.add_argument("--max-grad-norm", type=float, default=0.5)
    p.add_argument("--map", type=int, default=0)
    p.add_argument("--team-size", type=int, default=3)
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--out", type=str, default="runs/ppo_v1")
    p.add_argument("--device", type=str, default="cuda" if torch.cuda.is_available() else "cpu")
    p.add_argument("--save-every", type=int, default=10)
    p.add_argument("--max-steps", type=int, default=4000,
                   help="decision steps per episode before truncating as a draw (stalemate guard)")
    p.add_argument("--event-scale", type=float, default=1.0 / 3.0,
                   help="reward v4: scale for event terms (damage/kills/chests/weapon-use...); default 1/3")
    p.add_argument("--phi-scale", type=float, default=0.5,
                   help="reward v4: scale for potential shaping; default 1/2")
    p.add_argument("--anneal-frac", type=float, default=1.0 / 3.0,
                   help="last fraction of iterations trained with event/phi scales = 0 (pure win/loss + turn penalty); 0 = off")
    p.add_argument("--resume", type=str, default="",
                   help="'' = fresh run; 'auto' = <out>/policy.pt; or an explicit .pt path")
    p.add_argument("--opponent", type=str, default="heuristic", choices=["heuristic", "random"])
    p.add_argument("--opponent-ckpt", type=str, default="",
                   help="对手用另一个训练好的策略（.pt），默认对手是内置启发式基线；"
                        "用于让两个 AI 互相对战训练（见 league.py）")
    p.add_argument("--opponent-pool", type=str, default="",
                   help="对手池：逗号分隔的清单，每项是 heuristic / random / 一个 .pt 路径；"
                        "每局轮流抽一个当对手（例：heuristic,runs/ppo_v4/policy.pt）")
    p.add_argument("--learner-side", type=str, default="red", choices=["red", "blue", "alternate"],
                   help="哪一方由策略控制：red=策略执红、蓝方为基线启发式 AI（默认）; "
                        "blue=策略执蓝; alternate=每局红蓝交替（旧行为）")
    p.add_argument("--reward-flags", type=int, default=3,
                   help="reward v6 消融开关：bit0 = AOE 多杀/木箱挡弹奖励，bit1 = 掩体暴露惩罚（默认 3 = 全开）")
    return p.parse_args()


def atomic_torch_save(obj, path):
    tmp = path + ".tmp"
    torch.save(obj, tmp)
    os.replace(tmp, path)


def resolve_resume_path(args_str, out_dir):
    if not args_str:
        return ""
    if args_str == "auto":
        cand = os.path.join(out_dir, "policy.pt")
        if os.path.exists(cand):
            return cand
        best, best_it = "", -1
        for name in os.listdir(out_dir) if os.path.isdir(out_dir) else []:
            if name.startswith("policy_it") and name.endswith(".pt"):
                try:
                    it = int(name[len("policy_it"):-3])
                except ValueError:
                    continue
                if it > best_it:
                    best, best_it = os.path.join(out_dir, name), it
        return best
    return args_str


def main():
    args = parse_args()
    os.makedirs(args.out, exist_ok=True)

    resume_path = resolve_resume_path(args.resume, args.out)
    ckpt = None
    if resume_path:
        if not os.path.exists(resume_path):
            print("resume checkpoint not found: %s" % resume_path, flush=True)
            sys.exit(1)
        ckpt = torch.load(resume_path, map_location="cpu")
        print("resuming from %s (iter=%s)" % (resume_path, ckpt.get("iter", "?")), flush=True)

    arch = ckpt.get("arch") if ckpt else dict(obs_dim=OBS_DIM)
    policy = CandidatePolicy(**arch)
    if ckpt:
        policy.load_state_dict(ckpt["state_dict"])
        if policy.feat_dim != NUM_FEATURES:
            print("note: checkpoint feat_dim=%d -> padding to %d (new candidate features start at 0 weight)"
                  % (policy.feat_dim, NUM_FEATURES), flush=True)
            policy.pad_feat_dim(NUM_FEATURES)
        if policy.obs_dim != OBS_DIM:
            print("note: checkpoint obs_dim=%d -> padding to %d (new observation dims start at 0 weight)"
                  % (policy.obs_dim, OBS_DIM), flush=True)
            policy.pad_obs_dim(OBS_DIM)

    start_iter = int(ckpt.get("iter", 0)) if ckpt else 0
    total_steps = int(ckpt.get("total_steps", 0)) if ckpt else 0

    with open(os.path.join(args.out, "args.json"), "w", encoding="utf-8") as f:
        json.dump(vars(args), f, indent=2)
    with open(os.path.join(args.out, "last_args.json"), "w", encoding="utf-8") as f:
        json.dump(vars(args), f, indent=2)

    device = torch.device(args.device)
    policy.to(device)
    n_params = sum(p.numel() for p in policy.parameters())
    print("policy params: %.2fM, device: %s, start_iter: %d, total_steps: %d"
          % (n_params / 1e6, device, start_iter, total_steps), flush=True)

    opponent_pool = None
    if args.opponent_pool:
        opponent_pool = []
        for item in [x.strip() for x in args.opponent_pool.split(",") if x.strip()]:
            if item in ("heuristic", "random"):
                opponent_pool.append((item, None))
            else:
                if not os.path.exists(item):
                    print("opponent pool entry not found: %s" % item, flush=True)
                    sys.exit(1)
                ok = torch.load(item, map_location="cpu")
                op = make_policy(ok["arch"], ok["state_dict"], device="cpu")
                op.eval()
                opponent_pool.append(("policy", op))
                print("opponent pool += %s (iter=%s)" % (item, ok.get("iter", "?")), flush=True)
        print("opponent pool: %d entries (%s)" % (
            len(opponent_pool), ", ".join(k for k, _ in opponent_pool)), flush=True)

    opponent_policy = None
    if args.opponent_ckpt:
        if not os.path.exists(args.opponent_ckpt):
            print("opponent checkpoint not found: %s" % args.opponent_ckpt, flush=True)
            sys.exit(1)
        opp_ck = torch.load(args.opponent_ckpt, map_location="cpu")
        opponent_policy = make_policy(opp_ck["arch"], opp_ck["state_dict"], device="cpu")
        opponent_policy.eval()
        print("opponent policy: %s (iter=%s)" % (args.opponent_ckpt, opp_ck.get("iter", "?")), flush=True)

    optimizer = torch.optim.Adam(policy.parameters(), lr=args.lr)
    total_iters = args.iters
    if start_iter >= total_iters:
        print("nothing to do: checkpoint is already at iter %d (target %d); "
              "pass a larger --iters to continue" % (start_iter, total_iters), flush=True)
        return

    pool = RolloutPool(args.workers)

    log_path = os.path.join(args.out, "log.csv")
    if not (os.path.exists(log_path) and os.path.getsize(log_path) > 0):
        with open(log_path, "w", encoding="utf-8") as f:
            f.write(LOG_HEADER)
    elif start_iter > 0:
        # Drop rows produced after the checkpoint we are resuming from (those iterations will be re-run),
        # so the CSV never contains duplicate iteration numbers.
        kept = [LOG_HEADER]
        with open(log_path, "r", encoding="utf-8") as f:
            for line in f.readlines()[1:]:
                parts = line.strip().split(",")
                if not parts or not parts[0]:
                    continue
                try:
                    if int(parts[0]) <= start_iter:
                        kept.append(line if line.endswith("\n") else line + "\n")
                except ValueError:
                    continue
        with open(log_path, "w", encoding="utf-8") as f:
            f.writelines(kept)

    def handle_interrupt(signum, frame):
        raise KeyboardInterrupt

    for sig in (signal.SIGINT, getattr(signal, "SIGTERM", None), getattr(signal, "SIGBREAK", None)):
        if sig is not None:
            try:
                signal.signal(sig, handle_interrupt)
            except (ValueError, OSError):
                pass

    t_start = time.time()
    last_saved_iter = start_iter
    try:
        for it in range(start_iter + 1, total_iters + 1):
            t0 = time.time()
            remaining_frac = (total_iters - it + 1) / float(max(1, total_iters))
            annealing = args.anneal_frac > 0.0 and remaining_frac <= args.anneal_frac
            ev_scale = 0.0 if annealing else args.event_scale
            phi_scale = 0.0 if annealing else args.phi_scale

            learner_side = {"red": 0, "blue": 1, "alternate": 2}[args.learner_side]
            episodes = pool.collect(
                policy, args.steps_per_worker, seed_base=args.seed + it * 1000,
                map_id=args.map, team_size=args.team_size, gamma=args.gamma, lam=args.lam,
                opponent=args.opponent, max_steps=args.max_steps,
                event_scale=ev_scale, phi_scale=phi_scale, learner_side=learner_side,
                opponent_policy=opponent_policy, opponent_pool=opponent_pool,
                reward_flags=args.reward_flags,
            )
            batch = build_batch(episodes, feat_dim=policy.feat_dim)
            learner_steps = int(batch["obs"].shape[0])
            total_steps += learner_steps

            frac = 1.0 - (it - 1) / max(1, total_iters - 1)
            lr = args.lr if args.lr_fixed else args.lr * max(0.05, frac)
            for g in optimizer.param_groups:
                g["lr"] = lr
            ent = 0.01 * max(0.1, frac) if args.ent_coef > 0 else 0.0
            ent = min(args.ent_coef, ent) if args.ent_coef <= 0.01 else args.ent_coef

            stats = ppo_update(
                policy, optimizer, batch, device=device, epochs=args.epochs,
                minibatch=args.minibatch, clip=args.clip, ent_coef=ent,
                vf_coef=args.vf_coef, max_grad_norm=args.max_grad_norm,
            )

            wins = [e["meta"]["won"] for e in episodes]
            rets = [e["meta"]["ep_return"] for e in episodes]
            turns = [e["meta"]["turns"] for e in episodes]
            sec = time.time() - t0
            row = dict(
                it=it, learner_steps=learner_steps, episodes=len(episodes),
                win_rate=float(np.mean(wins)), avg_return=float(np.mean(rets)),
                avg_turns=float(np.mean(turns)),
                policy_loss=stats["policy_loss"], value_loss=stats["value_loss"],
                entropy=stats["entropy"], approx_kl=stats["approx_kl"],
                sec=sec, steps_per_sec=learner_steps / max(1e-6, sec),
            )
            print("[it %3d] steps=%5d eps=%3d win=%.2f ret=%+.2f turns=%.1f "
                  "ploss=%.3f vloss=%.3f ent=%.3f kl=%.4f  %.1fs (%.0f steps/s)%s"
                  % (it, learner_steps, len(episodes), row["win_rate"], row["avg_return"],
                     row["avg_turns"], row["policy_loss"], row["value_loss"], row["entropy"],
                     row["approx_kl"], sec, row["steps_per_sec"],
                     "  [anneal: pure win/loss]" if annealing else ""), flush=True)

            with open(log_path, "a", encoding="utf-8") as f:
                f.write("%d,%d,%d,%.4f,%.4f,%.2f,%.4f,%.4f,%.4f,%.5f,%.2f,%.1f\n" % (
                    row["it"], row["learner_steps"], row["episodes"], row["win_rate"],
                    row["avg_return"], row["avg_turns"], row["policy_loss"], row["value_loss"],
                    row["entropy"], row["approx_kl"], row["sec"], row["steps_per_sec"]))

            # Save the latest checkpoint every iteration so closing the process at any
            # moment loses at most the current (unfinished) iteration.
            payload = {
                "state_dict": policy.state_dict(),
                "arch": policy.arch(),
                "iter": it,
                "total_steps": total_steps,
                "args": vars(args),
            }
            atomic_torch_save(payload, os.path.join(args.out, "policy.pt"))
            last_saved_iter = it
            if it % args.save_every == 0 or it == total_iters:
                atomic_torch_save(payload, os.path.join(args.out, "policy_it%d.pt" % it))
    except KeyboardInterrupt:
        print("\ninterrupted: exiting; latest checkpoint is iter %d" % last_saved_iter, flush=True)
        pool.close()
        print("resume with: python -m mutiny_rl.train --out %s --iters N --resume auto"
              % args.out, flush=True)
        return

    pool.close()
    print("done: iter %d->%d, %d steps in %.1fs (%.0f steps/s overall)" % (
        start_iter, total_iters, total_steps, time.time() - t_start,
        total_steps / max(1e-6, time.time() - t_start)))


if __name__ == "__main__":
    main()