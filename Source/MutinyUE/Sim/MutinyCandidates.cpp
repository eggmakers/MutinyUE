#include "Sim/MutinyCandidates.h"

// ---------------------------------------------------------------------------
// Candidate generation for the RL action space (variant A: hierarchical steps).
// Everything here is deterministic: the same Sim state + Salt yields the same
// candidate list in the same order.
// ---------------------------------------------------------------------------

namespace
{
	float SaltJitter(uint32 Salt, int32 Index)
	{
		uint32 X = Salt * 2654435761u + static_cast<uint32>(Index + 1) * 40503u + 12345u;
		X ^= X >> 16;
		X *= 0x7feb352du;
		X ^= X >> 15;
		X *= 0x846ca68bu;
		X ^= X >> 16;
		return static_cast<float>(X & 0xFFFFFFu) / static_cast<float>(0x1000000);
	}

	int32 SlotOfPirate(const MutinySim& Sim, int32 PirateId)
	{
		for (int32 i = 0; i < Sim.Pirates.Num(); ++i)
		{
			if (Sim.Pirates[i].Id == PirateId) return i;
		}
		return -1;
	}

	struct FEstimate
	{
		float EnemyDmg = 0.f;
		float FriendlyDmg = 0.f;
		int32 EnemyHits = 0;
		int32 Kills = 0;
		float Terrain = 0.f;
	};

	// Analytic damage estimate around a preview impact point (mirrors AMutinyGameMode::ScorePreview).
	void EstimateFromPreview(const MutinySim& Sim, const FPreviewResult& Prev, EWeapon Weapon, ETeam Team, FEstimate& Est)
	{
		if (!Prev.bHasImpact) return;
		float Base = WeaponInfo(Weapon).Damage;
		if (Weapon == EWeapon::Boulder) Base = 20.f;
		if (Weapon == EWeapon::Pieces) Base = WeaponInfo(EWeapon::Cherry).Damage;
		if (Weapon == EWeapon::Voodoo) Base = 0.f;
		const float Radius = Prev.ExplosionRadius > 1.f ? Prev.ExplosionRadius : 10.f;
		for (int32 i = 0; i < Sim.Pirates.Num(); ++i)
		{
			const FPirate& P = Sim.Pirates[i];
			if (!P.bAlive) continue;
			const float D = static_cast<float>(FVector2D::Distance(P.Pos, Prev.ImpactPos));
			const float Reach = Radius + P.Radius * 0.85f;
			if (D > Reach) continue;
			const float F = 1.f - FMath::Clamp(D / (Radius + 1.f), 0.f, 1.f);
			float Dmg = Base * (0.35f + 0.65f * F);
			if (Sim.IsShieldedByCrate(Prev.ImpactPos, P.Pos)) Dmg *= 0.5f;
			if (P.Team != Team)
			{
				Est.EnemyDmg += Dmg;
				Est.EnemyHits += 1;
				if (Dmg >= P.Hp) Est.Kills += 1;
			}
			else
			{
				Est.FriendlyDmg += Dmg;
				if (Dmg >= P.Hp) Est.Kills -= 1;
			}
		}
		const float R = Radius * 0.82f;
		Est.Terrain = (3.14159f * R * R) / 64.f; // ~cells of 8px removed
	}

	// Predict whether a Voodoo-flung target ends up in the water (ballistic estimate, gravity 1250).
	bool PredictVoodooDrown(const MutinySim& Sim, const FPirate& Target, const FVector2D& LaunchVel)
	{
		FVector2D Pos = Target.Pos;
		FVector2D Vel = LaunchVel * 0.9;
		const float Dt = 1.f / 60.f;
		for (int32 i = 0; i < 300; ++i)
		{
			Vel.Y += 1250.f * Dt;
			Pos.X += Vel.X * Dt;
			Pos.Y += Vel.Y * Dt;
			if (Pos.Y > Sim.WaterY + 10.f) return true;
			if (Pos.X < -60.f || Pos.X > Sim.MapW + 60.f) return true;
			if (Pos.Y > Sim.MapH + 200.f) return true;
		}
		return false;
	}

