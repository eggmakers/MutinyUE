// Headless RL bridge for MutinyUE: C ABI over FRlFlow (turn flow + candidate layer)
// used by the Python training environment (Tools/rl/mutiny_rl/env.py).
//
// Build: see CMakeLists.txt in this folder (produces mutiny_rl.dll).

#include <cmath>
#include <cstdint>
#include <cstring>

#include "Sim/MutinyRlFlow.h"
#include "Sim/MutinyRlObs.h"

#if defined(_WIN32)
#define MU_EXPORT extern "C" __declspec(dllexport)
#else
#define MU_EXPORT extern "C"
#endif

namespace
{
	FRlFlow GFlow;
	TArray<FRlCandidate> GCands;
	bool GCandValid = false;

	const int32 ObsDim = MutinyRlObs::ObsDim; // 24 + 20*28 + 32*12 + 8*5 + 16*5 + 64*36*2 + 64
	const float Gamma = 0.995f;

	// --- reward configuration (RL_PLAN §4.3 v4) ---
	// 事件项与势函数权重按 v4 下调（1/3 与 1/2），让终局 ±1 主导；训练末段可由 Python 侧退火到 0。
	const float DefaultEventScale = 1.f / 3.f;
	const float DefaultPhiScale = 0.5f;
	float GEventScale = DefaultEventScale;
	float GPhiScale = DefaultPhiScale;

	// 僵局惩罚：从 TurnLimit 的 3/8 处开始每回合扣分，逐回合翻倍，封顶 0.1；到 TurnLimit 直接判负（见 FRlFlow::TurnLimit）。
	// 3v3: 第 30 回合起；10v10 (200 回合): 第 75 回合起。
	const float TurnPenaltyBase = 0.01f;
	const float TurnPenaltyTotal = 5.f; // 僵局扣分总量大致封顶 5 分，不随回合上限变大
	int32 GPenaltyTurn[2] = { 1, 1 };
	// reward v6 开关（消融实验用）：bit0 = AOE 多杀/木箱挡弹奖励，bit1 = 掩体暴露惩罚
	int32 GRewardFlags = 3;
	int32 GBattleStartTurn = -1; // 正式开打时的 TurnNumber（用于前五回合的摆阵暴露惩罚）

	int32 TurnPenaltyStartFor(int32 Limit)
	{
		return FMath::Max(20, static_cast<int32>(FMath::RoundToInt(Limit * 0.375f)));
	}

	float TurnPenaltyAt(int32 Turn)
	{
		const int32 Start = TurnPenaltyStartFor(GFlow.TurnLimit);
		if (Turn < Start) return 0.f;
		// 每回合翻倍，但封顶按「剩余回合数」反推：3v3 (80) = 0.1/回合（与旧版一致），10v10 (750) ≈ 0.0107/回合。
		const float Cap = TurnPenaltyTotal / static_cast<float>(FMath::Max(1, GFlow.TurnLimit - Start));
		float P = FMath::Min(TurnPenaltyBase, Cap);
		for (int32 t = Start; t < Turn; ++t)
		{
			P *= 2.f;
			if (P >= Cap) return Cap;
		}
		return P;
	}

	float RUseForWeapon(int32 Wi)
	{
		// r_use(w) from Tools/rl/RL_PLAN.md §4.3
		static const float Table[NumWeapons] = {
			0.008f, // Cherry
			0.020f, // Dynamite
			0.011f, // Rum
			0.024f, // Banana
			0.018f, // Parachute
			0.020f, // Crate (per crate; 0.002 -> 0.006 -> 0.012 -> 0.020 so the AI actually uses cover)
			0.018f, // Barrel (per barrel)
			0.014f, // Seagull (per bomb)
			0.016f, // Cannon
			0.026f, // Anchor
			0.010f, // Voodoo (main reward is the drown bonus)
			0.030f, // TidalWave
			0.006f, // Boulder
			0.007f, // Pieces (per coin)
		};
		return (Wi >= 0 && Wi < NumWeapons) ? Table[Wi] : 0.f;
	}

