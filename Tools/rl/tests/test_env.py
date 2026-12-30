"""Smoke tests for the headless RL environment (no pytest needed):

    cd Tools/rl
    python tests/test_env.py

Note: mutiny_rl.dll keeps the current match in process-global state, so one
process must only use a single MutinyEnv object at a time.
"""

import os
import random
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from mutiny_rl.env import (  # noqa: E402
    MutinyEnv, OBS_DIM, NUM_FEATURES,
)


def test_determinism():
    def run(seed):
        e = MutinyEnv()
        e.reset(0, 3, seed)
        i = 0
        while i < 400 and not e.is_done():
            if e.auto_step(i) < 0:
                break
            i += 1
        return e.is_done(), e.winner(), e.turn_number(), e.state_hash()

    a = run(424242)
    b = run(424242)
    c = run(999)
    assert a == b, (a, b)
    assert a != c
    assert a[0], "auto rollout must reach a winner"
    print("determinism ok: done=%s winner=%d turns=%d hash=%x" % (a[0], a[1], a[2], a[3]))


def test_every_candidate_is_legal():
    """At the first decisions of several seeds, every generated candidate must apply cleanly."""
    e = MutinyEnv()
    checked = 0
    for seed in (101, 202, 303):
        e.reset(0, 3, seed)
        rng = random.Random(seed)
        prefix = []
        for _step in range(8):
            if e.is_done():
                break
            n = e.num_candidates()
            assert n > 0
            decision = e.decision_type()
            for k in range(n):
                e.reset(0, 3, seed)
                for a in prefix:
                    assert e.apply(a)
                assert e.apply(k), "candidate %d/%d failed (seed %d decision %d)" % (k, n, seed, decision)
                checked += 1
            e.reset(0, 3, seed)
            for a in prefix:
                assert e.apply(a)
            pick = rng.randrange(n)
            assert e.apply(pick)
            prefix.append(pick)
            e.reward(0)
            e.reward(1)
    print("candidate legality ok: %d candidates applied without error" % checked)


def test_heuristic_games_finish():
    e = MutinyEnv()
    total = 0
    t0 = time.time()
    games = 6
    for seed in range(1000, 1000 + games):
        e.reset(0, 3, seed)
        steps = 0
        while not e.is_done() and steps < 2000:
            idx = e.heuristic_pick()
            assert idx >= 0 and e.apply(idx)
            e.reward(0)
            e.reward(1)
            steps += 1
        assert e.is_done(), "game %d did not finish" % seed
        assert e.winner() in (0, 1)
        total += steps
    dt = time.time() - t0
    print("heuristic games ok: %d games, %d decisions, %.0f decisions/s" % (games, total, total / dt))


def test_observation_contract():
    e = MutinyEnv()
    obs = e.reset(0, 3, 7)
    assert obs.shape == (OBS_DIM,)
    assert obs.dtype.name == "float32"
    f = e.candidates()
    assert f.ndim == 2 and f.shape[1] == NUM_FEATURES
    assert e.decision_type() == 0  # placement first
    r = 0.0
    while not e.is_done():
        idx = e.heuristic_pick()
        assert e.apply(idx)
        r += e.reward(0)
        e.reward(1)
    assert -5.0 <= r <= 5.0, r
    print("observation contract ok, heuristic red return=%.3f" % r)


def test_random_policy_rewards():
    e = MutinyEnv()
    total = 0.0
    for seed in (11, 12):
        e.reset(0, 3, seed)
        rng = random.Random(seed)
        steps = 0
        while not e.is_done() and steps < 5000:
            n = e.num_candidates()
            assert e.apply(rng.randrange(n))
            total += e.reward(0)
            e.reward(1)
            steps += 1
        assert e.is_done()
    print("random policy ok, cumulative red reward=%.3f" % total)


def test_turn_limit_and_penalty():
    e = MutinyEnv()
    assert e.turn_limit() == 80  # 3v3
    # 第 30 回合起每回扣分翻倍（0.01 起步），0.1 封顶
    assert abs(e.turn_penalty(29)) < 1e-9
    for turn, expect in ((30, 0.01), (31, 0.02), (32, 0.04), (33, 0.08), (34, 0.1), (79, 0.1)):
        assert abs(e.turn_penalty(turn) - expect) < 1e-6, (turn, e.turn_penalty(turn))

    # 双方一直「结束回合」→ 第 80 回合直接判负（winner=3），且累计扣分让双方回报都为负
    e.reset(0, 3, 7)
    r0 = r1 = 0.0
    steps = 0
    while not e.is_done() and steps < 3000:
        pick = None
        for k in range(e.num_candidates()):
            if e.candidate_info(k)["is_end"]:
                pick = k
                break
        if pick is None:
            pick = e.heuristic_pick()
        assert e.apply(pick)
        r0 += e.reward(0)
        r1 += e.reward(1)
        steps += 1
    assert e.is_done(), "stall game must terminate at the turn limit"
    assert e.winner() == 3, e.winner()
    assert e.turn_number() == 80, e.turn_number()
    assert r0 < -2.0 and r1 < -2.0, (r0, r1)
    print("turn limit ok: winner=3 at turn 80, rewards R0=%.2f R1=%.2f" % (r0, r1))


if __name__ == "__main__":
    test_determinism()
    test_observation_contract()
    test_heuristic_games_finish()
    test_random_policy_rewards()
    test_every_candidate_is_legal()
    test_turn_limit_and_penalty()
    print("all env tests passed")