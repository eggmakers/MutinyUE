"""ctypes wrapper around mutiny_rl.dll (headless MutinyUE simulation + candidate layer).

The DLL is built from Tools/rl/sim_shim (CMake, MSVC):
    cmake -S Tools/rl/sim_shim -B Tools/rl/sim_shim/build -G "Visual Studio 17 2022" -A x64
    cmake --build Tools/rl/sim_shim/build --config Release

API summary (see mutiny_bridge.cpp):
    mu_init(map, team_size, seed) -> obs_dim
    mu_reset(seed) -> obs_dim
    mu_is_done(), mu_winner(), mu_decision_type(), mu_decision_team()
    mu_num_candidates(), mu_candidate_features(buf, cap), mu_candidate_info(idx, buf)
    mu_apply(idx), mu_heuristic_pick(), mu_obs(perspective, buf, cap), mu_reward(team)
    mu_state_hash(), mu_auto_step(step)
"""

import ctypes
import os

import numpy as np

_HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_DLL = os.path.normpath(
    os.path.join(_HERE, "..", "sim_shim", "build", "Release", "mutiny_rl.dll")
)

# 5760 基础观察 + 4 维「时间/局势」（P0：回合进度、剩余回合比例、存活人数差、血量差）
OBS_DIM = 5764
# 40 维基础候选特征 + 4 维掩体/暴露特征（[40] 头顶掩体 [41] 锚暴露度 [42] 同锚可命中人数 [43] AOE 抱团人数）
NUM_FEATURES = 44
MAX_CANDIDATES = 384

MAP_DOCKS = 0
MAP_ARCHIPELAGO = 1
MAP_FLAGSHIP = 2

# ERlDecision
DEC_PLACEMENT = 0
DEC_SELECT_ACTOR = 1
DEC_SELF_THROW = 2
DEC_WEAPON = 3
DEC_PIECE = 4
DEC_PLACE_PROP = 5
DEC_CANNON_POS = 6
DEC_CANNON_AIM = 7

# EWeapon
WEAPON_NAMES = [
    "cherry", "dynamite", "rum", "banana", "parachute", "crate", "barrel",
    "seagull", "cannon", "anchor", "voodoo", "tidalwave", "boulder", "pieces",
]

# mu_winner() values
WINNER_NONE = -1
WINNER_RED = 0
WINNER_BLUE = 1
WINNER_DRAW = 2
WINNER_STALL_LOSS = 3  # 第 80 回合僵局判负：双方都算负


