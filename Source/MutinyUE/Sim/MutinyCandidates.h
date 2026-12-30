#pragma once

#include "CoreMinimal.h"
#include "Sim/MutinySim.h"

// ---------------------------------------------------------------------------
// RL candidate layer shared by the game (UE) and the headless training bridge.
//
// 每个决策步由这里确定性地生成一组合法候选 + 特征（40 维），策略对候选打分。
// 候选只映射到 MutinySim 现有公共 API，不改游戏规则。
// ---------------------------------------------------------------------------

enum class ERlDecision : uint8
{
	Placement = 0, // 摆阵：选一个可站立点
	SelectActor,   // 战斗：选本回合行动的海盗
	SelfThrow,     // 抛飞（含「不抛」）
	Weapon,        // 选武器动作（含轨迹候选、模式切换、结束回合）
	Piece,         // 八枚金币：每枚一次
	PlaceProp,     // 木箱 / 火药桶：每个一次
	CannonPos,     // 船炮：选炮位
	CannonAim,     // 船炮：选瞄准方向
	Count
};

// 40 维基础特征 + 4 维掩体/暴露特征（reward v6，从 40 扩到 44）；
// 旧权重（feat_dim=40）仍然可用：只读前 40 维（MutinyRlPolicy::Load 接受 FeatDim <= 该值）。
static constexpr int32 RLNumCandidateFeatures = 44;

struct FRlCandidate
{
	ERlDecision Decision = ERlDecision::Weapon;
	EWeapon Weapon = EWeapon::Cherry;
	int32 ActorId = -1;    // 行动海盗 id
	int32 TargetId = -1;   // 巫毒目标 / 瞄准目标 id（仅作特征/参考）
	FVector2D Vel = FVector2D::ZeroVector; // 抛射/抛飞初速度；船炮=瞄准方向
	FVector2D Pos = FVector2D::ZeroVector; // 落点 / 放置点 / 航线终点 / 炮位
	float Param = 0.f;     // 香蕉引爆延时（秒；0=自动）；降落伞=风向目标X
	bool bNoOp = false;    // 不抛
	bool bEndAction = false; // 结束回合 / 结束投掷 / 结束放置
	bool bModeSwitch = false; // 八枚金币/木箱/火药桶/船炮 的「进入」候选
	float Feat[RLNumCandidateFeatures];

	FRlCandidate() { FMemory::Memzero(Feat, sizeof(Feat)); }
};

namespace MutinyCandidates
{
	// 产生当前决策步的候选。Salt 用于候选采样的确定性抖动（同 Salt 同结果）。
	void GeneratePlacement(const MutinySim& Sim, ETeam Team, uint32 Salt, TArray<FRlCandidate>& Out);
	void GenerateActors(const MutinySim& Sim, ETeam Team, TArray<FRlCandidate>& Out);
	void GenerateSelfThrow(const MutinySim& Sim, int32 ActorId, uint32 Salt, TArray<FRlCandidate>& Out);
	void GenerateWeapons(const MutinySim& Sim, int32 ActorId, uint32 Salt, TArray<FRlCandidate>& Out);
	void GeneratePiece(const MutinySim& Sim, int32 ActorId, uint32 Salt, TArray<FRlCandidate>& Out);
	void GeneratePlaceProp(const MutinySim& Sim, int32 ActorId, uint32 Salt, TArray<FRlCandidate>& Out);
	void GenerateCannonPos(const MutinySim& Sim, int32 ActorId, uint32 Salt, TArray<FRlCandidate>& Out);
	void GenerateCannonAim(const MutinySim& Sim, uint32 Salt, TArray<FRlCandidate>& Out);

	// 候选的启发式打分（脚本 AI 对手 / 规则基线），越大越好；结束类候选返回 0 基准。
	float ScoreCandidate(const MutinySim& Sim, const FRlCandidate& C);

	// --- 掩体 / 暴露分析（reward v6 与候选特征共用，纯几何，不改游戏规则） ---------------
	// 锚从顶端垂直落到 X 列时的爆炸中心 Y（等于「头顶第一块地形」或地面）。
	float AnchorImpactY(const MutinySim& Sim, float X);
	// 站在 Pos 被一发锚正落时受到的最大伤害比例 [0,1]，0 = 头顶有足够掩体，锚打不到。
	float AnchorExposure(const MutinySim& Sim, const FVector2D& Pos);
	// 一发锚落在这个点能同时命中的己方人数（不含该点自身）。
	int32 AnchorClusterCount(const MutinySim& Sim, ETeam Team, const FVector2D& Pos);
	// 这个点 200px 内的己方人数（一发范围武器能一并轰到的范围，不含该点自身）。
	int32 AoeClusterCount(const MutinySim& Sim, ETeam Team, const FVector2D& Pos);
}
