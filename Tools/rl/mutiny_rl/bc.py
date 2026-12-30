"""行为克隆（BC）预热：用启发式对手的「候选选择」当标签，先把策略网络练到会下棋，再交给 PPO 微调。

用法（Tools/rl 下）：
    python -m mutiny_rl.bc --games 600 --workers 10 --epochs 6 --out runs/bc

产物：
    <out>/bc_data.npz   （obs float16 / feats float16 / n_cands / acts / returns）
    <out>/policy.pt     （格式与 train.py 兼容，iter=0，可被 --resume 接上）

采集内容（每个决策步一条样本）：
    obs      = env.obs(perspective=当前行动队)      5760 维
    feats    = 当前所有候选的特征                    每个候选 40 维
    act      = 启发式 heuristic_pick() 选中的候选下标
    returns  = 该队最终结果（+1 胜 / -1 负 / 0 平，僵局判负记为 -1）—— 同时训练 value 头
"""

import argparse
import multiprocessing as mp
import os
import time

import numpy as np
import torch
import torch.nn.functional as F

from .env import MutinyEnv, OBS_DIM, NUM_FEATURES
from .net import CandidatePolicy

_ENV = None


def _init_worker():
    global _ENV
    torch.set_num_threads(1)
    torch.set_grad_enabled(False)
    _ENV = MutinyEnv()


def _collect_worker(args):
    worker_id, games, seed_base, shard_path = args
    env = _ENV
    obs_list, feat_list, n_list, act_list, w_list, team_list = [], [], [], [], [], []
    for gi in range(games):
        seed = seed_base + worker_id * 100003 + gi
        env.reset(0, 3, seed)
        rows = []  # (obs16, feats16, n, act, team)
        while not env.is_done():
            team = env.decision_team()
            n = env.num_candidates()
            if n <= 0:
                break
            feats = env.candidates().astype(np.float16)
            obs = env.obs(perspective=team).astype(np.float16)
            idx = env.heuristic_pick()
            if idx < 0 or idx >= n:
                idx = 0
            ok = env.apply(idx)
            if not ok:
                break
            env.reward(0)
            env.reward(1)
            rows.append((obs, feats, n, idx, team))
        if not rows:
            continue
        w = env.winner() if env.is_done() else -1
        for (obs, feats, n, idx, team) in rows:
            if w == team:
                ret = 1.0
            elif w == 1 - team or w == 3:
                ret = -1.0
            else:
                ret = 0.0
            obs_list.append(obs)
            feat_list.append(feats)
            n_list.append(n)
            act_list.append(idx)
            w_list.append(ret)
            team_list.append(team)
    obs_arr = np.stack(obs_list) if obs_list else np.zeros((0, OBS_DIM), np.float16)
    feats_arr = np.concatenate(feat_list, axis=0) if feat_list else np.zeros((0, NUM_FEATURES), np.float16)
    n_arr = np.asarray(n_list, dtype=np.int16)
    act_arr = np.asarray(act_list, dtype=np.int16)
    w_arr = np.asarray(w_list, dtype=np.float32)
    team_arr = np.asarray(team_list, dtype=np.int8)
    np.savez(shard_path, obs=obs_arr, feats=feats_arr, n_cands=n_arr, acts=act_arr, returns=w_arr, teams=team_arr)
    return shard_path, len(n_list)