	struct FTeamSnap
	{
		float DamageEnemy = 0.f;
		float DamageFriendly = 0.f;
		int32 Kills = 0;
		int32 IndirectKills = 0;
		int32 FriendlyKills = 0;
		int32 OwnDeaths = 0;
		float TakenEnemy = 0.f; // 被敌方打中的伤害总量（用于前五回合的摆阵暴露惩罚）
		int32 Chests = 0;
		int32 Ammo = 0;
		int32 DrownVoodoo = 0;
		// 摆阵抱团度：己方海盗两两相距越近、对手一发范围武器能打中越多人。
		float ClusterVuln = 0.f;
		// reward v6：AOE 多杀 / 木箱挡弹 / 掩体暴露
		int32 AoeExtra = 0;
		int32 AoeShots = 0;
		int32 CrateBlocks = 0;
		int32 CrateShielded = 0;
		float RoofDug = 0.f; // 把敌人头顶掩体炸薄的总厚度（100px 单位）
		float AnchorRisk = 0.f;  // 己方被一发锚命中时的受伤比例之和（0 = 全在掩体里）
		int32 AnchorCluster = 0; // 一发锚能同时命中多人的额外人数之和
		float MinEnemyDist = 100000.f; // 己方存活海盗到最近敌人的最小距离（追人奖励用）
		float WeaponDamage[NumWeapons];
		int32 WeaponUses[NumWeapons];
		int32 WeaponHits[NumWeapons];
		int32 Steps = 0;
		int32 Passes = 0;

		FTeamSnap() { FMemory::Memzero(WeaponUses, sizeof(WeaponUses)); FMemory::Memzero(WeaponHits, sizeof(WeaponHits)); FMemory::Memzero(WeaponDamage, sizeof(WeaponDamage)); }
	};

	FTeamSnap GSnap[2];
	float GLastPhi[2] = { 0.f, 0.f };
	bool GTerminal[2] = { false, false };
	int32 GRiskTurn[2] = { -1, -1 };

	FTeamSnap TakeSnap(const FRlFlow& Flow, int32 Team)
	{
		FTeamSnap S;
		const MutinySim& Sim = Flow.Sim;
		for (int32 i = 0; i < Sim.PirateStats.Num(); ++i)
		{
			const FPirateStats& St = Sim.PirateStats[i];
			if (static_cast<int32>(St.Team) != Team) continue;
			S.DamageEnemy += St.DamageEnemy;
			S.DamageFriendly += St.DamageFriendly;
			S.Kills += St.Kills;
			S.IndirectKills += St.IndirectKills;
			S.FriendlyKills += St.FriendlyKills;
			S.TakenEnemy += St.TakenEnemy;
			S.Chests += St.ChestsOpened;
			S.DrownVoodoo += St.DrownKillsByWeapon[static_cast<int32>(EWeapon::Voodoo)];
			S.AoeExtra += St.AoeExtra;
			S.AoeShots += St.AoeShots;
			S.CrateBlocks += St.CrateBlocks;
			S.CrateShielded += St.CrateShielded;
			S.RoofDug += St.RoofDug;
			for (int32 w = 0; w < NumWeapons; ++w)
			{
				S.WeaponUses[w] += St.WeaponUses[w];
				S.WeaponHits[w] += St.WeaponHits[w];
				S.WeaponDamage[w] += St.WeaponDamage[w];
			}
		}
		TArray<FVector2D> Mine;
		TArray<FVector2D> Theirs;
		for (int32 i = 0; i < Sim.Pirates.Num(); ++i)
		{
			const FPirate& P = Sim.Pirates[i];
			if (!P.bAlive)
			{
				if (static_cast<int32>(P.Team) == Team) S.OwnDeaths += 1;
				continue;
			}
			if (static_cast<int32>(P.Team) == Team) Mine.Add(P.Pos);
			else Theirs.Add(P.Pos);
			if (static_cast<int32>(P.Team) != Team) continue;
			for (int32 w = 1; w < NumWeapons; ++w)
			{
				if (P.Ammo[w] > 0) S.Ammo += P.Ammo[w];
			}
		}
		for (int32 a = 0; a < Mine.Num(); ++a)
		{
			for (int32 b = 0; b < Theirs.Num(); ++b)
			{
				S.MinEnemyDist = FMath::Min(S.MinEnemyDist, static_cast<float>(FVector2D::Distance(Mine[a], Theirs[b])));
			}
		}
		// 一对海盗相距 < ClusterRadius 就意味着被一发范围武器同时轰到（炸药 110 / 锤 115 / 降落伞 120 半径，两人间距 < 2R 即可被一发打中）。
		{
			const float ClusterRadius = 200.f;
			for (int32 a = 0; a < Mine.Num(); ++a)
			{
				for (int32 b = a + 1; b < Mine.Num(); ++b)
				{
					const float D = static_cast<float>(FVector2D::Distance(Mine[a], Mine[b]));
					if (D < ClusterRadius) S.ClusterVuln += (ClusterRadius - D) / ClusterRadius;
				}
			}
		}
		// 掩体暴露（reward v6）：锚从顶端垂直砸落，头顶没有地形掩体的人会被正中。
		for (int32 a = 0; a < Mine.Num(); ++a)
		{
			S.AnchorRisk += MutinyCandidates::AnchorExposure(Sim, Mine[a]);
			const int32 Hit = MutinyCandidates::AnchorClusterCount(Sim, static_cast<ETeam>(Team), Mine[a]);
			if (Hit > 1) S.AnchorCluster += Hit - 1;
		}
		S.Steps = Flow.Counters.DecisionSteps[Team];
		S.Passes = Flow.Counters.Passes[Team];
		return S;
	}

