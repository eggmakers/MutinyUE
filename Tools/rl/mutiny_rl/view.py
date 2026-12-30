"""轻量可视化：把无头环境里的一局棋用 matplotlib 画出来（不改训练，不依赖 UE 渲染）。

用法（在 Tools/rl 下）：
    python -m mutiny_rl.view --seed 123 --save runs/view/heuristic.gif
    python -m mutiny_rl.view --policy runs/ppo_v2/policy.pt --seed 123 --save runs/view/policy.gif
    python -m mutiny_rl.view --show --fps 6 --seed 123      # 弹窗实时看（一局放完）

说明：
* 训练本身是纯逻辑快进（无渲染、无 UE），所以"训练时没有画面"是设计如此（速度是 UE 编辑器的 ~1000 倍）。
* 这个脚本用 mutiny_rl.dll 跑同样的一局棋，把每个决策步后的状态（地形/海盗/道具/宝箱/火区）画成动画。
* 每个决策步只取"动作结束后"的快照（0.3~0.5s 一帧），不是 60fps 物理动画。
"""

import argparse
import os
import sys

import numpy as np

import matplotlib
if "--show" not in sys.argv:
    matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib import animation
from matplotlib.colors import ListedColormap
from matplotlib import font_manager

# 中文字体（Windows 自带微软雅黑 / 黑体）
_cjk = None
for _name in ("Microsoft YaHei", "SimHei", "Noto Sans CJK SC", "Arial Unicode MS"):
    try:
        font_manager.findfont(font_manager.FontProperties(family=_name), fallback_to_default=False)
        _cjk = _name
        break
    except Exception:
        continue
if _cjk:
    matplotlib.rcParams["font.sans-serif"] = [_cjk, "DejaVu Sans"]
    matplotlib.rcParams["axes.unicode_minus"] = False

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from mutiny_rl.env import (  # noqa: E402
    MutinyEnv, WEAPON_NAMES, DEC_PLACEMENT, DEC_SELECT_ACTOR, DEC_SELF_THROW,
    DEC_WEAPON, DEC_PIECE, DEC_PLACE_PROP, DEC_CANNON_POS, DEC_CANNON_AIM,
)

GW, GH = 64, 36
N_PIRATE_FEAT = 28
N_PROP_FEAT = 12
N_CHEST_FEAT = 5
N_FIRE_FEAT = 5

# EBlockMat: 0 air / 1 wood / 2 rock / 3 grass
MAT_COLORS = np.array([
    [0.00, 0.00, 0.00, 0.00],  # air (transparent)
    [0.55, 0.36, 0.18, 1.00],  # wood
    [0.45, 0.45, 0.48, 1.00],  # rock
    [0.25, 0.60, 0.25, 1.00],  # grass
])


def parse_obs(obs):
    """把 5760 维观察向量拆成绘图用的结构。"""
    k = 0
    g = obs[k:k + 24]; k += 24
    W = float(g[3]) * 5760.0
    H = float(g[4]) * 3240.0
    water_y = float(g[5]) * H
    turn = float(g[6]) * 100.0
    remaining_placements = float(g[17]) * 10.0

    pirates = obs[k:k + 20 * N_PIRATE_FEAT].reshape(20, N_PIRATE_FEAT); k += 20 * N_PIRATE_FEAT
    props = obs[k:k + 32 * N_PROP_FEAT].reshape(32, N_PROP_FEAT); k += 32 * N_PROP_FEAT
    chests = obs[k:k + 8 * N_CHEST_FEAT].reshape(8, N_CHEST_FEAT); k += 8 * N_CHEST_FEAT
    fires = obs[k:k + 16 * N_FIRE_FEAT].reshape(16, N_FIRE_FEAT); k += 16 * N_FIRE_FEAT
    terr_occ = obs[k:k + GW * GH].reshape(GH, GW); k += GW * GH
    terr_mat = obs[k:k + GW * GH].reshape(GH, GW); k += GW * GH
    heights = obs[k:k + GW]; k += GW

    return dict(
        W=W, H=H, water_y=water_y, turn=turn, remaining_placement=remaining_placements,
        pirates=pirates, props=props, chests=chests, fires=fires,
        terr_occ=terr_occ, terr_mat=terr_mat, heights=heights,
    )


