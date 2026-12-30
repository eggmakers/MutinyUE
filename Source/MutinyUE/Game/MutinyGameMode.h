#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "InputCoreTypes.h"
#include "Sim/MutinySim.h"
#include "Sim/MutinyCandidates.h"
#include "Sim/MutinyRlPolicy.h"
#include "MutinyGameMode.generated.h"

class UTexture2D;
class SMutinyViewport;

enum class EAppScreen : uint8
{
	MainMenu,
	Setup,
	HowTo,
	Placement,
	Battle,
	RoundEnd,
	MatchEnd
};

enum class EGameModeType : uint8
{
	Solo = 0,
	Coop,
	PVP,
	Count
};

struct FTurnSlot
{
	ETeam Team = ETeam::Red;
	int32 PlayerIndex = 0; // 0 = P1, 1 = P2, -1 = AI
	bool bAI = false;
};

struct FAIPlan
{
	enum EKind { None, Projectile, Seagull, TidalWave, Voodoo, Anchor, Cannon } Kind = None;
	EWeapon Weapon = EWeapon::Cherry;
	FVector2D Vel = FVector2D::ZeroVector;
	FVector2D TargetPos = FVector2D::ZeroVector;
	FVector2D CannonPos = FVector2D::ZeroVector;
	int32 VoodooTarget = -1;
	float Score = -1e9f;
};

struct FAIActionReport
{
	bool bValid = false;
	bool bReposition = false;
	ETeam Team = ETeam::Red;
	EWeapon Weapon = EWeapon::Cherry;
	int32 ActorId = -1;
	FString ActorLabel;
	FString WeaponName;
	FString Effect;
};

// ---- Post-game review (settlement) data ----

struct FPirateSummary
{
	int32 PirateId = -1;
	ETeam Team = ETeam::Red;
	bool bCaptain = false;
	FString TeamLabel;
	FString RoleLabel;
	FString OwnerLabel;
	FString DisplayName;
	bool bAlive = true;
	bool bDrowned = false;
	int32 DeathTurn = 0;
	int32 AliveTurns = 0;
	float HpLeft = 0.f;
	float DamageEnemy = 0.f;
	float DamageFriendly = 0.f;
	int32 Kills = 0;
	int32 IndirectKills = 0;
	int32 Assists = 0;
	int32 FriendlyKills = 0;
	int32 FriendlyIndirectKills = 0;
	float MaxSingleHit = 0.f;
	int32 HitsLanded = 0;
	float TakenEnemy = 0.f;
	float TakenFriendly = 0.f;
	int32 HitsTaken = 0;
	int32 KnockedCount = 0;
	int32 VoodooHits = 0;
	int32 SeagullHits = 0;
	int32 Shots = 0;
	int32 ShotHits = 0;
	float Accuracy = 0.f;
	int32 WeaponUses[NumWeapons];
	int32 WeaponHits[NumWeapons];
	float WeaponDamage[NumWeapons];
	int32 ThrowSelfCount = 0;
	float ThrowSelfDistance = 0.f;
	int32 ChestsOpened = 0;
	int32 TerrainDestroyed = 0;
	float DamageShare = 0.f;
	float Score = 0.f;
	FString TopWeapon;
	FString TopDamageWeapon;
	TArray<FString> Titles;
	TArray<FString> WeaponLines;

	FPirateSummary()
	{
		FMemory::Memzero(WeaponUses, sizeof(WeaponUses));
		FMemory::Memzero(WeaponHits, sizeof(WeaponHits));
		FMemory::Memzero(WeaponDamage, sizeof(WeaponDamage));
	}

	int32 TotalKills() const { return Kills + IndirectKills; }
};

struct FTeamSummary
{
	ETeam Team = ETeam::Red;
	int32 TotalCount = 0;
	int32 AliveCount = 0;
	float HpLeft = 0.f;
	float DamageDealt = 0.f;
	float DamageTaken = 0.f;
	float FriendlyDamage = 0.f;
	int32 Kills = 0;
	int32 IndirectKills = 0;
	int32 Assists = 0;
	int32 Shots = 0;
	int32 ShotHits = 0;
	float Accuracy = 0.f;
	int32 TerrainDestroyed = 0;
	int32 ChestsOpened = 0;
	int32 ThrowSelfCount = 0;
	float ThrowDistance = 0.f;
	float AvgDamagePerTurn = 0.f;
	int32 WeaponUses[NumWeapons];
	int32 WeaponHits[NumWeapons];
	float WeaponDamage[NumWeapons];