	float ComputePhi(const FRlFlow& Flow, int32 Team)
	{
		if (Flow.Sim.Phase != EBattlePhase::Battle) return 0.f;
		const float Max0 = static_cast<float>(FMath::Max(1, Flow.TeamSize)) * 100.f;
		const float MyHp = Flow.Sim.TeamHp(static_cast<ETeam>(Team));
		const float EnHp = Flow.Sim.TeamHp(static_cast<ETeam>(1 - Team));
		return (Max0 - MyHp) / Max0 - (Max0 - EnHp) / Max0;
	}

	void ResetRewardState()
	{
		for (int32 t = 0; t < 2; ++t)
		{
			GSnap[t] = TakeSnap(GFlow, t);
			GLastPhi[t] = ComputePhi(GFlow, t);
			GTerminal[t] = false;
			GPenaltyTurn[t] = GFlow.Sim.TurnNumber;
			GRiskTurn[t] = -1;
		}
		GBattleStartTurn = -1;
		GCandValid = false;
	}

	const TArray<FRlCandidate>& EnsureCandidates()
	{
		if (!GCandValid)
		{
			GFlow.GenerateCandidates(GCands);
			GCandValid = true;
		}
		return GCands;
	}
}

// ---------------------------------------------------------------------------
// C ABI
// ---------------------------------------------------------------------------

MU_EXPORT int32 mu_obs_dim()
{
	return ObsDim;
}

MU_EXPORT int32 mu_init(int32 Map, int32 TeamSize, int32 Seed)
{
	GFlow.InitMatch(static_cast<EMapId>(Map), TeamSize, Seed);
	ResetRewardState();
	return ObsDim;
}

MU_EXPORT int32 mu_reset(int32 Seed)
{
	// Re-init with same map/team size but a new seed.
	GFlow.InitMatch(GFlow.Sim.MapId, GFlow.TeamSize, Seed);
	ResetRewardState();
	return ObsDim;
}

MU_EXPORT int32 mu_is_done()
{
	return GFlow.IsDone() ? 1 : 0;
}

MU_EXPORT int32 mu_winner()
{
	return GFlow.WinnerTeam;
}

MU_EXPORT int32 mu_phase()
{
	return static_cast<int32>(GFlow.Phase);
}

MU_EXPORT int32 mu_decision_type()
{
	return static_cast<int32>(GFlow.Decision);
}

MU_EXPORT int32 mu_decision_team()
{
	return static_cast<int32>(GFlow.DecisionTeam);
}

MU_EXPORT int32 mu_turn_number()
{
	return GFlow.Sim.TurnNumber;
}

MU_EXPORT int32 mu_num_candidates()
{
	return EnsureCandidates().Num();
}

MU_EXPORT int32 mu_candidate_feat_dim()
{
	return RLNumCandidateFeatures;
}