def describe_action(info):
    """把候选信息变成一行人类可读文字。"""
    d = info["decision"]
    w = WEAPON_NAMES[info["weapon"]] if 0 <= info["weapon"] < len(WEAPON_NAMES) else str(info["weapon"])
    pos = info["pos"]
    if info["is_end"]:
        return {DEC_WEAPON: "结束回合", DEC_PIECE: "结束投掷", DEC_PLACE_PROP: "结束放置"}.get(d, "结束")
    if info["is_noop"]:
        return "不抛飞"
    if d == DEC_PLACEMENT:
        return "摆阵 (%.0f, %.0f)" % pos
    if d == DEC_SELECT_ACTOR:
        return "选择海盗 actor=%d" % info["actor"]
    if d == DEC_SELF_THROW:
        return "抛飞 vel=(%.0f, %.0f)" % info["vel"]
    if d == DEC_WEAPON:
        if info["is_mode_switch"]:
            return "选武器 %s" % w
        return "%s vel=(%.0f, %.0f) 目标=(%.0f, %.0f)" % (w, info["vel"][0], info["vel"][1], pos[0], pos[1])
    if d == DEC_PIECE:
        return "金币 vel=(%.0f, %.0f)" % info["vel"]
    if d == DEC_PLACE_PROP:
        return "放置道具 (%.0f, %.0f)" % pos
    if d == DEC_CANNON_POS:
        return "摆船炮 (%.0f, %.0f)" % pos
    if d == DEC_CANNON_AIM:
        return "船炮瞄准 dir=(%.2f, %.2f)" % (info["vel"][0] / 1000.0, info["vel"][1] / 1000.0)
    return "动作"


def make_figure(frame, label, step, fig=None, ax=None):
    """画一帧。frame = (obs, label, step_index, hp_red, hp_blue)。"""
    obs, label, step_index, hp_red, hp_blue = frame
    st = parse_obs(obs)
    W, H = st["W"], st["H"]

    if fig is None:
        fig, ax = plt.subplots(figsize=(11, 6.2))
        fig.patch.set_facecolor("#1b1f27")
    ax.clear()
    ax.set_facecolor("#0f141c")
    ax.set_xlim(0, W)
    ax.set_ylim(H, 0)
    ax.set_aspect("equal")
    ax.axis("off")

    # 水
    ax.axhspan(st["water_y"], H, color="#1565c0", alpha=0.55, lw=0)
    ax.axhline(st["water_y"], color="#42a5f5", lw=1.0, alpha=0.8)

    # 地形
    mat = np.rint(st["terr_mat"] * 3.0).astype(int)
    mat = np.clip(mat, 0, 3)
    img = MAT_COLORS[np.clip(mat, 0, 3)]
    img[st["terr_occ"] < 0.5] = [0, 0, 0, 0]
    ax.imshow(img, extent=[0, W, H, 0], origin="upper", interpolation="nearest", zorder=1)

    # 火区
    for row in st["fires"]:
        if row[0] < 0.5:
            continue
        x, y = row[1] * W, row[2] * H
        ax.add_patch(plt.Circle((x, y), row[3] * 128.0, color="orange", alpha=0.35, lw=0, zorder=2))

    # 宝箱
    for row in st["chests"]:
        if row[0] < 0.5:
            continue
        ax.add_patch(plt.Rectangle((row[1] * W - 22, row[2] * H - 22), 44, 44, color="#ffc107", zorder=3))

    # 道具（木箱/火药桶/船炮）
    prop_colors = ["#8d6e63", "#c62828", "#607d8b"]
    for row in st["props"]:
        if row[0] < 0.5:
            continue
        kind = int(np.argmax(row[1:4]))
        x, y = row[5] * W, row[6] * H
        ax.add_patch(plt.Rectangle((x - 18, y - 18), 36, 36, color=prop_colors[kind], zorder=3,
                                   edgecolor="white", linewidth=0.6))

    # 海盗
    for row in st["pirates"]:
        if row[0] < 0.5 or row[1] < 0.5:
            continue
        team_red = row[2] > 0.5
        x, y = row[5] * W, row[6] * H
        hp = row[4]
        color = "#e53935" if team_red else "#1e88e5"
        ax.add_patch(plt.Circle((x, y), 22, color=color, zorder=4, ec="white" if row[3] > 0.5 else "black", lw=1.5 if row[3] > 0.5 else 0.8))
        # 血条
        ax.add_patch(plt.Rectangle((x - 20, y - 36), 40, 6, color="#333", zorder=5))
        ax.add_patch(plt.Rectangle((x - 20, y - 36), 40 * float(np.clip(hp, 0, 1)), 6,
                                   color="#66bb6a" if hp > 0.4 else "#ef5350", zorder=6))

    ax.set_title("step %d | 回合 %d | 红血 %.0f | 蓝血 %.0f\n%s" % (
        step_index, int(st["turn"]), hp_red, hp_blue, label),
        color="white", fontsize=10, loc="left")
    return fig, ax


