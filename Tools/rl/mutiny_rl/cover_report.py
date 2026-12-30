"""掩体 / AOE 行为报表（reward v6）。

统计一个策略在指定地图/人数下对基线启发式对局时的：
  * 摆阵结束时己方「锚暴露度」（AnchorRisk / 人数：0 = 全员在掩体里，1 = 全员露天）
  * 摆阵结束时「一发锚能连带命中的人数」（AnchorCluster）
  * 每局 AOE 多杀：AoeExtra（一发打中第 2 个及以后的敌人次数之和）/ AoeShots（一发打中 ≥2 人的发数）
  * 每局木箱挡下敌方发数（CrateBlocks）
  * 胜率

用法（Tools/rl 目录下）：
    python -m mutiny_rl.cover_report --ckpt runs/ppo_v14_red_10v10/policy.pt \
        --map 2 --team-size 10 --games 40 --learner-side red
"""

import argparse
import multiprocessing as mp

import numpy as np
import torch

from .env import MutinyEnv, WINNER_STALL_LOSS
from .net import make_policy

_ENV = None
_POLICY = None
_CFG = dict(max_steps=6000, learner_side=0, map_id=2, team_size=10)


def _init(ckpt_path, max_steps, learner_side, map_id, team_size):
    global _ENV, _POLICY
    torch.set_num_threads(1)
    torch.set_grad_enabled(False)
    ck = torch.load(ckpt_path, map_location="cpu")
    _POLICY = make_policy(ck["arch"], ck["state_dict"], device="cpu")
    _ENV = MutinyEnv()
    _CFG.update(max_steps=max_steps, learner_side=learner_side, map_id=map_id, team_size=team_size)


def _play(seed):
    env = _ENV
    cfg = _CFG
    env.reset(cfg["map_id"], cfg["team_size"], seed)
    learner = cfg["learner_side"]
    steps = 0
    # 摆阵结束时的暴露度（最后一刻 Placement 阶段的快照）
    place_risk = place_cluster = 0.0
    placed = 0
    seen_battle = False
    battle_start_turn = -1
    early_taken = None   # 开打前 5 回合被敌方打中的总伤害
    early_anchor = None  # 开打前 5 回合敌方用锚造成的伤害（对方 anchor_damage 的增量）
    prev_enemy_anchor = 0.0
    # 晚期（>300 回合）「只跳不打」统计
    late_turns = late_no_shot = 0
    prev_turn = None
    prev_team = None
    shot_in_turn = False
    while not env.is_done() and steps < cfg["max_steps"]:
        steps += 1
        cur_turn = env.turn_number()
        if prev_turn is not None and cur_turn != prev_turn:
            if prev_turn > 300 and prev_team == learner:
                late_turns += 1
                if not shot_in_turn:
                    late_no_shot += 1
            shot_in_turn = False
        prev_turn = cur_turn
        prev_team = env.decision_team()
        if env.phase() == 0 and not seen_battle:
            st = env.team_stats(learner)
            place_risk = st["anchor_risk"]
            place_cluster = st["anchor_cluster"]
            placed = len(env.team_positions(learner))
        else:
            if not seen_battle:
                seen_battle = True
                battle_start_turn = env.turn_number()
                base_taken = env.team_stats(learner)["taken_enemy"]
                prev_enemy_anchor = env.team_stats(1 - learner)["anchor_damage"]
            elif early_taken is None and env.turn_number() >= battle_start_turn + 5:
                early_taken = env.team_stats(learner)["taken_enemy"] - base_taken
                early_anchor = env.team_stats(1 - learner)["anchor_damage"] - prev_enemy_anchor
        if env.decision_team() == learner:
            feats = env.candidates()
            obs = env.obs(perspective=learner)
            a, _, _ = _POLICY.act(obs, feats, deterministic=True)
            info = env.candidate_info(a)
            if info["decision"] == 3 and not info["is_end"] and not info["is_mode_switch"]:
                shot_in_turn = True
            if not env.apply(a):
                env.apply(env.heuristic_pick())
        else:
            env.apply(env.heuristic_pick())
        env.reward(learner)
        env.reward(1 - learner)

    st = env.team_stats(learner)
    if early_taken is None:
        early_taken = st["taken_enemy"] - (base_taken if seen_battle else 0.0)
        early_anchor = env.team_stats(1 - learner)["anchor_damage"] - prev_enemy_anchor
    done = env.is_done()
    w = env.winner() if done else -1
    won = 0.0 if (not done or w == WINNER_STALL_LOSS or w == 1 - learner) else (1.0 if w == learner else 0.5)
    n = max(1, placed if placed > 0 else cfg["team_size"])
    return dict(seed=seed, won=won, turns=env.turn_number(), steps=steps,
                place_risk=place_risk / n, place_cluster=place_cluster / n,
                aoe_extra=st["aoe_extra"], aoe_shots=st["aoe_shots"], crate_blocks=st["crate_blocks"],
                extra_audit=st["crate_uses"], crate_shielded=st["crate_shielded"],
                end_risk=st["anchor_risk"] / n, early_taken=early_taken, early_anchor=early_anchor,
                taken_enemy=st["taken_enemy"], anchor_damage=st["anchor_damage"],
                anchor_uses=st["anchor_uses"], late_turns=late_turns, late_no_shot=late_no_shot,
                end_min_dist=st["min_enemy_dist"], roof_dug=st["roof_dug"], winner=w)


