#include "Sim/MutinyRlFlow.h"

// ---------------------------------------------------------------------------
// FRlFlow implementation (see header for the contract).
// ---------------------------------------------------------------------------


void FRlFlow::InitMatch(EMapId Map, int32 InTeamSize, int32 InSeed)
{
	TeamSize = FMath::Max(1, InTeamSize);
	// 3v3 → 80 回合，5v5 → 150，10v10 → 750（后者是无限制实测的中位数，见 RL_PLAN §16）。
	TurnLimit = TurnLimitFor(TeamSize);
	Seed = static_cast<uint32>(InSeed);
	Salt = static_cast<uint32>(InSeed) * 2654435761u + 17u;
	Sim.InitMatch(Map, TeamSize, InSeed);

	Phase = ERlFlowPhase::Placement;
	PlacementSlots.Reset();
	for (int32 i = 0; i < TeamSize; ++i)
	{
		FRlTeamSlot R;
		R.Team = ETeam::Red;
		PlacementSlots.Add(R);
		FRlTeamSlot B;
		B.Team = ETeam::Blue;
		PlacementSlots.Add(B);
	}
	PlacementSlotIndex = 0;
	BattleSlots.Reset();
	BattleSlotIndex = 0;

	Decision = ERlDecision::Placement;
	DecisionTeam = PlacementSlots.Num() > 0 ? PlacementSlots[0].Team : ETeam::Red;
	ActorId = -1;
	WinnerTeam = -1;
	TurnActions = 0;
	Counters = FRlRewardCounters();

	bPendingBanana = false;
	BananaActor = -1;
	BananaDelay = 0.f;
	BananaElapsed = 0.f;
	bParachuteWind = false;
	WindTargetX = 0.f;
}

int32 FRlFlow::GenerateCandidates(TArray<FRlCandidate>& Out) const
{
	Out.Reset();
	if (Phase == ERlFlowPhase::Done) return 0;
	switch (Decision)
	{
	case ERlDecision::Placement: MutinyCandidates::GeneratePlacement(Sim, DecisionTeam, Salt, Out); break;
	case ERlDecision::SelectActor: MutinyCandidates::GenerateActors(Sim, DecisionTeam, Out); break;
	case ERlDecision::SelfThrow: MutinyCandidates::GenerateSelfThrow(Sim, ActorId, Salt, Out); break;
	case ERlDecision::Weapon: MutinyCandidates::GenerateWeapons(Sim, ActorId, Salt, Out); break;
	case ERlDecision::Piece: MutinyCandidates::GeneratePiece(Sim, ActorId, Salt, Out); break;
	case ERlDecision::PlaceProp: MutinyCandidates::GeneratePlaceProp(Sim, ActorId, Salt, Out); break;
	case ERlDecision::CannonPos: MutinyCandidates::GenerateCannonPos(Sim, ActorId, Salt, Out); break;
	case ERlDecision::CannonAim: MutinyCandidates::GenerateCannonAim(Sim, Salt, Out); break;
	default: break;
	}
	return Out.Num();
}