// 每队累计的 AOE / 掩体统计（reward v6 报表用）：
// [0] AoeExtra  [1] AoeShots  [2] CrateBlocks  [3] AnchorRisk  [4] AnchorCluster
// [5] TakenEnemy  [6] DamageEnemy  [7] AnchorDamage(自己用锚打出的伤害)  [8] AnchorUses  [9] Kills
// [10] CrateUses  [11] CrateShieldedHits(被木箱减半的爆炸命中次数)
MU_EXPORT int32 mu_team_stats(int32 Team, float* Out)
{
	if (Team < 0 || Team > 1 || Out == nullptr) return 0;
	const FTeamSnap Now = TakeSnap(GFlow, Team);
	Out[0] = static_cast<float>(Now.AoeExtra);
	Out[1] = static_cast<float>(Now.AoeShots);
	Out[2] = static_cast<float>(Now.CrateBlocks);
	Out[3] = Now.AnchorRisk;
	Out[4] = static_cast<float>(Now.AnchorCluster);
	Out[5] = Now.TakenEnemy;
	Out[6] = Now.DamageEnemy;
	Out[7] = Now.WeaponDamage[static_cast<int32>(EWeapon::Anchor)];
	Out[8] = static_cast<float>(Now.WeaponUses[static_cast<int32>(EWeapon::Anchor)]);
	Out[9] = static_cast<float>(Now.Kills + Now.IndirectKills);
	Out[10] = static_cast<float>(Now.WeaponUses[static_cast<int32>(EWeapon::Crate)]);
	Out[11] = static_cast<float>(Now.CrateShielded);
	Out[12] = Now.MinEnemyDist;
	Out[13] = Now.RoofDug;
	return 1;
}

MU_EXPORT int32 mu_candidate_features(float* Out, int32 MaxCands)
{
	const TArray<FRlCandidate>& C = EnsureCandidates();
	const int32 N = FMath::Min(C.Num(), MaxCands);
	for (int32 i = 0; i < N; ++i)
	{
		FMemory::Memcpy(Out + i * RLNumCandidateFeatures, C[i].Feat, sizeof(float) * RLNumCandidateFeatures);
	}
	return N;
}

MU_EXPORT int32 mu_candidate_info(int32 Index, int32* OutInfo)
{
	// OutInfo: [decision, weapon, actorId, targetId, isEnd, isNoop, isModeSwitch, velX*1000, velY*1000, posX, posY, param*1000]
	const TArray<FRlCandidate>& C = EnsureCandidates();
	if (Index < 0 || Index >= C.Num()) return 0;
	const FRlCandidate& K = C[Index];
	OutInfo[0] = static_cast<int32>(K.Decision);
	OutInfo[1] = static_cast<int32>(K.Weapon);
	OutInfo[2] = K.ActorId;
	OutInfo[3] = K.TargetId;
	OutInfo[4] = K.bEndAction ? 1 : 0;
	OutInfo[5] = K.bNoOp ? 1 : 0;
	OutInfo[6] = K.bModeSwitch ? 1 : 0;
	OutInfo[7] = static_cast<int32>(K.Vel.X);
	OutInfo[8] = static_cast<int32>(K.Vel.Y);
	OutInfo[9] = static_cast<int32>(K.Pos.X);
	OutInfo[10] = static_cast<int32>(K.Pos.Y);
	OutInfo[11] = static_cast<int32>(K.Param * 1000.f);
	return 1;
}

MU_EXPORT int32 mu_apply(int32 Index)
{
	const TArray<FRlCandidate>& C = EnsureCandidates();
	if (Index < 0 || Index >= C.Num()) return 0;
	const bool bOk = GFlow.ApplyCandidate(C[Index]);
	GCandValid = false;
	return bOk ? 1 : 0;
}

