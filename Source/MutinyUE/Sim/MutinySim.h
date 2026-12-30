#pragma once

#include "CoreMinimal.h"

// ---------------------------------------------------------------------------
// Deterministic 2D turn-based artillery simulation for MutinyUE.
// Pure C++ (no UObjects) so it can be reused by AI search, replay and RL.
// ---------------------------------------------------------------------------

enum class EWeapon : uint8
{
	Cherry = 0,
	Dynamite,
	Rum,
	Banana,
	Parachute,
	Crate,
	Barrel,
	Seagull,
	Cannon,
	Anchor,
	Voodoo,
	TidalWave,
	Boulder,
	Pieces,
	Count
};

static constexpr int32 NumWeapons = static_cast<int32>(EWeapon::Count);

enum class ETeam : uint8
{
	Red = 0,
	Blue = 1
};

enum class EMapId : uint8
{
	Docks = 0,
	Archipelago,
	Flagship,
	Count
};

enum class EPropKind : uint8
{
	Crate,
	Barrel,
	Cannon
};

enum class EBlockMat : uint8
{
	Air = 0,
	Wood = 1,
	Rock = 2,
	Grass = 3
};

enum class EBattlePhase : uint8
{
	Placement,
	Battle,
	Finished
};

struct FWeaponInfo
{
	EWeapon Id;
	const TCHAR* Name;
	const TCHAR* Sprite;
	const TCHAR* Desc;
	float Radius;
	float Damage;
	float Knockback;
	float MinSpeed;
	float MaxSpeed;
	float ProjRadius;
	float GravityScale;
	float Bounce;
	float FuseTime;
	int32 PackCount;
	bool bPlacement;
	bool bBouncy;
};

const FWeaponInfo& WeaponInfo(EWeapon W);

struct FMapInfo
{
	EMapId Id;
	const TCHAR* Name;
	const TCHAR* Subtitle;
	const TCHAR* Background;
	int32 Capacity;
	int32 Width;
	int32 Height;
	int32 WaterY;
	int32 CellSize;
};

const FMapInfo& MapInfo(EMapId Id);

struct FTerrainGrid
{
	int32 W = 0;
	int32 H = 0;
	int32 Cell = 8;
	TArray<uint8> Cells;
	bool bHasDirtyRect = false;
	int32 DirtyMinX = 0;
	int32 DirtyMinY = 0;
	int32 DirtyMaxX = -1;
	int32 DirtyMaxY = -1;

	void Init(int32 InW, int32 InH, int32 InCell);
	FORCEINLINE bool InBounds(int32 X, int32 Y) const { return X >= 0 && Y >= 0 && X < W && Y < H; }
	FORCEINLINE uint8 At(int32 X, int32 Y) const { return InBounds(X, Y) ? Cells[Y * W + X] : 0; }
	FORCEINLINE void Set(int32 X, int32 Y, uint8 M) { if (InBounds(X, Y)) Cells[Y * W + X] = M; }
	void MarkDirty(int32 X0, int32 Y0, int32 X1, int32 Y1);
	void ClearDirtyRect() { bHasDirtyRect = false; DirtyMinX = 0; DirtyMinY = 0; DirtyMaxX = -1; DirtyMaxY = -1; }
	bool IsSolidCell(int32 X, int32 Y) const;
	bool IsSolidPoint(const FVector2D& P) const;
	void FillRectWorld(float X0, float Y0, float X1, float Y1, uint8 Mat);
	void FillCircleWorld(float Cx, float Cy, float R, uint8 Mat);
	void FillPolygonWorld(const TArray<FVector2D>& Poly, uint8 Mat);
	bool CarveCircle(const FVector2D& Center, float Radius, int32* OutRemoved = nullptr);
	int32 PruneUnsupported(int32 AnchorMinWorldY);
	float FindSurfaceY(float WorldX, float StartY, float MaxDist, float HalfWidth) const;
};