bool FRlFlow::ApplyCandidate(const FRlCandidate& C)
{
	if (Phase == ERlFlowPhase::Done) return false;
	Counters.DecisionSteps[static_cast<int32>(DecisionTeam)]++;
	bool bOk = true;

	switch (Decision)
	{
	case ERlDecision::Placement:
	{
		const bool bCap = Sim.CanPlaceType(DecisionTeam, true);
		bOk = Sim.PlacePirate(DecisionTeam, bCap, C.Pos);
		if (bOk) AdvancePlacement();
		break;
	}
	case ERlDecision::SelectActor:
	{
		ActorId = C.ActorId;
		const FPirate* P = Sim.FindPirate(ActorId);
		if (!P || !P->bAlive)
		{
			Sim.ClearActionState();
			FinishBattleTurn();
		}
		else if (!P->bUsedThrowSelf && P->bGrounded)
		{
			Decision = ERlDecision::SelfThrow;
		}
		else
		{
			Decision = ERlDecision::Weapon;
		}
		break;
	}
	case ERlDecision::SelfThrow:
	{
		if (C.bNoOp)
		{
			Decision = ERlDecision::Weapon;
		}
		else
		{
			bOk = Sim.ThrowSelf(ActorId, C.Vel);
			if (bOk)
			{
				TurnActions++;
				FastForward();
			}
		}
		break;
	}
	case ERlDecision::Weapon:
		bOk = ApplyWeapon(C);
		break;
	case ERlDecision::Piece:
	{
		if (C.bEndAction)
		{
			Sim.FinishPieces();
			TurnActions++;
			FastForward();
		}
		else
		{
			bOk = Sim.ThrowPiece(C.Vel);
			if (bOk)
			{
				TurnActions++;
				if (!Sim.IsPiecesMode()) FastForward();
			}
		}
		break;
	}
	case ERlDecision::PlaceProp:
	{
		if (C.bEndAction)
		{
			Sim.FinishPlacement();
			TurnActions++;
			FastForward();
		}
		else
		{
			bOk = Sim.PlacePropAt(C.Pos);
			if (bOk)
			{
				TurnActions++;
				if (!Sim.IsPlacing()) FastForward();
			}
		}
		break;
	}
	case ERlDecision::CannonPos:
	{
		bOk = Sim.PlaceCannon(ActorId, C.Pos);
		if (bOk) Decision = ERlDecision::CannonAim;
		break;
	}
	case ERlDecision::CannonAim:
	{
		bOk = Sim.FireCannon(C.Vel);
		if (bOk)
		{
			TurnActions++;
			FastForward();
		}
		break;
	}
	default:
		bOk = false;
		break;
	}
	return bOk;
}

bool FRlFlow::ApplyWeapon(const FRlCandidate& C)
{
	if (C.bEndAction)
	{
		if (TurnActions == 0) Counters.Passes[static_cast<int32>(DecisionTeam)]++;
		Sim.ClearActionState();
		FinishBattleTurn();
		return true;
	}
	if (C.bModeSwitch)
	{
		switch (C.Weapon)
		{
		case EWeapon::Pieces:
			if (!Sim.StartPiecesWeapon(ActorId)) return false;
			Decision = ERlDecision::Piece;
			return true;
		case EWeapon::Crate:
		case EWeapon::Barrel:
			if (!Sim.StartPlacementWeapon(ActorId, C.Weapon)) return false;
			Decision = ERlDecision::PlaceProp;
			return true;
		case EWeapon::Cannon:
			Decision = ERlDecision::CannonPos;
			return true;
		default:
			return false;
		}
	}
	switch (C.Weapon)
	{
	case EWeapon::TidalWave:
		if (!Sim.UseTidalWave(ActorId)) return false;
		TurnActions++;
		FastForward();
		return true;
	case EWeapon::Seagull:
	{
		const FPirate* P = Sim.FindPirate(ActorId);
		if (!P) return false;
		TArray<FVector2D> Path;
		Path.Add(P->Pos + FVector2D(0.f, -26.f));
		Path.Add(C.Pos);
		if (!Sim.LaunchSeagull(ActorId, Path, true)) return false;
		TurnActions++;
		FastForward();
		return true;
	}
	case EWeapon::Anchor:
		if (!Sim.UseProjectileWeapon(ActorId, EWeapon::Anchor, FVector2D::ZeroVector, C.Pos)) return false;
		TurnActions++;
		FastForward();
		return true;
	case EWeapon::Voodoo:
		if (!Sim.UseProjectileWeapon(ActorId, EWeapon::Voodoo, C.Vel, C.Pos, C.TargetId)) return false;
		TurnActions++;
		FastForward();
		return true;
	case EWeapon::Parachute:
		if (!Sim.UseProjectileWeapon(ActorId, EWeapon::Parachute, C.Vel, C.Pos)) return false;
		bParachuteWind = true;
		WindTargetX = C.Param;
		TurnActions++;
		FastForward();
		return true;
	case EWeapon::Banana:
		if (!Sim.UseProjectileWeapon(ActorId, EWeapon::Banana, C.Vel, C.Pos)) return false;
		if (C.Param > 0.01f)
		{
			bPendingBanana = true;
			BananaActor = ActorId;
			BananaDelay = C.Param;
			BananaElapsed = 0.f;
		}
		TurnActions++;
		FastForward();
		return true;
	default:
		if (!Sim.UseProjectileWeapon(ActorId, C.Weapon, C.Vel, C.Pos)) return false;
		TurnActions++;
		FastForward();
		return true;
	}
}