MU_EXPORT int32 mu_heuristic_pick()
{
	const TArray<FRlCandidate>& C = EnsureCandidates();
	if (C.Num() == 0) return -1;
	int32 BestIdx = -1;
	int32 EndIdx = -1;
	float Best = -1e30f;
	for (int32 i = 0; i < C.Num(); ++i)
	{
		const FRlCandidate& K = C[i];
		if (K.bEndAction || K.bNoOp)
		{
			if (EndIdx < 0 && K.bEndAction) EndIdx = i;
			continue;
		}
		const float S = MutinyCandidates::ScoreCandidate(GFlow.Sim, K);
		if (S > Best)
		{
			Best = S;
			BestIdx = i;
		}
	}
	if (BestIdx >= 0 && Best > 0.f) return BestIdx;
	if (EndIdx >= 0) return EndIdx;
	return BestIdx >= 0 ? BestIdx : 0;
}

MU_EXPORT int32 mu_team_positions(int32 Team, float* OutXY, int32 MaxCount)
{
	// 当前活着的某队海盗坐标（x,y 交替），用于摆阵抱团度报告。
	int32 N = 0;
	for (int32 i = 0; i < GFlow.Sim.Pirates.Num() && N < MaxCount; ++i)
	{
		const FPirate& P = GFlow.Sim.Pirates[i];
		if (!P.bAlive || static_cast<int32>(P.Team) != Team) continue;
		OutXY[N * 2 + 0] = static_cast<float>(P.Pos.X);
		OutXY[N * 2 + 1] = static_cast<float>(P.Pos.Y);
		++N;
	}
	return N;
}

MU_EXPORT int32 mu_obs(int32 Perspective, float* Out, int32 Cap)
{
	if (Cap < ObsDim) return 0;
	MutinyRlObs::Build(GFlow.Sim, Perspective, GFlow.ActorId, GFlow.TeamSize, GFlow.DecisionTeam, Out);
	return ObsDim;
}