	void FillFeatures(const MutinySim& Sim, FRlCandidate& C, ETeam Team, int32 DecisionActorId,
		const FEstimate& Est, const FVector2D& Impact, bool bHasImpact, bool bHitWater)
	{
		float* F = C.Feat;
		FMemory::Memzero(F, sizeof(float) * RLNumCandidateFeatures);

		// [0..3] action type one-hot: 0 摆放 / 1 出手(轨迹/抛飞/金币) / 2 放置·位置类 / 3 结束类
		int32 Type = 1;
		bool bHasWeapon = false;
		switch (C.Decision)
		{
		case ERlDecision::Placement: Type = 0; break;
		case ERlDecision::SelectActor: Type = 2; break;
		case ERlDecision::SelfThrow: Type = C.bNoOp ? 3 : 1; break;
		case ERlDecision::Weapon:
			if (C.bEndAction) Type = 3;
			else if (C.bModeSwitch) Type = 2;
			else Type = 1;
			bHasWeapon = !C.bEndAction;
			break;
		case ERlDecision::Piece: Type = C.bEndAction ? 3 : 1; bHasWeapon = !C.bEndAction; break;
		case ERlDecision::PlaceProp: Type = C.bEndAction ? 3 : 2; bHasWeapon = !C.bEndAction; break;
		case ERlDecision::CannonPos: Type = 2; bHasWeapon = true; break;
		case ERlDecision::CannonAim: Type = 2; bHasWeapon = true; break;
		default: break;
		}
		F[Type] = 1.f;

		// [4..17] weapon one-hot
		if (bHasWeapon)
		{
			const int32 Wi = static_cast<int32>(C.Weapon);
			if (Wi >= 0 && Wi < NumWeapons) F[4 + Wi] = 1.f;
			F[18] = (C.Weapon != EWeapon::Cherry) ? 1.f : 0.f; // consumes ammo
		}

		// [19] actor slot
		const int32 ActorId = C.ActorId >= 0 ? C.ActorId : DecisionActorId;
		const int32 ActorSlot = SlotOfPirate(Sim, ActorId);
		F[19] = ActorSlot >= 0 ? static_cast<float>(ActorSlot) / 20.f : 0.f;

		// [20] self-throw flag, [21..22] velocity
		F[20] = (C.Decision == ERlDecision::SelfThrow && !C.bNoOp) ? 1.f : 0.f;
		F[21] = static_cast<float>(C.Vel.X) / 1000.f;
		F[22] = static_cast<float>(C.Vel.Y) / 1000.f;

		// [23..25] params
		if (C.Decision == ERlDecision::Weapon && C.Weapon == EWeapon::Banana && !C.bEndAction && !C.bModeSwitch)
			F[23] = C.Param / 5.2f;
		if (C.Decision == ERlDecision::Weapon && C.Weapon == EWeapon::Parachute && !C.bEndAction && !C.bModeSwitch)
			F[24] = static_cast<float>(C.Param) / static_cast<float>(FMath::Max(1, Sim.MapW));
		if (C.TargetId >= 0 && C.Decision == ERlDecision::Weapon && C.Weapon == EWeapon::Voodoo)
		{
			const int32 TSlot = SlotOfPirate(Sim, C.TargetId);
			F[25] = TSlot >= 0 ? static_cast<float>(TSlot) / 20.f : 0.f;
		}

		// [26..34] preview estimate
		const float W = static_cast<float>(FMath::Max(1, Sim.MapW));
		const float H = static_cast<float>(FMath::Max(1, Sim.MapH));
		F[26] = static_cast<float>(Impact.X) / W;
		F[27] = static_cast<float>(Impact.Y) / H;
		F[28] = bHasImpact ? 1.f : 0.f;
		F[29] = bHitWater ? 1.f : 0.f;
		F[30] = Est.EnemyDmg / 100.f;
		F[31] = Est.FriendlyDmg / 100.f;
		F[32] = static_cast<float>(Est.EnemyHits) / 5.f;
		F[33] = static_cast<float>(Est.Kills) / 3.f;
		F[34] = Est.Terrain / 50.f;

		// [35..36] distances (placement-like decisions: distance from the candidate position)
		// SelectActor / SelfThrow 也填（仅 10v10）：策略需要「离敌人多远」才知道该派谁出手、往哪边跳。
		// 实测残局 1v1 相隔 2313px 时，SelfThrow 没有这个特征 → 红方每回合往反方向跳、蓝方直接结束回合 → 打满 750 回合。
		const bool bDistFeature =
			C.Decision == ERlDecision::Placement || C.Decision == ERlDecision::PlaceProp ||
			C.Decision == ERlDecision::CannonPos ||
			(Sim.TeamSize >= 8 && (C.Decision == ERlDecision::SelectActor ||
				(C.Decision == ERlDecision::SelfThrow && !C.bNoOp)));
		if (bDistFeature)
		{
			float NearestEnemy = 1e9f;
			float NearestAlly = 1e9f;
			for (int32 i = 0; i < Sim.Pirates.Num(); ++i)
			{
				const FPirate& P = Sim.Pirates[i];
				if (!P.bAlive || P.Id == ActorId) continue;
				const float D = static_cast<float>(FVector2D::Distance(P.Pos, C.Pos));
				if (P.Team != Team) NearestEnemy = FMath::Min(NearestEnemy, D);
				else NearestAlly = FMath::Min(NearestAlly, D);
			}
			F[35] = NearestEnemy < 1e8f ? NearestEnemy / 1000.f : 1.f;
			F[36] = NearestAlly < 1e8f ? NearestAlly / 1000.f : 1.f;
		}

		// [37..39] sub-step markers
		F[37] = (C.Decision == ERlDecision::Piece) ? static_cast<float>(8 - Sim.GetPiecesLeft()) / 8.f : 0.f;
		F[38] = Sim.IsPlacing() ? static_cast<float>(3 - Sim.PlacementsLeft) / 3.f : 0.f;
		F[39] = (C.Decision == ERlDecision::CannonAim) ? 1.f : 0.f;

		// [40..43] 掩体 / 暴露（reward v6）：只在「换位置」类决策上有意义（摆阵 / 抛飞落点 / 摆道具 / 炮位）
		const bool bPosDecision =
			C.Decision == ERlDecision::Placement ||
			(C.Decision == ERlDecision::SelfThrow && !C.bNoOp) ||
			C.Decision == ERlDecision::PlaceProp ||
			C.Decision == ERlDecision::CannonPos;
		if (bPosDecision)
		{
			const FVector2D Q = C.Pos;
			const float Expose = MutinyCandidates::AnchorExposure(Sim, Q);
			const float Overhead = 1.f - Expose; // 头顶掩体越好，暴露越低
			int32 AnchorIn = MutinyCandidates::AnchorClusterCount(Sim, Team, Q) + (Expose > 0.f ? 1 : 0);
			const int32 AoeIn = MutinyCandidates::AoeClusterCount(Sim, Team, Q) + 1;
			F[40] = FMath::Clamp(Overhead, 0.f, 1.f);
			F[41] = FMath::Clamp(Expose, 0.f, 1.f);
			F[42] = FMath::Clamp(static_cast<float>(AnchorIn - 1) / 9.f, 0.f, 1.f);
			F[43] = FMath::Clamp(static_cast<float>(AoeIn - 1) / 9.f, 0.f, 1.f);
		}
	}

	// Alive enemies sorted by distance to a point.
	int32 CollectEnemies(const MutinySim& Sim, ETeam Team, const FVector2D& From, const FPirate** Out, int32 MaxOut)
	{
		const FPirate* Tmp[64];
		int32 N = 0;
		for (int32 i = 0; i < Sim.Pirates.Num() && N < 64; ++i)
		{
			const FPirate& P = Sim.Pirates[i];
			if (!P.bAlive || P.Team == Team) continue;
			Tmp[N++] = &P;
		}
		for (int32 i = 0; i < N; ++i)
		{
			for (int32 j = i + 1; j < N; ++j)
			{
				if (FVector2D::DistSquared(Tmp[j]->Pos, From) < FVector2D::DistSquared(Tmp[i]->Pos, From))
				{
					const FPirate* S = Tmp[i];
					Tmp[i] = Tmp[j];
					Tmp[j] = S;
				}
			}
		}
		const int32 Count = FMath::Min(N, MaxOut);
		for (int32 i = 0; i < Count; ++i) Out[i] = Tmp[i];
		return Count;
	}