void FRlFlow::AdvancePlacement()
{
	if (Sim.RemainingPlacements(ETeam::Red) == 0 && Sim.RemainingPlacements(ETeam::Blue) == 0)
	{
		BeginBattle();
		return;
	}
	PlacementSlotIndex++;
	while (PlacementSlotIndex < PlacementSlots.Num() && Sim.RemainingPlacements(PlacementSlots[PlacementSlotIndex].Team) == 0)
	{
		PlacementSlotIndex++;
	}
	if (PlacementSlotIndex >= PlacementSlots.Num())
	{
		BeginBattle();
		return;
	}
	Decision = ERlDecision::Placement;
	DecisionTeam = PlacementSlots[PlacementSlotIndex].Team;
	Salt = Salt * 1664525u + 1013904223u;
}

void FRlFlow::BeginBattle()
{
	Phase = ERlFlowPhase::Battle;
	Sim.BeginBattle();
	BattleSlots.Reset();
	FRlTeamSlot R;
	R.Team = ETeam::Red;
	BattleSlots.Add(R);
	FRlTeamSlot B;
	B.Team = ETeam::Blue;
	BattleSlots.Add(B);
	BattleSlotIndex = 0;
	StartBattleTurn(BattleSlots[0].Team);
}

void FRlFlow::StartBattleTurn(ETeam Team)
{
	Sim.SetCurrentTeam(Team);
	DecisionTeam = Team;
	ActorId = -1;
	TurnActions = 0;
	Decision = ERlDecision::SelectActor;
	Salt = Salt * 1664525u + 1013904223u;
}

void FRlFlow::FinishBattleTurn()
{
	if (Sim.NumAlive(ETeam::Red) == 0 || Sim.NumAlive(ETeam::Blue) == 0)
	{
		CheckRoundOver();
		return;
	}
	Sim.DropTurnChest();
	Sim.ClearActionState();
	BattleSlotIndex = (BattleSlotIndex + 1) % BattleSlots.Num();
	Sim.TurnNumber++;
	CheckRoundOver();
	if (Phase == ERlFlowPhase::Done) return;
	StartBattleTurn(BattleSlots[BattleSlotIndex].Team);
}

void FRlFlow::CheckRoundOver()
{
	if (Phase == ERlFlowPhase::Done) return;
	const int32 Red = Sim.NumAlive(ETeam::Red);
	const int32 Blue = Sim.NumAlive(ETeam::Blue);
	if (Red == 0 || Blue == 0)
	{
		Phase = ERlFlowPhase::Done;
		WinnerTeam = (Red == 0 && Blue == 0) ? 2 : (Red > 0 ? 0 : 1);
		bPendingBanana = false;
		bParachuteWind = false;
		return;
	}
	// 僵局规则：第 TurnLimit 回合仍无胜者 → 直接判负（双方都算负）。
	if (Sim.Phase == EBattlePhase::Battle && Sim.TurnNumber >= TurnLimit)
	{
		Phase = ERlFlowPhase::Done;
		WinnerTeam = WinnerStallLoss;
		bPendingBanana = false;
		bParachuteWind = false;
	}
}

void FRlFlow::FastForward()
{
	const float Dt = 1.f / 60.f;
	int32 Guard = 0;
	while (Sim.IsResolving() && Guard++ < 3600)
	{
		if (bParachuteWind)
		{
			bool bFound = false;
			float Wx = 0.f;
			for (int32 i = 0; i < Sim.Projectiles.Num(); ++i)
			{
				const FProjectile& Pr = Sim.Projectiles[i];
				if (!Pr.bDead && Pr.Kind == EWeapon::Parachute)
				{
					const float Diff = WindTargetX - static_cast<float>(Pr.Pos.X);
					Wx = FMath::Clamp(Diff / 140.f, -1.f, 1.f) * 170.f;
					bFound = true;
					break;
				}
			}
			Sim.WindX = bFound ? Wx : 0.f;
			if (!bFound) bParachuteWind = false;
		}
		if (bPendingBanana)
		{
			BananaElapsed += Dt;
			if (BananaElapsed >= BananaDelay)
			{
				if (Sim.ResolvingActorId == BananaActor) Sim.DetonateBanana();
				bPendingBanana = false;
			}
		}
		Sim.Update(Dt);
	}
	if (Sim.IsResolving())
	{
		// Backstop: never let a stuck resolution stall training.
		Sim.bResolving = false;
		Sim.bResolutionPending = true;
		Sim.bPendingEndsTurn = true;
	}

	CheckRoundOver();
	if (IsDone()) return;

	bool bEndsTurn = true;
	if (Sim.ConsumeResolution(bEndsTurn))
	{
		Sim.ResolvingActorId = -1;
		bPendingBanana = false;
		bParachuteWind = false;
		if (bEndsTurn)
		{
			FinishBattleTurn();
		}
		else
		{
			// 抛飞落地：同一海盗继续选武器
			const FPirate* P = Sim.FindPirate(ActorId);
			if (!P || !P->bAlive)
			{
				Sim.ClearActionState();
				FinishBattleTurn();
			}
			else
			{
				Decision = ERlDecision::Weapon;
			}
		}
	}
	CheckRoundOver();
}