MU_EXPORT float mu_reward(int32 Team)
{
	if (Team < 0 || Team > 1) return 0.f;
	const FTeamSnap Now = TakeSnap(GFlow, Team);
	const FTeamSnap& Prev = GSnap[Team];
	float R = 0.f;
	float Events = 0.f;
	Events += 0.002f * (Now.DamageEnemy - Prev.DamageEnemy);
	Events += 0.06f * static_cast<float>(Now.Kills - Prev.Kills);
	Events += 0.06f * static_cast<float>(Now.IndirectKills - Prev.IndirectKills);
	Events -= 0.06f * static_cast<float>(Now.OwnDeaths - Prev.OwnDeaths);
	Events += 0.05f * static_cast<float>(Now.Chests - Prev.Chests);
	Events += 0.005f * static_cast<float>(Now.Ammo - Prev.Ammo);
	Events += 0.20f * static_cast<float>(Now.DrownVoodoo - Prev.DrownVoodoo);
	float RUse = 0.f; // 武器使用奖励：它单独算，退火后也保留一定下限（否则木箱/火药桶这类“不直接造伤害”的武器会被完全忘掉）。
	for (int32 w = 0; w < NumWeapons; ++w)
	{
		const int32 Uses = Now.WeaponUses[w] - Prev.WeaponUses[w];
		if (Uses <= 0) continue;
		const int32 Hits = FMath::Min(Now.WeaponHits[w] - Prev.WeaponHits[w], Uses);
		const float Use = RUseForWeapon(w);
		if (w == static_cast<int32>(EWeapon::Crate) || w == static_cast<int32>(EWeapon::Barrel))
		{
			RUse += Use * static_cast<float>(Uses);
		}
		else
		{
			RUse += Use * (0.25f * static_cast<float>(Uses) + 0.75f * static_cast<float>(Hits));
		}
	}
	Events -= 0.001f * static_cast<float>(Now.Steps - Prev.Steps);
	Events -= 0.01f * static_cast<float>(Now.Passes - Prev.Passes);
	R += GEventScale * Events; // v4: 事件项默认 ×1/3
	R += FMath::Max(GEventScale, 0.4f) * RUse; // 武器使用奖励：退火期保底 ×0.4

	// --- reward v5（2026-12-28）：摆阵抱团 + 早回合被打中 + 误伤，退火期保底 ×0.5（不会被彻底忘掉） ---
	float Safety = 0.f;
	const float SizeF = static_cast<float>(FMath::Max(1, GFlow.TeamSize));
	if (GFlow.Sim.Phase == EBattlePhase::Placement)
	{
		// 摆阵：把人摆得太挤（对手一发范围武器能同时打中多人）→ 扣分
		const float Growth = Now.ClusterVuln - Prev.ClusterVuln;
		if (Growth > 0.f) Safety -= 0.25f * Growth;
		// reward v6：头顶没掩体（敌人一发锚就能打中）→ 扣分；一发锚能同时打中多人 → 再扣
		if (GRewardFlags & 2)
		{
			// P2：10v10 用 2.5 会把蓝方训成「全员进洞不出手」（暴露度 0.000、胜率只有 31.7%），
			// 所以大队伍把系数降到 1.2 / 0.8；3v3、5v5 保持原来的 2.5 / 1.5。
			const bool bBigTeam = GFlow.TeamSize >= 8;
			const float RiskW = bBigTeam ? 1.2f : 2.5f;
			const float ClusterW = bBigTeam ? 0.8f : 1.5f;
			const float RiskGrowth = (Now.AnchorRisk - Prev.AnchorRisk) / SizeF;
			if (RiskGrowth > 0.f) Safety -= RiskW * RiskGrowth;
			const float AnchorClusterGrowth = static_cast<float>(Now.AnchorCluster - Prev.AnchorCluster) / SizeF;
			if (AnchorClusterGrowth > 0.f) Safety -= ClusterW * AnchorClusterGrowth;
		}
	}
	else if (GFlow.Sim.Phase == EBattlePhase::Battle)
	{
		// 摆阵暴露惩罚：摆阵后敌人第 1 回合就能打中你→重罚；第 2~5 回合仍能打中则每回合扣分减半（轻微惩罚）。
		if (GBattleStartTurn < 0) GBattleStartTurn = GFlow.Sim.TurnNumber;
		const int32 BattleTurn = GFlow.Sim.TurnNumber - GBattleStartTurn + 1;
		if (BattleTurn >= 1 && BattleTurn <= 5)
		{
			const float Taken = Now.TakenEnemy - Prev.TakenEnemy;
			if (Taken > 0.f)
			{
				// 按队伍人数归一：3v3 基准 0.05/点，10v10 → 0.015/点（一发锚 45 伤害 ≈ 0.68 分）
				const float Base = 0.05f * FMath::Clamp(3.f / SizeF, 0.3f, 1.f);
				float W = Base;
				for (int32 t = 1; t < BattleTurn; ++t) W *= 0.5f;
				Safety -= W * Taken;
			}
		}
		// reward v6 掩体意识：每回合按「露头比例」扣一次（按回合计费，同一回合内的多个决策步不重复扣），
		// 总量封顶 ≈0.6/局（1.2 * 0.5 退火保底），不会盖过终局 ±1。
		if ((GRewardFlags & 2) && GRiskTurn[Team] != GFlow.Sim.TurnNumber)
		{
			GRiskTurn[Team] = GFlow.Sim.TurnNumber;
			const float Norm = FMath::Clamp(Now.AnchorRisk / SizeF, 0.f, 1.f);
			Safety -= (1.2f / static_cast<float>(FMath::Max(1, GFlow.TurnLimit))) * Norm;
		}
	}
	// 「追上去」奖励（reward v6.1，2026-12-28）：10v10 后期双方常隔着 1000+px（樱桃最大射程 ~650px），
	// 750 回合的终局信号被 γ 折没了，AI 只会原地跳、打不出手 → 僵局。
	// 只在「自己行动、距离还在射程外」时按缩短量给密集奖励（对手行动不计，避免白拿）。
	if (GFlow.Sim.Phase == EBattlePhase::Battle && static_cast<int32>(GFlow.DecisionTeam) == Team)
	{
		const float Closed = Prev.MinEnemyDist - Now.MinEnemyDist;
		if (Now.MinEnemyDist > 450.f)
		{
			if (Closed > 2.f) R += 0.30f * FMath::Min(Closed, 400.f) / 400.f;
			// 射程外还拉开距离 = 拖延（实测残局 1v1 相隔 2313px 时红方每回合往反方向跳）→ 反向小惩罚
			else if (Closed < -2.f) R -= 0.10f * FMath::Min(-Closed, 400.f) / 400.f;
		}
	}
	{
		// 清场：击倒敌人额外 +分（不退火）—— 大队伍对局里推动 AI 把人清完，而不是拖到僵局
		const float Kills = static_cast<float>((Now.Kills - Prev.Kills) + (Now.IndirectKills - Prev.IndirectKills));
		if (Kills > 0.f) Safety += 0.08f * Kills;
	}
	{
		// 误伤：打到自己人比 v4 严 5 倍（0.004 → 0.02/点），误杀另扣 0.25/人
		const float FriendlyDmg = Now.DamageFriendly - Prev.DamageFriendly;
		if (FriendlyDmg > 0.f) Safety -= 0.02f * FriendlyDmg;
		const int32 FriendlyKills = Now.FriendlyKills - Prev.FriendlyKills;
		if (FriendlyKills > 0) Safety -= 0.25f * static_cast<float>(FriendlyKills);
	}
	R += FMath::Max(GEventScale, 0.5f) * Safety;

	// --- reward v6（2026-12-28）：AOE 多杀奖励（不参与退火，始终生效）+ 木箱挡弹 ---
	if (GRewardFlags & 1)
	{
		// 一发武器打中第 2 个及以后的敌人：每个 +0.15；一发打中 ≥2 人（AoeShots）：额外 +0.06。
		// 打中 3 人 = +0.36、4 人 = +0.51，远大于一次击倒（约 0.1），逼 AI 去找 AOE 机会。
		const int32 Extra = Now.AoeExtra - Prev.AoeExtra;
		if (Extra > 0) R += 0.15f * static_cast<float>(Extra);
		const int32 MultiShots = Now.AoeShots - Prev.AoeShots;
		if (MultiShots > 0) R += 0.06f * static_cast<float>(MultiShots);
		// 自己摆的木箱挡下敌方一发 → +0.10（掩体确实有用）
		const int32 Blocks = Now.CrateBlocks - Prev.CrateBlocks;
		if (Blocks > 0) R += 0.10f * static_cast<float>(Blocks);
		// P4：木箱把一次爆炸伤害减半（己方海盗被木箱挡住）→ +0.08 / 人次
		const int32 Shaded = Now.CrateShielded - Prev.CrateShielded;
		if (Shaded > 0) R += 0.08f * static_cast<float>(Shaded);
		// reward v6.2 挖掩体：把敌人头顶的掩体炸薄 100px → +0.10（不退火）。
		// 10v10 残局里对手躲在洞里打不到，只有把洞顶炸开才有机会，这里给它一个密集梯度。
		const float Dug = Now.RoofDug - Prev.RoofDug;
		if (Dug > 0.f) R += 0.10f * Dug;
	}

	const float Phi = ComputePhi(GFlow, Team);
	R += GPhiScale * (Gamma * Phi - GLastPhi[Team]); // v4: 势函数默认 ×1/2
	GLastPhi[Team] = Phi;

	// 僵局惩罚：第 30 回合起每回合扣分（逐回合翻倍，0.1 封顶），到第 80 回合直接判负。
	if (GFlow.Sim.Phase == EBattlePhase::Battle)
	{
		for (int32 T = GPenaltyTurn[Team] + 1; T <= GFlow.Sim.TurnNumber; ++T)
		{
			R -= TurnPenaltyAt(T);
		}
	}
	GPenaltyTurn[Team] = GFlow.Sim.TurnNumber;

	if (GFlow.IsDone() && !GTerminal[Team])
	{
		GTerminal[Team] = true;
		if (GFlow.WinnerTeam == FRlFlow::WinnerStallLoss) R -= 1.f; // 僵局判负：双方都 -1
		else if (GFlow.WinnerTeam == Team) R += 1.f;
		else if (GFlow.WinnerTeam == 1 - Team) R -= 1.f;
	}

	GSnap[Team] = Now;
	return R;
}