	// Build a trajectory candidate, run a preview and fill its features.
	void AddPreviewCandidate(const MutinySim& Sim, ETeam Team, ERlDecision Decision, EWeapon W, int32 ActorId, int32 TargetId,
		const FVector2D& Vel, const FVector2D& TargetPos, float Param, int32 VoodooTarget, TArray<FRlCandidate>& Out)
	{
		FRlCandidate C;
		C.Decision = Decision;
		C.Weapon = W;
		C.ActorId = ActorId;
		C.TargetId = TargetId;
		C.Vel = Vel;
		C.Pos = TargetPos;
		C.Param = Param;

		FEstimate Est;
		FVector2D Impact = TargetPos;
		bool bHasImpact = false;
		bool bHitWater = false;
		if (W == EWeapon::Voodoo)
		{
			const FPreviewResult Prev = Sim.PreviewAction(ActorId, W, Vel, TargetPos, VoodooTarget);
			if (Prev.bHasImpact)
			{
				Impact = Prev.ImpactPos;
				bHasImpact = true;
				Est.EnemyHits = 1;
			}
			if (const FPirate* Target = Sim.FindPirate(VoodooTarget))
			{
				if (PredictVoodooDrown(Sim, *Target, Vel))
				{
					Est.Kills = 1; // 预计把目标扔进海里
				}
			}
		}
		else
		{
			const FPreviewResult Prev = Sim.PreviewAction(ActorId, W, Vel, TargetPos, VoodooTarget);
			if (Prev.bHasImpact)
			{
				Impact = Prev.ImpactPos;
				bHasImpact = true;
				bHitWater = Prev.bHitWater;
			}
			EstimateFromPreview(Sim, Prev, W, Team, Est);
		}
		FillFeatures(Sim, C, Team, ActorId, Est, Impact, bHasImpact, bHitWater);
		Out.Add(C);
	}

	// 解析弹道解：给定初速大小与重力，求能打到 To 的发射速度（低伸 / 高抛两解）。
	// 坐标系里 Y 向下（重力给 Vel.Y 加正值），所以 y = vy*t + 0.5*g*t^2，u = tanθ 满足
	//   A*u^2 + X*u + (A - dy) = 0，A = g*X^2/(2*v^2)，X=|dx|，dy = y_to - y_from。
	bool SolveBallisticVelocity(const FVector2D& From, const FVector2D& To, float Speed, float Gravity, bool bHighArc, FVector2D& OutVel)
	{
		const float Dx = static_cast<float>(To.X - From.X);
		const float Dy = static_cast<float>(To.Y - From.Y);
		const float X = FMath::Abs(Dx);
		if (X < 1.f || Speed <= 1.f || Gravity <= 1.f) return false;
		const float A = Gravity * X * X / (2.f * Speed * Speed);
		const float Disc = X * X - 4.f * A * (A - Dy);
		if (Disc < 0.f) return false; // 这个初速根本打不到那么远
		const float S = FMath::Sqrt(Disc);
		const float U = bHighArc ? ((-X - S) / (2.f * A)) : ((-X + S) / (2.f * A));
		const float Cos = 1.f / FMath::Sqrt(1.f + U * U);
		const float Sin = U * Cos;
		const float Sign = Dx >= 0.f ? 1.f : -1.f;
		OutVel = FVector2D(Sign * Cos * Speed, Sin * Speed);
		return true;
	}

	// Trajectory sampling toward the nearest enemies (same idea as the rule AI's FindBestProjectileShot).
	void AddAimTrajectories(const MutinySim& Sim, ETeam Team, int32 ActorId, EWeapon W, TArray<FRlCandidate>& Out, int32 MaxTraj)
	{
		const FPirate* Actor = Sim.FindPirate(ActorId);
		if (!Actor) return;
		const FWeaponInfo& Info = WeaponInfo(W);
		const FVector2D Start = Actor->Pos + FVector2D(0.f, -24.f);
		const FPirate* Enemies[16];
		const int32 NumEnemies = CollectEnemies(Sim, Team, Actor->Pos, Enemies, 2);
		const float Pits[3] = { -0.28f, -0.62f, -1.0f };
		const float Fracs[2] = { 0.62f, 0.95f };
		int32 Added = 0;
		for (int32 Ti = 0; Ti < NumEnemies && Added < MaxTraj; ++Ti)
		{
			const FPirate* Target = Enemies[Ti];
			const float BaseAng = FMath::Atan2(static_cast<float>(Target->Pos.Y - Start.Y), static_cast<float>(Target->Pos.X - Start.X));
			for (int32 Pi = 0; Pi < 3 && Added < MaxTraj; ++Pi)
			{
				for (int32 Fi = 0; Fi < 2 && Added < MaxTraj; ++Fi)
				{
					const float Speed = FMath::Lerp(Info.MinSpeed, Info.MaxSpeed, Fracs[Fi]);
					const float Ang = BaseAng + Pits[Pi];
					const FVector2D Vel(FMath::Cos(Ang) * Speed, FMath::Sin(Ang) * Speed);
					AddPreviewCandidate(Sim, Team, ERlDecision::Weapon, W, ActorId, Target->Id, Vel, Target->Pos, 0.f, -1, Out);
					++Added;
				}
			}
		}
		// A small coverage fan so shots exist even when the enemy is behind cover.
		const float DirSign = (NumEnemies > 0 && Enemies[0]->Pos.X < Actor->Pos.X) ? -1.f : 1.f;
		for (int32 k = 0; k < 6 && Added < MaxTraj + 6; ++k)
		{
			const float Elev = FMath::DegreesToRadians(-(85.f - 13.f * static_cast<float>(k)));
			const float Speed = FMath::Lerp(Info.MinSpeed, Info.MaxSpeed, 0.75f);
			const FVector2D Vel(DirSign * FMath::Cos(Elev) * Speed, FMath::Sin(Elev) * Speed);
			AddPreviewCandidate(Sim, Team, ERlDecision::Weapon, W, ActorId, -1, Vel, Actor->Pos, 0.f, -1, Out);
			++Added;
		}

		// 精确弹道解（2026-12-28 修）：上面 3 档仰角 × 2 档速度的粗网格在近距离经常全部打偏
		//（实测 10v10 后期：敌人只有 385px，82 个候选里「预计伤害 > 0」的有 0 个 → AI 只能跳一下结束回合 → 一直打到僵局）。
		// 这里对最近的 1~2 个敌人用解析解反推发射速度（低伸 / 高抛），保证「能打到」的候选一定存在。
		// 降落伞后半段是缓降 + 风，解析解不适用，跳过。
		// 只在 10v10 加：3v3/5v5 的现役权重是在没有这批候选的分布上训练的（实测 5v5 蓝方 89%→56%，红方 69%→87%）。
		if (Sim.TeamSize >= 8 && W != EWeapon::Parachute && W != EWeapon::Seagull)
		{
			const float G = 1300.f * Info.GravityScale;
			const float SolveFracs[2] = { 0.80f, 1.0f };
			const int32 SolveEnemies = FMath::Min(NumEnemies, 2);
			for (int32 Ti = 0; Ti < SolveEnemies; ++Ti)
			{
				const FPirate* Target = Enemies[Ti];
				for (int32 Fi = 0; Fi < 2; ++Fi)
				{
					const float Speed = FMath::Lerp(Info.MinSpeed, Info.MaxSpeed, SolveFracs[Fi]);
					for (int32 Arc = 0; Arc < 2; ++Arc)
					{
						FVector2D Vel;
						if (!SolveBallisticVelocity(Start, Target->Pos, Speed, G, Arc == 1, Vel)) continue;
						// 真正出手点是「Pos + (0,-10) + 方向*30」，按方向再解一次做修正
						const FVector2D Dir = Vel.GetSafeNormal();
						const FVector2D Start2 = Actor->Pos + FVector2D(0.f, -10.f) + Dir * 30.f;
						FVector2D Vel2;
						if (SolveBallisticVelocity(Start2, Target->Pos, Speed, G, Arc == 1, Vel2)) Vel = Vel2;
						AddPreviewCandidate(Sim, Team, ERlDecision::Weapon, W, ActorId, Target->Id, Vel, Target->Pos, 0.f, -1, Out);
					}
				}
			}
		}
	}

