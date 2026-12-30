"""Multiprocess rollout collection.

Each worker owns one MutinyEnv (its own ctypes handle on mutiny_rl.dll, one per
process) and collects complete episodes of the learner (policy) vs a built-in
heuristic opponent. Workers are reused across PPO iterations via multiprocessing.Pool.
"""

import multiprocessing as mp

import numpy as np
import torch

from .env import MutinyEnv
from .net import make_policy

_WORKER_ENV = None


def _init_worker():
    global _WORKER_ENV
    torch.set_num_threads(1)
    torch.set_grad_enabled(False)
    _WORKER_ENV = MutinyEnv()


def _gae(rewards, values, gamma, lam):
    t_len = len(rewards)
    adv = np.zeros(t_len, dtype=np.float32)
    carry = 0.0
    for t in reversed(range(t_len)):
        next_v = values[t + 1] if t + 1 < t_len else 0.0
        delta = rewards[t] + gamma * next_v - values[t]
        carry = delta + gamma * lam * carry
        adv[t] = carry
    ret = adv + np.asarray(values, dtype=np.float32)
    return adv, ret


def _collect(args):
    (arch, weights, seed_base, map_id, team_size, target_steps, gamma, lam,
     max_steps, ev_scale, phi_scale, learner_side, pool, reward_flags) = args
    policy = make_policy(arch, weights, device="cpu")
    # opponent pool: each entry is ("heuristic", None) / ("random", None) / ("policy", net)
    opponents = []
    for kind, opp in pool:
        if kind == "policy":
            opponents.append(("policy", make_policy(opp[0], opp[1], device="cpu")))
        else:
            opponents.append((kind, None))
    env = _WORKER_ENV
    env.set_shaping_scale(ev_scale, phi_scale)
    env.set_reward_flags(reward_flags)

    episodes = []
    total_steps = 0
    ep_i = 0
    while total_steps < target_steps:
        seed = int(seed_base * 100003 + ep_i)
        ep_map = (ep_i % 3) if map_id < 0 else map_id  # map -1 = cycle Docks / Archipelago / Flagship
        if team_size < 0:
            # 每张图的满员配置（Docks 3 / Archipelago 5 / Flagship 10），偶数局用满员、奇数局减 2 人增加变化
            _caps = (3, 5, 10)
            ep_team = _caps[ep_map] - (2 if (ep_i % 2) else 0)
            ep_team = max(1, ep_team)
        else:
            ep_team = team_size
        env.reset(ep_map, ep_team, seed)
        opp_kind, opp_net = opponents[(seed_base + ep_i) % len(opponents)]
        # 默认 learner_side == 0：策略固定执红方，蓝方永远是基线（启发式）AI；
        # 1 = 策略固定执蓝；2 = 每局红蓝交替（旧行为）。
        learner = (ep_i % 2) if learner_side == 2 else learner_side

        obs_l, feats_l, acts, logps, values, rews = [], [], [], [], [], []
        carry = 0.0
        pending = -1
        env_steps = 0
        while not env.is_done() and env_steps < max_steps:
            env_steps += 1
            team = env.decision_team()
            if team == learner:
                feats = env.candidates()
                if feats.shape[0] == 0:
                    break
                obs = env.obs(perspective=team)
                a, lp, v = policy.act(obs, feats, deterministic=False)
                ok = env.apply(a)
                if not ok:
                    # Should never happen: candidates are generated legal; fall back to end/noop.
                    a = max(0, env.num_candidates() - 1)
                    env.apply(a)
                r = env.reward(learner)
                obs_l.append(obs)
                feats_l.append(feats)
                acts.append(a)
                logps.append(lp)
                values.append(v)
                rews.append(float(r) + carry)
                carry = 0.0
                pending = len(rews) - 1
            else:
                if opp_kind == "policy" and opp_net is not None:
                    feats = env.candidates()
                    if feats.shape[0] == 0:
                        break
                    obs = env.obs(perspective=team)
                    opp, _, _ = opp_net.act(obs, feats, deterministic=True)
                    if not env.apply(opp):
                        env.apply(env.heuristic_pick())
                elif opp_kind == "random":
                    opp = int(np.random.randint(0, env.num_candidates()))
                    env.apply(opp)
                else:
                    opp = env.heuristic_pick()
                    env.apply(opp)
                r = env.reward(learner)
                if pending >= 0:
                    rews[pending] += float(r)
                else:
                    carry += float(r)

        if len(acts) == 0:
            ep_i += 1
            continue

        adv, ret = _gae(rews, values, gamma, lam)
        done = env.is_done()
        winner = env.winner() if done else -1  # -1 = truncated (stalemate cap) -> treated as draw
        episodes.append(dict(
            obs=np.stack(obs_l).astype(np.float32),
            feats=feats_l,
            acts=np.asarray(acts, dtype=np.int64),
            logps=np.asarray(logps, dtype=np.float32),
            values=np.asarray(values, dtype=np.float32),
            rewards=np.asarray(rews, dtype=np.float32),
            adv=adv,
            ret=ret,
            meta=dict(
                seed=seed, learner=learner, winner=winner, turns=env.turn_number(),
                steps=len(acts), ep_return=float(np.sum(rews)), truncated=not done,
                won=(1.0 if (done and winner == learner)
                     else 0.0 if (done and (winner == 1 - learner or winner == 3))
                     else 0.5),
            ),
        ))
        total_steps += len(acts)
        ep_i += 1
    return episodes


class RolloutPool:
    """Thin wrapper around a multiprocessing Pool of env workers."""

    def __init__(self, num_workers):
        self.num_workers = num_workers
        ctx = mp.get_context("spawn")
        self.pool = ctx.Pool(processes=num_workers, initializer=_init_worker)

    def collect(self, policy, steps_per_worker, seed_base, map_id=0, team_size=3,
                gamma=0.995, lam=0.95, opponent="heuristic", max_steps=3000,
                event_scale=1.0 / 3.0, phi_scale=0.5, learner_side=0,
                opponent_policy=None, opponent_pool=None, reward_flags=3):
        arch = policy.arch()
        weights = {k: v.detach().cpu().numpy() for k, v in policy.state_dict().items()}
        # opponent_pool: list of ("heuristic"/"random"/"policy", torch_policy|None); overrides `opponent`
        pool_specs = []
        if opponent_pool:
            for kind, opp in opponent_pool:
                if kind == "policy":
                    pool_specs.append(("policy", (opp.arch(),
                                                  {k: v.detach().cpu().numpy()
                                                   for k, v in opp.state_dict().items()})))
                else:
                    pool_specs.append((kind, None))
        elif opponent_policy is not None:
            pool_specs.append(("policy", (opponent_policy.arch(),
                                          {k: v.detach().cpu().numpy()
                                           for k, v in opponent_policy.state_dict().items()})))
        else:
            pool_specs.append((opponent, None))
        args = [
            (arch, weights, seed_base + i * 7919, map_id, team_size, steps_per_worker, gamma, lam,
             max_steps, event_scale, phi_scale, learner_side, pool_specs, reward_flags)
            for i in range(self.num_workers)
        ]
        results = self.pool.map(_collect, args)
        episodes = []
        for r in results:
            episodes.extend(r)
        return episodes

    def close(self):
        self.pool.close()
        self.pool.join()