def play(env, policy=None, seed=0, map_id=0, team_size=3, max_steps=4000, rl_side=0):
    """跑一局，返回帧列表 [(obs, label, step, hp_red, hp_blue)] 与结果。

    rl_side: 0 = 策略执红方对启发式；1 = 策略执蓝方；2 = 策略双方自对弈。
    """
    env.reset(map_id, team_size, seed)
    frames = []
    step = 0
    while not env.is_done() and step < max_steps:
        team = env.decision_team()
        n = env.num_candidates()
        if n <= 0:
            break
        use_policy = policy is not None and (rl_side == 2 or team == rl_side)
        if use_policy:
            feats = env.candidates()
            obs_p = env.obs(perspective=team)
            idx, _, _ = policy.act(obs_p, feats, deterministic=True)
            if idx < 0 or idx >= n:
                idx = env.heuristic_pick()
        else:
            idx = env.heuristic_pick()
        info = env.candidate_info(idx)
        ok = env.apply(idx)
        if not ok:
            break
        env.reward(0)
        env.reward(1)
        frames.append((env.obs(perspective=0), describe_action(info), step, _hp(env, 0), _hp(env, 1)))
        step += 1
    return frames, env.winner(), env.turn_number()


def _hp(env, team):
    # obs 的 22/23 是双方总血比例；直接用 DLL 的 mu_debug_team_hp
    try:
        env.lib.mu_debug_team_hp.argtypes = [__import__("ctypes").c_int]
        env.lib.mu_debug_team_hp.restype = __import__("ctypes").c_float
        return float(env.lib.mu_debug_team_hp(team))
    except Exception:
        return 0.0


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--policy", type=str, default="", help="checkpoint 路径（留空 = 启发式自对弈）")
    p.add_argument("--rl-side", type=int, default=0, choices=[0, 1, 2],
                   help="策略执哪一方：0=红 1=蓝 2=双方自对弈")
    p.add_argument("--seed", type=int, default=0)
    p.add_argument("--map", type=int, default=0)
    p.add_argument("--team-size", type=int, default=3)
    p.add_argument("--max-steps", type=int, default=4000)
    p.add_argument("--fps", type=float, default=4.0)
    p.add_argument("--max-frames", type=int, default=0, help="0 = 全部")
    p.add_argument("--save", type=str, default="", help="保存 .gif / .mp4")
    p.add_argument("--show", action="store_true", help="弹窗播放")
    p.add_argument("--stills", type=str, default="", help="保存若干关键帧 PNG 到该目录")
    args = p.parse_args()

    policy = None
    if args.policy:
        import torch
        from mutiny_rl.net import make_policy
        ck = torch.load(args.policy, map_location="cpu")
        policy = make_policy(ck["arch"], ck["state_dict"], device="cpu")
        print("loaded policy: %s (iter=%s)" % (args.policy, ck.get("iter", "?")))

    env = MutinyEnv()
    frames, winner, turns = play(env, policy, args.seed, args.map, args.team_size, args.max_steps, args.rl_side)
    if args.max_frames and len(frames) > args.max_frames:
        frames = frames[:args.max_frames]
    print("frames: %d, winner: %d (0=红 1=蓝 2=平 3=80回合僵局判负), turns: %d" % (len(frames), winner, turns))
    if not frames:
        return

    if args.stills:
        os.makedirs(args.stills, exist_ok=True)
        picks = sorted(set([0, len(frames) // 3, len(frames) // 2, (2 * len(frames)) // 3, len(frames) - 1]))
        for i in picks:
            fig, ax = make_figure(frames[i], None, None)
            path = os.path.join(args.stills, "frame_%03d.png" % i)
            fig.savefig(path, dpi=110, facecolor=fig.get_facecolor())
            plt.close(fig)
        print("stills saved to", args.stills)

    if not (args.save or args.show):
        return

    fig, ax = plt.subplots(figsize=(11, 6.2))
    fig.patch.set_facecolor("#1b1f27")
    if args.save and args.save.lower().endswith(".mp4"):
        from matplotlib.animation import FFMpegWriter
        writer = FFMpegWriter(fps=args.fps)
    else:
        writer = None

    def update(i):
        make_figure(frames[i], None, None, fig=fig, ax=ax)
        return ax,

    anim = animation.FuncAnimation(fig, update, frames=len(frames), interval=1000.0 / max(0.1, args.fps), blit=False)
    if args.save:
        os.makedirs(os.path.dirname(os.path.abspath(args.save)), exist_ok=True)
        if writer is not None:
            anim.save(args.save, writer=writer)
        else:
            anim.save(args.save, writer=animation.PillowWriter(fps=args.fps))
        print("saved", args.save)
    if args.show:
        plt.show()
    plt.close(fig)


if __name__ == "__main__":
    main()