	void AddEndCandidate(ERlDecision Decision, EWeapon Weapon, int32 ActorId, TArray<FRlCandidate>& Out)
	{
		FRlCandidate C;
		C.Decision = Decision;
		C.Weapon = Weapon;
		C.ActorId = ActorId;
		C.bEndAction = true;
		C.bNoOp = true;
		Out.Add(C);
	}
}

namespace MutinyCandidates
{
	float AnchorImpactY(const MutinySim& Sim, float X)
	{
		const FTerrainGrid& T = Sim.Terrain;
		if (T.W <= 0 || T.H <= 0) return static_cast<float>(Sim.WaterY);
		const int32 Cx = FMath::Clamp(FMath::FloorToInt(X / static_cast<float>(FMath::Max(1, T.Cell))), 0, T.W - 1);
		for (int32 Cy = 1; Cy < T.H; ++Cy)
		{
			if (T.At(Cx, Cy) == 0) continue;
			// 锚头半径 24 ≈ 3 格（8px/格）：需要上方留出空间才算「顶到这块地形」
			if (T.At(Cx, Cy - 1) != 0 || T.At(Cx, Cy - 2) != 0 || T.At(Cx, Cy - 3) != 0) continue;
			return static_cast<float>(Cy * T.Cell) - 20.f; // 与海盗站立偏移一致
		}
		return static_cast<float>(Sim.WaterY);
	}

	float AnchorExposure(const MutinySim& Sim, const FVector2D& Pos)
	{
		const float ImpactY = AnchorImpactY(Sim, Pos.X);
		const float D = FMath::Abs(static_cast<float>(Pos.Y) - ImpactY);
		const float Radius = WeaponInfo(EWeapon::Anchor).Radius; // 115
		const float Reach = Radius + 20.f * 0.85f;               // 与 ExplodeAt 的 Reach 一致（海盗半径 20）
		if (D > Reach) return 0.f;
		const float F = 1.f - FMath::Clamp(D / (Radius + 1.f), 0.f, 1.f);
		return 0.35f + 0.65f * F;
	}

	int32 AnchorClusterCount(const MutinySim& Sim, ETeam Team, const FVector2D& Pos)
	{
		const FVector2D Center(Pos.X, AnchorImpactY(Sim, Pos.X));
		const float Radius = WeaponInfo(EWeapon::Anchor).Radius;
		int32 N = 0;
		for (int32 i = 0; i < Sim.Pirates.Num(); ++i)
		{
			const FPirate& P = Sim.Pirates[i];
			if (!P.bAlive || P.Team != Team) continue;
			if (FVector2D::Distance(P.Pos, Center) <= Radius + P.Radius * 0.85f) ++N;
		}
		return N;
	}

	int32 AoeClusterCount(const MutinySim& Sim, ETeam Team, const FVector2D& Pos)
	{
		int32 N = 0;
		for (int32 i = 0; i < Sim.Pirates.Num(); ++i)
		{
			const FPirate& P = Sim.Pirates[i];
			if (!P.bAlive || P.Team != Team) continue;
			if (FVector2D::Distance(P.Pos, Pos) < 200.f) ++N;
		}
		return N;
	}

	void GeneratePlacement(const MutinySim& Sim, ETeam Team, uint32 Salt, TArray<FRlCandidate>& Out)
	{
		TArray<FVector2D> Spots;
		Sim.GetStandablePoints(Team, Spots);

		// 已放好的己方海盗：新人太靠近它们就会被对手一发范围武器一网打尽，
		// 所以候选里直接排除抱团位置（与 reward v5 的抱团扣分配合）。
		TArray<FVector2D> Mine;
		for (int32 i = 0; i < Sim.Pirates.Num(); ++i)
		{
			const FPirate& P = Sim.Pirates[i];
			if (P.bAlive && P.Team == Team) Mine.Add(P.Pos);
		}

		auto Collect = [&](float MinOwnDist, bool bPerColumn) -> TArray<FVector2D>
		{
			TArray<FVector2D> Picked;
			for (int32 i = 0; i < Spots.Num(); ++i)
			{
				const FVector2D& S = Spots[i];
				if (!Sim.IsPlacementValid(Team, S)) continue;
				bool bBlocked = false;
				for (int32 j = 0; j < Mine.Num(); ++j)
				{
					if (FVector2D::Distance(Mine[j], S) < MinOwnDist) { bBlocked = true; break; }
				}
				if (bBlocked) continue;
				bool bTooClose = false;
				for (int32 j = 0; j < Picked.Num(); ++j)
				{
					if (bPerColumn ? (FMath::Abs(Picked[j].X - S.X) < 44.0)
						: (FVector2D::Distance(Picked[j], S) < 44.f)) { bTooClose = true; break; }
				}
				if (!bTooClose) Picked.Add(S);
			}
			return Picked;
		};

		// 保底阶梯：200px → 150px → 不限制（总会给出合法候选）
		TArray<FVector2D> Picked = Collect(200.f, true);
		if (Picked.Num() == 0) Picked = Collect(150.f, true);
		if (Picked.Num() == 0) Picked = Collect(0.f, true);

		const int32 Stride = Picked.Num() > 48 ? (Picked.Num() + 47) / 48 : 1;
		for (int32 i = 0; i < Picked.Num(); i += Stride)
		{
			FRlCandidate C;
			C.Decision = ERlDecision::Placement;
			C.Pos = Picked[i];
			FEstimate Est;
			FillFeatures(Sim, C, Team, -1, Est, C.Pos, false, false);
			Out.Add(C);
		}

		// reward v6：追加「头顶有掩体」的候选（GetStandablePoints 会在同一列给出下层平台，
		// 但上面的抽稀只保留一列一个，所以这里单独补一份，让策略真的能选到掩体里）。
		// 只在 10v10（队伍 >= 8）追加：3v3/5v5 的现役权重是在没有这批候选的分布上训练的，
		// 实测给它们多这批选项会让蓝方 5v5 从 88.7% 掉到 72%（红方 49%→84%），所以小队伍保持原样。
		if (Sim.TeamSize >= 8)
		{
			TArray<FVector2D> Covered;
			const int32 MaxCovered = 12;
			for (int32 i = 0; i < Spots.Num() && Covered.Num() < MaxCovered; ++i)
			{
				const FVector2D& S = Spots[i];
				if (!Sim.IsPlacementValid(Team, S)) continue;
				if (AnchorExposure(Sim, S) > 0.5f) continue;
				bool bBlocked = false;
				for (int32 j = 0; j < Mine.Num(); ++j)
				{
					if (FVector2D::Distance(Mine[j], S) < 200.f) { bBlocked = true; break; }
				}
				if (bBlocked) continue;
				for (int32 j = 0; j < Picked.Num(); ++j)
				{
					if (FVector2D::Distance(Picked[j], S) < 44.f) { bBlocked = true; break; }
				}
				if (bBlocked) continue;
				for (int32 j = 0; j < Covered.Num(); ++j)
				{
					if (FVector2D::Distance(Covered[j], S) < 120.f) { bBlocked = true; break; }
				}
				if (bBlocked) continue;
				Covered.Add(S);

				FRlCandidate C;
				C.Decision = ERlDecision::Placement;
				C.Pos = S;
				FEstimate Est;
				FillFeatures(Sim, C, Team, -1, Est, C.Pos, false, false);
				Out.Add(C);
			}
		}
		(void)Salt;
	}

