#pragma once

#include "CoreMinimal.h"
#include "Sim/MutinySim.h"
#include "Sim/MutinyCandidates.h"

// ---------------------------------------------------------------------------
// Headless / shared turn-flow for RL training. Mirrors AMutinyGameMode's flow
// (Solo pattern: Red places first, Red acts first) so training matches the game:
//   Placement: Red/Blue alternating, captain first
//   Battle:    Red -> Blue alternating, each side makes 1..N decisions per turn
//   Turn end:  DropTurnChest + ClearActionState + TurnNumber++
//   Parachute: WindX steered toward the chosen target X (as in UpdateBattle)
//   Banana:    optional timed detonation via DetonateBanana()
// ---------------------------------------------------------------------------

enum class ERlFlowPhase : uint8
{
	Placement = 0,
	Battle,
	Done
};

struct FRlTeamSlot
{
	ETeam Team = ETeam::Red;
};

struct FRlRewardCounters
{
	int32 DecisionSteps[2] = { 0, 0 };
	int32 Passes[2] = { 0, 0 };
};

class FRlFlow
{
public:
	MutinySim Sim;
	ERlFlowPhase Phase = ERlFlowPhase::Placement;
	int32 TeamSize = 3;
	uint32 Seed = 0;
	uint32 Salt = 0;

	TArray<FRlTeamSlot> PlacementSlots;
	int32 PlacementSlotIndex = 0;
	TArray<FRlTeamSlot> BattleSlots;
	int32 BattleSlotIndex = 0;

	ETeam DecisionTeam = ETeam::Red;
	ERlDecision Decision = ERlDecision::Placement;
	int32 ActorId = -1;

	// -1 未结束, 0 红胜, 1 蓝胜, 2 平局, 3 僵局判负(双方都算负)
	int32 WinnerTeam = -1;
	int32 TurnActions = 0;

	// 僵局规则（仅 RL 环境，UE 对局不变）：第 TurnLimit 回合仍无胜者 → 双方判负（WinnerTeam=3）。
	// 实测（§16）：3v3 一般 10~20 回合，5v5 一般 30~50，10v10 自然分胜负中位 ~750 回合。
	// 所以按队伍人数分档：3v3 = 80，5v5 = 150，10v10 = 750。
	static constexpr int32 TurnLimitMin = 80;
	static constexpr int32 TurnLimitMax = 750;
	int32 TurnLimit = 80;
	static constexpr int32 WinnerStallLoss = 3;

	// 分档回合上限（也用于观察里的「回合进度」特征，保证训练/推理同一套口径）
	static int32 TurnLimitFor(int32 InTeamSize)
	{
		return InTeamSize <= 3 ? 80 : (InTeamSize <= 5 ? 150 : 750);
	}

	FRlRewardCounters Counters;

	void InitMatch(EMapId Map, int32 InTeamSize, int32 InSeed);
	int32 GenerateCandidates(TArray<FRlCandidate>& Out) const;
	bool ApplyCandidate(const FRlCandidate& C);
	int32 HeuristicPick() const;
	uint64 StateHash() const;
	bool IsDone() const { return Phase == ERlFlowPhase::Done; }

private:
	bool ApplyWeapon(const FRlCandidate& C);
	void AdvancePlacement();
	void BeginBattle();
	void StartBattleTurn(ETeam Team);
	void FinishBattleTurn();
	void FastForward();
	void CheckRoundOver();

	bool bPendingBanana = false;
	int32 BananaActor = -1;
	float BananaDelay = 0.f;
	float BananaElapsed = 0.f;
	bool bParachuteWind = false;
	float WindTargetX = 0.f;
};