def collect(args):
    os.makedirs(args.out, exist_ok=True)
    tmp_dir = os.path.join(args.out, "_shards")
    os.makedirs(tmp_dir, exist_ok=True)
    per = max(1, (args.games + args.workers - 1) // args.workers)
    tasks = []
    for wi in range(args.workers):
        g = min(per, max(0, args.games - wi * per))
        if g <= 0:
            continue
        tasks.append((wi, g, args.seed, os.path.join(tmp_dir, "shard_%02d.npz" % wi)))

    t0 = time.time()
    ctx = mp.get_context("spawn")
    with ctx.Pool(args.workers, initializer=_init_worker) as pool:
        res = pool.map(_collect_worker, tasks)
    total = sum(r[1] for r in res)
    print("collected %d samples from %d games in %.1fs" % (total, args.games, time.time() - t0), flush=True)

    obs = np.concatenate([np.load(p)["obs"] for p, _ in res], axis=0)
    feats = np.concatenate([np.load(p)["feats"] for p, _ in res], axis=0)
    n_cands = np.concatenate([np.load(p)["n_cands"] for p, _ in res], axis=0)
    acts = np.concatenate([np.load(p)["acts"] for p, _ in res], axis=0)
    ret = np.concatenate([np.load(p)["returns"] for p, _ in res], axis=0)
    teams = np.concatenate([np.load(p)["teams"] for p, _ in res], axis=0)

    data_path = os.path.join(args.out, "bc_data.npz")
    np.savez(data_path, obs=obs, feats=feats, n_cands=n_cands, acts=acts, returns=ret, teams=teams)
    print("saved %s (obs %s, feats %s)" % (data_path, obs.shape, feats.shape), flush=True)
    return data_path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="runs/bc")
    ap.add_argument("--games", type=int, default=600)
    ap.add_argument("--workers", type=int, default=10)
    ap.add_argument("--seed", type=int, default=900000)
    ap.add_argument("--epochs", type=int, default=6)
    ap.add_argument("--batch-size", type=int, default=512)
    ap.add_argument("--lr", type=float, default=3e-4)
    ap.add_argument("--value-weight", type=float, default=0.25)
    ap.add_argument("--collect-only", action="store_true")
    ap.add_argument("--train-only", action="store_true")
    ap.add_argument("--device", default="cuda" if torch.cuda.is_available() else "cpu")
    args = ap.parse_args()

    data_path = os.path.join(args.out, "bc_data.npz")
    if not (args.train_only and os.path.exists(data_path)):
        if os.path.exists(data_path) and not args.collect_only:
            print("reusing existing", data_path, flush=True)
        else:
            data_path = collect(args)
    if args.collect_only:
        return

    d = np.load(data_path)
    obs_all = d["obs"]
    feats_all = d["feats"]
    n_all = d["n_cands"].astype(np.int64)
    acts_all = d["acts"].astype(np.int64)
    ret_all = d["returns"].astype(np.float32)
    offsets = np.concatenate([[0], np.cumsum(n_all)[:-1]])
    n_total = len(acts_all)
    print("dataset: %d samples, %d candidate rows" % (n_total, len(feats_all)), flush=True)

    device = torch.device(args.device)
    policy = CandidatePolicy(obs_dim=OBS_DIM)
    policy.to(device)
    opt = torch.optim.Adam(policy.parameters(), lr=args.lr)
    rng = np.random.default_rng(0)

    for epoch in range(1, args.epochs + 1):
        perm = rng.permutation(n_total)
        t0 = time.time()
        tot_loss = tot_acc = tot_v = 0.0
        nb = 0
        for start in range(0, n_total, args.batch_size):
            idx = perm[start:start + args.batch_size]
            b = len(idx)
            counts = n_all[idx]
            nmax = int(counts.max())
            feats_b = np.zeros((b, nmax, NUM_FEATURES), dtype=np.float32)
            mask_b = np.zeros((b, nmax), dtype=bool)
            for i, k in enumerate(idx):
                c = int(n_all[k])
                o = int(offsets[k])
                feats_b[i, :c] = feats_all[o:o + c]
                mask_b[i, :c] = True
            obs_b = obs_all[idx].astype(np.float32)
            acts_b = acts_all[idx]
            ret_b = ret_all[idx]
            obs_t = torch.as_tensor(obs_b, device=device)
            feats_t = torch.as_tensor(feats_b, device=device)
            mask_t = torch.as_tensor(mask_b, device=device)
            acts_t = torch.as_tensor(acts_b, device=device)
            ret_t = torch.as_tensor(ret_b, device=device)
            logits, v = policy(obs_t, feats_t, mask_t)
            ce = F.cross_entropy(logits, acts_t)
            vloss = F.mse_loss(v, ret_t)
            loss = ce + args.value_weight * vloss
            opt.zero_grad(set_to_none=True)
            loss.backward()
            torch.nn.utils.clip_grad_norm_(policy.parameters(), 0.5)
            opt.step()
            acc = (logits.argmax(-1) == acts_t).float().mean()
            tot_loss += float(ce.item()); tot_acc += float(acc.item()); tot_v += float(vloss.item())
            nb += 1
        print("epoch %d/%d  ce=%.4f  acc=%.3f  vloss=%.4f  (%.1fs)" % (
            epoch, args.epochs, tot_loss / nb, tot_acc / nb, tot_v / nb, time.time() - t0), flush=True)

    ckpt_path = os.path.join(args.out, "policy.pt")
    torch.save({"state_dict": policy.state_dict(), "arch": policy.arch(), "iter": 0, "total_steps": 0}, ckpt_path)
    print("saved", ckpt_path, flush=True)


if __name__ == "__main__":
    main()