	void GenerateActors(const MutinySim& Sim, ETeam Team, TArray<FRlCandidate>& Out)
	{
		const FWeaponInfo& Cherry = WeaponInfo(EWeapon::Cherry);
		const float CherryG = 1300.f * Cherry.GravityScale;
		// 只在 10v10 填「这个海盗打不打得到人」：3v3/5v5 的现役权重是在这批特征恒为 0 的分布上训练的，
		// 实测一旦填上会让 5v5 蓝方从 89% 掉到 10%（策略被推向错误的行动海盗）。
		const bool bFillHit = Sim.TeamSize >= 8;
		for (int32 i = 0; i < Sim.Pirates.Num(); ++i)
		{
			const FPirate& P = Sim.Pirates[i];
			if (!P.bAlive || P.Team != Team) continue;
			FRlCandidate C;
			C.Decision = ERlDecision::SelectActor;
			C.ActorId = P.Id;
			C.Pos = P.Pos;

			if (!bFillHit)
			{
				FEstimate NoEst;
				FillFeatures(Sim, C, Team, P.Id, NoEst, P.Pos, false, false);
				Out.Add(C);
				continue;
			}
			// 「这个海盗现在打不打得到人」：对最近的 1~2 个敌人用解析弹道解 + 预览，
			// 把最好的一发的预计伤害/命中写进特征。没有这组信号时策略只能瞎选行动海盗
			//（实测 10v10 晚期：9 个己方海盗里 7 个能打到人，偏偏选中了唯一打不到的那个 → 只跳不打 → 打到 750 回合僵局）。
			FEstimate Est;
			FVector2D Impact = P.Pos;
			bool bHasImpact = false;
			bool bHitWater = false;
			float BestScore = 0.f;
			const FPirate* Enemies[16];
			const int32 NumEnemies = CollectEnemies(Sim, Team, P.Pos, Enemies, 2);
			const FVector2D Start = P.Pos + FVector2D(0.f, -24.f);
			for (int32 Ti = 0; Ti < NumEnemies; ++Ti)
			{
				const FPirate* Target = Enemies[Ti];
				for (int32 Fi = 0; Fi < 2; ++Fi)
				{
					const float Speed = FMath::Lerp(Cherry.MinSpeed, Cherry.MaxSpeed, Fi == 0 ? 0.8f : 1.0f);
					for (int32 Arc = 0; Arc < 2; ++Arc)
					{
						FVector2D Vel;
						if (!SolveBallisticVelocity(Start, Target->Pos, Speed, CherryG, Arc == 1, Vel)) continue;
						const FVector2D Dir = Vel.GetSafeNormal();
						const FVector2D Start2 = P.Pos + FVector2D(0.f, -10.f) + Dir * 30.f;
						FVector2D Vel2;
						if (SolveBallisticVelocity(Start2, Target->Pos, Speed, CherryG, Arc == 1, Vel2)) Vel = Vel2;
						const FPreviewResult Prev = Sim.PreviewAction(P.Id, EWeapon::Cherry, Vel, Target->Pos);
						if (!Prev.bHasImpact) continue;
						FEstimate Try;
						EstimateFromPreview(Sim, Prev, EWeapon::Cherry, Team, Try);
						const float Score = Try.EnemyDmg + 25.f * static_cast<float>(Try.Kills) - 1.6f * Try.FriendlyDmg;
						if (Score > BestScore)
						{
							BestScore = Score;
							Est = Try;
							Impact = Prev.ImpactPos;
							bHasImpact = true;
							bHitWater = Prev.bHitWater;
						}
					}
				}
			}
			FillFeatures(Sim, C, Team, P.Id, Est, Impact, bHasImpact, bHitWater);
			Out.Add(C);
		}
	}