class MutinyEnv:
    """One headless 1v1 match instance (Red vs Blue, shared rules with the game)."""

    def __init__(self, dll_path=None):
        dll_path = dll_path or os.environ.get("MUTINY_RL_DLL") or DEFAULT_DLL
        if not os.path.exists(dll_path):
            raise FileNotFoundError(
                "mutiny_rl.dll not found at %s; build Tools/rl/sim_shim first" % dll_path
            )
        lib = ctypes.CDLL(dll_path)
        self.lib = lib
        c_int = ctypes.c_int
        c_float = ctypes.c_float
        c_uint64 = ctypes.c_uint64
        c_int_p = ctypes.POINTER(c_int)
        c_float_p = ctypes.POINTER(c_float)

        lib.mu_obs_dim.restype = c_int
        lib.mu_init.argtypes = [c_int, c_int, c_int]
        lib.mu_init.restype = c_int
        lib.mu_reset.argtypes = [c_int]
        lib.mu_reset.restype = c_int
        lib.mu_is_done.restype = c_int
        lib.mu_winner.restype = c_int
        lib.mu_phase.restype = c_int
        lib.mu_decision_type.restype = c_int
        lib.mu_decision_team.restype = c_int
        lib.mu_turn_number.restype = c_int
        lib.mu_num_candidates.restype = c_int
        lib.mu_candidate_feat_dim.restype = c_int
        lib.mu_candidate_features.argtypes = [c_float_p, c_int]
        lib.mu_candidate_features.restype = c_int
        lib.mu_candidate_info.argtypes = [c_int, c_int_p]
        lib.mu_candidate_info.restype = c_int
        lib.mu_apply.argtypes = [c_int]
        lib.mu_apply.restype = c_int
        lib.mu_heuristic_pick.restype = c_int
        lib.mu_obs.argtypes = [c_int, c_float_p, c_int]
        lib.mu_obs.restype = c_int
        lib.mu_team_positions.argtypes = [c_int, c_float_p, c_int]
        lib.mu_team_positions.restype = c_int
        lib.mu_reward.argtypes = [c_int]
        lib.mu_reward.restype = c_float
        lib.mu_team_stats.argtypes = [c_int, c_float_p]
        lib.mu_team_stats.restype = c_int
        lib.mu_phi.argtypes = [c_int]
        lib.mu_phi.restype = c_float
        lib.mu_state_hash.restype = c_uint64
        lib.mu_auto_step.argtypes = [c_int]
        lib.mu_auto_step.restype = c_int
        lib.mu_set_shaping_scale.argtypes = [c_float, c_float]
        lib.mu_set_shaping_scale.restype = None
        lib.mu_turn_penalty.argtypes = [c_int]
        lib.mu_turn_penalty.restype = c_float
        lib.mu_turn_limit.restype = c_int
        lib.mu_set_turn_limit.argtypes = [c_int]
        lib.mu_set_turn_limit.restype = None
        lib.mu_set_reward_flags.argtypes = [c_int]
        lib.mu_set_reward_flags.restype = None
        lib.mu_reward_flags.restype = c_int

        dll_feat_dim = int(lib.mu_candidate_feat_dim())
        if dll_feat_dim != NUM_FEATURES:
            raise RuntimeError(
                "mutiny_rl.dll emits %d candidate features but env.py expects %d; rebuild the DLL"
                % (dll_feat_dim, NUM_FEATURES)
            )
        dll_obs_dim = int(lib.mu_obs_dim())
        if dll_obs_dim != OBS_DIM:
            raise RuntimeError(
                "mutiny_rl.dll emits %d-dim observations but env.py expects %d; rebuild the DLL"
                % (dll_obs_dim, OBS_DIM)
            )
        self._feat_buf = np.zeros((MAX_CANDIDATES, NUM_FEATURES), dtype=np.float32)
        self._obs_buf = np.zeros(OBS_DIM, dtype=np.float32)
        self._info_buf = (c_int * 12)()
        self._stats_buf = (c_float * 14)()
        self.map_id = MAP_DOCKS
        self.team_size = 3
        self.seed = 0

    # ------------------------------------------------------------- lifecycle
    def reset(self, map_id=MAP_DOCKS, team_size=3, seed=0):
        self.map_id = map_id
        self.team_size = team_size
        self.seed = seed
        self.lib.mu_init(map_id, team_size, seed)
        return self.obs()

    def reset_seed(self, seed):
        self.seed = seed
        self.lib.mu_reset(seed)
        return self.obs()

    def is_done(self):
        return bool(self.lib.mu_is_done())

    def winner(self):
        return int(self.lib.mu_winner())

    def decision_type(self):
        return int(self.lib.mu_decision_type())

    def decision_team(self):
        return int(self.lib.mu_decision_team())

    def turn_number(self):
        return int(self.lib.mu_turn_number())

    # ------------------------------------------------------------- observations
    def obs(self, perspective=None):
        n = self.lib.mu_obs(
            int(perspective) if perspective is not None else 0,
            self._obs_buf.ctypes.data_as(ctypes.POINTER(ctypes.c_float)),
            OBS_DIM,
        )
        if n != OBS_DIM:
            raise RuntimeError("mu_obs wrote %d floats (expected %d)" % (n, OBS_DIM))
        return self._obs_buf.copy()

    def phase(self):
        """0 = placement, 1 = battle, 2 = done."""
        return int(self.lib.mu_phase())

    def team_positions(self, team):
        """[(x, y), ...] of the currently alive pirates of `team`."""
        buf = (ctypes.c_float * (2 * 40))()
        n = self.lib.mu_team_positions(int(team), buf, 40)
        return [(buf[i * 2], buf[i * 2 + 1]) for i in range(n)]

    def obs_dim(self):
        return int(self.lib.mu_obs_dim())

    def num_candidates(self):
        return int(self.lib.mu_num_candidates())

    def candidates(self):
        n = self.num_candidates()
        if n <= 0:
            return np.zeros((0, NUM_FEATURES), dtype=np.float32)
        if n > MAX_CANDIDATES:
            raise RuntimeError("env has %d candidates (> MAX_CANDIDATES=%d)" % (n, MAX_CANDIDATES))
        self.lib.mu_candidate_features(
            self._feat_buf.ctypes.data_as(ctypes.POINTER(ctypes.c_float)), n
        )
        return self._feat_buf[:n].copy()

    def candidate_info(self, index):
        ok = self.lib.mu_candidate_info(index, self._info_buf)
        if not ok:
            raise IndexError(index)
        b = self._info_buf
        return {
            "decision": int(b[0]), "weapon": int(b[1]), "actor": int(b[2]), "target": int(b[3]),
            "is_end": bool(b[4]), "is_noop": bool(b[5]), "is_mode_switch": bool(b[6]),
            "vel": (int(b[7]), int(b[8])), "pos": (int(b[9]), int(b[10])), "param": int(b[11]) / 1000.0,
        }

    # ------------------------------------------------------------- actions
    def apply(self, index):
        return bool(self.lib.mu_apply(int(index)))

    def heuristic_pick(self):
        return int(self.lib.mu_heuristic_pick())

    def reward(self, team):
        return float(self.lib.mu_reward(int(team)))

    def team_stats(self, team):
        """累计统计（reward v6 报表用）：
        aoe_extra, aoe_shots, crate_blocks, anchor_risk, anchor_cluster,
        taken_enemy, damage_enemy, anchor_damage, anchor_uses, kills.
        """
        if not self.lib.mu_team_stats(int(team), self._stats_buf):
            raise RuntimeError("mu_team_stats failed")
        b = self._stats_buf
        return {
            "aoe_extra": float(b[0]), "aoe_shots": float(b[1]), "crate_blocks": float(b[2]),
            "anchor_risk": float(b[3]), "anchor_cluster": float(b[4]),
            "taken_enemy": float(b[5]), "damage_enemy": float(b[6]),
            "anchor_damage": float(b[7]), "anchor_uses": float(b[8]), "kills": float(b[9]),
            "crate_uses": float(b[10]), "crate_shielded": float(b[11]),
            "min_enemy_dist": float(b[12]), "roof_dug": float(b[13]),
        }

    def phi(self, team):
        return float(self.lib.mu_phi(int(team)))

    def state_hash(self):
        return int(self.lib.mu_state_hash())

    def auto_step(self, step_index):
        return int(self.lib.mu_auto_step(int(step_index)))

    # ------------------------------------------------------------- reward config
    def set_shaping_scale(self, event_scale, phi_scale):
        """Reward v4: event terms default 1/3, potential shaping default 1/2 (0 = off)."""
        self.lib.mu_set_shaping_scale(float(event_scale), float(phi_scale))

    def set_reward_flags(self, flags):
        """reward v6 开关：bit0 = AOE/木箱挡弹奖励，bit1 = 掩体暴露惩罚（3 = 全开）。"""
        self.lib.mu_set_reward_flags(int(flags))

    def reward_flags(self):
        return int(self.lib.mu_reward_flags())

    def turn_penalty(self, turn):
        return float(self.lib.mu_turn_penalty(int(turn)))

    def turn_limit(self):
        return int(self.lib.mu_turn_limit())

    def set_turn_limit(self, limit):
        """Override the stall-judge turn limit for this match (<= 0 = no limit)."""
        self.lib.mu_set_turn_limit(int(limit))