struct FPirate
{
	int32 Id = -1;
	ETeam Team = ETeam::Red;
	bool bCaptain = false;
	bool bAlive = true;
	bool bDrowned = false;
	FVector2D Pos = FVector2D::ZeroVector;
	FVector2D Vel = FVector2D::ZeroVector;
	float Radius = 20.f;
	float Hp = 100.f;
	float MaxHp = 100.f;
	bool bGrounded = false;
	bool bKnocked = false;
	bool bSelfThrown = false;
	float AirTime = 0.f;
	float KnockDistance = 0.f;
	int32 Ammo[NumWeapons];
	bool bUsedThrowSelf = false;
	float AnimTime = 0.f;
	float HitFlash = 0.f;
	float DeathTime = 0.f;
	float BurnTimer = 0.f;
	// Passive bookkeeping for post-game stats (never affects simulation).
	FVector2D ThrowStartPos = FVector2D::ZeroVector;
	int32 LastDamagerId = -1;
	ETeam LastDamagerTeam = ETeam::Red;
	float LastDamageTime = -1e9f;
	EWeapon LastDamagerWeapon = EWeapon::Cherry;

	FPirate() { FMemory::Memzero(Ammo, sizeof(Ammo)); }
};

struct FProjectile
{
	int32 Id = -1;
	int32 OwnerId = -1;
	ETeam Team = ETeam::Red;
	EWeapon Kind = EWeapon::Cherry;
	FVector2D Pos = FVector2D::ZeroVector;
	FVector2D Vel = FVector2D::ZeroVector;
	float Radius = 8.f;
	float Age = 0.f;
	float MaxAge = 7.f;
	float RestTime = 0.f;
	float Fuse = -1.f;
	float DamageScale = 1.f;
	int32 TargetPirateId = -1;
	FVector2D VoodooLaunchVel = FVector2D::ZeroVector;
	bool bGrounded = false;
	bool bDetonatable = false;
	bool bDead = false;
	bool bPreview = false;
	int32 ShotId = -1;
	TArray<int32> HitIds;
};

struct FProp
{
	int32 Id = -1;
	EPropKind Kind = EPropKind::Crate;
	ETeam Team = ETeam::Red;
	int32 OwnerPirate = -1;
	FVector2D Pos = FVector2D::ZeroVector;
	FVector2D Vel = FVector2D::ZeroVector;
	float Radius = 18.f;
	float Hp = 30.f;
	bool bGrounded = false;
	bool bTriggered = false;
	float TriggerTimer = 0.f;
	bool bDead = false;
	float Angle = 0.f;
	float Age = 0.f;
	int32 ShotId = -1;
};

struct FFireZone
{
	FVector2D Pos = FVector2D::ZeroVector;
	float Radius = 80.f;
	int32 TurnsLeft = 2;
	float Age = 0.f;
	float TickTimer = 0.f;
	ETeam Team = ETeam::Red;
	int32 OwnerId = -1;
	int32 ShotId = -1;
	EWeapon Weapon = EWeapon::Rum;
};

struct FChest
{
	FVector2D Pos = FVector2D::ZeroVector;
	FVector2D Vel = FVector2D::ZeroVector;
	bool bGrounded = false;
	float Age = 0.f;
};

struct FSeagull
{
	bool bActive = false;
	int32 OwnerId = -1;
	ETeam Team = ETeam::Red;
	FVector2D Pos = FVector2D::ZeroVector;
	TArray<FVector2D> Path;
	int32 Segment = 0;
	float SegmentT = 0.f;
	float Speed = 620.f;
	int32 BombsLeft = 3;
	bool bAutoDrop = false;
	int32 AutoDropped = 0;
	float Age = 0.f;
	float Traveled = 0.f;
	float TotalLength = 0.f;
	FVector2D Dir = FVector2D(1.f, 0.f);
	int32 ShotId = -1;
};

struct FActiveWave
{
	bool bActive = false;
	ETeam Team = ETeam::Red;
	float X = 0.f;
	float Dir = 1.f;
	float Speed = 1150.f;
	float Height = 320.f;
	float Age = 0.f;
	int32 OwnerId = -1;
	int32 ShotId = -1;
	TArray<int32> HitIds;
};