	void GenerateSelfThrow(const MutinySim& Sim, int32 ActorId, uint32 Salt, TArray<FRlCandidate>& Out)
	{
		const FPirate* Actor = Sim.FindPirate(ActorId);
		if (!Actor) return;
		const ETeam Team = Actor->Team;
		{
			FRlCandidate Noop;
			Noop.Decision = ERlDecision::SelfThrow;
			Noop.ActorId = ActorId;
			Noop.bNoOp = true;
			FEstimate Est;
			FillFeatures(Sim, Noop, Team, ActorId, Est, Actor->Pos, false, false);
			Out.Add(Noop);
		}
		if (!Actor->bAlive || !Actor->bGrounded || Actor->bUsedThrowSelf) return;

		const FVector2D OldPos = Actor->Pos;
		const float Elevations[6] = { -82.f, -70.f, -58.f, -46.f, -34.f, -20.f };
		const float Fracs[4] = { 0.3f, 0.55f, 0.8f, 1.0f };
		TArray<FVector2D> Landed;
		int32 Added = 0;
		for (int32 DirSign = -1; DirSign <= 1 && Added < 24; DirSign += 2)
		{
			for (int32 Ei = 0; Ei < 6 && Added < 24; ++Ei)
			{
				const float Rad = FMath::DegreesToRadians(Elevations[Ei]);
				for (int32 Fi = 0; Fi < 4 && Added < 24; ++Fi)
				{
					const float Speed = FMath::Lerp(330.f, 980.f, Fracs[Fi]);
					const FVector2D Vel(DirSign * FMath::Cos(Rad) * Speed, FMath::Sin(Rad) * Speed);
					const FPreviewResult Prev = Sim.PreviewSelfThrow(ActorId, Vel);
					if (!Prev.bValid || !Prev.bHasImpact || Prev.bHitWater) continue;
					const FVector2D Land = Prev.ImpactPos;
					if (Land.Y + Actor->Radius > Sim.WaterY - 6.f) continue;
					if (FMath::Abs(Land.X - OldPos.X) < 60.0) continue;
					bool bDup = false;
					for (int32 j = 0; j < Landed.Num(); ++j)
					{
						if (FVector2D::DistSquared(Landed[j], Land) < 30.0 * 30.0) { bDup = true; break; }
					}
					if (bDup) continue;
					Landed.Add(Land);

					FRlCandidate C;
					C.Decision = ERlDecision::SelfThrow;
					C.ActorId = ActorId;
					C.Vel = Vel;
					C.Pos = Land;
					FEstimate Est;
					FillFeatures(Sim, C, Team, ActorId, Est, Land, true, false);
					Out.Add(C);
					++Added;
				}
			}
		}
		(void)Salt;
	}