MU_EXPORT void mu_set_shaping_scale(float EventScale, float PhiScale)
{
	GEventScale = EventScale;
	GPhiScale = PhiScale;
}

MU_EXPORT float mu_turn_penalty(int32 Turn)
{
	return TurnPenaltyAt(Turn);
}

MU_EXPORT void mu_set_reward_flags(int32 Flags)
{
	// reward v6 消融开关：bit0 = AOE 多杀/木箱挡弹奖励，bit1 = 掩体暴露惩罚（默认 3 = 全开）
	GRewardFlags = Flags;
}

MU_EXPORT int32 mu_reward_flags()
{
	return GRewardFlags;
}

MU_EXPORT int32 mu_turn_limit()
{
	return GFlow.TurnLimit;
}

MU_EXPORT void mu_set_turn_limit(int32 Limit)
{
	// 实验用：Limit <= 0 表示取消回合上限（无僵局判负）。
	GFlow.TurnLimit = Limit > 0 ? Limit : 100000;
}

MU_EXPORT float mu_phi(int32 Team)
{
	return ComputePhi(GFlow, Team);
}

MU_EXPORT uint64 mu_state_hash()
{
	return GFlow.StateHash();
}

// Deterministic pseudo-policy used by the determinism / cross-build hash check.
MU_EXPORT int32 mu_auto_step(int32 StepIndex)
{
	const TArray<FRlCandidate>& C = EnsureCandidates();
	if (C.Num() == 0) return -1;
	const int32 Idx = (StepIndex * 7 + 3) % C.Num();
	if (!GFlow.ApplyCandidate(C[Idx])) return -1;
	GCandValid = false;
	return Idx;
}