int32 FRlFlow::HeuristicPick() const
{
	TArray<FRlCandidate> Cands;
	GenerateCandidates(Cands);
	if (Cands.Num() == 0) return -1;

	int32 BestIdx = -1;
	int32 EndIdx = -1;
	float Best = -1e30f;
	for (int32 i = 0; i < Cands.Num(); ++i)
	{
		const FRlCandidate& C = Cands[i];
		if (C.bEndAction || C.bNoOp)
		{
			if (EndIdx < 0 && C.bEndAction) EndIdx = i;
			continue;
		}
		const float S = MutinyCandidates::ScoreCandidate(Sim, C);
		if (S > Best)
		{
			Best = S;
			BestIdx = i;
		}
	}
	if (BestIdx >= 0 && Best > 0.f) return BestIdx;
	if (EndIdx >= 0) return EndIdx;
	if (BestIdx >= 0) return BestIdx;
	return 0;
}

uint64 FRlFlow::StateHash() const
{
	uint64 H = 1469598103934665603ULL;
	auto MixU32 = [&H](uint32 V)
	{
		for (int32 b = 0; b < 4; ++b)
		{
			H ^= static_cast<uint64>((V >> (8 * b)) & 0xFFu);
			H *= 1099511628211ULL;
		}
	};
	auto MixF = [&MixU32](float V)
	{
		uint32 Bits = 0;
		FMemory::Memcpy(&Bits, &V, sizeof(Bits));
		MixU32(Bits);
	};
	auto MixD = [&MixU32](double V)
	{
		uint64 Bits = 0;
		FMemory::Memcpy(&Bits, &V, sizeof(Bits));
		MixU32(static_cast<uint32>(Bits & 0xFFFFFFFFu));
		MixU32(static_cast<uint32>(Bits >> 32));
	};

	// flow state
	MixU32(static_cast<uint32>(Phase));
	MixU32(static_cast<uint32>(Decision));
	MixU32(static_cast<uint32>(DecisionTeam));
	MixU32(static_cast<uint32>(ActorId));
	MixU32(static_cast<uint32>(PlacementSlotIndex));
	MixU32(static_cast<uint32>(BattleSlotIndex));
	MixU32(static_cast<uint32>(WinnerTeam));
	MixU32(static_cast<uint32>(TurnActions));

	// sim scalar state
	MixU32(static_cast<uint32>(Sim.Phase));
	MixU32(static_cast<uint32>(Sim.CurrentTurnTeam));
	MixU32(static_cast<uint32>(Sim.TurnNumber));
	MixU32(static_cast<uint32>(Sim.Seed));
	MixU32(static_cast<uint32>(Sim.Rand.GetCurrentSeed()));
	MixF(Sim.WindX);
	MixF(Sim.ElapsedTime);
	MixU32(static_cast<uint32>(Sim.bResolving));
	MixU32(static_cast<uint32>(Sim.bPlacing));
	MixU32(static_cast<uint32>(Sim.bPiecesMode));
	MixU32(static_cast<uint32>(Sim.bCannonAiming));
	MixU32(static_cast<uint32>(Sim.PiecesLeft));
	MixU32(static_cast<uint32>(Sim.PlacementsLeft));

	// pirates
	MixU32(static_cast<uint32>(Sim.Pirates.Num()));
	for (int32 i = 0; i < Sim.Pirates.Num(); ++i)
	{
		const FPirate& P = Sim.Pirates[i];
		MixU32(static_cast<uint32>(P.Id));
		MixU32(static_cast<uint32>(P.Team));
		MixU32(P.bAlive ? 1u : 0u);
		MixU32(P.bDrowned ? 1u : 0u);
		MixU32(P.bGrounded ? 1u : 0u);
		MixU32(P.bKnocked ? 1u : 0u);
		MixU32(P.bUsedThrowSelf ? 1u : 0u);
		MixF(P.Hp);
		MixD(P.Pos.X);
		MixD(P.Pos.Y);
		MixD(P.Vel.X);
		MixD(P.Vel.Y);
		MixF(P.BurnTimer);
		for (int32 w = 0; w < NumWeapons; ++w) MixU32(static_cast<uint32>(P.Ammo[w]));
	}
	// projectiles
	MixU32(static_cast<uint32>(Sim.Projectiles.Num()));
	for (int32 i = 0; i < Sim.Projectiles.Num(); ++i)
	{
		const FProjectile& Pr = Sim.Projectiles[i];
		MixU32(static_cast<uint32>(Pr.Kind));
		MixU32(Pr.bDead ? 1u : 0u);
		MixF(Pr.MaxAge);
		MixF(Pr.Fuse);
		MixD(Pr.Pos.X);
		MixD(Pr.Pos.Y);
		MixD(Pr.Vel.X);
		MixD(Pr.Vel.Y);
	}
	// props
	MixU32(static_cast<uint32>(Sim.Props.Num()));
	for (int32 i = 0; i < Sim.Props.Num(); ++i)
	{
		const FProp& P = Sim.Props[i];
		MixU32(static_cast<uint32>(P.Kind));
		MixU32(P.bDead ? 1u : 0u);
		MixF(P.Hp);
		MixD(P.Pos.X);
		MixD(P.Pos.Y);
		MixD(P.Vel.X);
		MixD(P.Vel.Y);
	}
	// chests / fires
	MixU32(static_cast<uint32>(Sim.Chests.Num()));
	for (int32 i = 0; i < Sim.Chests.Num(); ++i)
	{
		MixD(Sim.Chests[i].Pos.X);
		MixD(Sim.Chests[i].Pos.Y);
		MixD(Sim.Chests[i].Vel.X);
		MixD(Sim.Chests[i].Vel.Y);
	}
	MixU32(static_cast<uint32>(Sim.Fires.Num()));
	for (int32 i = 0; i < Sim.Fires.Num(); ++i)
	{
		MixD(Sim.Fires[i].Pos.X);
		MixD(Sim.Fires[i].Pos.Y);
		MixF(Sim.Fires[i].Radius);
		MixU32(static_cast<uint32>(Sim.Fires[i].TurnsLeft));
	}
	MixU32(Sim.Seagull.bActive ? 1u : 0u);
	MixD(Sim.Seagull.Pos.X);
	MixD(Sim.Seagull.Pos.Y);
	MixU32(Sim.Wave.bActive ? 1u : 0u);
	MixD(Sim.Wave.X);

	// terrain cells
	MixU32(static_cast<uint32>(Sim.Terrain.W));
	MixU32(static_cast<uint32>(Sim.Terrain.H));
	for (int32 i = 0; i < Sim.Terrain.Cells.Num(); ++i)
	{
		H ^= static_cast<uint64>(Sim.Terrain.Cells[i]);
		H *= 1099511628211ULL;
	}

	// passive stats (LLM/RL-visible bookkeeping)
	for (int32 i = 0; i < Sim.PirateStats.Num(); ++i)
	{
		const FPirateStats& S = Sim.PirateStats[i];
		MixF(S.DamageEnemy);
		MixF(S.DamageFriendly);
		MixU32(static_cast<uint32>(S.Kills));
		MixU32(static_cast<uint32>(S.IndirectKills));
		MixU32(static_cast<uint32>(S.ChestsOpened));
		for (int32 w = 0; w < NumWeapons; ++w)
		{
			MixU32(static_cast<uint32>(S.WeaponUses[w]));
			MixU32(static_cast<uint32>(S.WeaponHits[w]));
			MixF(S.WeaponDamage[w]);
			MixU32(static_cast<uint32>(S.DrownKillsByWeapon[w]));
		}
	}
	return H;
}