struct FExplosionFx
{
	FVector2D Pos = FVector2D::ZeroVector;
	float Radius = 100.f;
	float Age = 0.f;
	float Duration = 0.45f;
};

struct FSplashFx
{
	FVector2D Pos = FVector2D::ZeroVector;
	float Age = 0.f;
	float Duration = 0.55f;
};

struct FFloatText
{
	FVector2D Pos = FVector2D::ZeroVector;
	FString Text;
	FLinearColor Color = FLinearColor::White;
	float Age = 0.f;
	float Duration = 1.1f;
};

struct FPreviewResult
{
	TArray<FVector2D> Points;
	FVector2D ImpactPos = FVector2D::ZeroVector;
	float ExplosionRadius = 0.f;
	bool bHasImpact = false;
	bool bHitWater = false;
	bool bValid = false;
};

// Attribution carried from a weapon use down to each damage event (passive stats only).
struct FDamageSource
{
	int32 PirateId = -1;
	ETeam Team = ETeam::Red;
	EWeapon Weapon = EWeapon::Cherry;
	int32 ShotId = -1;
};

// One "出手": a single weapon use that can hit (coins count per coin, seagull per bird).
struct FShotRecord
{
	int32 Id = -1;
	int32 PirateId = -1;
	ETeam Team = ETeam::Red;
	EWeapon Weapon = EWeapon::Cherry;
	FVector2D Origin = FVector2D::ZeroVector;
	bool bHitEnemy = false;
	bool bHitFriendly = false;
	int32 Kills = 0;
	// 这一发打中了几个**不同**的敌人（AOE 多杀判定；海盗 id < 32，用位掩码去重）。
	uint32 EnemyVictimMask = 0;
	int32 EnemyVictims = 0;
};

// Per-pirate lifetime-of-a-round stat block. Recorded passively; preview copies discard it.
struct FPirateStats
{
	int32 PirateId = -1;
	ETeam Team = ETeam::Red;
	bool bCaptain = false;

	// Offense
	float DamageEnemy = 0.f;
	float DamageFriendly = 0.f;
	int32 Kills = 0;
	int32 IndirectKills = 0;
	int32 Assists = 0;
	int32 FriendlyKills = 0;
	int32 FriendlyIndirectKills = 0;
	float MaxSingleHit = 0.f;
	int32 HitsLanded = 0;

	// Defense
	float TakenEnemy = 0.f;
	float TakenFriendly = 0.f;
	int32 HitsTaken = 0;
	int32 KnockedCount = 0;
	int32 VoodooHits = 0;
	int32 SeagullHits = 0;

	// Actions
	int32 Shots = 0;
	int32 ShotHits = 0;
	int32 WeaponUses[NumWeapons];
	int32 WeaponHits[NumWeapons];
	float WeaponDamage[NumWeapons];
	int32 ThrowSelfCount = 0;
	float ThrowSelfDistance = 0.f;
	int32 ChestsOpened = 0;
	int32 TerrainDestroyed = 0;
	// AOE / 掩体（reward v6）：一发打中第 2 个及以后的敌人计 AoeExtra；一发打中 ≥2 人计 AoeShots；
	// 自己摆的木箱挡下敌方一发计 CrateBlocks。
	int32 AoeExtra = 0;
	int32 AoeShots = 0;
	int32 CrateBlocks = 0;
	int32 CrateShielded = 0;
	float RoofDug = 0.f; // 把敌人头顶掩体炸薄的总厚度（单位：100px，reward v6.2）

	// Status
	bool bDrowned = false;
	int32 DeathTurn = 0;
	int32 DeathOrder = 0;
	// Drown kills credited to this attacker, bucketed by the weapon that last damaged the victim.
	int32 DrownKillsByWeapon[NumWeapons];

	// Attacker pirate id -> enemy damage this victim took from them (for assists).
	TMap<int32, float> EnemyCredit;

	FPirateStats()
	{
		FMemory::Memzero(WeaponUses, sizeof(WeaponUses));
		FMemory::Memzero(WeaponHits, sizeof(WeaponHits));
		FMemory::Memzero(WeaponDamage, sizeof(WeaponDamage));
		FMemory::Memzero(DrownKillsByWeapon, sizeof(DrownKillsByWeapon));
	}