def run(ckpt_path, game_path=None, games=40, seed_base=900000, workers=10, max_steps=6000,
        learner_side=0, map_id=2, team_size=10, opponent="heuristic", quiet=False):
    """game_path 可为 None；当前只用基线启发式作为对手（opponent 参数保留给后续扩展）。"""
    ctx = mp.get_context("spawn")
    seeds = [seed_base + i for i in range(games)]
    with ctx.Pool(workers, initializer=_init,
                  initargs=(ckpt_path, max_steps, learner_side, map_id, team_size)) as pool:
        res = pool.map(_play, seeds)

    won = np.array([r["won"] for r in res])
    out = dict(
        games=len(res), win_rate=float(won.mean()),
        avg_turns=float(np.mean([r["turns"] for r in res])),
        place_risk=float(np.mean([r["place_risk"] for r in res])),
        place_cluster=float(np.mean([r["place_cluster"] for r in res])),
        end_risk=float(np.mean([r["end_risk"] for r in res])),
        aoe_extra=float(np.mean([r["aoe_extra"] for r in res])),
        aoe_shots=float(np.mean([r["aoe_shots"] for r in res])),
        crate_blocks=float(np.mean([r["crate_blocks"] for r in res])),
        crate_uses=float(np.mean([r["extra_audit"] for r in res])),
        crate_shielded=float(np.mean([r["crate_shielded"] for r in res])),
        early_taken=float(np.mean([r["early_taken"] for r in res])),
        early_anchor=float(np.mean([r["early_anchor"] for r in res])),
        taken_enemy=float(np.mean([r["taken_enemy"] for r in res])),
        anchor_damage=float(np.mean([r["anchor_damage"] for r in res])),
        anchor_uses=float(np.mean([r["anchor_uses"] for r in res])),
        late_turns=int(sum(r["late_turns"] for r in res)),
        late_no_shot=int(sum(r["late_no_shot"] for r in res)),
        end_min_dist=float(np.mean([r["end_min_dist"] for r in res])),
        roof_dug=float(np.mean([r["roof_dug"] for r in res])),
        stall=int(sum(1 for r in res if r["winner"] == WINNER_STALL_LOSS)),
    )
    if not quiet:
        print("games=%d win=%.3f turns=%.1f stall=%d" % (out["games"], out["win_rate"], out["avg_turns"], out["stall"]))
        print("  摆阵暴露度=%.3f (0=全在掩体) | 摆阵同锚连带=%.3f | 局末暴露度=%.3f"
              % (out["place_risk"], out["place_cluster"], out["end_risk"]))
        print("  AOE 多杀: extra=%.2f 发/局, multi-shot=%.2f 发/局 | 木箱: 放 %.2f 个, 挡弹 %.2f 发, 挡爆 %.2f 人次"
              % (out["aoe_extra"], out["aoe_shots"], out["crate_uses"], out["crate_blocks"], out["crate_shielded"]))
        print("  开局 5 回合被打 %.1f 伤害（其中敌方用锚 %.1f）| 全场被打 %.1f | 自己用锚 %.1f 次/%.1f 伤害"
              % (out["early_taken"], out["early_anchor"], out["taken_enemy"], out["anchor_uses"], out["anchor_damage"]))
        if out["late_turns"] > 0:
            print("  晚期(>300回合) 己方 %d 个回合里 %d 个「只跳不打」(%.0f%%) | 终局最近敌人距离 %.0f px | 挖掩体 %.1f 百px/局"
                  % (out["late_turns"], out["late_no_shot"],
                     100.0 * out["late_no_shot"] / out["late_turns"], out["end_min_dist"], out["roof_dug"]))
    return out


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--ckpt", type=str, required=True)
    p.add_argument("--games", type=int, default=40)
    p.add_argument("--workers", type=int, default=10)
    p.add_argument("--max-steps", type=int, default=6000)
    p.add_argument("--map", type=int, default=2)
    p.add_argument("--team-size", type=int, default=10)
    p.add_argument("--learner-side", type=str, default="red", choices=["red", "blue"])
    p.add_argument("--seed-base", type=int, default=900000)
    args = p.parse_args()
    run(args.ckpt, games=args.games, seed_base=args.seed_base, workers=args.workers,
        max_steps=args.max_steps, learner_side=0 if args.learner_side == "red" else 1,
        map_id=args.map, team_size=args.team_size)


if __name__ == "__main__":
    main()
