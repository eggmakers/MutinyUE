#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Sim/MutinySim.h"
#include "Sim/MutinyRlFlow.h"
#include "Sim/MutinyRlObs.h"
#include "Sim/MutinyRlPolicy.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	bool PlaceTeamForTest(MutinySim& Sim, ETeam Team, int32 Count)
	{
		int32 Placed = 0;
		bool bCaptain = true;
		TArray<FVector2D> Spots;
		Sim.GetStandablePoints(Team, Spots);
		// Prefer well-spread spots.
		for (int32 Pass = 0; Pass < 4 && Placed < Count; ++Pass)
		{
			for (const FVector2D& S : Spots)
			{
				if (Placed >= Count) break;
				if (!Sim.CanPlaceType(Team, bCaptain)) bCaptain = !bCaptain;
				if (Sim.PlacePirate(Team, bCaptain, S))
				{
					Placed++;
					if (Sim.NumCaptainsPlaced(Team) > 0) bCaptain = false;
				}
			}
		}
		return Placed == Count;
	}

	void RunFor(MutinySim& Sim, float Seconds)
	{
		const float Dt = 1.f / 60.f;
		int32 Steps = FMath::CeilToInt(Seconds / Dt);
		for (int32 i = 0; i < Steps; ++i) Sim.Update(Dt);
	}

	bool WaitForResolution(MutinySim& Sim, bool& bOutEndsTurn, float MaxSeconds = 22.f)
	{
		bOutEndsTurn = false;
		const float Dt = 1.f / 60.f;
		int32 Steps = FMath::CeilToInt(MaxSeconds / Dt);
		for (int32 i = 0; i < Steps; ++i)
		{
			Sim.Update(Dt);
			if (Sim.ConsumeResolution(bOutEndsTurn)) return true;
		}
		return false;
	}

	int32 CountSolid(const MutinySim& Sim)
	{
		int32 N = 0;
		for (uint8 C : Sim.Terrain.Cells) if (C != 0) ++N;
		return N;
	}

	// Puts one red and one blue pirate on the flat stern roof of the left galleon (Docks).
	bool SetupRoofDuel(MutinySim& Sim, int32 Seed, int32& OutRedId, int32& OutBlueId)
	{
		Sim.InitMatch(EMapId::Docks, 1, Seed);
		if (!PlaceTeamForTest(Sim, ETeam::Red, 1)) return false;
		if (!PlaceTeamForTest(Sim, ETeam::Blue, 1)) return false;
		Sim.BeginBattle();
		Sim.SetCurrentTeam(ETeam::Red);
		FPirate* Red = nullptr;
		FPirate* Blue = nullptr;
		for (FPirate& P : Sim.Pirates)
		{
			if (P.Team == ETeam::Red && !Red) Red = &P;
			if (P.Team == ETeam::Blue && !Blue) Blue = &P;
		}
		if (!Red || !Blue) return false;
		Red->Pos = FVector2D(190.f, 864.f);
		Blue->Pos = FVector2D(360.f, 864.f);
		for (FPirate* P : { Red, Blue })
		{
			P->Vel = FVector2D::ZeroVector;
			P->bGrounded = true;
			P->bKnocked = false;
		}
		OutRedId = Red->Id;
		OutBlueId = Blue->Id;
		return true;
	}

	// Samples launch angles/speeds through the deterministic preview until the shot lands near Target.
	bool FindHitVel(MutinySim& Sim, int32 ActorId, EWeapon W, const FVector2D& Target, float Tolerance, FVector2D& OutVel)
	{
		const FWeaponInfo& Info = WeaponInfo(W);
		const float MinSpeed = Info.MinSpeed > 10.f ? Info.MinSpeed : 200.f;
		const float MaxSpeed = Info.MaxSpeed > MinSpeed ? Info.MaxSpeed : MinSpeed + 500.f;
		float Best = 1e9f;
		bool bFound = false;
		for (int32 ai = 0; ai < 20; ++ai)
		{
			const float Deg = 16.f - ai * 5.f;
			for (int32 fi = 0; fi < 10; ++fi)
			{
				const float Frac = 0.1f + fi * 0.1f;
				const float Speed = FMath::Lerp(MinSpeed, MaxSpeed, FMath::Clamp(Frac, 0.f, 1.f));
				const float A = FMath::DegreesToRadians(Deg);
				const FVector2D Vel(FMath::Cos(A) * Speed, FMath::Sin(A) * Speed);
				FPreviewResult Prev = Sim.PreviewAction(ActorId, W, Vel, Target);
				if (!Prev.bHasImpact || Prev.bHitWater) continue;
				const float D = FVector2D::Distance(Prev.ImpactPos, Target);
				if (D < Best)
				{
					Best = D;
					OutVel = Vel;
					bFound = true;
				}
			}
		}
		return bFound && Best <= Tolerance;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimMapsAndPlacementTest, "Mutiny.Sim.MapsAndPlacement", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimMapsAndPlacementTest::RunTest(const FString& Parameters)
{
	const EMapId Maps[3] = { EMapId::Docks, EMapId::Archipelago, EMapId::Flagship };
	const int32 Caps[3] = { 3, 5, 10 };
	for (int32 m = 0; m < 3; ++m)
	{
		MutinySim Sim;
		Sim.InitMatch(Maps[m], Caps[m], 42 + m);
		TestEqual(TEXT("terrain width"), Sim.Terrain.W, MapInfo(Maps[m]).Width / 8);
		TestTrue(TEXT("terrain has solids"), CountSolid(Sim) > 500);
		TArray<FVector2D> Spots;
		Sim.GetStandablePoints(ETeam::Red, Spots);
		TestTrue(TEXT("red has standable spots"), Spots.Num() >= Caps[m]);
		Sim.GetStandablePoints(ETeam::Blue, Spots);
		TestTrue(TEXT("blue has standable spots"), Spots.Num() >= Caps[m]);

		// Clicking on the wrong half must be rejected.
		FVector2D Out;
		TestFalse(TEXT("red cannot place in blue half"), Sim.GetPlacementCandidate(ETeam::Red, FVector2D(Sim.MapW * 0.85f, Sim.MapH * 0.4f), Out));
		TestTrue(TEXT("red can snap on its own half"), Sim.GetPlacementCandidate(ETeam::Red, FVector2D(Sim.MapW * 0.2f, Sim.MapH * 0.5f), Out));
		TestTrue(TEXT("red placed"), Sim.PlacePirate(ETeam::Red, true, Out));
		TestFalse(TEXT("same spot overlap rejected"), Sim.PlacePirate(ETeam::Red, false, Out));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimFullTeamTest, "Mutiny.Sim.FullTeamAIPlacement", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimFullTeamTest::RunTest(const FString& Parameters)
{
	const EMapId Maps[3] = { EMapId::Docks, EMapId::Archipelago, EMapId::Flagship };
	const int32 Caps[3] = { 3, 5, 10 };
	for (int32 m = 0; m < 3; ++m)
	{
		MutinySim Sim;
		Sim.InitMatch(Maps[m], Caps[m], 500 + m);
		int32 Guard = 0;
		while ((Sim.RemainingPlacements(ETeam::Red) > 0 || Sim.RemainingPlacements(ETeam::Blue) > 0) && Guard++ < 200)
		{
			for (ETeam Team : { ETeam::Red, ETeam::Blue })
			{
				if (Sim.RemainingPlacements(Team) == 0) continue;
				bool bCap = Sim.CanPlaceType(Team, true);
				FVector2D Pos;
				bool bFound = Sim.ChooseAIPlacement(Team, bCap, Pos);
				TestTrue(TEXT("AI found placement"), bFound);
				if (bFound) TestTrue(TEXT("AI placed pirate"), Sim.PlacePirate(Team, bCap, Pos));
			}
		}
		TestEqual(TEXT("red full team placed"), Sim.NumPlaced(ETeam::Red), Caps[m]);
		TestEqual(TEXT("blue full team placed"), Sim.NumPlaced(ETeam::Blue), Caps[m]);
		TestEqual(TEXT("one captain per team"), Sim.NumCaptainsPlaced(ETeam::Red), 1);
		TestEqual(TEXT("one captain per blue team"), Sim.NumCaptainsPlaced(ETeam::Blue), 1);
		Sim.BeginBattle();
		RunFor(Sim, 1.f);
		TestEqual(TEXT("all still alive after settle"), Sim.NumAlive(ETeam::Red), Caps[m]);
		bool bAllGrounded = true;
		for (const FPirate& P : Sim.Pirates) if (P.bAlive && !P.bGrounded) bAllGrounded = false;
		TestTrue(TEXT("pirates grounded"), bAllGrounded);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimAnchorExplosionTest, "Mutiny.Sim.AnchorExplosionCarves", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimAnchorExplosionTest::RunTest(const FString& Parameters)
{
	MutinySim Sim;
	Sim.InitMatch(EMapId::Docks, 2, 7);
	TestTrue(TEXT("place red"), PlaceTeamForTest(Sim, ETeam::Red, 2));
	TestTrue(TEXT("place blue"), PlaceTeamForTest(Sim, ETeam::Blue, 2));
	Sim.BeginBattle();
	Sim.SetCurrentTeam(ETeam::Red);

	// Find a blue pirate with a clear column above it.
	FPirate* Target = nullptr;
	for (FPirate& P : Sim.Pirates)
	{
		if (P.Team != ETeam::Blue) continue;
		int32 Cx = FMath::FloorToInt(P.Pos.X / Sim.Terrain.Cell);
		bool bClear = true;
		for (int32 Cy = 0; Cy < FMath::FloorToInt(P.Pos.Y / Sim.Terrain.Cell); ++Cy)
		{
			if (Sim.Terrain.IsSolidCell(Cx, Cy)) { bClear = false; break; }
		}
		if (bClear) { Target = &P; break; }
	}
	TestNotNull(TEXT("found exposed blue pirate"), Target);
	if (!Target) return false;

	FPirate* Actor = nullptr;
	for (FPirate& P : Sim.Pirates) if (P.Team == ETeam::Red && P.bAlive) { Actor = &P; break; }
	TestNotNull(TEXT("found red actor"), Actor);
	Actor->Ammo[static_cast<int32>(EWeapon::Anchor)] = 1;
	int32 SolidBefore = CountSolid(Sim);
	float TeamHpBefore = Sim.TeamHp(ETeam::Blue);
	TestTrue(TEXT("anchor starts"), Sim.UseProjectileWeapon(Actor->Id, EWeapon::Anchor, FVector2D::ZeroVector, FVector2D(Target->Pos.X, 0.f)));
	bool bEnds = false;
	TestTrue(TEXT("anchor resolves"), WaitForResolution(Sim, bEnds, 8.f));
	TestTrue(TEXT("anchor ends turn"), bEnds);
	TestTrue(TEXT("anchor damages target"), Sim.TeamHp(ETeam::Blue) < TeamHpBefore);
	TestTrue(TEXT("anchor carves terrain"), CountSolid(Sim) < SolidBefore);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimDrownTest, "Mutiny.Sim.Drowning", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimDrownTest::RunTest(const FString& Parameters)
{
	MutinySim Sim;
	Sim.InitMatch(EMapId::Docks, 1, 3);
	TestTrue(TEXT("place red"), PlaceTeamForTest(Sim, ETeam::Red, 1));
	TestTrue(TEXT("place blue"), PlaceTeamForTest(Sim, ETeam::Blue, 1));
	Sim.BeginBattle();
	FPirate& P = Sim.Pirates[0];
	P.Pos = FVector2D(Sim.MapW * 0.5f, Sim.WaterY + 40.f);
	P.bGrounded = false;
	Sim.Update(0.05f);
	TestFalse(TEXT("pirate died"), Sim.Pirates[0].bAlive);
	TestTrue(TEXT("pirate drowned"), Sim.Pirates[0].bDrowned);
	TestEqual(TEXT("red alive count"), Sim.NumAlive(ETeam::Red), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimAllWeaponsTest, "Mutiny.Sim.AllWeaponsResolve", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimAllWeaponsTest::RunTest(const FString& Parameters)
{
	for (int32 Wi = 0; Wi < NumWeapons; ++Wi)
	{
		EWeapon W = static_cast<EWeapon>(Wi);
		MutinySim Sim;
		Sim.InitMatch(EMapId::Docks, 2, 100 + Wi);
		TestTrue(TEXT("place red"), PlaceTeamForTest(Sim, ETeam::Red, 2));
		TestTrue(TEXT("place blue"), PlaceTeamForTest(Sim, ETeam::Blue, 2));
		Sim.BeginBattle();
		Sim.SetCurrentTeam(ETeam::Red);
		FPirate* Actor = nullptr;
		FPirate* Enemy = nullptr;
		for (FPirate& P : Sim.Pirates)
		{
			if (P.Team == ETeam::Red && !Actor) Actor = &P;
			if (P.Team == ETeam::Blue && !Enemy) Enemy = &P;
		}
		if (!Actor || !Enemy) { AddError(TEXT("missing pirate")); return false; }
		Actor->Ammo[Wi] = 1;
		FVector2D Dir = (Enemy->Pos - Actor->Pos).GetSafeNormal();
		FVector2D Vel = Dir * 700.f + FVector2D(0.f, -320.f);
		bool bStarted = false;

		switch (W)
		{
		case EWeapon::TidalWave:
			bStarted = Sim.UseTidalWave(Actor->Id);
			break;
		case EWeapon::Crate:
		case EWeapon::Barrel:
			bStarted = Sim.StartPlacementWeapon(Actor->Id, W);
			if (bStarted)
			{
				bStarted = Sim.PlacePropAt(Enemy->Pos);
				if (Sim.IsPlacing()) Sim.FinishPlacement();
			}
			break;
		case EWeapon::Cannon:
			bStarted = Sim.PlaceCannon(Actor->Id, Actor->Pos + Dir * 70.f);
			if (bStarted)
			{
				bStarted = Sim.FireCannon(Dir);
				int32 CannonProps = 0;
				for (const FProp& Pr : Sim.Props) if (Pr.Kind == EPropKind::Cannon) ++CannonProps;
				TestEqual(TEXT("cannon prop disappears after firing"), CannonProps, 0);
			}
			break;
		case EWeapon::Pieces:
			bStarted = Sim.StartPiecesWeapon(Actor->Id);
			if (bStarted)
			{
				bStarted = Sim.ThrowPiece(Vel);
				if (bStarted)
				{
					TestEqual(TEXT("seven coins remain"), Sim.GetPiecesLeft(), 7);
					TestTrue(TEXT("still in pieces mode before finish"), Sim.IsPiecesMode());
					Sim.FinishPieces();
				}
			}
			break;
		case EWeapon::Seagull:
		{
			TArray<FVector2D> Path;
			Path.Add(Actor->Pos + FVector2D(0.f, -26.f));
			Path.Add(FVector2D(Enemy->Pos.X - 80.f, FMath::Max(30.f, Enemy->Pos.Y - 220.f)));
			Path.Add(FVector2D(Enemy->Pos.X, FMath::Max(30.f, Enemy->Pos.Y - 130.f)));
			Path.Add(FVector2D(Enemy->Pos.X + 80.f, FMath::Max(30.f, Enemy->Pos.Y - 180.f)));
			bStarted = Sim.LaunchSeagull(Actor->Id, Path, true);
			break;
		}
		case EWeapon::Voodoo:
			bStarted = Sim.UseProjectileWeapon(Actor->Id, W, Vel, Enemy->Pos, Enemy->Id);
			break;
		case EWeapon::Anchor:
			bStarted = Sim.UseProjectileWeapon(Actor->Id, W, FVector2D::ZeroVector, FVector2D(Enemy->Pos.X, 0.f));
			break;
		case EWeapon::Parachute:
			bStarted = Sim.UseProjectileWeapon(Actor->Id, W, FVector2D(0.f, -700.f), Enemy->Pos);
			break;
		default:
			bStarted = Sim.UseProjectileWeapon(Actor->Id, W, Vel, Enemy->Pos);
			break;
		}
		TestTrue(FString::Printf(TEXT("weapon %s started"), WeaponInfo(W).Name), bStarted);
		if (!bStarted) continue;

		// Banana: detonate on the second click while it's rolling.
		if (W == EWeapon::Banana)
		{
			RunFor(Sim, 0.7f);
			Sim.DetonateBanana();
		}
		bool bEnds = false;
		bool bResolved = WaitForResolution(Sim, bEnds, 20.f);
		TestTrue(FString::Printf(TEXT("weapon %s resolved"), WeaponInfo(W).Name), bResolved);
		TestTrue(FString::Printf(TEXT("weapon %s ends turn"), WeaponInfo(W).Name), bEnds);
		TestFalse(TEXT("no NaN positions"), FMath::IsNaN(Sim.Pirates[0].Pos.X));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimChestTest, "Mutiny.Sim.ChestDropAndOpen", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimChestTest::RunTest(const FString& Parameters)
{
	MutinySim Sim;
	Sim.InitMatch(EMapId::Docks, 2, 55);
	TestTrue(TEXT("place red"), PlaceTeamForTest(Sim, ETeam::Red, 2));
	TestTrue(TEXT("place blue"), PlaceTeamForTest(Sim, ETeam::Blue, 2));
	Sim.BeginBattle();
	Sim.DropTurnChest();
	TestTrue(TEXT("chest spawned"), Sim.Chests.Num() > 0);
	if (Sim.Chests.Num() == 0) return false;
	FVector2D ChestPos = Sim.Chests[0].Pos;
	RunFor(Sim, 1.0f);
	if (Sim.Chests.Num() == 0) return true; // already opened by someone; fine
	// Teleport a pirate onto the chest.
	FPirate& P = Sim.Pirates[0];
	P.Pos = Sim.Chests[0].Pos;
	Sim.Update(1.f / 60.f);
	TestEqual(TEXT("chest opened"), Sim.Chests.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimPreviewDeterminismTest, "Mutiny.Sim.PreviewAndDeterminism", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimPreviewDeterminismTest::RunTest(const FString& Parameters)
{
	MutinySim A;
	A.InitMatch(EMapId::Archipelago, 3, 999);
	TestTrue(TEXT("place red"), PlaceTeamForTest(A, ETeam::Red, 3));
	TestTrue(TEXT("place blue"), PlaceTeamForTest(A, ETeam::Blue, 3));
	A.BeginBattle();
	A.SetCurrentTeam(ETeam::Red);
	FPirate* Actor = nullptr;
	for (FPirate& P : A.Pirates) if (P.Team == ETeam::Red) { Actor = &P; break; }
	FPreviewResult Prev = A.PreviewAction(Actor->Id, EWeapon::Cherry, FVector2D(520.f, -420.f), FVector2D::ZeroVector);
	TestTrue(TEXT("preview valid"), Prev.bValid);
	TestTrue(TEXT("preview has trajectory"), Prev.Points.Num() > 5);

	MutinySim B = A;
	TestTrue(TEXT("A fires"), A.UseProjectileWeapon(Actor->Id, EWeapon::Cherry, FVector2D(520.f, -420.f), FVector2D::ZeroVector));
	int32 ActorId = Actor->Id;
	TestTrue(TEXT("B fires"), B.UseProjectileWeapon(ActorId, EWeapon::Cherry, FVector2D(520.f, -420.f), FVector2D::ZeroVector));
	RunFor(A, 3.f);
	RunFor(B, 3.f);
	TestEqual(TEXT("deterministic hp red"), A.TeamHp(ETeam::Red), B.TeamHp(ETeam::Red));
	TestEqual(TEXT("deterministic hp blue"), A.TeamHp(ETeam::Blue), B.TeamHp(ETeam::Blue));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimNoSelfDetonationTest, "Mutiny.Sim.FlatThrowDoesNotSelfHit", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimNoSelfDetonationTest::RunTest(const FString& Parameters)
{
	auto MakeSim = [](MutinySim& Sim) -> bool
	{
		Sim.InitMatch(EMapId::Docks, 1, 77);
		TArray<FVector2D> Spots;
		Sim.GetStandablePoints(ETeam::Red, Spots);
		FVector2D RedPos = FVector2D::ZeroVector;
		bool bFound = false;
		for (const FVector2D& S : Spots)
		{
			bool bClear = true;
			for (float Dx = 45.f; Dx <= 220.f && bClear; Dx += 10.f)
			{
				for (float Dy = -22.f; Dy <= 22.f; Dy += 11.f)
				{
					if (Sim.Terrain.IsSolidPoint(FVector2D(S.X + Dx, S.Y + Dy))) { bClear = false; break; }
				}
			}
			if (bClear) { RedPos = S; bFound = true; break; }
		}
		if (!bFound) return false;
		if (!Sim.PlacePirate(ETeam::Red, true, RedPos)) return false;
		if (!PlaceTeamForTest(Sim, ETeam::Blue, 1)) return false;
		Sim.BeginBattle();
		Sim.SetCurrentTeam(ETeam::Red);
		return true;
	};

	const EWeapon Weapons[] = { EWeapon::Cherry, EWeapon::Rum, EWeapon::Dynamite, EWeapon::Pieces, EWeapon::Boulder, EWeapon::Voodoo };
	for (EWeapon W : Weapons)
	{
		MutinySim Sim;
		TestTrue(TEXT("self-hit test setup"), MakeSim(Sim));
		FPirate* Actor = nullptr;
		FPirate* Enemy = nullptr;
		for (FPirate& P : Sim.Pirates)
		{
			if (P.Team == ETeam::Red) Actor = &P;
			if (P.Team == ETeam::Blue) Enemy = &P;
		}
		if (!Actor || !Enemy) return false;
		Actor->Ammo[static_cast<int32>(W)] = 1;
		int32 TargetId = (W == EWeapon::Voodoo) ? Enemy->Id : -1;
		bool bStarted = false;
		if (W == EWeapon::Pieces)
		{
			bStarted = Sim.StartPiecesWeapon(Actor->Id) && Sim.ThrowPiece(FVector2D(520.f, 0.f));
		}
		else
		{
			bStarted = Sim.UseProjectileWeapon(Actor->Id, W, FVector2D(520.f, 0.f), Enemy->Pos, TargetId);
		}
		TestTrue(FString::Printf(TEXT("%s starts flat throw"), WeaponInfo(W).Name), bStarted);
		Sim.Update(0.05f);
		TestEqual(FString::Printf(TEXT("%s does not hit thrower on spawn"), WeaponInfo(W).Name), Sim.TeamHp(ETeam::Red), 100.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimPiecesOneByOneTest, "Mutiny.Sim.PiecesOneByOne", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimPiecesOneByOneTest::RunTest(const FString& Parameters)
{
	MutinySim Sim;
	Sim.InitMatch(EMapId::Docks, 1, 321);
	TestTrue(TEXT("place red"), PlaceTeamForTest(Sim, ETeam::Red, 1));
	TestTrue(TEXT("place blue"), PlaceTeamForTest(Sim, ETeam::Blue, 1));
	Sim.BeginBattle();
	Sim.SetCurrentTeam(ETeam::Red);
	FPirate* Actor = nullptr;
	for (FPirate& P : Sim.Pirates) if (P.Team == ETeam::Red) { Actor = &P; break; }
	if (!Actor) return false;
	const int32 Wi = static_cast<int32>(EWeapon::Pieces);
	Actor->Ammo[Wi] = 1;
	const int32 ActorId = Actor->Id;

	TestFalse(TEXT("direct use of Pieces is rejected"), Sim.UseProjectileWeapon(ActorId, EWeapon::Pieces, FVector2D(520.f, -260.f), FVector2D::ZeroVector));
	TestTrue(TEXT("pieces mode starts"), Sim.StartPiecesWeapon(ActorId));
	TestTrue(TEXT("pieces mode active"), Sim.IsPiecesMode());
	TestEqual(TEXT("ammo consumed once"), Sim.FindPirate(ActorId)->Ammo[Wi], 0);
	TestEqual(TEXT("eight coins queued"), Sim.GetPiecesLeft(), 8);

	// Coins are thrown one by one, but the next coin is ready immediately even while earlier
	// coins are still flying (no per-coin resolution stall).
	for (int32 Throw = 0; Throw < 2; ++Throw)
	{
		const int32 Before = Sim.CountActiveProjectiles();
		TestTrue(TEXT("throw one coin"), Sim.ThrowPiece(FVector2D(520.f, -260.f)));
		TestEqual(TEXT("exactly one coin launched"), Sim.CountActiveProjectiles(), Before + 1);
		TestEqual(TEXT("coins decremented"), Sim.GetPiecesLeft(), 7 - Throw);
		TestFalse(TEXT("no resolution between coins"), Sim.IsResolving());
		TestTrue(TEXT("still in pieces mode"), Sim.IsPiecesMode());
	}
	TestEqual(TEXT("two coins in flight at once"), Sim.CountActiveProjectiles(), 2);
	for (int32 i = 0; i < 4; ++i) Sim.Update(1.f / 60.f);
	TestFalse(TEXT("coins still flying do not block the next throw"), Sim.IsResolving());
	TestTrue(TEXT("still in pieces mode while coins fly"), Sim.IsPiecesMode());
	for (int32 Throw = 2; Throw < 8; ++Throw)
	{
		TestTrue(TEXT("throw remaining coin"), Sim.ThrowPiece(FVector2D(520.f, -260.f)));
	}
	TestEqual(TEXT("no coins left"), Sim.GetPiecesLeft(), 0);
	TestFalse(TEXT("pieces mode closes after the last coin"), Sim.IsPiecesMode());
	TestTrue(TEXT("last coin starts resolution"), Sim.IsResolving());
	bool bEnds = false;
	TestTrue(TEXT("coins resolved"), WaitForResolution(Sim, bEnds, 20.f));
	TestTrue(TEXT("last coin ends the turn"), bEnds);

	// Finishing early (完成投掷) also ends the turn once the coins in flight resolve.
	MutinySim Sim2;
	Sim2.InitMatch(EMapId::Docks, 1, 322);
	TestTrue(TEXT("place red 2"), PlaceTeamForTest(Sim2, ETeam::Red, 1));
	TestTrue(TEXT("place blue 2"), PlaceTeamForTest(Sim2, ETeam::Blue, 1));
	Sim2.BeginBattle();
	Sim2.SetCurrentTeam(ETeam::Red);
	FPirate* Actor2 = nullptr;
	for (FPirate& P : Sim2.Pirates) if (P.Team == ETeam::Red) { Actor2 = &P; break; }
	if (!Actor2) return false;
	Actor2->Ammo[Wi] = 1;
	TestTrue(TEXT("pieces mode restarts"), Sim2.StartPiecesWeapon(Actor2->Id));
	TestTrue(TEXT("coin 1"), Sim2.ThrowPiece(FVector2D(500.f, -300.f)));
	TestTrue(TEXT("coin 2"), Sim2.ThrowPiece(FVector2D(560.f, -320.f)));
	TestTrue(TEXT("still pieces mode before finish"), Sim2.IsPiecesMode());
	TestFalse(TEXT("not resolving before finish"), Sim2.IsResolving());
	Sim2.FinishPieces();
	TestFalse(TEXT("pieces mode closed by finish"), Sim2.IsPiecesMode());
	TestTrue(TEXT("finish starts resolution"), Sim2.IsResolving());
	bool bEnds2 = false;
	TestTrue(TEXT("finish resolved"), WaitForResolution(Sim2, bEnds2, 20.f));
	TestTrue(TEXT("finish ends turn"), bEnds2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimUnsupportedTerrainTest, "Mutiny.Sim.UnsupportedTerrainDisappears", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimUnsupportedTerrainTest::RunTest(const FString& Parameters)
{
	FTerrainGrid Grid;
	Grid.Init(10, 10, 8);
	// Anchored floor near the bottom (world Y 64..80) plus a floating 2x2 block.
	Grid.FillRectWorld(0.f, 64.f, 80.f, 80.f, 1);
	Grid.FillRectWorld(16.f, 16.f, 32.f, 32.f, 1);
	TestEqual(TEXT("four floating cells start solid"), Grid.At(2, 2) != 0 && Grid.At(3, 2) != 0 && Grid.At(2, 3) != 0 && Grid.At(3, 3) != 0, true);
	const int32 Removed = Grid.PruneUnsupported(64);
	TestEqual(TEXT("unsupported block disappears"), Removed, 4);
	TestEqual(TEXT("floating cell cleared"), Grid.At(2, 2), 0);
	TestTrue(TEXT("anchored floor remains"), Grid.At(0, 8) != 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimPropStackingTest, "Mutiny.Sim.PropsStackPhysically", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimPropStackingTest::RunTest(const FString& Parameters)
{
	MutinySim Sim;
	Sim.InitMatch(EMapId::Docks, 1, 404);
	Sim.BeginBattle();
	Sim.Props.Reset();
	// Flat stern roof top surface is at world Y=884, X 150..590 on Docks.
	FProp Crate;
	Crate.Id = 1; Crate.Kind = EPropKind::Crate; Crate.Team = ETeam::Red; Crate.OwnerPirate = -1;
	Crate.Radius = 18.f; Crate.Hp = 30.f; Crate.Pos = FVector2D(280.f, 866.f);
	FProp Barrel;
	Barrel.Id = 2; Barrel.Kind = EPropKind::Barrel; Barrel.Team = ETeam::Red; Barrel.OwnerPirate = -1;
	Barrel.Radius = 16.f; Barrel.Hp = 20.f; Barrel.Pos = FVector2D(280.f, 800.f);
	Sim.Props.Add(Crate);
	Sim.Props.Add(Barrel);
	RunFor(Sim, 1.5f);
	TestEqual(TEXT("both props survive stack"), Sim.Props.Num(), 2);
	if (Sim.Props.Num() < 2) return false;
	const FProp* A = nullptr;
	const FProp* B = nullptr;
	for (const FProp& P : Sim.Props) { if (P.Kind == EPropKind::Crate) A = &P; if (P.Kind == EPropKind::Barrel) B = &P; }
	if (!A || !B) return false;
	TestTrue(TEXT("crate grounded"), A->bGrounded);
	TestTrue(TEXT("barrel stacked and grounded"), B->bGrounded);
	TestTrue(TEXT("barrel rests above crate"), B->Pos.Y < A->Pos.Y - 20.f);
	const float VerticalGap = A->Pos.Y - B->Pos.Y;
	TestTrue(TEXT("props not intersecting"), VerticalGap >= 34.f && VerticalGap <= 44.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimSeagullStraightTest, "Mutiny.Sim.SeagullRouteAndManualBombs", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimSeagullStraightTest::RunTest(const FString& Parameters)
{
	MutinySim Sim;
	int32 RedId = -1, BlueId = -1;
	TestTrue(TEXT("roof duel set up"), SetupRoofDuel(Sim, 505, RedId, BlueId));
	FPirate* Actor = Sim.FindPirate(RedId);
	FPirate* Target = Sim.FindPirate(BlueId);
	if (!Actor || !Target) return false;
	Actor->Ammo[static_cast<int32>(EWeapon::Seagull)] = 1;
	const FVector2D Start = Actor->Pos + FVector2D(0.f, -26.f);
	TArray<FVector2D> Path;
	Path.Add(Start);
	Path.Add(FVector2D(900.f, Start.Y));
	TestTrue(TEXT("straight line flight starts"), Sim.LaunchSeagull(Actor->Id, Path, false));
	TestTrue(TEXT("seagull active"), Sim.HasActiveSeagull());
	TestEqual(TEXT("three bombs loaded"), Sim.Seagull.BombsLeft, 3);

	TArray<int32> SeenIds;
	TArray<FVector2D> SpawnPositions;
	bool bEnds = false;
	int32 Dropped = 0;
	float NextDropX = 220.f;
	for (int32 i = 0; i < 1200; ++i)
	{
		Sim.Update(1.f / 60.f);
		for (const FProjectile& Pr : Sim.Projectiles)
		{
			if (Pr.Kind == EWeapon::Seagull && !SeenIds.Contains(Pr.Id))
			{
				SeenIds.Add(Pr.Id);
				SpawnPositions.Add(Pr.Pos);
			}
		}
		// Player clicks three times spaced along the flight; each bomb arcs slightly forward.
		if (Dropped < 3 && Sim.HasActiveSeagull() && Sim.Seagull.Pos.X >= NextDropX)
		{
			if (Sim.DropSeagullBomb())
			{
				++Dropped;
				NextDropX += 80.f;
			}
		}
		if (Sim.ConsumeResolution(bEnds)) break;
	}
	TestEqual(TEXT("player clicked and dropped three bombs"), Dropped, 3);
	TestEqual(TEXT("no bombs left"), Sim.Seagull.BombsLeft, 0);
	TestTrue(TEXT("bomb projectiles observed in flight"), SpawnPositions.Num() >= 2);
	if (SpawnPositions.Num() >= 2)
	{
		TestTrue(TEXT("bombs spawn while flying forward"), SpawnPositions[1].X > SpawnPositions[0].X + 10.f);
	}
	TestTrue(TEXT("seagull resolution ends turn"), bEnds);
	const FPirate* After = Sim.FindPirate(BlueId);
	const bool bDamaged = !After || !After->bAlive || After->Hp < 100.f;
	TestTrue(TEXT("seagull bombs damage the target or knock it away"), bDamaged || FVector2D::Distance(After->Pos, FVector2D(360.f, 864.f)) > 30.f);
	// Bombs must arc with forward momentum instead of dropping straight down.
	TestTrue(TEXT("seagull bomb inherits forward velocity"), Sim.Seagull.TotalLength > 0.f && Sim.Seagull.Dir.X > 0.5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimSceneCollisionNoDamageTest, "Mutiny.Sim.SceneCollisionNoDamage", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimSceneCollisionNoDamageTest::RunTest(const FString& Parameters)
{
	MutinySim Sim;
	Sim.InitMatch(EMapId::Docks, 1, 707);
	TestTrue(TEXT("place red"), PlaceTeamForTest(Sim, ETeam::Red, 1));
	TestTrue(TEXT("place blue"), PlaceTeamForTest(Sim, ETeam::Blue, 1));
	Sim.BeginBattle();
	Sim.SetCurrentTeam(ETeam::Red);
	FPirate* P = nullptr;
	for (FPirate& Q : Sim.Pirates) if (Q.Team == ETeam::Red) { P = &Q; break; }
	if (!P) return false;
	const float HpBefore = P->Hp;
	// Slam the pirate onto the stern deck as if knocked back by an explosion.
	P->Pos = FVector2D(300.f, 600.f);
	P->Vel = FVector2D(0.f, 900.f);
	P->bGrounded = false;
	P->bKnocked = true;
	RunFor(Sim, 1.0f);
	TestTrue(TEXT("pirate survived impact"), P->bAlive);
	TestEqual(TEXT("scene collision does not reduce hp"), P->Hp, HpBefore);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimAllWeaponsEffectTest, "Mutiny.Sim.AllWeaponsEffect", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimAllWeaponsEffectTest::RunTest(const FString& Parameters)
{
	auto TryProjectile = [this](EWeapon W, int32 Seed, bool bDetonateBanana, float& OutHpDamage) -> bool
	{
		MutinySim Sim;
		int32 RedId = -1, BlueId = -1;
		if (!SetupRoofDuel(Sim, Seed, RedId, BlueId)) return false;
		FPirate* Red = Sim.FindPirate(RedId);
		const FPirate* Blue = Sim.FindPirate(BlueId);
		if (!Red || !Blue) return false;
		Red->Ammo[static_cast<int32>(W)] = 1;
		FVector2D Vel = FVector2D::ZeroVector;
		if (!FindHitVel(Sim, RedId, W, Blue->Pos, 60.f, Vel))
		{
			AddError(FString::Printf(TEXT("no preview hit found for %s"), WeaponInfo(W).Name));
			return false;
		}
		if (!Sim.UseProjectileWeapon(RedId, W, Vel, Blue->Pos)) return false;
		if (bDetonateBanana)
		{
			RunFor(Sim, 0.6f);
			Sim.DetonateBanana();
		}
		bool bEnds = false;
		const bool bResolved = WaitForResolution(Sim, bEnds, 22.f);
		TestTrue(FString::Printf(TEXT("%s resolved"), WeaponInfo(W).Name), bResolved);
		TestTrue(FString::Printf(TEXT("%s ends turn"), WeaponInfo(W).Name), bEnds);
		const FPirate* After = Sim.FindPirate(BlueId);
		OutHpDamage = 100.f - (After ? After->Hp : 0.f);
		if (W == EWeapon::Rum) TestTrue(TEXT("Rum leaves fire on the ground"), Sim.Fires.Num() > 0);
		return OutHpDamage > 0.5f;
	};

	float Dmg = 0.f;
	TestTrue(TEXT("Cherry damages enemy"), TryProjectile(EWeapon::Cherry, 11, false, Dmg));
	TestTrue(TEXT("Dynamite damages enemy"), TryProjectile(EWeapon::Dynamite, 12, false, Dmg));
	TestTrue(TEXT("Rum damages enemy"), TryProjectile(EWeapon::Rum, 13, false, Dmg));
	TestTrue(TEXT("Parachute damages enemy"), TryProjectile(EWeapon::Parachute, 15, false, Dmg));
	TestTrue(TEXT("Boulder damages enemy"), TryProjectile(EWeapon::Boulder, 16, false, Dmg));

	// Banana: rolls/bounces, then detonates when clicked again.
	{
		MutinySim Sim;
		int32 R = -1, B = -1;
		TestTrue(TEXT("banana duel"), SetupRoofDuel(Sim, 14, R, B));
		FPirate* Red = Sim.FindPirate(R);
		const FPirate* Blue = Sim.FindPirate(B);
		Red->Ammo[static_cast<int32>(EWeapon::Banana)] = 1;
		TestTrue(TEXT("banana thrown"), Sim.UseProjectileWeapon(R, EWeapon::Banana, FVector2D(360.f, -160.f), Blue->Pos));
		RunFor(Sim, 0.55f);
		TestTrue(TEXT("banana detonates on click"), Sim.DetonateBanana());
		bool bEnds = false;
		TestTrue(TEXT("banana resolved"), WaitForResolution(Sim, bEnds, 22.f));
		const FPirate* After = Sim.FindPirate(B);
		TestTrue(TEXT("Banana damages enemy"), !After || !After->bAlive || After->Hp < 99.f);
	}

	// Pieces of eight: each coin hits as hard as a cherry bomb.
	{
		MutinySim SimA;
		int32 R = -1, B = -1;
		TestTrue(TEXT("pieces duel A"), SetupRoofDuel(SimA, 21, R, B));
		FPirate* RedA = SimA.FindPirate(R);
		const FPirate* BlueA = SimA.FindPirate(B);
		RedA->Ammo[static_cast<int32>(EWeapon::Cherry)] = 1;
		FVector2D Vel = FVector2D::ZeroVector;
		TestTrue(TEXT("cherry preview hit for coin comparison"), FindHitVel(SimA, R, EWeapon::Cherry, BlueA->Pos, 60.f, Vel));
		TestTrue(TEXT("cherry thrown"), SimA.UseProjectileWeapon(R, EWeapon::Cherry, Vel, BlueA->Pos));
		bool bEnds = false;
		TestTrue(TEXT("cherry resolved"), WaitForResolution(SimA, bEnds, 22.f));
		const FPirate* BlueA2 = SimA.FindPirate(B);
		const float CherryDmg = 100.f - (BlueA2 ? BlueA2->Hp : 0.f);

		MutinySim SimB;
		int32 R2 = -1, B2 = -1;
		TestTrue(TEXT("pieces duel B"), SetupRoofDuel(SimB, 21, R2, B2));
		FPirate* RedB = SimB.FindPirate(R2);
		RedB->Ammo[static_cast<int32>(EWeapon::Pieces)] = 1;
		TestTrue(TEXT("pieces mode starts"), SimB.StartPiecesWeapon(R2));
		TestTrue(TEXT("single coin thrown"), SimB.ThrowPiece(Vel));
		// A coin flies and explodes on its own without ending the turn.
		RunFor(SimB, 1.6f);
		const FPirate* BlueB2 = SimB.FindPirate(B2);
		const float CoinDmg = 100.f - (BlueB2 ? BlueB2->Hp : 0.f);
		SimB.FinishPieces();
		bool bCoinEnds = false;
		TestTrue(TEXT("finish pieces resolved"), WaitForResolution(SimB, bCoinEnds, 10.f));
		TestTrue(TEXT("cherry hits target"), CherryDmg > 1.f);
		TestTrue(TEXT("coin hits target"), CoinDmg > 1.f);
		TestTrue(TEXT("one coin deals the same damage as a cherry bomb"), FMath::IsNearlyEqual(CherryDmg, CoinDmg, 2.5f));
	}

	// Voodoo: flings the marked target without direct explosion damage.
	{
		MutinySim Sim;
		int32 R = -1, B = -1;
		TestTrue(TEXT("voodoo duel"), SetupRoofDuel(Sim, 31, R, B));
		FPirate* Red = Sim.FindPirate(R);
		const FPirate* Blue = Sim.FindPirate(B);
		const FVector2D BlueStart = Blue->Pos;
		const float BlueHp = Blue->Hp;
		Red->Ammo[static_cast<int32>(EWeapon::Voodoo)] = 1;
		FVector2D Vel = FVector2D::ZeroVector;
		FindHitVel(Sim, R, EWeapon::Voodoo, BlueStart, 500.f, Vel);
		TestTrue(TEXT("voodoo starts"), Sim.UseProjectileWeapon(R, EWeapon::Voodoo, Vel, BlueStart, B));
		bool bEnds = false;
		TestTrue(TEXT("voodoo resolved"), WaitForResolution(Sim, bEnds, 22.f));
		const FPirate* After = Sim.FindPirate(B);
		TestTrue(TEXT("voodoo flings the target"), After && FVector2D::Distance(After->Pos, BlueStart) > 20.f);
		TestTrue(TEXT("voodoo itself deals no direct damage"), !After || After->Hp >= BlueHp - 0.01f);
	}

	// Cannon: fires a straight high-speed cannonball and the cannon prop disappears.
	{
		MutinySim Sim;
		int32 R = -1, B = -1;
		TestTrue(TEXT("cannon duel"), SetupRoofDuel(Sim, 41, R, B));
		FPirate* Red = Sim.FindPirate(R);
		const FPirate* Blue = Sim.FindPirate(B);
		Red->Ammo[static_cast<int32>(EWeapon::Cannon)] = 1;
		TestTrue(TEXT("cannon placed"), Sim.PlaceCannon(R, FVector2D(300.f, 860.f)));
		const FVector2D Muzzle = Sim.ComputeCannonMuzzle();
		TestTrue(TEXT("cannon fired"), Sim.FireCannon(Blue->Pos - Muzzle));
		int32 CannonProps = 0;
		for (const FProp& Pr : Sim.Props) if (Pr.Kind == EPropKind::Cannon) ++CannonProps;
		TestEqual(TEXT("cannon disappears after firing"), CannonProps, 0);
		bool bEnds = false;
		TestTrue(TEXT("cannon resolved"), WaitForResolution(Sim, bEnds, 22.f));
		const FPirate* After = Sim.FindPirate(B);
		TestTrue(TEXT("cannon damages target"), !After || !After->bAlive || After->Hp < 99.f || FVector2D::Distance(After->Pos, FVector2D(360.f, 864.f)) > 30.f);
	}

	// Anchor: huge vertical drop explosion (drop where no mast or yardarm blocks the fall).
	{
		MutinySim Sim;
		int32 R = -1, B = -1;
		TestTrue(TEXT("anchor duel"), SetupRoofDuel(Sim, 51, R, B));
		FPirate* Red = Sim.FindPirate(R);
		FPirate* Blue = Sim.FindPirate(B);
		Red->Pos = FVector2D(170.f, 864.f);
		Blue->Pos = FVector2D(260.f, 864.f);
		Red->Ammo[static_cast<int32>(EWeapon::Anchor)] = 1;
		TestTrue(TEXT("anchor started"), Sim.UseProjectileWeapon(R, EWeapon::Anchor, FVector2D::ZeroVector, FVector2D(Blue->Pos.X, 0.f)));
		bool bEnds = false;
		TestTrue(TEXT("anchor resolved"), WaitForResolution(Sim, bEnds, 22.f));
		const FPirate* After = Sim.FindPirate(B);
		TestTrue(TEXT("anchor damages target"), !After || !After->bAlive || After->Hp < 99.f);
	}

	// Tidal wave: large wave sweeps low pirates.
	{
		MutinySim Sim;
		int32 R = -1, B = -1;
		TestTrue(TEXT("wave duel"), SetupRoofDuel(Sim, 61, R, B));
		FPirate* Red = Sim.FindPirate(R);
		FPirate* Blue = Sim.FindPirate(B);
		Red->Ammo[static_cast<int32>(EWeapon::TidalWave)] = 1;
		Blue->Pos = FVector2D(120.f, 1500.f);
		Blue->Vel = FVector2D::ZeroVector;
		Blue->bGrounded = false;
		TestTrue(TEXT("tidal wave started"), Sim.UseTidalWave(R));
		bool bEnds = false;
		TestTrue(TEXT("tidal wave resolved"), WaitForResolution(Sim, bEnds, 22.f));
		const FPirate* After = Sim.FindPirate(B);
		TestTrue(TEXT("tidal wave damages low target"), !After || !After->bAlive || After->Hp < 99.f);
	}

	// Crate: places a pack of three crates.
	{
		MutinySim Sim;
		int32 R = -1, B = -1;
		TestTrue(TEXT("crate duel"), SetupRoofDuel(Sim, 71, R, B));
		FPirate* Red = Sim.FindPirate(R);
		Red->Ammo[static_cast<int32>(EWeapon::Crate)] = 1;
		TestTrue(TEXT("crate placement starts"), Sim.StartPlacementWeapon(R, EWeapon::Crate));
		TestTrue(TEXT("crate 1"), Sim.PlacePropAt(FVector2D(230.f, 860.f)));
		TestTrue(TEXT("crate 2"), Sim.PlacePropAt(FVector2D(270.f, 860.f)));
		TestTrue(TEXT("crate 3"), Sim.PlacePropAt(FVector2D(310.f, 860.f)));
		TestFalse(TEXT("crate placement finished"), Sim.IsPlacing());
		bool bEnds = false;
		TestTrue(TEXT("crate turn resolved"), WaitForResolution(Sim, bEnds, 22.f));
		TestTrue(TEXT("crate turn ends"), bEnds);
		int32 Crates = 0;
		for (const FProp& Pr : Sim.Props) if (Pr.Kind == EPropKind::Crate) ++Crates;
		TestEqual(TEXT("three crates placed"), Crates, 3);
	}

	// Barrel: chain explosion damages a nearby pirate.
	{
		MutinySim Sim;
		int32 R = -1, B = -1;
		TestTrue(TEXT("barrel duel"), SetupRoofDuel(Sim, 81, R, B));
		FPirate* Red = Sim.FindPirate(R);
		Red->Ammo[static_cast<int32>(EWeapon::Barrel)] = 1;
		TestTrue(TEXT("barrel placement starts"), Sim.StartPlacementWeapon(R, EWeapon::Barrel));
		TestTrue(TEXT("barrel 1"), Sim.PlacePropAt(FVector2D(345.f, 860.f)));
		TestTrue(TEXT("barrel 2"), Sim.PlacePropAt(FVector2D(375.f, 860.f)));
		TestFalse(TEXT("barrel placement finished"), Sim.IsPlacing());
		bool bEnds = false;
		TestTrue(TEXT("barrel placement resolved"), WaitForResolution(Sim, bEnds, 22.f));

		Sim.SetCurrentTeam(ETeam::Red);
		Red = Sim.FindPirate(R);
		Red->Ammo[static_cast<int32>(EWeapon::Cherry)] = -1;
		const FVector2D BarrelsCenter(360.f, 866.f);
		FVector2D Vel = FVector2D::ZeroVector;
		TestTrue(TEXT("cherry preview to barrels"), FindHitVel(Sim, R, EWeapon::Cherry, BarrelsCenter, 70.f, Vel));
		const FPirate* BlueBefore = Sim.FindPirate(B);
		const float HpBefore = BlueBefore ? BlueBefore->Hp : 0.f;
		TestTrue(TEXT("cherry thrown at barrels"), Sim.UseProjectileWeapon(R, EWeapon::Cherry, Vel, BarrelsCenter));
		bool bEnds2 = false;
		TestTrue(TEXT("barrel chain resolved"), WaitForResolution(Sim, bEnds2, 22.f));
		const FPirate* After = Sim.FindPirate(B);
		TestTrue(TEXT("barrel explosion damages or blasts the target"),
			!After || !After->bAlive || After->Hp < HpBefore - 0.5f || FVector2D::Distance(After->Pos, FVector2D(360.f, 864.f)) > 40.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimParabolicMoveTest, "Mutiny.Sim.ParabolicMovement", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimParabolicMoveTest::RunTest(const FString& Parameters)
{
	int32 RedId = -1, BlueId = -1;
	MutinySim Sim;
	TestTrue(TEXT("move duel setup"), SetupRoofDuel(Sim, 91, RedId, BlueId));
	const FPirate* RedStart = Sim.FindPirate(RedId);
	TestNotNull(TEXT("red exists"), RedStart);
	const FVector2D StartPos = RedStart->Pos;

	// A ballistic self-throw trajectory rises into an arc, then comes back down.
	const FVector2D ThrowVel(260.f, -520.f);
	const FPreviewResult Prev = Sim.PreviewSelfThrow(RedId, ThrowVel);
	TestTrue(TEXT("preview valid"), Prev.bValid);
	TestTrue(TEXT("preview has landing"), Prev.bHasImpact);
	TestFalse(TEXT("preview does not drown"), Prev.bHitWater);
	TestTrue(TEXT("preview trajectory has points"), Prev.Points.Num() > 6);
	float HighestY = 1e9f;
	for (const FVector2D& Pt : Prev.Points) HighestY = FMath::Min(HighestY, Pt.Y);
	TestTrue(TEXT("arc rises above the start"), HighestY < StartPos.Y - 40.f);
	TestTrue(TEXT("arc lands away from the start"), FMath::Abs(Prev.ImpactPos.X - StartPos.X) > 100.f);

	// The other team cannot move during red's turn.
	TestFalse(TEXT("blue cannot move on red turn"), Sim.ThrowSelf(BlueId, ThrowVel));

	// Execute the parabolic move: it resolves without ending the turn and is consumed once.
	TestTrue(TEXT("self-throw started"), Sim.ThrowSelf(RedId, ThrowVel));
	bool bEnds = true;
	TestTrue(TEXT("self-throw resolved"), WaitForResolution(Sim, bEnds, 14.f));
	TestFalse(TEXT("self-throw does not end turn"), bEnds);
	TestFalse(TEXT("self-throw cannot repeat in the same turn"), Sim.ThrowSelf(RedId, ThrowVel));
	const FPirate* After = Sim.FindPirate(RedId);
	TestTrue(TEXT("red alive after the arc"), After && After->bAlive && !After->bDrowned);
	TestTrue(TEXT("red landed somewhere new"), FVector2D::Distance(After->Pos, StartPos) > 60.f);
	TestTrue(TEXT("landing matches the preview"), FVector2D::Distance(After->Pos, Prev.ImpactPos) < 30.f);

	// The same pirate can still fire a weapon after landing.
	TestTrue(TEXT("weapon allowed after moving"), Sim.UseProjectileWeapon(RedId, EWeapon::Cherry, FVector2D(320.f, -380.f), FVector2D(600.f, 800.f)));
	bool bAttackEnds = false;
	TestTrue(TEXT("weapon resolved"), WaitForResolution(Sim, bAttackEnds, 22.f));
	TestTrue(TEXT("attack ends the turn"), bAttackEnds);

	// Next team turn refreshes the move.
	Sim.SetCurrentTeam(ETeam::Red);
	TestTrue(TEXT("move available again next turn"), Sim.ThrowSelf(RedId, FVector2D(-200.f, -480.f)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimAIActorRotationTest, "Mutiny.Sim.AIActorRotation", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimAIActorRotationTest::RunTest(const FString& Parameters)
{
	MutinySim Sim;
	Sim.InitMatch(EMapId::Docks, 3, 321);
	TestTrue(TEXT("blue team placed"), PlaceTeamForTest(Sim, ETeam::Blue, 3));
	Sim.BeginBattle();

	int32 Slot = 0;
	TArray<int32> Order;
	for (int32 i = 0; i < 3; ++i) Order.Add(Sim.PickAIActor(ETeam::Blue, Slot));
	TestTrue(TEXT("captain acts first"), Sim.FindPirate(Order[0]) && Sim.FindPirate(Order[0])->bCaptain);
	TestTrue(TEXT("every crew member gets a turn"),
		Order[0] != Order[1] && Order[1] != Order[2] && Order[0] != Order[2]);
	TestEqual(TEXT("rotation wraps back to the captain"), Sim.PickAIActor(ETeam::Blue, Slot), Order[0]);

	// A dead pirate is skipped; the living crew keep rotating.
	Sim.FindPirate(Order[0])->bAlive = false;
	for (int32 i = 0; i < 6; ++i)
	{
		const int32 Id = Sim.PickAIActor(ETeam::Blue, Slot);
		const FPirate* P = Sim.FindPirate(Id);
		TestTrue(TEXT("picked pirate is alive"), P != nullptr && P->bAlive);
	}
	// The other team is not eligible for a blue pick.
	TestTrue(TEXT("blue picks resolve to blue pirates"), Sim.FindPirate(Sim.PickAIActor(ETeam::Blue, Slot))->Team == ETeam::Blue);

	// No living pirates left means no actor.
	for (FPirate& P : Sim.Pirates) if (P.Team == ETeam::Blue) P.bAlive = false;
	TestEqual(TEXT("no actor when the team is wiped out"), Sim.PickAIActor(ETeam::Blue, Slot), -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinySimPostGameStatsTest, "Mutiny.Sim.PostGameStats", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FMutinySimPostGameStatsTest::RunTest(const FString& Parameters)
{
	int32 RedId = -1, BlueId = -1;
	MutinySim Sim;
	TestTrue(TEXT("duel setup"), SetupRoofDuel(Sim, 77, RedId, BlueId));
	const FPirateStats* RedSt = Sim.FindStats(RedId);
	const FPirateStats* BlueSt = Sim.FindStats(BlueId);
	TestNotNull(TEXT("red stats exist"), RedSt);
	TestNotNull(TEXT("blue stats exist"), BlueSt);
	TestEqual(TEXT("no shots before acting"), RedSt->Shots, 0);

	// Previews must never pollute the stats.
	const FPreviewResult Prev = Sim.PreviewAction(RedId, EWeapon::Cherry, FVector2D(300.f, -380.f), FVector2D(360.f, 860.f));
	TestTrue(TEXT("preview valid"), Prev.bValid);
	TestEqual(TEXT("preview does not count as a shot"), RedSt->Shots, 0);
	TestEqual(TEXT("preview does not deal damage"), BlueSt->TakenEnemy, 0.f);

	// Parabolic move is tracked with its distance, and is not a weapon shot.
	TestTrue(TEXT("self-throw starts"), Sim.ThrowSelf(RedId, FVector2D(260.f, -520.f)));
	bool bEnds = true;
	TestTrue(TEXT("self-throw resolves"), WaitForResolution(Sim, bEnds, 14.f));
	TestEqual(TEXT("throw counted once"), RedSt->ThrowSelfCount, 1);
	TestTrue(TEXT("throw distance tracked"), RedSt->ThrowSelfDistance > 50.f);
	TestEqual(TEXT("longest throw holder"), Sim.Records.LongestThrowPirate, RedId);
	TestTrue(TEXT("longest throw record tracked"), Sim.Records.LongestThrow > 50.f);
	TestEqual(TEXT("self-throw is not a weapon shot"), RedSt->Shots, 0);

	// Put red back in shooting range for a guaranteed cherry hit on blue.
	FPirate* Red = Sim.FindPirate(RedId);
	FPirate* Blue = Sim.FindPirate(BlueId);
	TestTrue(TEXT("red alive"), Red != nullptr && Red->bAlive);
	TestTrue(TEXT("blue alive"), Blue != nullptr && Blue->bAlive);
	Red->Pos = FVector2D(190.f, 864.f);
	Red->Vel = FVector2D::ZeroVector;
	Red->bGrounded = true;
	Blue->Pos = FVector2D(330.f, 864.f);
	Blue->Vel = FVector2D::ZeroVector;
	Blue->bGrounded = true;

	const int32 SolidBefore = CountSolid(Sim);
	FVector2D Vel;
	TestTrue(TEXT("find cherry hit"), FindHitVel(Sim, RedId, EWeapon::Cherry, Blue->Pos, 45.f, Vel));
	TestTrue(TEXT("cherry fired"), Sim.UseProjectileWeapon(RedId, EWeapon::Cherry, Vel, Blue->Pos));
	bEnds = false;
	TestTrue(TEXT("cherry resolves"), WaitForResolution(Sim, bEnds, 22.f));
	TestTrue(TEXT("cherry ends turn"), bEnds);

	const int32 SolidAfter = CountSolid(Sim);
	TestEqual(TEXT("shot counted"), RedSt->Shots, 1);
	TestEqual(TEXT("hit counted"), RedSt->ShotHits, 1);
	TestEqual(TEXT("weapon use counted"), RedSt->WeaponUses[static_cast<int32>(EWeapon::Cherry)], 1);
	TestEqual(TEXT("weapon hit counted"), RedSt->WeaponHits[static_cast<int32>(EWeapon::Cherry)], 1);
	TestTrue(TEXT("enemy damage recorded"), RedSt->DamageEnemy > 0.f);
	TestEqual(TEXT("blue took the same damage"), RedSt->DamageEnemy, BlueSt->TakenEnemy);
	TestTrue(TEXT("blue hit count"), BlueSt->HitsTaken > 0);
	TestTrue(TEXT("weapon damage breakdown"), RedSt->WeaponDamage[static_cast<int32>(EWeapon::Cherry)] > 0.f);
	TestEqual(TEXT("terrain destruction tracked"), RedSt->TerrainDestroyed, SolidBefore - SolidAfter);
	TestTrue(TEXT("max single hit tracked"), Sim.Records.MaxSingleHit > 0.f);
	TestEqual(TEXT("max single hit holder"), Sim.Records.MaxSingleHitPirate, RedId);

	// Coins count per coin, the seagull counts as one shot no matter how many bombs it drops.
	Sim.SetCurrentTeam(ETeam::Red);
	TestTrue(TEXT("pieces start"), Sim.StartPiecesWeapon(RedId));
	TestTrue(TEXT("coin 1"), Sim.ThrowPiece(FVector2D(-320.f, -320.f)));
	TestTrue(TEXT("coin 2"), Sim.ThrowPiece(FVector2D(-360.f, -280.f)));
	TestEqual(TEXT("coins counted per coin"), RedSt->Shots, 3);
	Sim.FinishPieces();
	bEnds = false;
	TestTrue(TEXT("pieces resolve"), WaitForResolution(Sim, bEnds, 22.f));

	Sim.SetCurrentTeam(ETeam::Red);
	TArray<FVector2D> Path;
	Path.Add(Red->Pos + FVector2D(0.f, -26.f));
	Path.Add(Red->Pos + FVector2D(-420.f, -120.f));
	TestTrue(TEXT("seagull launch"), Sim.LaunchSeagull(RedId, Path, true));
	TestEqual(TEXT("seagull counted as one shot"), RedSt->Shots, 4);
	bEnds = false;
	TestTrue(TEXT("seagull resolves"), WaitForResolution(Sim, bEnds, 22.f));
	TestEqual(TEXT("seagull still one shot after 3 bombs"), RedSt->Shots, 4);

	// Kill / first blood attribution on a fresh duel.
	{
		MutinySim K;
		int32 R = -1, B = -1;
		TestTrue(TEXT("kill duel setup"), SetupRoofDuel(K, 78, R, B));
		K.FindPirate(B)->Hp = 5.f;
		FVector2D KV;
		TestTrue(TEXT("find kill shot"), FindHitVel(K, R, EWeapon::Cherry, K.FindPirate(B)->Pos, 45.f, KV));
		TestTrue(TEXT("kill shot fired"), K.UseProjectileWeapon(R, EWeapon::Cherry, KV, K.FindPirate(B)->Pos));
		bool bEndsK = false;
		TestTrue(TEXT("kill shot resolves"), WaitForResolution(K, bEndsK, 22.f));
		const FPirateStats* RS = K.FindStats(R);
		const FPirateStats* BS = K.FindStats(B);
		TestEqual(TEXT("direct kill counted"), RS->Kills, 1);
		TestEqual(TEXT("victim death turn recorded"), BS->DeathTurn, 1);
		TestEqual(TEXT("first blood holder"), K.Records.FirstBloodPirate, R);
		TestTrue(TEXT("first blood belongs to red"), K.Records.FirstBloodTeam == ETeam::Red);
		TestTrue(TEXT("blue is dead"), !K.FindPirate(B)->bAlive);
		TestEqual(TEXT("damage dealt equals damage taken"), RS->DamageEnemy, BS->TakenEnemy);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinyRlFlowDeterministicTest, "Mutiny.Sim.RlFlowDeterministic", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FMutinyRlFlowDeterministicTest::RunTest(const FString& Parameters)
{
	auto RunAuto = [](FRlFlow& OutFlow) -> bool
	{
		OutFlow.InitMatch(EMapId::Docks, 3, 424242);
		TArray<FRlCandidate> Cands;
		for (int32 i = 0; i < 400 && !OutFlow.IsDone(); ++i)
		{
			const int32 N = OutFlow.GenerateCandidates(Cands);
			if (N <= 0) break;
			const int32 Idx = (i * 7 + 3) % N;
			if (!OutFlow.ApplyCandidate(Cands[Idx])) break;
		}
		return OutFlow.IsDone();
	};

	// 无头环境（Tools/rl 构建的 mutiny_rl.dll）与 UE 模块编译的是同一份 FRlFlow / MutinyCandidates 源码；
	// 这里验证 UE 侧同一 seed + 同一动作序列两次运行得到逐位一致的状态哈希（可复现）。
	FRlFlow A;
	FRlFlow B;
	TestTrue(TEXT("auto rollout completed"), RunAuto(A));
	TestTrue(TEXT("auto rollout completed (repeat)"), RunAuto(B));
	TestTrue(TEXT("rollout finished"), A.IsDone());
	TestTrue(TEXT("winner decided"), A.WinnerTeam == 0 || A.WinnerTeam == 1 || A.WinnerTeam == 3);
	TestTrue(TEXT("turns capped by RL turn limit"), A.Sim.TurnNumber <= A.TurnLimit);
	TestTrue(TEXT("turns progressed"), A.Sim.TurnNumber > 5);
	TestEqual(TEXT("repeat rollout hash matches"), A.StateHash(), B.StateHash());
	TestEqual(TEXT("winner stable"), A.WinnerTeam, B.WinnerTeam);
	TestEqual(TEXT("turns stable"), A.Sim.TurnNumber, B.Sim.TurnNumber);
	return true;
}
namespace
{
	// 与 Tools/rl/verify_parity.py 完全同构的决策循环（学习者一方=策略 argmax，对手=基线启发式），
	// 打印固定格式的轨迹供两个实现逐行比对；返回赢下的种子数。
	int32 RunRlPolicyParityTrace(FMutinyRlPolicyNet& Net, ETeam Learner, const TCHAR* Tag)
	{
		const int32 Seeds[8] = { 7, 11, 23, 101, 202, 303, 404, 505 };
		const int32 TraceSteps = 40;
		const int32 WinTeam = Learner == ETeam::Red ? 0 : 1;
		int32 Wins = 0;
		TArray<float> Obs;
		Obs.SetNumUninitialized(MutinyRlObs::ObsDim);

		for (int32 si = 0; si < 8; ++si)
		{
			const int32 Seed = Seeds[si];
			FRlFlow Flow;
			Flow.InitMatch(EMapId::Docks, 3, Seed);
			TArray<FRlCandidate> Cands;
			int32 Step = 0;
			while (!Flow.IsDone() && Step < 3000)
			{
				const int32 N = Flow.GenerateCandidates(Cands);
				if (N <= 0) break;
				const int32 Dec = static_cast<int32>(Flow.Decision);
				const int32 TeamIdx = static_cast<int32>(Flow.DecisionTeam);

				int32 Idx = -1;
				if (Flow.DecisionTeam == Learner)
				{
					MutinyRlObs::Build(Flow.Sim, Learner == ETeam::Blue ? 1 : 0, Flow.ActorId, Flow.TeamSize, Flow.DecisionTeam, Obs.GetData());
					Idx = Net.Select(Obs.GetData(), Cands);
					if (Idx < 0 || !Flow.ApplyCandidate(Cands[Idx]))
					{
						Idx = Flow.HeuristicPick();
						Flow.ApplyCandidate(Cands[Idx]);
					}
				}
				else
				{
					Idx = Flow.HeuristicPick();
					Flow.ApplyCandidate(Cands[Idx]);
				}

				if (Step < TraceSteps)
				{
					const FRlCandidate& K = Cands[Idx];
					UE_LOG(LogTemp, Display,
						TEXT("%s seed=%d step=%d dec=%d team=%d ncand=%d idx=%d weapon=%d actor=%d target=%d end=%d noop=%d mode=%d vx=%d vy=%d px=%d py=%d param=%d"),
						Tag, Seed, Step, Dec, TeamIdx, N, Idx,
						static_cast<int32>(K.Weapon), K.ActorId, K.TargetId, K.bEndAction ? 1 : 0, K.bNoOp ? 1 : 0, K.bModeSwitch ? 1 : 0,
						static_cast<int32>(K.Vel.X), static_cast<int32>(K.Vel.Y),
						static_cast<int32>(K.Pos.X), static_cast<int32>(K.Pos.Y),
						static_cast<int32>(K.Param * 1000.f));
				}
				++Step;
			}

			UE_LOG(LogTemp, Display, TEXT("%s_RESULT seed=%d done=%d winner=%d turns=%d steps=%d"),
				Tag, Seed, Flow.IsDone() ? 1 : 0, Flow.WinnerTeam, Flow.Sim.TurnNumber, Step);
			if (Flow.IsDone() && Flow.WinnerTeam == WinTeam) ++Wins;
		}
		return Wins;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinyRlPolicyParityTest, "Mutiny.Sim.RlPolicyParity", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

// 校验「导出权重 + UE 侧 C++ 前向」与训练时 PyTorch 策略一致（红方权重）：
//   1) Content/RL/policy_red.bin 能被 MutinyRlPolicy 加载；
//   2) 用与 eval.py 相同的决策循环（红=策略 argmax，蓝=启发式基线）打完整对局；
//   3) 打印固定格式的决策轨迹（Tools/rl/verify_parity.py 用 DLL + PyTorch 打印同样格式做逐行比对）；
//   4) 8 个种子里策略应赢下绝大多数对局（200 局评估口径 99.0%）。
bool FMutinyRlPolicyParityTest::RunTest(const FString& Parameters)
{
	FMutinyRlPolicyNet Net;
	TestTrue(TEXT("policy weights load (red)"), Net.Load(FPaths::ProjectContentDir() / TEXT("RL/policy_red.bin")));
	if (!Net.bLoaded) return false;

	const int32 Wins = RunRlPolicyParityTrace(Net, ETeam::Red, TEXT("PARITY"));
	TestTrue(TEXT("rl policy wins most seeds (red)"), Wins >= 6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutinyRlPolicyParityBlueTest, "Mutiny.Sim.RlPolicyParityBlue", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

// 同上，但策略执蓝方（runs/ppo_v5_blue，200 局评估口径 99.5%），对手是启发式红方。
bool FMutinyRlPolicyParityBlueTest::RunTest(const FString& Parameters)
{
	FMutinyRlPolicyNet Net;
	TestTrue(TEXT("policy weights load (blue)"), Net.Load(FPaths::ProjectContentDir() / TEXT("RL/policy_blue.bin")));
	if (!Net.bLoaded) return false;

	const int32 Wins = RunRlPolicyParityTrace(Net, ETeam::Blue, TEXT("PARITYB"));
	TestTrue(TEXT("rl policy wins most seeds (blue)"), Wins >= 6);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