	float Accuracy() const { return Shots > 0 ? static_cast<float>(ShotHits) / static_cast<float>(Shots) : 0.f; }
	int32 TotalKills() const { return Kills + IndirectKills; }
};

// Single-round highlight records shown on the review screen.
struct FMatchRecords
{
	float MaxSingleHit = 0.f;
	int32 MaxSingleHitPirate = -1;
	EWeapon MaxSingleHitWeapon = EWeapon::Cherry;
	float MaxFriendlyHit = 0.f;
	int32 MaxFriendlyHitPirate = -1;
	int32 MaxMultiKill = 0;
	int32 MaxMultiKillPirate = -1;
	EWeapon MaxMultiKillWeapon = EWeapon::Cherry;
	int32 FirstBloodPirate = -1;
	ETeam FirstBloodTeam = ETeam::Red;
	EWeapon FirstBloodWeapon = EWeapon::Cherry;
	float LongestThrow = 0.f;
	int32 LongestThrowPirate = -1;
	float FarthestHit = 0.f;
	int32 FarthestHitPirate = -1;
	EWeapon FarthestHitWeapon = EWeapon::Cherry;
};

class MutinySim
{
public:
	// --- World ---
	FTerrainGrid Terrain;
	EMapId MapId = EMapId::Docks;
	int32 MapW = 1920;
	int32 MapH = 1080;
	int32 WaterY = 1000;
	int32 TeamSize = 3;
	EBattlePhase Phase = EBattlePhase::Placement;
	ETeam CurrentTurnTeam = ETeam::Red;
	int32 TurnNumber = 1;
	uint64 Seed = 1;
	FRandomStream Rand;

	TArray<FPirate> Pirates;
	TArray<FProjectile> Projectiles;
	TArray<FProp> Props;
	TArray<FFireZone> Fires;
	TArray<FChest> Chests;
	FSeagull Seagull;
	FActiveWave Wave;

	// Visual/event state (also copied during previews, which is harmless).
	TArray<FExplosionFx> Explosions;
	TArray<FSplashFx> Splashes;
	TArray<FFloatText> FloatTexts;
	bool bTerrainDirty = true;
	float ElapsedTime = 0.f;
	int32 LastChestWeaponCount = 0;

	// Passive post-game statistics (also copied during previews; recording skips preview mode).
	TArray<FPirateStats> PirateStats;
	TArray<FShotRecord> Shots;
	FMatchRecords Records;
	int32 DeathCounter = 0;
	int32 NextShotId = 1;

	// Action / resolution state.
	bool bResolving = false;
	bool bResolvingEndsTurn = true;
	int32 ResolvingActorId = -1;
	bool bPlacing = false;
	EWeapon PlacingWeapon = EWeapon::Crate;
	int32 PlacingPirateId = -1;
	int32 PlacementsLeft = 0;
	bool bPiecesMode = false;
	int32 PiecesPirateId = -1;
	int32 PiecesLeft = 0;
	bool bCannonAiming = false;
	int32 AimingCannonPropId = -1;
	int32 AimingPirateId = -1;
	float WindX = 0.f;
	bool bResolutionPending = false;
	bool bPendingEndsTurn = true;
	float ResolveSettleTimer = 0.f;
	float ResolveAge = 0.f;

	// Preview internals.
	bool bPreviewMode = false;
	TArray<FVector2D> PreviewPoints;
	FVector2D PreviewImpactPos = FVector2D::ZeroVector;
	float PreviewImpactRadius = 0.f;
	bool bPreviewHasImpact = false;
	bool bPreviewHitWater = false;
	int32 PreviewProjId = -1;

	MutinySim() { Rand.Initialize(1); }

	// --- Setup ---
	void InitMatch(EMapId InMap, int32 InTeamSize, int32 InSeed);
	void BeginBattle();
	void SetCurrentTeam(ETeam InTeam);
	void BeginTurnResetFlags();
	void DropTurnChest();
	void ClearActionState();

