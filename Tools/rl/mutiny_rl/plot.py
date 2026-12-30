"""把一次训练 run 的 log.csv 画成曲线图。

用法（Tools/rl 下）：
    python -m mutiny_rl.plot --run runs/ppo_v2
输出：<run>/curves.png（胜率 / 平均回报 / 平均回合数 / 策略熵）
"""

import argparse
import csv
import os

import numpy as np

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib import font_manager

for _name in ("Microsoft YaHei", "SimHei", "Noto Sans CJK SC"):
    try:
        font_manager.findfont(font_manager.FontProperties(family=_name), fallback_to_default=False)
        matplotlib.rcParams["font.sans-serif"] = [_name, "DejaVu Sans"]
        matplotlib.rcParams["axes.unicode_minus"] = False
        break
    except Exception:
        continue


def smooth(x, w=7):
    if len(x) < w:
        return x
    pad = w // 2
    xp = np.pad(x, (pad, pad), mode="edge")
    return np.convolve(xp, np.ones(w) / w, mode="valid")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--run", default="runs/ppo_v2")
    ap.add_argument("--out", default="")
    args = ap.parse_args()

    log_path = os.path.join(args.run, "log.csv")
    rows = list(csv.DictReader(open(log_path, encoding="utf-8")))
    it = np.array([int(r["iter"]) for r in rows])

    def col(k):
        return np.array([float(r[k]) for r in rows])

    fig, axes = plt.subplots(2, 2, figsize=(12, 7.5), sharex=True)
    fig.patch.set_facecolor("#1b1f27")
    for ax in axes.flat:
        ax.set_facecolor("#232936")
        ax.tick_params(colors="white")
        ax.grid(alpha=0.25)
        for s in ax.spines.values():
            s.set_color("#666")

    ax = axes[0, 0]
    ax.plot(it, col("win_rate") * 100, color="#9aa", lw=0.8, alpha=0.5)
    ax.plot(it, smooth(col("win_rate") * 100), color="#4fc3f7", lw=1.8)
    ax.set_title("对启发式对手胜率 %（训练采样策略）", color="white", fontsize=10)

    ax = axes[0, 1]
    ax.plot(it, col("avg_return"), color="#9aa", lw=0.8, alpha=0.5)
    ax.plot(it, smooth(col("avg_return")), color="#66bb6a", lw=1.8)
    ax.set_title("平均 episode 回报 avg_return", color="white", fontsize=10)

    ax = axes[1, 0]
    ax.plot(it, col("avg_turns"), color="#9aa", lw=0.8, alpha=0.5)
    ax.plot(it, smooth(col("avg_turns")), color="#ffb74d", lw=1.8)
    ax.set_title("平均回合数 avg_turns", color="white", fontsize=10)

    ax = axes[1, 1]
    ax.plot(it, col("entropy"), color="#9aa", lw=0.8, alpha=0.5)
    ax.plot(it, smooth(col("entropy")), color="#b39ddb", lw=1.8)
    ax.set_title("策略熵 entropy", color="white", fontsize=10)

    for ax in axes[1]:
        ax.set_xlabel("iteration", color="white")

    fig.suptitle("MutinyUE PPO 训练曲线  %s（%d 轮）" % (args.run, len(rows)), color="white", fontsize=12)
    fig.tight_layout()
    out = args.out or os.path.join(args.run, "curves.png")
    fig.savefig(out, dpi=110, facecolor=fig.get_facecolor())
    print("saved", out)


if __name__ == "__main__":
    main()