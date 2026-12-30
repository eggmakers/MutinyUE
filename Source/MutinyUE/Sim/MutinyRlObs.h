#pragma once

#include "CoreMinimal.h"
#include "Sim/MutinySim.h"

// ---------------------------------------------------------------------------
// RL observation builder shared by the headless training bridge and the
// in-game RL AI (AMutinyGameMode). Mirrors the policy's 5764-dim input:
//   24 global + 20*28 pirates + 32*12 props + 8*5 chests + 16*5 fires
//   + 64*36 occupancy + 64*36 material + 64 column heights
//   + 4 「时间/局势」特征（P0，追加在末尾，旧 5760 维权重只读前面部分）
// Perspective = 0 (Red view) or 1 (Blue view, x mirrored so "own team" is 1).
// ---------------------------------------------------------------------------

namespace MutinyRlObs
{
	static constexpr int32 ObsDim = 5764;

	void Build(const MutinySim& Sim, int32 Perspective, int32 ActorId, int32 TeamSize, ETeam DecisionTeam, float* Out);
}