	FTeamSummary()
	{
		FMemory::Memzero(WeaponUses, sizeof(WeaponUses));
		FMemory::Memzero(WeaponHits, sizeof(WeaponHits));
		FMemory::Memzero(WeaponDamage, sizeof(WeaponDamage));
	}
};

struct FRecordEntry
{
	FString Label;
	float Value = 0.f;
	FString Display;
};

struct FMatchSummary
{
	bool bValid = false;
	FString MapName;
	FString ModeName;
	int32 TeamSize = 0;
	int32 Turns = 0;
	float ElapsedSeconds = 0.f;
	float RealSeconds = 0.f;
	int32 WinnerTeam = -1;
	TArray<FPirateSummary> Pirates;
	FTeamSummary Teams[2];
	FMatchRecords Records;
	TArray<FRecordEntry> RecordList;
	int32 TotalShots = 0;
	int32 TotalHits = 0;
	float TotalDamage = 0.f;
	int32 TotalTerrain = 0;
	FString MvpName;
	FString MvpTitle;
	FString LogCsvShort;
	FString SummaryCsvShort;
};

struct FHistoryRecord
{
	FString Key;
	FString Label;
	double Num = 0.0;
	FString Value;
	FString Holder;
	FString Date;
	bool bNewThisRound = false;
};

struct FUIButton
{
	FBox2D Rect = FBox2D(ForceInit);
	FString Label;
	FName Action;
	bool bEnabled = true;
	bool bPrimary = false;
	bool bCustom = false;
	FString Shortcut;
	FKey ShortcutKey;
};

// One RL policy file (red / blue) plus its load bookkeeping.
struct FMutinyRlPolicySlot
{
	FMutinyRlPolicyNet Net;
	bool bLoadTried = false;
	// 权重变体：RL/policy_<side>_<N>v<N>.bin（例如 policy_red_10v10.bin）存在时优先用它，
	// 否则退回 RL/policy_<side>.bin。按本局人数选择，换人数后重新加载。
	int32 VariantTeamSize = -1;
};