	// --- Queries ---
	int32 NumAlive(ETeam Team) const;
	// Round-robin AI actor pick: returns a living pirate of Team (captain listed first) and
	// advances Slot so every crew member gets its own turn to act.
	int32 PickAIActor(ETeam Team, int32& Slot) const;
	int32 NumPlaced(ETeam Team) const;
	int32 NumCaptainsPlaced(ETeam Team) const;
	float TeamHp(ETeam Team) const;
	float TeamMaxHp(ETeam Team) const;
	int32 RemainingPlacements(ETeam Team) const;
	bool CanPlaceType(ETeam Team, bool bCaptain) const;
	int32 CrewCount() const { return FMath::Max(0, TeamSize - 1); }
	FPirate* FindPirate(int32 Id);
	const FPirate* FindPirate(int32 Id) const;
	FPirate* FindPirateAt(const FVector2D& Pt, float ExtraRadius = 10.f, int32 ExcludeId = -1);
	bool IsOwnHalf(ETeam Team, float X) const;
	bool IsBattleBusy() const { return bResolving || bPlacing || bCannonAiming; }
	bool IsResolving() const { return bResolving; }
	bool HasActiveSeagull() const { return Seagull.bActive; }
	bool HasActiveWave() const { return Wave.bActive; }
	bool HasActiveBanana(int32 OwnerId = -1) const;
	bool IsPlacing() const { return bPlacing; }
	bool IsPiecesMode() const { return bPiecesMode; }
	int32 GetPiecesLeft() const { return PiecesLeft; }
	int32 GetPiecesPirateId() const { return PiecesPirateId; }
	bool IsCannonAiming() const { return bCannonAiming; }
	FVector2D GetCameraFocusPoint() const;
	int32 CountActiveProjectiles() const;
	// 掩体判定（P4）：From 到 To 的连线中间是否隔着一个还没被炸毁的木箱（爆炸伤害减半）。
	bool IsShieldedByCrate(const FVector2D& From, const FVector2D& To) const;
	// 头顶掩体厚度（px）：Pos 正上方第一块实心地形离它多远；没有（露天）返回 600。
	// 用来算「把对方的掩体炸薄了多少」（reward v6.2 的挖掩体奖励）。
	float RoofGap(const FVector2D& Pos) const;
	// 挡下这一发的木箱属于谁（海盗 id；没有木箱挡着返回 -1）。
	int32 FindShieldingCrateOwner(const FVector2D& From, const FVector2D& To) const;
	FPirateStats* FindStats(int32 PirateId);
	const FPirateStats* FindStats(int32 PirateId) const;
	FPirateStats& StatsFor(int32 PirateId);
	int32 NewShot(int32 PirateId, EWeapon Weapon);
	FShotRecord* FindShot(int32 ShotId);
	const FShotRecord* FindShot(int32 ShotId) const;
	void MarkShotHit(int32 ShotId, bool bEnemy);

	// --- Placement ---
	bool GetPlacementCandidate(ETeam Team, const FVector2D& Click, FVector2D& OutPos) const;
	bool IsPlacementValid(ETeam Team, const FVector2D& Pos) const;
	bool PlacePirate(ETeam Team, bool bCaptain, const FVector2D& Pos);
	bool ChooseAIPlacement(ETeam Team, bool bCaptain, FVector2D& OutPos);
	void GetStandablePoints(ETeam Team, TArray<FVector2D>& Out) const;

	// --- Actions ---
	// Parabolic self-throw: flings the pirate along a ballistic arc to reposition, after which
	// the same pirate may still use one weapon this turn.
	bool ThrowSelf(int32 PirateId, const FVector2D& Velocity);
	bool UseProjectileWeapon(int32 PirateId, EWeapon Weapon, const FVector2D& LaunchVel, const FVector2D& TargetPos, int32 VoodooTarget = -1);
	bool StartPlacementWeapon(int32 PirateId, EWeapon Weapon);
	bool PlacePropAt(const FVector2D& Pos);
	void FinishPlacement();
	bool StartPiecesWeapon(int32 PirateId);
	bool ThrowPiece(const FVector2D& Velocity);
	void FinishPieces();
	bool PlaceCannon(int32 PirateId, const FVector2D& Pos);
	bool FireCannon(const FVector2D& AimDir);
	void CancelCannon();
	bool LaunchSeagull(int32 PirateId, const TArray<FVector2D>& Path, bool bAutoDrop);
	bool DropSeagullBomb();
	bool DetonateBanana();
	bool UseTidalWave(int32 PirateId);
	void EndGo();

