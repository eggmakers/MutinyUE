#include "Sim/MutinyRlObs.h"
#include "Sim/MutinyRlFlow.h"

namespace MutinyRlObs
{
void Build(const MutinySim& Sim, int32 Perspective, int32 ActorId, int32 TeamSize, ETeam DecisionTeam, float* Out)
{
	int32 K = 0;
	const bool bMirror = (Perspective == 1);
	const float W = static_cast<float>(FMath::Max(1, Sim.MapW));
	const float H = static_cast<float>(FMath::Max(1, Sim.MapH));

	auto PutX = [&](float X) { return bMirror ? 1.f - X : X; };

	// ---- global 24 ----
	for (int32 i = 0; i < 3; ++i) Out[K++] = (static_cast<int32>(Sim.MapId) == i) ? 1.f : 0.f; // 0..2
	Out[K++] = W / 5760.f;                    // 3
	Out[K++] = H / 3240.f;                    // 4
	Out[K++] = static_cast<float>(Sim.WaterY) / H; // 5
	Out[K++] = FMath::Min(1.f, static_cast<float>(Sim.TurnNumber) / 100.f); // 6
	// 7..14 phase one-hot (8)
	{
		const bool bPlacement = Sim.Phase == EBattlePhase::Placement;
		const bool bResolving = Sim.bResolving;
		const bool bPieces = Sim.bPiecesMode;
		const bool bPlacing = Sim.bPlacing;
		const bool bCannon = Sim.bCannonAiming;
		const bool bSeagull = Sim.Seagull.bActive;
		const bool bWave = Sim.Wave.bActive;
		const bool bIdle = Sim.Phase == EBattlePhase::Battle && !bResolving && !bPieces && !bPlacing && !bCannon && !bSeagull && !bWave;
		Out[K++] = bPlacement ? 1.f : 0.f;
		Out[K++] = bIdle ? 1.f : 0.f;
		Out[K++] = bResolving ? 1.f : 0.f;
		Out[K++] = bPieces ? 1.f : 0.f;
		Out[K++] = bPlacing ? 1.f : 0.f;
		Out[K++] = bCannon ? 1.f : 0.f;
		Out[K++] = bSeagull ? 1.f : 0.f;
		Out[K++] = bWave ? 1.f : 0.f;
	}
	Out[K++] = bMirror ? 1.f : 0.f;                                    // 15 当前行动方视角（1 = 蓝方）
	Out[K++] = Sim.WindX / 170.f;                                      // 16
	Out[K++] = static_cast<float>(Sim.RemainingPlacements(DecisionTeam)) / 10.f; // 17 己方剩余摆放数
	Out[K++] = static_cast<float>(Sim.PiecesLeft) / 8.f;              // 18
	Out[K++] = static_cast<float>(Sim.PlacementsLeft) / 3.f;          // 19
	Out[K++] = static_cast<float>(Sim.NumAlive(ETeam::Red)) / 10.f;    // 20
	Out[K++] = static_cast<float>(Sim.NumAlive(ETeam::Blue)) / 10.f;   // 21
	{
		const float RedMax = static_cast<float>(FMath::Max(1, TeamSize)) * 100.f;
		const float BlueMax = RedMax;
		Out[K++] = Sim.TeamHp(ETeam::Red) / RedMax;   // 22
		Out[K++] = Sim.TeamHp(ETeam::Blue) / BlueMax; // 23
	}

	// ---- pirates 20 x 28 ----
	for (int32 Slot = 0; Slot < 20; ++Slot)
	{
		const bool bPresent = Slot < Sim.Pirates.Num();
		const FPirate* P = bPresent ? &Sim.Pirates[Slot] : nullptr;
		Out[K++] = bPresent ? 1.f : 0.f;                                   // mask
		Out[K++] = (P && P->bAlive) ? 1.f : 0.f;                           // alive
		Out[K++] = P ? (static_cast<int32>(P->Team) == Perspective ? 1.f : 0.f) : 0.f; // team (relative: 1=own)
		Out[K++] = (P && P->bCaptain) ? 1.f : 0.f;                         // captain
		Out[K++] = P ? P->Hp / 100.f : 0.f;                                // hp
		Out[K++] = P ? PutX(static_cast<float>(P->Pos.X) / W) : 0.f;      // x
		Out[K++] = P ? static_cast<float>(P->Pos.Y) / H : 0.f;            // y
		Out[K++] = P ? (bMirror ? -1.f : 1.f) * static_cast<float>(P->Vel.X) / 1000.f : 0.f; // vx
		Out[K++] = P ? static_cast<float>(P->Vel.Y) / 1000.f : 0.f;       // vy
		Out[K++] = (P && P->bGrounded) ? 1.f : 0.f;                        // grounded
		Out[K++] = (P && P->bKnocked) ? 1.f : 0.f;                         // knocked
		Out[K++] = P ? P->BurnTimer / 3.f : 0.f;                           // burn
		Out[K++] = (P && P->bUsedThrowSelf) ? 1.f : 0.f;                   // usedThrowSelf
		for (int32 w = 0; w < NumWeapons; ++w)
		{
			float A = 0.f;
			if (P)
			{
				if (w == static_cast<int32>(EWeapon::Cherry)) A = 1.f; // infinite
				else A = FMath::Clamp(static_cast<float>(P->Ammo[w]), 0.f, 3.f) / 3.f;
			}
			Out[K++] = A;
		}
		Out[K++] = (P && P->Id == ActorId) ? 1.f : 0.f;                   // isCurrentActor
	}

	// ---- props 32 x 12 ----
	for (int32 Slot = 0; Slot < 32; ++Slot)
	{
		const bool bPresent = Slot < Sim.Props.Num();
		const FProp* Pr = bPresent ? &Sim.Props[Slot] : nullptr;
		Out[K++] = bPresent ? 1.f : 0.f;
		for (int32 k = 0; k < 3; ++k) Out[K++] = (Pr && static_cast<int32>(Pr->Kind) == k) ? 1.f : 0.f;
		Out[K++] = Pr ? (static_cast<int32>(Pr->Team) == Perspective ? 1.f : 0.f) : 0.f;
		Out[K++] = Pr ? PutX(static_cast<float>(Pr->Pos.X) / W) : 0.f;
		Out[K++] = Pr ? static_cast<float>(Pr->Pos.Y) / H : 0.f;
		Out[K++] = Pr ? (bMirror ? -1.f : 1.f) * static_cast<float>(Pr->Vel.X) / 1000.f : 0.f;
		Out[K++] = Pr ? static_cast<float>(Pr->Vel.Y) / 1000.f : 0.f;
		Out[K++] = Pr ? Pr->Hp / 100.f : 0.f;
		Out[K++] = (Pr && Pr->bGrounded) ? 1.f : 0.f;
		Out[K++] = (Pr && (Pr->bTriggered || Pr->bDead)) ? 1.f : 0.f;
	}

	// ---- chests 8 x 5 ----
	for (int32 Slot = 0; Slot < 8; ++Slot)
	{
		const bool bPresent = Slot < Sim.Chests.Num();
		const FChest* Ch = bPresent ? &Sim.Chests[Slot] : nullptr;
		Out[K++] = bPresent ? 1.f : 0.f;
		Out[K++] = Ch ? PutX(static_cast<float>(Ch->Pos.X) / W) : 0.f;
		Out[K++] = Ch ? static_cast<float>(Ch->Pos.Y) / H : 0.f;
		Out[K++] = Ch ? (bMirror ? -1.f : 1.f) * static_cast<float>(Ch->Vel.X) / 1000.f : 0.f;
		Out[K++] = Ch ? static_cast<float>(Ch->Vel.Y) / 1000.f : 0.f;
	}

	// ---- fires 16 x 5 ----
	for (int32 Slot = 0; Slot < 16; ++Slot)
	{
		const bool bPresent = Slot < Sim.Fires.Num();
		const FFireZone* Fz = bPresent ? &Sim.Fires[Slot] : nullptr;
		Out[K++] = bPresent ? 1.f : 0.f;
		Out[K++] = Fz ? PutX(static_cast<float>(Fz->Pos.X) / W) : 0.f;
		Out[K++] = Fz ? static_cast<float>(Fz->Pos.Y) / H : 0.f;
		Out[K++] = Fz ? Fz->Radius / 128.f : 0.f;
		Out[K++] = Fz ? static_cast<float>(Fz->TurnsLeft) / 3.f : 0.f;
	}

	// ---- terrain: 64 x 36 occupancy, 64 x 36 material, 64 column heights ----
	const int32 GW = 64, GH = 36;
	const int32 TW = Sim.Terrain.W, TH = Sim.Terrain.H;
	for (int32 gy = 0; gy < GH; ++gy)
	{
		for (int32 gx = 0; gx < GW; ++gx)
		{
			const int32 Col = bMirror ? (GW - 1 - gx) : gx;
			const int32 Cx = FMath::Clamp((Col * TW) / GW, 0, FMath::Max(0, TW - 1));
			const int32 Cy = FMath::Clamp((gy * TH) / GH, 0, FMath::Max(0, TH - 1));
			Out[K++] = Sim.Terrain.At(Cx, Cy) != 0 ? 1.f : 0.f;
		}
	}
	for (int32 gy = 0; gy < GH; ++gy)
	{
		for (int32 gx = 0; gx < GW; ++gx)
		{
			const int32 Col = bMirror ? (GW - 1 - gx) : gx;
			const int32 Cx = FMath::Clamp((Col * TW) / GW, 0, FMath::Max(0, TW - 1));
			const int32 Cy = FMath::Clamp((gy * TH) / GH, 0, FMath::Max(0, TH - 1));
			Out[K++] = static_cast<float>(Sim.Terrain.At(Cx, Cy)) / 3.f;
		}
	}
	for (int32 gx = 0; gx < GW; ++gx)
	{
		const int32 Col = bMirror ? (GW - 1 - gx) : gx;
		const int32 Cx = FMath::Clamp((Col * TW) / GW, 0, FMath::Max(0, TW - 1));
		float Y = 1.f;
		for (int32 Cy = 0; Cy < TH; ++Cy)
		{
			if (Sim.Terrain.At(Cx, Cy) != 0)
			{
				Y = static_cast<float>(Cy * Sim.Terrain.Cell) / H;
				break;
			}
		}
		Out[K++] = Y;
	}

	// ---- 时间 / 局势 4 维（P0，追加在末尾）------------------------------------
	// 旧的 global[6] = min(1, Turn/100) 到第 100 回合就饱和了，10v10（750 回合判负）里
	// 网络完全看不清「离僵局判负还有多远」，所以这里补一组按回合上限归一的时间特征 + 人数/血量差。
	{
		const int32 Limit = FMath::Max(1, FRlFlow::TurnLimitFor(TeamSize));
		const float Progress = FMath::Clamp(static_cast<float>(Sim.TurnNumber) / static_cast<float>(Limit), 0.f, 1.f);
		const float Left = FMath::Clamp(static_cast<float>(Limit - Sim.TurnNumber) / static_cast<float>(Limit), 0.f, 1.f);
		const ETeam MyTeam = Perspective == 1 ? ETeam::Blue : ETeam::Red;
		const ETeam OtherTeam = Perspective == 1 ? ETeam::Red : ETeam::Blue;
		const float SizeF = static_cast<float>(FMath::Max(1, TeamSize));
		Out[K++] = Progress;
		Out[K++] = Left;
		Out[K++] = (static_cast<float>(Sim.NumAlive(MyTeam)) - static_cast<float>(Sim.NumAlive(OtherTeam))) / SizeF;
		Out[K++] = (Sim.TeamHp(MyTeam) - Sim.TeamHp(OtherTeam)) / (100.f * SizeF);
	}
}
}