UCLASS()
class MUTINYUE_API AMutinyGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AMutinyGameMode();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	// ---- Resources ----
	UPROPERTY()
	TMap<FName, TObjectPtr<UTexture2D>> SpriteTextures;
	UPROPERTY()
	TMap<FName, TObjectPtr<UTexture2D>> BackgroundTextures;
	UPROPERTY()
	TObjectPtr<UTexture2D> TerrainTexture;
	TArray<FColor> TerrainPixels;
	int32 TerrainTexW = 0;
	int32 TerrainTexH = 0;

	void EnsureTextures();
	void InitTerrainTexture();
	void UpdateTerrainTexture();
	UTexture2D* GetSprite(FName Name) const;
	UTexture2D* GetBackground(FName Name) const;

	// ---- App / match state (read by the Slate viewport) ----
	EAppScreen Screen = EAppScreen::MainMenu;
	EGameModeType Mode = EGameModeType::Solo;
	MutinySim Sim;

	EMapId SetupMap = EMapId::Docks;
	int32 SetupTeamSize = 3;
	EMapId CurrentMap = EMapId::Docks;
	int32 CurrentTeamSize = 3;

	// ---- RL AI opponent (trained candidate-scoring policy) ----
	// Solo 模式下启用后 AI 由 RL 策略控制：可执蓝（默认）/ 执红 / 观战（红蓝双方都由 RL 自动对打）。
	bool bUseRlAI = false;
	// RL AI 执哪一方（红方用 policy_red.bin、蓝方用 policy_blue.bin，分别训练）
	ETeam RlAiTeam = ETeam::Blue;
	ETeam RlHumanTeam() const { return RlAiTeam == ETeam::Red ? ETeam::Blue : ETeam::Red; }
	// 观战：双方都由 RL 驱动，玩家不操作（红方先摆阵先行动）。
	bool bRlSpectate = false;
	// 自测开关（环境变量 MUTINY_RL_AUTOPLAY=1）：自动开一局观战，打完打印结果并退出。
	bool bRlAutoPlay = false;
	float RlAutoPlayQuitTimer = 0.f;
	// 采样温度：0 = 确定性 argmax（标准强度），>0 = softmax 采样（越大越随机）。
	float RlTemperature = 0.f;
	// 观战速度档（P5，G 键切换）：0 = 正常（10v10 0.08s/步），1 = 快，2 = 极速
	int32 RlSpeedIndex = 0;
	void ActionToggleRlSpeed();
	// 观战系列赛比分（一直自动重开下一局）。
	int32 RlSeriesRed = 0;
	int32 RlSeriesBlue = 0;
	float RlSeriesNextTimer = -1.f;
	bool IsRlSolo() const { return bUseRlAI && Mode == EGameModeType::Solo; }
	bool IsRlSpectate() const { return bRlSpectate && Mode == EGameModeType::Solo; }
	void UpdateRlPlacement();
	void UpdateRlAI(float Dt);
	bool EnsureRlPolicy(ETeam Side);
	FMutinyRlPolicyNet& RlNetFor(ETeam Side) { return RlNets[Side == ETeam::Red ? 0 : 1].Net; }
	const FMutinyRlPolicyNet& RlNetFor(ETeam Side) const { return RlNets[Side == ETeam::Red ? 0 : 1].Net; }
	void RlGenerateCandidates(TArray<FRlCandidate>& Out) const;
	bool RlApplyCandidate(const FRlCandidate& C);
	bool RlApplyWeapon(const FRlCandidate& C);
	int32 RlHeuristicPick(const TArray<FRlCandidate>& Cands) const;
	void RlEndTurn();

	// RL decision state (mirrors FRlFlow so the in-game AI plays the trained policy).
	FMutinyRlPolicySlot RlNets[2]; // [0] = 红方权重, [1] = 蓝方权重
	ERlDecision RlDecision = ERlDecision::SelectActor;
	int32 RlActorId = -1;
	bool bRlActionDone = false;
	float RlStepTimer = 0.f;
	FString RlPickInfo; // 本步 top1 / 次选 logit，写进复盘日志便于解释 RL 的选择
	bool bRlBananaPending = false;
	int32 RlBananaActor = -1;
	float RlBananaDelay = 0.f;
	float RlBananaElapsed = 0.f;

	// PvP match state.
	int32 PvPRoundIndex = 0;
	int32 PvPWinRed = 0;
	int32 PvPWinBlue = 0;
	TArray<EMapId> PvPMapOrder;
	ETeam PvPFirstPlacerTeam = ETeam::Red;
	ETeam PvPSecondPlacerTeam = ETeam::Blue;

	// Flow state.
	TArray<FTurnSlot> PlacementSlots;
	int32 PlacementSlotIndex = 0;
	TArray<FTurnSlot> BattleSlots;
	int32 BattleSlotIndex = 0;
	FTurnSlot CurrentPlacer;
	FTurnSlot CurrentTurn;
	bool bPlaceCaptain = true;
	bool bRoundEndPending = false;
	float RoundEndDelay = 0.f;
	int32 RoundWinnerTeam = -1; // 0 red, 1 blue, 2 draw
	float AITimer = 0.f;
	float BannerTimer = 0.f;
	FString BannerText;
	float ScreenTime = 0.f;
	int32 RoundSeedCounter = 0;

	// AI action readout shown by the HUD.
	FAIActionReport AIActionReport;
	bool bAIActionPending = false;
	int32 AIActorId = -1;
	bool bAIPlacementOnly = false;
	ETeam AITeamSnap = ETeam::Red;
	ETeam AIEnemySnap = ETeam::Blue;
	float AISnapEnemyHp = 0.f;
	float AISnapFriendlyHp = 0.f;
	int32 AISnapEnemyAlive = 0;
	int32 AISnapFriendlyAlive = 0;
	int32 AISnapSolid = 0;
	int32 AITargetPirateId = -1;
	FVector2D AISnapTargetPos = FVector2D::ZeroVector;
	// Pirate acting during the current AI turn (kept across self-throw move -> attack).
	int32 AITurnActorId = -1;
	// Round-robin cursor (per team) so every living AI pirate gets its own turn to act.
	int32 AITeamActorSlot[2] = { 0, 0 };

	// Placement.
	FVector2D PlacementGhostWorld = FVector2D::ZeroVector;
	bool bPlacementGhostValid = false;

	// Battle interaction.
	int32 SelectedPirateId = -1;
	int32 SelectedWeapon = -1;
	bool bSelfThrowMode = false;
	bool bAwaitingVoodooTarget = false;
	int32 VoodooTargetId = -1;
	bool bDragging = false;
	FVector2D DragStartWorld = FVector2D::ZeroVector;
	FVector2D DragCurrentWorld = FVector2D::ZeroVector;
	float AIWindTargetX = 0.f;
	bool bSeagullDrawing = false;
	TArray<FVector2D> SeagullDrawPath;
	FVector2D SeagullLastPoint = FVector2D::ZeroVector;
	bool bCannonTargeting = false;
	FPreviewResult AimPreview;
	bool bAimPreviewValid = false;
	FPreviewResult ThrowPreview;
	bool bThrowPreviewValid = false;
	FPreviewResult CannonPreview;
	bool bCannonPreviewValid = false;
	float AITurnDelayShown = 0.f;

	// Camera.
	FVector2D CameraCenter = FVector2D(960.f, 540.f);
	FVector2D CameraTarget = FVector2D(960.f, 540.f);
	float CameraUserZoom = 1.0f;
	// When true the player has taken manual control of the view; auto-follow is suspended
	// until the next selection / action / turn change.
	bool bCameraManual = false;
	bool bWasResolving = false;

	// Mouse / viewport.
	FVector2D ViewSize = FVector2D(1600.f, 900.f);
	FVector2D MouseLocal = FVector2D::ZeroVector;
	FVector2D MouseWorld = FVector2D::ZeroVector;

	// ---- Match log: table-form record of every action, saved as CSV + Markdown for review ----
	FString MatchLogCsvPath;
	FString MatchLogMdPath;
	FString MatchLogCsvShort;
	TArray<FString> MatchLogMeta;
	TArray<TArray<FString>> MatchLogRows;
	int32 MatchLogNextIndex = 1;
	// Snapshot taken when an action starts, finalized when its resolution completes.
	bool bLogPending = false;
	ETeam LogTeam = ETeam::Red;
	FString LogActor;
	FString LogAction;
	FString LogParam;
	float LogEnemyHp = 0.f;
	float LogFriendlyHp = 0.f;
	int32 LogEnemyAlive = 0;
	int32 LogFriendlyAlive = 0;
	int32 LogSolid = 0;

	// ---- Post-game review (settlement screen + stats export) ----
	FMatchSummary LastSummary;
	TArray<FHistoryRecord> HistoryRecords;
	FTeamSummary PvPCumulative[2];
	TArray<FRecordEntry> PvPRecordList;
	int32 PvPTurns = 0;
	float PvPRealSeconds = 0.f;
	float BattleRealTime = 0.f;
	int32 ReviewPage = 0;
	FString SummaryCsvShort;
	FString SummaryMdShort;

	void ActionSetReviewPage(int32 Page);
	void ActionStepReviewPage(int32 Delta);
	void BuildMatchSummary();
	void ExportSummaryFiles();
	void LoadHistoryRecords();
	void SaveHistoryRecords();
	void UpdateHistoryRecords();
	void AccumulatePvP();
	FString PirateRoleLabel(const FPirate& P) const;
	FString PirateOwnerLabel(ETeam Team) const;
	FString RecordHolderName(int32 PirateId) const;

	// ---- Actions from the widget ----
	void ActionOpenMode(EGameModeType InMode);
	void ActionBackToMenu();
	void ActionOpenHowTo();
	void ActionSetupSelectMap(EMapId Map);
	void ActionSetupAdjustSize(int32 Delta);
	void ActionSetupToggleAI();
	void ActionSetupToggleTemp();
	void ActionSetupStart();
	void ActionRoundEndNext();
	void ActionRoundEndRematch();
	void ActionMatchEndRematch();
	void ActionQuit();

	void SetPlacementCaptain(bool bCaptain);
	void HandlePlacementClick(const FVector2D& World);
	void HandleWorldLeftDown(const FVector2D& World, const FVector2D& InViewSize);
	void HandleWorldLeftUp(const FVector2D& World, const FVector2D& InViewSize);
	void HandleWorldRightClick();
	void OnMouseMove(FVector2D Local, const FVector2D& InViewSize);
	void OnWheel(float Delta);
	void PanCamera(const FVector2D& DeltaScreen, const FVector2D& InViewSize);
	void CenterCameraOn(const FVector2D& World);
	void OnViewportSize(const FVector2D& Size);

	void SelectWeapon(int32 WeaponIndex);
	void ToggleSelfThrow();
	void FinishPlacementsAction();
	void EndGoAction();
	bool CanHumanAct() const;
	int32 GetCurrentHumanPlayerIndex() const;

	// ---- Coordinate helpers ----
	float GetZoom(const FVector2D& InViewSize) const;
	FVector2D WorldToScreen(const FVector2D& World, const FVector2D& InViewSize) const;
	FVector2D ScreenToWorld(const FVector2D& Screen, const FVector2D& InViewSize) const;
	FString SlotDisplayName(const FTurnSlot& Slot) const;

	// ---- AI ----
	void ExecuteAITurn();
	FAIPlan ComputeAIPlan(int32 ActorId, TArray<const FPirate*>& OutEnemies);
	// Samples parabolic self-throw arcs; returns the best launch velocity if it meaningfully
	// improves the AI's attack from the landing spot.
	bool PlanAISelfThrow(int32 ActorId, FVector2D& OutVel, float& OutScore);
	float ScorePreview(const FPreviewResult& P, EWeapon Weapon, int32 ActorId) const;
	bool FindBestProjectileShot(int32 ActorId, EWeapon Weapon, FVector2D& OutVel, FVector2D& OutTarget, int32& OutVoodooTarget, float& OutScore);
	FString PirateDisplayName(const FPirate& P) const;
	int32 CountTerrainSolid() const;
	void CaptureAIActionSnapshot(ETeam Team, int32 TargetId);
	void BeginAIActionReport(int32 ActorId, EWeapon Weapon, bool bPlacementOnly);
	void UpdateAIActionEffect(bool bFinal);

	// ---- Match log ----
	void InitMatchLog();
	void FlushMatchLog();
	void AppendLogRow(const FString& Team, const FString& Actor, const FString& Action, const FString& Param, int32 EnemyDmg, int32 EnemyKills, int32 FriendlyDmg, int32 FriendlyKills, int32 TerrainRemoved, const FString& Effect);
	void BeginLogAction(ETeam Team, const FString& Actor, const FString& Action, const FString& Param);
	void AddLogParam(const FString& Extra);
	void CommitLogAction();
	void LogDirectAction(ETeam Team, const FString& Actor, const FString& Action, const FString& Param, const FString& Effect);
	FString ActorLogName(const FPirate& P) const;

private:
	TSharedPtr<SMutinyViewport> ViewportWidget;

	void StartRound(EMapId Map, int32 TeamSize);
	void StartPvPMatch();
	void StartPvPRound();
	void StartNextPvPRound();
	void BuildPlacementSlots();
	void AdvancePlacement();
	void BeginCombat();
	void BuildBattleSlots();
	void StartBattleTurn();
	void AdvanceBattleTurn();
	void FinishBattleTurn();
	void ResolveRoundEnd();
	void ShowBanner(const FString& Text, float Duration = 2.0f);
	void UpdateCamera(float Dt);
	void UpdatePlacement(float Dt);
	void UpdateBattle(float Dt);
	void UpdateAimPreview();
	void UpdatePlacementGhost();

	static FString TeamName(ETeam Team);
};