	// --- Simulation ---
	void Update(float Delta);
	void Substep(float Dt);
	bool ConsumeResolution(bool& bOutEndsTurn);
	void UpdateFx(float Dt);

	// --- Previews ---
	FPreviewResult PreviewAction(int32 PirateId, EWeapon Weapon, const FVector2D& LaunchVel, const FVector2D& TargetPos, int32 VoodooTarget = -1) const;
	FPreviewResult PreviewSelfThrow(int32 PirateId, const FVector2D& Velocity) const;
	FPreviewResult PreviewCannon(const FVector2D& Start, const FVector2D& Dir) const;

	FVector2D GetLaunchVelocity(const FPirate& Pirate, EWeapon Weapon, const FVector2D& PullVector) const;
	FVector2D ComputeCannonMuzzle() const;
	void GetFireExtinguishHelp();

private:
	int32 NextPirateId = 0;
	int32 NextProjectileId = 1;
	int32 NextPropId = 1;

	void IntegratePirate(FPirate& P, float Dt);
	void IntegrateProjectile(FProjectile& P, float Dt);
	void IntegrateProp(FProp& P, float Dt);
	FVector2D PropHalfExtent(const FProp& P) const;
	void ResolvePropCollisions();
	void ResolvePiratePropCollisions();
	void IntegrateChest(FChest& C, float Dt);
	void UpdateSeagull(float Dt);
	void UpdateWave(float Dt);
	void UpdateFires(float Dt);
	void UpdateProps(float Dt);
	void UpdateChests(float Dt);
	void UpdateExplosionVisuals(float Dt);

	void AddProjectile(const FProjectile& P);
	void SpawnWeaponProjectile(int32 PirateId, EWeapon Weapon, const FVector2D& Start, const FVector2D& Velocity, int32 TargetPirateId = -1, int32 ShotId = -1);
	void SpawnProp(EPropKind Kind, ETeam Team, int32 OwnerPirate, const FVector2D& Pos, int32 ShotId = -1);
	bool ResolveCircleTerrain(FVector2D& Pos, FVector2D& Vel, float Radius, float Dt, float Restitution, FVector2D& OutNormal, float& OutImpactSpeed);
	bool FindTerrainNormal(const FVector2D& Pos, float Radius, FVector2D& OutNormal, float& OutPenetration) const;
	void ImpactProjectile(FProjectile& Proj, const FVector2D& At);
	void ExplodeAt(const FVector2D& Center, float Radius, float MaxDamage, float Knockback, ETeam OwnerTeam, int32 OwnerId, EWeapon SourceWeapon = EWeapon::Cherry, int32 ShotId = -1);
	void AddFire(const FVector2D& Center, float Radius, int32 Turns, ETeam Team, int32 OwnerId = -1, int32 ShotId = -1, EWeapon SourceWeapon = EWeapon::Rum);
	void DamagePirate(FPirate& P, float Dmg, const FVector2D& TextPos, const FLinearColor& Color, const FDamageSource* Source = nullptr);
	void KillPirate(FPirate& P, bool bDrowned, const FDamageSource* KillSource = nullptr);
	void RecordDamage(FPirate& Victim, float Applied, const FDamageSource* Source);
	void RecordKill(FPirate& Victim, bool bDrowned, const FDamageSource* KillSource);
	void AddSelfThrowDistance(FPirate& P);
	void Splash(const FVector2D& Pos);
	void AddFloat(const FVector2D& Pos, const FString& Text, const FLinearColor& Color);
	void InitLoadout(FPirate& P);
	void OpenChest(FChest& C, FPirate& P);
	void TriggerPropExplosion(FProp& P, float Delay);
	bool IsSeagullTargetPosition(const FVector2D& P) const;
};