// --- debug helpers ---
MU_EXPORT int32 mu_debug_candidate_apply(int32 Index)
{
	return mu_apply(Index);
}

MU_EXPORT int32 mu_candidate_f64(int32 Index, double* Out)
{
	// Out (10 doubles): velX, velY, posX, posY, aimX, aimY, param, actorId, targetId, weapon
	const TArray<FRlCandidate>& C = EnsureCandidates();
	if (Index < 0 || Index >= C.Num()) return 0;
	const FRlCandidate& K = C[Index];
	Out[0] = K.Vel.X;
	Out[1] = K.Vel.Y;
	Out[2] = K.Pos.X;
	Out[3] = K.Pos.Y;
	Out[4] = K.Param;
	Out[5] = 0.0;
	Out[6] = static_cast<double>(K.ActorId);
	Out[7] = static_cast<double>(K.TargetId);
	Out[8] = static_cast<double>(static_cast<int32>(K.Weapon));
	Out[9] = K.bEndAction ? 1.0 : 0.0;
	return 1;
}

MU_EXPORT float mu_debug_team_hp(int32 Team)
{
	return GFlow.Sim.TeamHp(static_cast<ETeam>(Team));
}

MU_EXPORT int32 mu_debug_num_pirates()
{
	return GFlow.Sim.Pirates.Num();
}

MU_EXPORT int32 mu_debug_pirate(int32 Index, float* Out)
{
	// Out: [alive, team, hp, x, y, ammoTotal, drownKillsVoodoo, kills, indirectKills, chests, ..., damageEnemy]
	if (Index < 0 || Index >= GFlow.Sim.Pirates.Num()) return 0;
	const FPirate& P = GFlow.Sim.Pirates[Index];
	Out[0] = P.bAlive ? 1.f : 0.f;
	Out[1] = static_cast<float>(P.Team);
	Out[2] = P.Hp;
	Out[3] = static_cast<float>(P.Pos.X);
	Out[4] = static_cast<float>(P.Pos.Y);
	float Ammo = 0.f;
	for (int32 w = 1; w < NumWeapons; ++w) Ammo += static_cast<float>(FMath::Max(0, P.Ammo[w]));
	Out[5] = Ammo;
	const FPirateStats* St = GFlow.Sim.FindStats(P.Id);
	Out[6] = St ? static_cast<float>(St->DrownKillsByWeapon[static_cast<int32>(EWeapon::Voodoo)]) : 0.f;
	Out[7] = St ? static_cast<float>(St->Kills) : 0.f;
	Out[8] = St ? static_cast<float>(St->IndirectKills) : 0.f;
	Out[9] = St ? static_cast<float>(St->ChestsOpened) : 0.f;
	Out[10] = St ? St->DamageEnemy : 0.f;
	Out[11] = St ? St->DamageFriendly : 0.f;
	return 1;
}