	void GenerateWeapons(const MutinySim& Sim, int32 ActorId, uint32 Salt, TArray<FRlCandidate>& Out)
	{
		const FPirate* Actor = Sim.FindPirate(ActorId);
		if (!Actor || !Actor->bAlive) return;
		const ETeam Team = Actor->Team;

		auto HasAmmo = [&](EWeapon W) -> bool
		{
			if (W == EWeapon::Cherry) return true;
			return Actor->Ammo[static_cast<int32>(W)] > 0;
		};

		// --- 直接轨迹类武器 ---
		const EWeapon TrajWeapons[] = { EWeapon::Cherry, EWeapon::Dynamite, EWeapon::Rum, EWeapon::Banana, EWeapon::Parachute, EWeapon::Boulder };
		for (int32 wi = 0; wi < 6; ++wi)
		{
			const EWeapon W = TrajWeapons[wi];
			if (!HasAmmo(W)) continue;
			if (W == EWeapon::Banana)
			{
				// 4 条基准弧线 × 5 档引爆延时（0 = 自动 5.2s）
				TArray<FRlCandidate> Base;
				AddAimTrajectories(Sim, Team, ActorId, EWeapon::Cherry, Base, 4);
				static const float Delays[5] = { 0.4f, 0.8f, 1.4f, 2.2f, 0.f };
				for (int32 bi = 0; bi < Base.Num() && bi < 4; ++bi)
				{
					for (int32 di = 0; di < 5; ++di)
					{
						AddPreviewCandidate(Sim, Team, ERlDecision::Weapon, EWeapon::Banana, ActorId, Base[bi].TargetId,
							Base[bi].Vel, Base[bi].Pos, Delays[di], -1, Out);
					}
				}
				continue;
			}
			if (W == EWeapon::Parachute)
			{
				TArray<FRlCandidate> Base;
				AddAimTrajectories(Sim, Team, ActorId, EWeapon::Parachute, Base, 4);
				for (int32 bi = 0; bi < Base.Num() && bi < 4; ++bi)
				{
					const float TargetX = static_cast<float>(Base[bi].Pos.X);
					const float Winds[3] = { TargetX, TargetX - 150.f, TargetX + 150.f };
					for (int32 k = 0; k < 3; ++k)
					{
						AddPreviewCandidate(Sim, Team, ERlDecision::Weapon, EWeapon::Parachute, ActorId, Base[bi].TargetId,
							Base[bi].Vel, Base[bi].Pos, Winds[k], -1, Out);
					}
				}
				continue;
			}
			AddAimTrajectories(Sim, Team, ActorId, W, Out, W == EWeapon::Cherry ? 8 : 12);
		}

		// --- 锚：敌人附近 5 档落点 x ---
		if (HasAmmo(EWeapon::Anchor))
		{
			const FPirate* Enemies[16];
			const int32 NumEnemies = CollectEnemies(Sim, Team, Actor->Pos, Enemies, 3);
			const float Offsets[5] = { -120.f, -60.f, 0.f, 60.f, 120.f };
			for (int32 ei = 0; ei < NumEnemies; ++ei)
			{
				for (int32 oi = 0; oi < 5; ++oi)
				{
					const float X = FMath::Clamp(static_cast<float>(Enemies[ei]->Pos.X) + Offsets[oi], 20.f, static_cast<float>(Sim.MapW - 20));
					const FVector2D Pos(X, Enemies[ei]->Pos.Y);
					AddPreviewCandidate(Sim, Team, ERlDecision::Weapon, EWeapon::Anchor, ActorId, Enemies[ei]->Id,
						FVector2D::ZeroVector, Pos, 0.f, -1, Out);
				}
			}
		}

		// --- 海鸥：敌人周围环上的航线终点 ---
		if (HasAmmo(EWeapon::Seagull))
		{
			const FPirate* Enemies[16];
			const int32 NumEnemies = CollectEnemies(Sim, Team, Actor->Pos, Enemies, 2);
			for (int32 ei = 0; ei < NumEnemies; ++ei)
			{
				for (int32 k = 0; k < 8; ++k)
				{
					const float Ang = 2.f * 3.14159265f * static_cast<float>(k) / 8.f;
					const FVector2D End(Enemies[ei]->Pos.X + FMath::Cos(Ang) * 80.f, Enemies[ei]->Pos.Y + FMath::Sin(Ang) * 80.f);
					FRlCandidate C;
					C.Decision = ERlDecision::Weapon;
					C.Weapon = EWeapon::Seagull;
					C.ActorId = ActorId;
					C.TargetId = Enemies[ei]->Id;
					C.Pos = End;
					FEstimate Est;
					const FVector2D Start = Actor->Pos + FVector2D(0.f, -26.f);
					for (int32 d = 0; d < 3; ++d)
					{
						const float Alpha = (d == 0) ? 0.22f : (d == 1 ? 0.5f : 0.78f);
						const FVector2D Drop = Start + (End - Start) * Alpha;
						FPreviewResult Approx;
						Approx.bHasImpact = true;
						Approx.ImpactPos = Drop;
						Approx.ExplosionRadius = WeaponInfo(EWeapon::Seagull).Radius;
						EstimateFromPreview(Sim, Approx, EWeapon::Seagull, Team, Est);
					}
					FillFeatures(Sim, C, Team, ActorId, Est, End, false, false);
					Out.Add(C);
				}
			}
		}

		// --- 巫毒娃娃：每个敌人 6 条弧线 ---
		if (HasAmmo(EWeapon::Voodoo))
		{
			const FPirate* Enemies[16];
			const int32 NumEnemies = CollectEnemies(Sim, Team, Actor->Pos, Enemies, 3);
			const FVector2D Start = Actor->Pos + FVector2D(0.f, -24.f);
			const float Pits[3] = { -0.28f, -0.62f, -1.0f };
			const float Fracs[2] = { 0.62f, 0.95f };
			const FWeaponInfo& Info = WeaponInfo(EWeapon::Voodoo);
			for (int32 ei = 0; ei < NumEnemies; ++ei)
			{
				const FPirate* Target = Enemies[ei];
				const float BaseAng = FMath::Atan2(static_cast<float>(Target->Pos.Y - Start.Y), static_cast<float>(Target->Pos.X - Start.X));
				for (int32 pi = 0; pi < 3; ++pi)
				{
					for (int32 fi = 0; fi < 2; ++fi)
					{
						const float Speed = FMath::Lerp(Info.MinSpeed, Info.MaxSpeed, Fracs[fi]);
						const float Ang = BaseAng + Pits[pi];
						const FVector2D Vel(FMath::Cos(Ang) * Speed, FMath::Sin(Ang) * Speed);
						AddPreviewCandidate(Sim, Team, ERlDecision::Weapon, EWeapon::Voodoo, ActorId, Target->Id,
							Vel, Target->Pos, 0.f, Target->Id, Out);
					}
				}
			}
		}

		// --- 海啸：1 个候选 ---
		if (HasAmmo(EWeapon::TidalWave))
		{
			FRlCandidate C;
			C.Decision = ERlDecision::Weapon;
			C.Weapon = EWeapon::TidalWave;
			C.ActorId = ActorId;
			FEstimate Est;
			for (int32 i = 0; i < Sim.Pirates.Num(); ++i)
			{
				const FPirate& P = Sim.Pirates[i];
				if (!P.bAlive) continue;
				if (P.Pos.Y > Sim.WaterY - 300.f)
				{
					if (P.Team != Team)
					{
						Est.EnemyDmg += 45.f;
						Est.EnemyHits += 1;
						if (P.Hp <= 45.f) Est.Kills += 1;
					}
					else
					{
						Est.FriendlyDmg += 45.f;
						if (P.Hp <= 45.f) Est.Kills -= 1;
					}
				}
			}
			FillFeatures(Sim, C, Team, ActorId, Est, Actor->Pos, false, false);
			Out.Add(C);
		}

		// --- 模式切换类：八枚金币 / 木箱 / 火药桶 / 船炮 ---
		const EWeapon ModeWeapons[] = { EWeapon::Pieces, EWeapon::Crate, EWeapon::Barrel, EWeapon::Cannon };
		for (int32 wi = 0; wi < 4; ++wi)
		{
			const EWeapon W = ModeWeapons[wi];
			if (!HasAmmo(W)) continue;
			FRlCandidate C;
			C.Decision = ERlDecision::Weapon;
			C.Weapon = W;
			C.ActorId = ActorId;
			C.bModeSwitch = true;
			FEstimate Est;
			if (W == EWeapon::Pieces)
			{
				// 用单枚金币轨迹的预览估计「八枚金币」的潜力
				const FPirate* Enemies[16];
				const int32 NumEnemies = CollectEnemies(Sim, Team, Actor->Pos, Enemies, 1);
				const FVector2D Start = Actor->Pos + FVector2D(0.f, -24.f);
				if (NumEnemies > 0)
				{
					const FPirate* Target = Enemies[0];
					const float BaseAng = FMath::Atan2(static_cast<float>(Target->Pos.Y - Start.Y), static_cast<float>(Target->Pos.X - Start.X));
					const FWeaponInfo& Info = WeaponInfo(EWeapon::Pieces);
					float Best = -1.f;
					const float Pits[3] = { -0.28f, -0.62f, -1.0f };
					const float Fracs[2] = { 0.62f, 0.95f };
					for (int32 pi = 0; pi < 3; ++pi)
					{
						for (int32 fi = 0; fi < 2; ++fi)
						{
							const float Speed = FMath::Lerp(Info.MinSpeed, Info.MaxSpeed, Fracs[fi]);
							const float Ang = BaseAng + Pits[pi];
							const FVector2D Vel(FMath::Cos(Ang) * Speed, FMath::Sin(Ang) * Speed);
							const FPreviewResult Prev = Sim.PreviewAction(ActorId, EWeapon::Pieces, Vel, Target->Pos);
							FEstimate One;
							EstimateFromPreview(Sim, Prev, EWeapon::Pieces, Team, One);
							if (One.EnemyDmg > Best)
							{
								Best = One.EnemyDmg;
								Est = One;
							}
						}
					}
					Est.EnemyDmg *= 4.f; // 八枚中约一半能命中
					Est.EnemyHits *= 4;
				}
			}
			FillFeatures(Sim, C, Team, ActorId, Est, Actor->Pos, false, false);
			Out.Add(C);
		}

		AddEndCandidate(ERlDecision::Weapon, EWeapon::Cherry, ActorId, Out);
		(void)Salt;
	}

	void GeneratePiece(const MutinySim& Sim, int32 ActorId, uint32 Salt, TArray<FRlCandidate>& Out)
	{
		const FPirate* Actor = Sim.FindPirate(ActorId);
		if (!Actor) return;
		const ETeam Team = Actor->Team;
		TArray<FRlCandidate> Base;
		AddAimTrajectories(Sim, Team, ActorId, EWeapon::Pieces, Base, 10);
		for (int32 i = 0; i < Base.Num() && i < 14; ++i)
		{
			Out.Add(Base[i]);
		}
		AddEndCandidate(ERlDecision::Piece, EWeapon::Pieces, ActorId, Out);
		(void)Salt;
	}

