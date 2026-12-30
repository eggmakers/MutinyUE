"""Dashboard for human-vs-AI matches: parses the replay logs written by the game.

The game writes `Saved/ReplayLogs/ReplayLog_<map>_<timestamp>.csv/.md` for every match.
This script classifies each match (mode, AI kind: rule / RL / spectate, map, team size)
and reports the human's record plus what the AI likes to use.

    python -m mutiny_rl.human_stats
    python -m mutiny_rl.human_stats --dir ../../Saved/ReplayLogs --last 20
"""

import argparse
import collections
import csv
import io
import os
import re

DEFAULT_DIR = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                            "..", "..", "..", "Saved", "ReplayLogs"))


def _read_csv(path):
    meta = {}
    rows = []
    with io.open(path, encoding="utf-8-sig") as f:
        lines = f.read().splitlines()
    body_start = 0
    for i, line in enumerate(lines):
        if line.startswith("#"):
            m = re.match(r"#\s*([^:]+):\s*(.*)$", line)
            if m:
                meta[m.group(1).strip()] = m.group(2).strip()
        else:
            body_start = i
            break
    reader = csv.reader(lines[body_start:])
    header = next(reader, None)
    for row in reader:
        if row:
            rows.append(row)
    return meta, header, rows


def parse_match(path):
    meta, header, rows = _read_csv(path)
    if not rows or not header:
        return None
    idx = {name: i for i, name in enumerate(header)}

    def col(row, name):
        i = idx.get(name)
        return row[i] if i is not None and i < len(row) else ""

    actors = set()
    weapons = collections.Counter()
    ai_kinds = set()
    for row in rows:
        actor = col(row, "行动者")
        if actor and actor != "系统":
            actors.add(actor)
            if "RL AI" in actor:
                ai_kinds.add("rl")
            elif "AI" in actor:
                ai_kinds.add("rule")
        action = col(row, "行动")
        if action and action not in ("摆阵：队长", "摆阵：船员", "抛飞移动", "结束回合", "回合结束", "无法行动"):
            weapons[action] += 1

    last = rows[-1]
    effect = col(last, "效果")
    winner = None
    if "红方胜利" in effect:
        winner = "red"
    elif "蓝方胜利" in effect:
        winner = "blue"
    elif "平局" in effect:
        winner = "draw"

    turns = 0
    for row in rows:
        try:
            turns = max(turns, int(col(row, "回合") or 0))
        except ValueError:
            pass

    mode = meta.get("模式", "?")
    ai_desc = meta.get("AI", "")
    if ai_desc:
        spectate = ai_desc.startswith("观战")
        ai_kind = "rl" if "RL" in ai_desc else ("rule" if "规则" in ai_desc else "none")
    else:
        ai_kind = "rl" if ai_kinds == {"rl"} else ("rule" if ai_kinds == {"rule"} else
                                                  ("none" if not ai_kinds else "mixed"))
        spectate = ai_kind == "rl" and all("RL AI" in a for a in actors)
    return dict(path=path, time=meta.get("时间", "?"), mode=mode, map=meta.get("地图", "?"),
                team_size=int(meta.get("每队人数", "0") or 0), winner=winner, turns=turns,
                ai_kind=ai_kind, spectate=spectate, ai_desc=ai_desc or "-", weapons=weapons)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dir", default=DEFAULT_DIR)
    ap.add_argument("--last", type=int, default=0, help="只看最近 N 局（0 = 全部）")
    args = ap.parse_args()

    files = sorted([f for f in os.listdir(args.dir) if f.startswith("ReplayLog_") and f.endswith(".csv")
                    and "_summary" not in f])
    matches = []
    for name in files:
        m = parse_match(os.path.join(args.dir, name))
        if m:
            matches.append(m)

    if args.last > 0:
        matches = matches[-args.last:]
    if not matches:
        print("no matches found in %s" % args.dir)
        return

    print("matches: %d  (%s .. %s)" % (len(matches), matches[0]["time"], matches[-1]["time"]))

    # 1) human record, grouped by (mode, ai kind, map, team size)
    groups = collections.defaultdict(lambda: dict(n=0, win=0, loss=0, draw=0, turns=0))
    for m in matches:
        if m["spectate"] or m["ai_kind"] == "none":
            key = ("观战(RL vs RL)" if m["spectate"] else "热座对战(人 vs 人)", m["map"], m["team_size"])
            g = groups[key]
            g["n"] += 1
            g["turns"] += m["turns"]
            continue
        # 单人/合作：AI 在蓝方 → 人类(红方)胜 = red；AI 在红方时人类执蓝
        key = ("单人" if m["mode"].startswith("单人") else "合作", m["ai_kind"], m["map"], m["team_size"])
        g = groups[key]
        g["n"] += 1
        g["turns"] += m["turns"]
        human_won = (m["winner"] == "red")
        if m["winner"] == "draw" or m["winner"] is None:
            g["draw"] += 1
        elif human_won:
            g["win"] += 1
        else:
            g["loss"] += 1

    print("\n== 你的战绩（人类 vs AI，按 模式/对手/地图/人数 分组）==")
    print("  %-8s %-6s %-12s %4s %5s %5s %5s %7s" % ("模式", "对手", "地图", "人数", "局数", "胜", "负", "平均回合"))
    for key in sorted(groups, key=lambda k: (-groups[k]["n"], str(k))):
        g = groups[key]
        if len(key) == 3:
            print("  %-8s %-6s %-12s %4d %5d %5s %5s %7.1f" % (key[0], "-", key[1], key[2], g["n"], "-", "-",
                                                              g["turns"] / max(1, g["n"])))
            continue
        mode, kind, mp, size = key
        print("  %-8s %-6s %-12s %4d %5d %5d %5d %7.1f" % (
            mode, "RL" if kind == "rl" else "规则", mp, size, g["n"], g["win"], g["loss"],
            g["turns"] / max(1, g["n"])))
        if g["draw"]:
            print("      (其中平局 %d 局)" % g["draw"])

    # 2) overall human record vs AI
    human_n = human_w = human_l = 0
    for m in matches:
        if m["spectate"] or m["ai_kind"] == "none":
            continue
        human_n += 1
        if m["winner"] == "red":
            human_w += 1
        elif m["winner"] == "blue":
            human_l += 1
    if human_n:
        print("\n  合计：%d 局，你赢 %d（%.0f%%），输 %d（%.0f%%）"
              % (human_n, human_w, 100.0 * human_w / human_n, human_l, 100.0 * human_l / human_n))

    # 3) what the AI (and you) actually use
    ai_weapons = collections.Counter()
    for m in matches:
        if m["ai_kind"] in ("rl", "rule") or m["spectate"]:
            ai_weapons.update(m["weapons"])
    if ai_weapons:
        top = ai_weapons.most_common(8)
        total = sum(ai_weapons.values())
        print("\n== AI 最常用动作（%d 次出手）==" % total)
        for name, cnt in top:
            print("  %-10s %5d  (%.0f%%)" % (name, cnt, 100.0 * cnt / max(1, total)))


if __name__ == "__main__":
    main()