	void GeneratePlaceProp(const MutinySim& Sim, int32 ActorId, uint32 Salt, TArray<FRlCandidate>& Out)
	{
		const FPirate* Actor = Sim.FindPirate(ActorId);
		if (!Actor) return;
		const ETeam Team = Actor->Team;
		const float Dxs[7] = { -160.f, -80.f, -40.f, 0.f, 40.f, 80.f, 160.f };
		const float Dys[2] = { 0.f, -70.f };
		int32 Added = 0;
		for (int32 xi = 0; xi < 7 && Added < 12; ++xi)
		{
			for (int32 yi = 0; yi < 2 && Added < 12; ++yi)
			{
				FRlCandidate C;
				C.Decision = ERlDecision::PlaceProp;
				C.Weapon = Sim.PlacingWeapon;
				C.ActorId = ActorId;
				C.Pos = FVector2D(Actor->Pos.X + Dxs[xi], Actor->Pos.Y + Dys[yi]);
				FEstimate Est;
				FillFeatures(Sim, C, Team, ActorId, Est, C.Pos, false, false);
				Out.Add(C);
				++Added;
			}
		}
		AddEndCandidate(ERlDecision::PlaceProp, Sim.PlacingWeapon, ActorId, Out);
		(void)Salt;
	}

	void GenerateCannonPos(const MutinySim& Sim, int32 ActorId, uint32 Salt, TArray<FRlCandidate>& Out)
	{
		const FPirate* Actor = Sim.FindPirate(ActorId);
		if (!Actor) return;
		const ETeam Team = Actor->Team;
		const float Ranges[2] = { 110.f, 190.f };
		for (int32 k = 0; k < 8; ++k)
		{
			const float Ang = 2.f * 3.14159265f * static_cast<float>(k) / 8.f;
			for (int32 ri = 0; ri < 2; ++ri)
			{
				FRlCandidate C;
				C.Decision = ERlDecision::CannonPos;
				C.Weapon = EWeapon::Cannon;
				C.ActorId = ActorId;
				C.Pos = FVector2D(Actor->Pos.X + FMath::Cos(Ang) * Ranges[ri], Actor->Pos.Y + FMath::Sin(Ang) * Ranges[ri]);
				FEstimate Est;
				FillFeatures(Sim, C, Team, ActorId, Est, C.Pos, false, false);
				Out.Add(C);
			}
		}
		(void)Salt;
	}

	void GenerateCannonAim(const MutinySim& Sim, uint32 Salt, TArray<FRlCandidate>& Out)
	{
		const FVector2D Muzzle = Sim.ComputeCannonMuzzle();
		const ETeam Team = Sim.CurrentTurnTeam;
		const FPirate* Enemies[16];
		const int32 NumEnemies = CollectEnemies(Sim, Team, Muzzle, Enemies, 2);
		const float Offsets[6] = { 0.f, -0.06f, 0.06f, -0.12f, 0.12f, -0.2f };
		for (int32 ei = 0; ei < NumEnemies; ++ei)
		{
			const float BaseAng = FMath::Atan2(static_cast<float>(Enemies[ei]->Pos.Y - Muzzle.Y), static_cast<float>(Enemies[ei]->Pos.X - Muzzle.X));
			for (int32 oi = 0; oi < 6; ++oi)
			{
				const float Ang = BaseAng + Offsets[oi];
				const FVector2D Dir(FMath::Cos(Ang), FMath::Sin(Ang));
				FRlCandidate C;
				C.Decision = ERlDecision::CannonAim;
				C.Weapon = EWeapon::Cannon;
				C.TargetId = Enemies[ei]->Id;
				C.Vel = Dir;
				C.Pos = Muzzle + Dir * 400.0;
				FEstimate Est;
				FVector2D Impact = C.Pos;
				bool bHasImpact = false;
				bool bHitWater = false;
				const FPreviewResult Prev = Sim.PreviewCannon(Muzzle, Dir);
				if (Prev.bHasImpact)
				{
					Impact = Prev.ImpactPos;
					bHasImpact = true;
					bHitWater = Prev.bHitWater;
				}
				EstimateFromPreview(Sim, Prev, EWeapon::Cannon, Team, Est);
				FillFeatures(Sim, C, Team, -1, Est, Impact, bHasImpact, bHitWater);
				Out.Add(C);
			}
		}
		(void)Salt;
	}

	float ScoreCandidate(const MutinySim& Sim, const FRlCandidate& C)
	{
		const float* F = C.Feat;
		if (C.bEndAction)
		{
			return 0.f; // 结束类基线分
		}
		if (C.Decision == ERlDecision::Placement)
		{
			// 近似规则 AI 的 ChooseAIPlacement：分散、靠前（向中线）、离水远、有高度
			const float W = static_cast<float>(FMath::Max(1, Sim.MapW));
			const float Half = W * 0.5f;
			const bool bLeftHalf = C.Pos.X < Sim.MapW * 0.5;
			const float TowardCenter = bLeftHalf ? (static_cast<float>(C.Pos.X) / Half) : ((W - static_cast<float>(C.Pos.X)) / Half);
			const float AllyDist = F[36] * 1000.f; // 无友军时 1.0
			const float Spread = FMath::Clamp(AllyDist / 220.f, 0.f, 1.f) * 1.4f;
			const float WaterClear = FMath::Clamp((Sim.WaterY - static_cast<float>(C.Pos.Y)) / 180.f, 0.f, 1.f) * 1.2f;
			const float Height = FMath::Clamp((Sim.WaterY - static_cast<float>(C.Pos.Y)) / 500.f, 0.f, 1.f) * 0.6f;
			return Spread + WaterClear + Height + TowardCenter * 0.55f;
		}
		if (C.Decision == ERlDecision::SelectActor)
		{
			return 1.f; // 优先第一个（存活海盗里 id 最小的，通常是队长）
		}
		if (C.Decision == ERlDecision::SelfThrow)
		{
			return C.bNoOp ? 0.f : -1.f;
		}
		if (C.bModeSwitch)
		{
			switch (C.Weapon)
			{
			case EWeapon::Pieces: return 12.f;
			case EWeapon::Cannon: return 9.f;
			case EWeapon::Barrel: return 4.f;
			case EWeapon::Crate: return 1.f;
			default: return 0.f;
			}
		}
		if (C.Decision == ERlDecision::CannonPos || C.Decision == ERlDecision::PlaceProp)
		{
			// 位置类：偏好靠近敌人（船炮）/ 靠近己方海盗（道具）
			const float NearEnemy = F[35] * 1000.f;
			if (C.Decision == ERlDecision::CannonPos) return 40.f - NearEnemy * 0.05f;
			return 5.f - NearEnemy * 0.01f;
		}
		const float EnemyDmg = F[30] * 100.f;
		const float FriendlyDmg = F[31] * 100.f;
		const int32 Kills = static_cast<int32>(F[33] * 3.f + 0.5f);
		const bool bHitWater = F[29] > 0.5f;
		const bool bHasImpact = F[28] > 0.5f;
		float Score = EnemyDmg + 25.f * static_cast<float>(Kills) - 1.6f * FriendlyDmg - (bHitWater ? 40.f : 0.f);
		if (!bHasImpact) Score -= 20.f;
		return Score;
	}
}
