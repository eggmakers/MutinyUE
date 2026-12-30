#include "Game/MutinyGameMode.h"
#include "Game/MutinyPlayerController.h"
#include "Game/SMutinyViewport.h"
#include "Sim/MutinyRlObs.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "GameFramework/PlayerController.h"
#include "Framework/Application/SlateApplication.h"

namespace
{
	const FLinearColor ColRed(0.851f, 0.290f, 0.227f, 1.f);
	const FLinearColor ColBlue(0.227f, 0.482f, 0.851f, 1.f);
}

AMutinyGameMode::AMutinyGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	PlayerControllerClass = AMutinyPlayerController::StaticClass();
	DefaultPawnClass = nullptr;
	HUDClass = nullptr;
}

void AMutinyGameMode::BeginPlay()
{
	Super::BeginPlay();
	// Keep frame pacing stable and avoid burning CPU/GPU at uncapped refresh rates.
	if (GEngine) GEngine->Exec(GetWorld(), TEXT("t.MaxFPS 60"));
	EnsureTextures();
	LoadHistoryRecords();
	Sim.InitMatch(EMapId::Docks, 3, 1234);
	InitTerrainTexture();
	CameraCenter = FVector2D(Sim.MapW * 0.5f, Sim.MapH * 0.5f);
	CameraTarget = CameraCenter;

	if (GEngine && GEngine->GameViewport)
	{
		TSharedRef<SMutinyViewport> Widget = SNew(SMutinyViewport).GameMode(this);
		ViewportWidget = Widget;
		GEngine->GameViewport->AddViewportWidgetContent(Widget, 10);
		if (APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
		{
			PC->bShowMouseCursor = true;
			FInputModeGameAndUI InputMode;
			InputMode.SetWidgetToFocus(Widget);
			InputMode.SetHideCursorDuringCapture(false);
			InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
			PC->SetInputMode(InputMode);
		}
	}

	if (!FPlatformMisc::GetEnvironmentVariable(TEXT("MUTINY_RL_AUTOPLAY")).IsEmpty())
	{
		// 回归验证：直接开一局「观战：RL 红 vs RL 蓝」，打完打印结果并退出。
		bRlAutoPlay = true;
		bUseRlAI = true;
		bRlSpectate = true;
		Mode = EGameModeType::Solo;
		UE_LOG(LogTemp, Display, TEXT("RL_AUTOPLAY start: spectate RL(red) vs RL(blue)"));
		StartRound(EMapId::Docks, 3);
	}
	else if (!FPlatformMisc::GetEnvironmentVariable(TEXT("MUTINY_RL_SPECTATE")).IsEmpty())
	{
		// 直接进观战模式（RL 红 vs RL 蓝），默认 Flagship 10v10（演示统一用 10v10）。
		// 可用 MUTINY_RL_MAP=0/1/2、MUTINY_RL_TEAM=<人数> 覆盖。
		bUseRlAI = true;
		bRlSpectate = true;
		Mode = EGameModeType::Solo;
		EMapId SpecMap = EMapId::Flagship;
		int32 SpecTeam = 10;
		const FString MapEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("MUTINY_RL_MAP"));
		if (!MapEnv.IsEmpty())
		{
			const int32 M = FCString::Atoi(*MapEnv);
			if (M >= 0 && M < static_cast<int32>(EMapId::Count)) SpecMap = static_cast<EMapId>(M);
		}
		const FString TeamEnv = FPlatformMisc::GetEnvironmentVariable(TEXT("MUTINY_RL_TEAM"));
		if (!TeamEnv.IsEmpty())
		{
			const int32 T = FCString::Atoi(*TeamEnv);
			if (T >= 1 && T <= 10) SpecTeam = T;
		}
		StartRound(SpecMap, SpecTeam);
	}
}

void AMutinyGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ViewportWidget.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(ViewportWidget.ToSharedRef());
	}
	ViewportWidget.Reset();
	Super::EndPlay(EndPlayReason);
}

void AMutinyGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.1f);
	ScreenTime += Dt;
	if (BannerTimer > 0.f) BannerTimer = FMath::Max(0.f, BannerTimer - Dt);

	if (Screen == EAppScreen::Placement)
	{
		UpdatePlacement(Dt);
	}
	else if (Screen == EAppScreen::Battle)
	{
		UpdateBattle(Dt);
	}
	if (RlSeriesNextTimer >= 0.f)
	{
		if (Screen == EAppScreen::RoundEnd && IsRlSpectate())
		{
			RlSeriesNextTimer -= Dt;
			if (RlSeriesNextTimer <= 0.f)
			{
				RlSeriesNextTimer = -1.f;
				ActionRoundEndNext(); // StartRound(当前图, 当前人数)，系列比分继续累加
			}
		}
		else
		{
			RlSeriesNextTimer = -1.f;
		}
	}
	if (bRlAutoPlay && (Screen == EAppScreen::RoundEnd || Screen == EAppScreen::MatchEnd))
	{
		RlAutoPlayQuitTimer += Dt;
		if (RlAutoPlayQuitTimer >= 0.75f)
		{
			UE_LOG(LogTemp, Display, TEXT("RL_AUTOPLAY result: winner=%d turns=%d seconds=%.1f"), RoundWinnerTeam, Sim.TurnNumber, Sim.ElapsedTime);
			FPlatformMisc::RequestExit(false);
		}
	}
	UpdateCamera(Dt);

	if (Sim.bTerrainDirty && TerrainTexture)
	{
		UpdateTerrainTexture();
	}
}

// ---------------------------------------------------------------------------
// Textures
// ---------------------------------------------------------------------------

void AMutinyGameMode::EnsureTextures()
{
	if (SpriteTextures.Num() > 0) return;
	const FString SpriteDir = FPaths::ProjectContentDir() / TEXT("Art/Sprites");
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(SpriteDir / TEXT("*.png")), true, false);
	for (const FString& F : Files)
	{
		FString Path = SpriteDir / F;
		FString Name = FPaths::GetBaseFilename(F);
		UTexture2D* Tex = FImageUtils::ImportFileAsTexture2D(Path);
		if (Tex)
		{
			Tex->Filter = TF_Bilinear;
			Tex->SRGB = true;
			Tex->UpdateResource();
			SpriteTextures.Add(FName(*Name), Tex);
		}
	}
	const FString BgDir = FPaths::ProjectContentDir() / TEXT("Art/Backgrounds");
	Files.Reset();
	IFileManager::Get().FindFiles(Files, *(BgDir / TEXT("*.png")), true, false);
	for (const FString& F : Files)
	{
		FString Path = BgDir / F;
		FString Name = FPaths::GetBaseFilename(F);
		UTexture2D* Tex = FImageUtils::ImportFileAsTexture2D(Path);
		if (Tex)
		{
			Tex->Filter = TF_Bilinear;
			Tex->SRGB = true;
			Tex->UpdateResource();
			BackgroundTextures.Add(FName(*Name), Tex);
		}
	}
}

UTexture2D* AMutinyGameMode::GetSprite(FName Name) const
{
	if (const TObjectPtr<UTexture2D>* T = SpriteTextures.Find(Name)) return T->Get();
	return nullptr;
}

UTexture2D* AMutinyGameMode::GetBackground(FName Name) const
{
	if (const TObjectPtr<UTexture2D>* T = BackgroundTextures.Find(Name)) return T->Get();
	return nullptr;
}

static FColor TerrainCellColor(uint8 Mat, bool bTop, bool bLeft, bool bRight, int32 X, int32 Y)
{
	uint32 H = static_cast<uint32>(X * 73856093 ^ Y * 19349663 ^ 0x9E3779B9);
	float N = (static_cast<float>(H & 255) / 255.f - 0.5f) * 0.10f;
	FColor C(0, 0, 0, 255);
	switch (Mat)
	{
	case static_cast<uint8>(EBlockMat::Wood):
		C = bTop ? FColor(207, 151, 92) : FColor(169, 113, 62);
		break;
	case static_cast<uint8>(EBlockMat::Rock):
		C = bTop ? FColor(150, 162, 172) : FColor(110, 122, 132);
		break;
	case static_cast<uint8>(EBlockMat::Grass):
		C = bTop ? FColor(142, 198, 92) : FColor(111, 168, 75);
		break;
	default: break;
	}
	if ((bLeft || bRight) && !bTop) C = FColor(C.R * 0.72f, C.G * 0.72f, C.B * 0.72f, 255);
	C.R = static_cast<uint8>(FMath::Clamp(C.R * (1.f + N), 0.f, 255.f));
	C.G = static_cast<uint8>(FMath::Clamp(C.G * (1.f + N), 0.f, 255.f));
	C.B = static_cast<uint8>(FMath::Clamp(C.B * (1.f + N), 0.f, 255.f));
	return C;
}

void AMutinyGameMode::InitTerrainTexture()
{
	int32 W = Sim.Terrain.W;
	int32 H = Sim.Terrain.H;
	if (W <= 0 || H <= 0) return;
	TerrainTexW = W;
	TerrainTexH = H;
	TerrainPixels.SetNumUninitialized(W * H);
	// A brand-new transient texture starts with uninitialized memory, so the first upload
	// must always cover the whole map (never just the map-building dirty rect).
	Sim.Terrain.ClearDirtyRect();
	TerrainTexture = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
	if (TerrainTexture)
	{
		TerrainTexture->SRGB = true;
		TerrainTexture->Filter = TF_Nearest;
		TerrainTexture->AddressX = TA_Clamp;
		TerrainTexture->AddressY = TA_Clamp;
		TerrainTexture->UpdateResource();
		UpdateTerrainTexture();
	}
}

void AMutinyGameMode::UpdateTerrainTexture()
{
	if (!TerrainTexture || TerrainTexW != Sim.Terrain.W || TerrainTexH != Sim.Terrain.H)
	{
		InitTerrainTexture();
		return;
	}
	const int32 W = TerrainTexW;
	const int32 H = TerrainTexH;
	int32 X0 = 0, Y0 = 0, X1 = W - 1, Y1 = H - 1;
	if (Sim.Terrain.bHasDirtyRect)
	{
		// Expand by one cell because edge shading depends on neighboring cells.
		X0 = FMath::Clamp(Sim.Terrain.DirtyMinX - 1, 0, W - 1);
		Y0 = FMath::Clamp(Sim.Terrain.DirtyMinY - 1, 0, H - 1);
		X1 = FMath::Clamp(Sim.Terrain.DirtyMaxX + 1, 0, W - 1);
		Y1 = FMath::Clamp(Sim.Terrain.DirtyMaxY + 1, 0, H - 1);
	}
	for (int32 Y = Y0; Y <= Y1; ++Y)
	{
		for (int32 X = X0; X <= X1; ++X)
		{
			uint8 Mat = Sim.Terrain.Cells[Y * W + X];
			if (Mat == 0)
			{
				TerrainPixels[Y * W + X] = FColor(0, 0, 0, 0);
			}
			else
			{
				bool bTop = !Sim.Terrain.IsSolidCell(X, Y - 1);
				bool bLeft = !Sim.Terrain.IsSolidCell(X - 1, Y);
				bool bRight = !Sim.Terrain.IsSolidCell(X + 1, Y);
				TerrainPixels[Y * W + X] = TerrainCellColor(Mat, bTop, bLeft, bRight, X, Y);
			}
		}
	}
	const int32 RW = X1 - X0 + 1;
	const int32 RH = Y1 - Y0 + 1;
	// UpdateTextureRegions stores the region/data pointers until the render thread consumes them,
	// so hand over heap-owned copies and release them in the cleanup callback.
	const int32 NumBytes = W * H * 4;
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(X0, Y0, X0, Y0, RW, RH);
	uint8* DataCopy = new uint8[NumBytes];
	FMemory::Memcpy(DataCopy, TerrainPixels.GetData(), NumBytes);
	TerrainTexture->UpdateTextureRegions(0, 1, Region, W * 4, 4, DataCopy, [Region, DataCopy](uint8*, const FUpdateTextureRegion2D*)
	{
		delete[] DataCopy;
		delete Region;
	});
	Sim.Terrain.ClearDirtyRect();
	Sim.bTerrainDirty = false;
}

// ---------------------------------------------------------------------------
// Flow helpers
// ---------------------------------------------------------------------------

FString AMutinyGameMode::TeamName(ETeam Team)
{
	return Team == ETeam::Red ? FString(TEXT("红方")) : FString(TEXT("蓝方"));
}

FString AMutinyGameMode::SlotDisplayName(const FTurnSlot& Slot) const
{
	if (Slot.bAI) return IsRlSolo() ? FString::Printf(TEXT("%s RL AI"), *TeamName(Slot.Team)) : FString(TEXT("蓝方 AI"));
	if (Mode == EGameModeType::PVP)
	{
		return FString::Printf(TEXT("%s · 玩家%d"), *TeamName(Slot.Team), Slot.PlayerIndex + 1);
	}
	if (Mode == EGameModeType::Coop)
	{
		return FString::Printf(TEXT("玩家%d · 红方"), Slot.PlayerIndex + 1);
	}
	return FString::Printf(TEXT("玩家 · %s"), *TeamName(Slot.Team));
}

void AMutinyGameMode::ShowBanner(const FString& Text, float Duration)
{
	BannerText = Text;
	BannerTimer = Duration;
}

FString AMutinyGameMode::PirateDisplayName(const FPirate& P) const
{
	const FString TeamPrefix = P.Team == ETeam::Red ? TEXT("红方") : TEXT("蓝方");
	const bool bRlSide = IsRlSpectate() || (IsRlSolo() && P.Team == RlAiTeam);
	const FString AiTag = bRlSide ? TEXT("RL AI") : TEXT("AI");
	if (P.bCaptain) return FString::Printf(TEXT("%s %s · 队长"), *TeamPrefix, *AiTag);
	int32 CrewNumber = 1;
	for (const FPirate& Q : Sim.Pirates)
	{
		if (Q.Team != P.Team || Q.bCaptain) continue;
		if (Q.Id == P.Id) break;
		++CrewNumber;
	}
	return FString::Printf(TEXT("%s %s · 船员#%d"), *TeamPrefix, *AiTag, CrewNumber);
}

int32 AMutinyGameMode::CountTerrainSolid() const
{
	int32 Count = 0;
	for (uint8 C : Sim.Terrain.Cells) if (C != 0) ++Count;
	return Count;
}

// ---------------------------------------------------------------------------
// Match log: table-form record of every action (saved as CSV + Markdown)
// ---------------------------------------------------------------------------

namespace
{
	const TCHAR* GMatchLogHeaders[] = {
		TEXT("序号"), TEXT("回合"), TEXT("队伍"), TEXT("行动者"), TEXT("行动"), TEXT("参数"),
		TEXT("对敌伤害"), TEXT("击倒敌人"), TEXT("误伤己方"), TEXT("己方阵亡"), TEXT("破坏地形"),
		TEXT("效果"), TEXT("红方血量"), TEXT("蓝方血量")
	};
	const int32 GMatchLogNumCols = static_cast<int32>(UE_ARRAY_COUNT(GMatchLogHeaders));

	FString SanitizeLogText(const FString& In)
	{
		FString S = In;
		S.ReplaceInline(TEXT("\r"), TEXT(" "));
		S.ReplaceInline(TEXT("\n"), TEXT(" "));
		return S;
	}

	FString CsvLogField(const FString& In)
	{
		FString S = SanitizeLogText(In);
		if (S.Contains(TEXT(",")) || S.Contains(TEXT("\"")))
		{
			S.ReplaceInline(TEXT("\""), TEXT("\"\""));
			return FString::Printf(TEXT("\"%s\""), *S);
		}
		return S;
	}

	FString MdLogField(const FString& In)
	{
		FString S = SanitizeLogText(In);
		S.ReplaceInline(TEXT("|"), TEXT("/"));
		return S;
	}
}

void AMutinyGameMode::InitMatchLog()
{
	MatchLogRows.Reset();
	MatchLogMeta.Reset();
	MatchLogNextIndex = 1;
	bLogPending = false;
	LogParam.Reset();

	const FString MapName = MapInfo(CurrentMap).Name;
	const FString MapTag = FString(MapInfo(CurrentMap).Background).Replace(TEXT("bg_"), TEXT(""));
	const FString TimeStr = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("ReplayLogs");
	IFileManager::Get().MakeDirectory(*Dir, true);
	FString BaseName = FString::Printf(TEXT("ReplayLog_%s_%s"), *MapTag, *TimeStr);
	int32 Suffix = 2;
	while (IFileManager::Get().FileExists(*(Dir / (BaseName + TEXT(".csv")))))
	{
		BaseName = FString::Printf(TEXT("ReplayLog_%s_%s_%d"), *MapTag, *TimeStr, Suffix++);
	}
	MatchLogCsvPath = Dir / (BaseName + TEXT(".csv"));
	MatchLogMdPath = Dir / (BaseName + TEXT(".md"));
	MatchLogCsvShort = FString::Printf(TEXT("ReplayLogs/%s.csv"), *BaseName);
	SummaryCsvShort = FString::Printf(TEXT("ReplayLogs/%s_summary_pirates.csv"), *BaseName);
	SummaryMdShort = FString::Printf(TEXT("ReplayLogs/%s_summary.md"), *BaseName);

	const TCHAR* ModeName = Mode == EGameModeType::Solo ? TEXT("单人打AI") : (Mode == EGameModeType::Coop ? TEXT("双人合作打AI") : TEXT("红蓝热座对战"));
	MatchLogMeta.Add(FString::Printf(TEXT("时间: %s"), *FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S"))));
	MatchLogMeta.Add(FString::Printf(TEXT("模式: %s"), ModeName));
	MatchLogMeta.Add(FString::Printf(TEXT("地图: %s"), *MapName));
	MatchLogMeta.Add(FString::Printf(TEXT("每队人数: %d"), CurrentTeamSize));
	{
		// 对手类型写进日志元信息，方便 human_stats.py 统计「人类 vs RL」战绩。
		FString AiDesc = TEXT("规则");
		if (Mode == EGameModeType::Solo)
		{
			if (IsRlSpectate()) AiDesc = TEXT("观战 RL红 vs RL蓝");
			else if (IsRlSolo()) AiDesc = RlAiTeam == ETeam::Red ? TEXT("RL执红") : TEXT("RL执蓝");
			if (IsRlSolo()) AiDesc += FString::Printf(TEXT(" 采样温度=%.1f"), RlTemperature);
		}
		else if (Mode == EGameModeType::Coop) AiDesc = TEXT("规则");
		else AiDesc = TEXT("无AI");
		MatchLogMeta.Add(FString::Printf(TEXT("AI: %s"), *AiDesc));
	}
	if (Mode == EGameModeType::PVP)
	{
		MatchLogMeta.Add(FString::Printf(TEXT("对局: 第 %d/3 局  红 %d : %d 蓝"), PvPRoundIndex + 1, PvPWinRed, PvPWinBlue));
	}
	FlushMatchLog();
	UE_LOG(LogTemp, Display, TEXT("[MatchLog] %s"), *MatchLogCsvPath);
}

void AMutinyGameMode::FlushMatchLog()
{
	if (MatchLogCsvPath.IsEmpty()) return;

	FString Csv;
	Csv += TEXT("# MutinyUE 对局复盘日志（表格式）\r\n");
	for (const FString& Meta : MatchLogMeta) Csv += FString::Printf(TEXT("# %s\r\n"), *Meta);
	for (int32 c = 0; c < GMatchLogNumCols; ++c)
	{
		if (c > 0) Csv += TEXT(",");
		Csv += CsvLogField(GMatchLogHeaders[c]);
	}
	Csv += TEXT("\r\n");
	for (const TArray<FString>& Row : MatchLogRows)
	{
		for (int32 c = 0; c < GMatchLogNumCols; ++c)
		{
			if (c > 0) Csv += TEXT(",");
			Csv += CsvLogField(Row.IsValidIndex(c) ? Row[c] : FString());
		}
		Csv += TEXT("\r\n");
	}
	FFileHelper::SaveStringToFile(Csv, *MatchLogCsvPath, FFileHelper::EEncodingOptions::ForceUTF8);

	FString Md;
	Md += TEXT("# MutinyUE 对局复盘日志\r\n\r\n");
	for (const FString& Meta : MatchLogMeta) Md += FString::Printf(TEXT("- %s\r\n"), *Meta);
	Md += TEXT("\r\n| ");
	for (int32 c = 0; c < GMatchLogNumCols; ++c)
	{
		if (c > 0) Md += TEXT(" | ");
		Md += MdLogField(GMatchLogHeaders[c]);
	}
	Md += TEXT(" |\r\n|");
	for (int32 c = 0; c < GMatchLogNumCols; ++c) Md += TEXT(" --- |");
	Md += TEXT("\r\n");
	for (const TArray<FString>& Row : MatchLogRows)
	{
		Md += TEXT("| ");
		for (int32 c = 0; c < GMatchLogNumCols; ++c)
		{
			if (c > 0) Md += TEXT(" | ");
			Md += MdLogField(Row.IsValidIndex(c) ? Row[c] : FString());
		}
		Md += TEXT(" |\r\n");
	}
	FFileHelper::SaveStringToFile(Md, *MatchLogMdPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}

void AMutinyGameMode::AppendLogRow(const FString& Team, const FString& Actor, const FString& Action, const FString& Param,
	int32 EnemyDmg, int32 EnemyKills, int32 FriendlyDmg, int32 FriendlyKills, int32 TerrainRemoved, const FString& Effect)
{
	TArray<FString> Row;
	Row.Reserve(GMatchLogNumCols);
	Row.Add(FString::FromInt(MatchLogNextIndex++));
	Row.Add(FString::FromInt(Sim.TurnNumber));
	Row.Add(Team);
	Row.Add(Actor);
	Row.Add(Action);
	Row.Add(Param);
	Row.Add(FString::FromInt(EnemyDmg));
	Row.Add(FString::FromInt(EnemyKills));
	Row.Add(FString::FromInt(FriendlyDmg));
	Row.Add(FString::FromInt(FriendlyKills));
	Row.Add(FString::FromInt(TerrainRemoved));
	Row.Add(Effect);
	Row.Add(FString::FromInt(FMath::CeilToInt(Sim.TeamHp(ETeam::Red))));
	Row.Add(FString::FromInt(FMath::CeilToInt(Sim.TeamHp(ETeam::Blue))));
	MatchLogRows.Add(MoveTemp(Row));
	FlushMatchLog();
	UE_LOG(LogTemp, Display, TEXT("[MatchLog] row %d | %s | %s | %s | %s"), MatchLogRows.Num(), *Actor, *Action, *Param, *Effect);
}

void AMutinyGameMode::BeginLogAction(ETeam Team, const FString& Actor, const FString& Action, const FString& Param)
{
	const ETeam Enemy = Team == ETeam::Red ? ETeam::Blue : ETeam::Red;
	bLogPending = true;
	LogTeam = Team;
	LogActor = Actor;
	LogAction = Action;
	LogParam = Param;
	LogEnemyHp = Sim.TeamHp(Enemy);
	LogFriendlyHp = Sim.TeamHp(Team);
	LogEnemyAlive = Sim.NumAlive(Enemy);
	LogFriendlyAlive = Sim.NumAlive(Team);
	LogSolid = CountTerrainSolid();
}

void AMutinyGameMode::AddLogParam(const FString& Extra)
{
	if (Extra.IsEmpty()) return;
	if (LogParam.IsEmpty()) LogParam = Extra;
	else LogParam += TEXT("; ") + Extra;
}

void AMutinyGameMode::CommitLogAction()
{
	if (!bLogPending) return;
	bLogPending = false;
	const ETeam Enemy = LogTeam == ETeam::Red ? ETeam::Blue : ETeam::Red;
	const int32 EnemyDmg = FMath::Max(0, FMath::RoundToInt(LogEnemyHp - Sim.TeamHp(Enemy)));
	const int32 FriendlyDmg = FMath::Max(0, FMath::RoundToInt(LogFriendlyHp - Sim.TeamHp(LogTeam)));
	const int32 EnemyKills = FMath::Max(0, LogEnemyAlive - Sim.NumAlive(Enemy));
	const int32 FriendlyKills = FMath::Max(0, LogFriendlyAlive - Sim.NumAlive(LogTeam));
	const int32 TerrainRemoved = FMath::Max(0, LogSolid - CountTerrainSolid());
	TArray<FString> Parts;
	if (EnemyDmg > 0) Parts.Add(FString::Printf(TEXT("对敌方造成 %d 伤害"), EnemyDmg));
	if (EnemyKills > 0) Parts.Add(FString::Printf(TEXT("击倒敌方 %d 人"), EnemyKills));
	if (FriendlyDmg > 0) Parts.Add(FString::Printf(TEXT("误伤己方 %d"), FriendlyDmg));
	if (FriendlyKills > 0) Parts.Add(FString::Printf(TEXT("己方阵亡 %d 人"), FriendlyKills));
	if (TerrainRemoved > 0) Parts.Add(FString::Printf(TEXT("破坏地形 %d 格"), TerrainRemoved));
	const FString Effect = Parts.Num() > 0 ? FString::Join(Parts, TEXT("，")) : FString(TEXT("无直接命中"));
	AppendLogRow(TeamName(LogTeam), LogActor, LogAction, LogParam, EnemyDmg, EnemyKills, FriendlyDmg, FriendlyKills, TerrainRemoved, Effect);
	LogParam.Reset();
}

void AMutinyGameMode::LogDirectAction(ETeam Team, const FString& Actor, const FString& Action, const FString& Param, const FString& Effect)
{
	AppendLogRow(TeamName(Team), Actor, Action, Param, 0, 0, 0, 0, 0, Effect);
}

FString AMutinyGameMode::ActorLogName(const FPirate& P) const
{
	if (CurrentTurn.bAI) return PirateDisplayName(P);
	FString RoleText;
	if (P.bCaptain) RoleText = TEXT("队长");
	else
	{
		int32 CrewNumber = 1;
		for (const FPirate& Q : Sim.Pirates)
		{
			if (Q.Team != P.Team || Q.bCaptain) continue;
			if (Q.Id == P.Id) break;
			++CrewNumber;
		}
		RoleText = FString::Printf(TEXT("船员#%d"), CrewNumber);
	}
	return SlotDisplayName(CurrentTurn) + TEXT(" · ") + RoleText;
}

// ---------------------------------------------------------------------------
// Post-game review: stats summary, history records, CSV / Markdown export
// ---------------------------------------------------------------------------

namespace
{
	struct FHistoryDef { const TCHAR* Key; const TCHAR* Label; };
	const FHistoryDef GHistoryDefs[] = {
		{ TEXT("MaxSingleHit"), TEXT("单次最高伤害") },
		{ TEXT("MaxDamage"), TEXT("单局个人最高输出") },
		{ TEXT("MaxKills"), TEXT("单局个人最多击倒") },
		{ TEXT("BestAccuracy"), TEXT("单局最高命中率(≥4次出手)") },
		{ TEXT("LongestThrow"), TEXT("最远抛飞") },
		{ TEXT("MaxMultiKill"), TEXT("单发最多击倒") },
		{ TEXT("MaxTerrain"), TEXT("单局最多拆船") },
		{ TEXT("MaxFriendly"), TEXT("单局最大乌龙") },
		{ TEXT("Matches"), TEXT("已完赛局数") },
	};
	const int32 GNumHistoryDefs = static_cast<int32>(UE_ARRAY_COUNT(GHistoryDefs));

	FString HistoryValueText(const FString& Key, double Value)
	{
		if (Key == TEXT("BestAccuracy")) return FString::Printf(TEXT("%.0f%%"), Value);
		if (Key == TEXT("LongestThrow")) return FString::Printf(TEXT("%d px"), static_cast<int32>(FMath::RoundToInt(Value)));
		return FString::Printf(TEXT("%d"), static_cast<int32>(FMath::RoundToInt(Value)));
	}

	const TCHAR* PirateStatusText(bool bAlive, bool bDrowned)
	{
		if (bAlive) return TEXT("存活");
		return bDrowned ? TEXT("溺水") : TEXT("阵亡");
	}
}

void AMutinyGameMode::ActionSetReviewPage(int32 Page)
{
	if (Screen != EAppScreen::RoundEnd && Screen != EAppScreen::MatchEnd) return;
	ReviewPage = FMath::Clamp(Page, 0, 3);
}

void AMutinyGameMode::ActionStepReviewPage(int32 Delta)
{
	if (Screen != EAppScreen::RoundEnd && Screen != EAppScreen::MatchEnd) return;
	ReviewPage = ((ReviewPage + Delta) % 4 + 4) % 4;
}

FString AMutinyGameMode::PirateRoleLabel(const FPirate& P) const
{
	if (P.bCaptain) return TEXT("队长");
	int32 CrewNumber = 1;
	for (const FPirate& Q : Sim.Pirates)
	{
		if (Q.Team != P.Team || Q.bCaptain) continue;
		if (Q.Id == P.Id) break;
		++CrewNumber;
	}
	return FString::Printf(TEXT("船员#%d"), CrewNumber);
}

FString AMutinyGameMode::PirateOwnerLabel(ETeam Team) const
{
	if (Mode == EGameModeType::PVP) return Team == ETeam::Red ? TEXT("玩家1") : TEXT("玩家2");
	if (Mode == EGameModeType::Solo)
	{
		if (IsRlSpectate()) return TEXT("RL AI");
		if (IsRlSolo()) return Team == RlAiTeam ? TEXT("RL AI") : TEXT("玩家");
		return Team == ETeam::Red ? TEXT("玩家") : TEXT("AI");
	}
	return Team == ETeam::Blue ? TEXT("AI") : TEXT("玩家");
}

FString AMutinyGameMode::RecordHolderName(int32 PirateId) const
{
	const FPirate* P = Sim.FindPirate(PirateId);
	if (!P) return TEXT("—");
	return FString::Printf(TEXT("%s · %s（%s）"), *TeamName(P->Team), *PirateRoleLabel(*P), *PirateOwnerLabel(P->Team));
}

void AMutinyGameMode::BuildMatchSummary()
{
	LastSummary = FMatchSummary();
	FMatchSummary& S = LastSummary;
	S.bValid = true;
	S.MapName = MapInfo(CurrentMap).Name;
	S.ModeName = Mode == EGameModeType::Solo ? TEXT("单人打AI") : (Mode == EGameModeType::Coop ? TEXT("双人合作打AI") : TEXT("红蓝热座对战"));
	S.TeamSize = CurrentTeamSize;
	S.Turns = Sim.TurnNumber;
	S.ElapsedSeconds = Sim.ElapsedTime;
	S.RealSeconds = BattleRealTime;
	S.WinnerTeam = RoundWinnerTeam;
	S.Records = Sim.Records;
	S.LogCsvShort = MatchLogCsvShort;
	S.SummaryCsvShort = SummaryCsvShort;

	for (const FPirate& P : Sim.Pirates)
	{
		const FPirateStats* St = Sim.FindStats(P.Id);
		if (!St) continue;
		FPirateSummary PS;
		PS.PirateId = P.Id;
		PS.Team = P.Team;
		PS.bCaptain = P.bCaptain;
		PS.TeamLabel = TeamName(P.Team);
		PS.RoleLabel = PirateRoleLabel(P);
		PS.OwnerLabel = PirateOwnerLabel(P.Team);
		PS.DisplayName = FString::Printf(TEXT("%s · %s [%s]"), *PS.TeamLabel, *PS.RoleLabel, *PS.OwnerLabel);
		PS.bAlive = P.bAlive;
		PS.bDrowned = St->bDrowned;
		PS.DeathTurn = St->DeathTurn;
		PS.AliveTurns = St->DeathTurn > 0 ? St->DeathTurn : Sim.TurnNumber;
		PS.HpLeft = P.bAlive ? P.Hp : 0.f;
		PS.DamageEnemy = St->DamageEnemy;
		PS.DamageFriendly = St->DamageFriendly;
		PS.Kills = St->Kills;
		PS.IndirectKills = St->IndirectKills;
		PS.Assists = St->Assists;
		PS.FriendlyKills = St->FriendlyKills;
		PS.FriendlyIndirectKills = St->FriendlyIndirectKills;
		PS.MaxSingleHit = St->MaxSingleHit;
		PS.HitsLanded = St->HitsLanded;
		PS.TakenEnemy = St->TakenEnemy;
		PS.TakenFriendly = St->TakenFriendly;
		PS.HitsTaken = St->HitsTaken;
		PS.KnockedCount = St->KnockedCount;
		PS.VoodooHits = St->VoodooHits;
		PS.SeagullHits = St->SeagullHits;
		PS.Shots = St->Shots;
		PS.ShotHits = St->ShotHits;
		PS.Accuracy = St->Accuracy();
		FMemory::Memcpy(PS.WeaponUses, St->WeaponUses, sizeof(PS.WeaponUses));
		FMemory::Memcpy(PS.WeaponHits, St->WeaponHits, sizeof(PS.WeaponHits));
		FMemory::Memcpy(PS.WeaponDamage, St->WeaponDamage, sizeof(PS.WeaponDamage));
		PS.ThrowSelfCount = St->ThrowSelfCount;
		PS.ThrowSelfDistance = St->ThrowSelfDistance;
		PS.ChestsOpened = St->ChestsOpened;
		PS.TerrainDestroyed = St->TerrainDestroyed;

		int32 TopUseW = -1, TopUseN = 0;
		int32 TopDmgW = -1;
		float TopDmgV = 0.f;
		TArray<int32> UsedWeapons;
		for (int32 w = 0; w < NumWeapons; ++w)
		{
			if (St->WeaponUses[w] > 0 || St->WeaponDamage[w] > 0.f) UsedWeapons.Add(w);
			if (St->WeaponUses[w] > TopUseN) { TopUseN = St->WeaponUses[w]; TopUseW = w; }
			if (St->WeaponDamage[w] > TopDmgV) { TopDmgV = St->WeaponDamage[w]; TopDmgW = w; }
		}
		UsedWeapons.Sort([St](int32 A, int32 B)
		{
			if (St->WeaponUses[A] != St->WeaponUses[B]) return St->WeaponUses[A] > St->WeaponUses[B];
			return St->WeaponDamage[A] > St->WeaponDamage[B];
		});
		for (int32 i = 0; i < UsedWeapons.Num() && i < 6; ++i)
		{
			const int32 w = UsedWeapons[i];
			PS.WeaponLines.Add(FString::Printf(TEXT("%s×%d 中%d 伤%d"), WeaponInfo(static_cast<EWeapon>(w)).Name, St->WeaponUses[w], St->WeaponHits[w], FMath::RoundToInt(St->WeaponDamage[w])));
		}
		if (UsedWeapons.Num() > 6) PS.WeaponLines.Add(TEXT("…"));
		PS.TopWeapon = TopUseW >= 0 ? FString(WeaponInfo(static_cast<EWeapon>(TopUseW)).Name) : FString(TEXT("—"));
		PS.TopDamageWeapon = TopDmgW >= 0 ? FString(WeaponInfo(static_cast<EWeapon>(TopDmgW)).Name) : FString(TEXT("—"));
		PS.Score = St->DamageEnemy + (St->Kills + St->IndirectKills) * 30.f + St->Assists * 10.f + St->TerrainDestroyed * 0.05f - St->DamageFriendly * 1.0f;
		S.Pirates.Add(MoveTemp(PS));
	}
	S.Pirates.Sort([](const FPirateSummary& A, const FPirateSummary& B)
	{
		if (A.Team != B.Team) return static_cast<int32>(A.Team) < static_cast<int32>(B.Team);
		if (A.bCaptain != B.bCaptain) return A.bCaptain;
		return A.PirateId < B.PirateId;
	});

	for (int32 t = 0; t < 2; ++t)
	{
		S.Teams[t] = FTeamSummary();
		S.Teams[t].Team = static_cast<ETeam>(t);
	}
	for (const FPirateSummary& P : S.Pirates)
	{
		FTeamSummary& T = S.Teams[static_cast<int32>(P.Team)];
		T.TotalCount++;
		if (P.bAlive) { T.AliveCount++; T.HpLeft += P.HpLeft; }
		T.DamageDealt += P.DamageEnemy;
		T.DamageTaken += P.TakenEnemy + P.TakenFriendly;
		T.FriendlyDamage += P.DamageFriendly;
		T.Kills += P.Kills;
		T.IndirectKills += P.IndirectKills;
		T.Assists += P.Assists;
		T.Shots += P.Shots;
		T.ShotHits += P.ShotHits;
		T.TerrainDestroyed += P.TerrainDestroyed;
		T.ChestsOpened += P.ChestsOpened;
		T.ThrowSelfCount += P.ThrowSelfCount;
		T.ThrowDistance += P.ThrowSelfDistance;
		for (int32 w = 0; w < NumWeapons; ++w)
		{
			T.WeaponUses[w] += P.WeaponUses[w];
			T.WeaponHits[w] += P.WeaponHits[w];
			T.WeaponDamage[w] += P.WeaponDamage[w];
		}
	}
	for (int32 t = 0; t < 2; ++t)
	{
		FTeamSummary& T = S.Teams[t];
		T.Accuracy = T.Shots > 0 ? static_cast<float>(T.ShotHits) / T.Shots : 0.f;
		T.AvgDamagePerTurn = S.Turns > 0 ? T.DamageDealt / S.Turns : 0.f;
		S.TotalShots += T.Shots;
		S.TotalHits += T.ShotHits;
		S.TotalDamage += T.DamageDealt;
		S.TotalTerrain += T.TerrainDestroyed;
	}
	for (int32 i = 0; i < S.Pirates.Num(); ++i)
	{
		FPirateSummary& P = S.Pirates[i];
		const float TeamDmg = S.Teams[static_cast<int32>(P.Team)].DamageDealt;
		P.DamageShare = TeamDmg > 0.f ? P.DamageEnemy / TeamDmg : 0.f;
	}

	// MVP and honour titles.
	int32 MvpIdx = -1;
	for (int32 i = 0; i < S.Pirates.Num(); ++i)
	{
		if (MvpIdx < 0 || S.Pirates[i].Score > S.Pirates[MvpIdx].Score) MvpIdx = i;
	}
	if (MvpIdx >= 0)
	{
		S.Pirates[MvpIdx].Titles.Insert(FString(TEXT("MVP")), 0);
		S.MvpName = S.Pirates[MvpIdx].DisplayName;
	}
	int32 BestDmgIdx = -1, BestKillIdx = -1, BestAccIdx = -1, BestTerrainIdx = -1, BestFriendlyIdx = -1, BestAliveIdx = -1, BestThrowIdx = -1;
	for (int32 i = 0; i < S.Pirates.Num(); ++i)
	{
		const FPirateSummary& P = S.Pirates[i];
		if (P.DamageEnemy > 0.f && (BestDmgIdx < 0 || P.DamageEnemy > S.Pirates[BestDmgIdx].DamageEnemy)) BestDmgIdx = i;
		if (P.TotalKills() > 0 && (BestKillIdx < 0 || P.TotalKills() > S.Pirates[BestKillIdx].TotalKills() || (P.TotalKills() == S.Pirates[BestKillIdx].TotalKills() && P.DamageEnemy > S.Pirates[BestKillIdx].DamageEnemy))) BestKillIdx = i;
		if (P.ShotHits > 0 && P.Shots >= 4 && (BestAccIdx < 0 || P.Accuracy > S.Pirates[BestAccIdx].Accuracy || (FMath::IsNearlyEqual(P.Accuracy, S.Pirates[BestAccIdx].Accuracy) && P.ShotHits > S.Pirates[BestAccIdx].ShotHits))) BestAccIdx = i;
		if (P.TerrainDestroyed > 0 && (BestTerrainIdx < 0 || P.TerrainDestroyed > S.Pirates[BestTerrainIdx].TerrainDestroyed)) BestTerrainIdx = i;
		if (P.DamageFriendly > 0.f && (BestFriendlyIdx < 0 || P.DamageFriendly > S.Pirates[BestFriendlyIdx].DamageFriendly)) BestFriendlyIdx = i;
		if (P.bAlive && (BestAliveIdx < 0 || P.HpLeft > S.Pirates[BestAliveIdx].HpLeft)) BestAliveIdx = i;
		if (P.ThrowSelfDistance > 0.f && (BestThrowIdx < 0 || P.ThrowSelfDistance > S.Pirates[BestThrowIdx].ThrowSelfDistance)) BestThrowIdx = i;
	}
	auto AddTitle = [&S](int32 Idx, const TCHAR* TitleName)
	{
		if (Idx >= 0) S.Pirates[Idx].Titles.Add(TitleName);
	};
	AddTitle(BestDmgIdx, TEXT("伤害王"));
	AddTitle(BestKillIdx, TEXT("击倒王"));
	AddTitle(BestAccIdx, TEXT("命中王"));
	AddTitle(BestTerrainIdx, TEXT("拆船王"));
	AddTitle(BestFriendlyIdx, TEXT("乌龙王"));
	AddTitle(BestAliveIdx, TEXT("常青树"));
	AddTitle(BestThrowIdx, TEXT("神抛手"));
	if (MvpIdx >= 0) S.MvpTitle = FString::Join(S.Pirates[MvpIdx].Titles, TEXT(" · "));

	// Key records for the overview page.
	auto AddRec = [&S](const TCHAR* Label, float Value, const FString& Display)
	{
		FRecordEntry E;
		E.Label = Label;
		E.Value = Value;
		E.Display = Display;
		S.RecordList.Add(E);
	};
	const FMatchRecords& R = S.Records;
	if (R.MaxSingleHit > 0.f)
	{
		AddRec(TEXT("单次最高伤害"), R.MaxSingleHit, FString::Printf(TEXT("%d（%s · %s）"), FMath::RoundToInt(R.MaxSingleHit), *RecordHolderName(R.MaxSingleHitPirate), WeaponInfo(R.MaxSingleHitWeapon).Name));
	}
	if (R.MaxFriendlyHit > 0.f)
	{
		AddRec(TEXT("单次最大乌龙"), R.MaxFriendlyHit, FString::Printf(TEXT("%d（%s）"), FMath::RoundToInt(R.MaxFriendlyHit), *RecordHolderName(R.MaxFriendlyHitPirate)));
	}
	if (R.MaxMultiKill >= 2)
	{
		AddRec(TEXT("单发多杀"), static_cast<float>(R.MaxMultiKill), FString::Printf(TEXT("%d 人（%s · %s）"), R.MaxMultiKill, *RecordHolderName(R.MaxMultiKillPirate), WeaponInfo(R.MaxMultiKillWeapon).Name));
	}
	if (R.FirstBloodPirate >= 0)
	{
		AddRec(TEXT("首杀"), 0.f, FString::Printf(TEXT("%s · %s"), *RecordHolderName(R.FirstBloodPirate), WeaponInfo(R.FirstBloodWeapon).Name));
	}
	if (R.FarthestHit > 0.f)
	{
		AddRec(TEXT("最远命中"), R.FarthestHit, FString::Printf(TEXT("%d px（%s · %s）"), FMath::RoundToInt(R.FarthestHit), *RecordHolderName(R.FarthestHitPirate), WeaponInfo(R.FarthestHitWeapon).Name));
	}
	if (R.LongestThrow > 0.f)
	{
		AddRec(TEXT("最远抛飞"), R.LongestThrow, FString::Printf(TEXT("%d px（%s）"), FMath::RoundToInt(R.LongestThrow), *RecordHolderName(R.LongestThrowPirate)));
	}

	ExportSummaryFiles();
}

void AMutinyGameMode::ExportSummaryFiles()
{
	if (!LastSummary.bValid || MatchLogCsvPath.IsEmpty()) return;
	const FMatchSummary& S = LastSummary;
	const FString Base = FPaths::GetBaseFilename(MatchLogCsvPath);
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("ReplayLogs");
	IFileManager::Get().MakeDirectory(*Dir, true);

	const FString PiratePath = Dir / (Base + TEXT("_summary_pirates.csv"));
	const FString TeamPath = Dir / (Base + TEXT("_summary_team.csv"));
	const FString WeaponPath = Dir / (Base + TEXT("_summary_weapons.csv"));
	const FString MdPath = Dir / (Base + TEXT("_summary.md"));

	const FString ResultText = S.WinnerTeam == 0 ? FString(TEXT("红方胜利")) : (S.WinnerTeam == 1 ? FString(TEXT("蓝方胜利")) : FString(TEXT("平局")));
	TArray<FString> MetaLines;
	MetaLines.Add(FString::Printf(TEXT("时间: %s"), *FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S"))));
	MetaLines.Add(FString::Printf(TEXT("模式: %s"), *S.ModeName));
	MetaLines.Add(FString::Printf(TEXT("地图: %s"), *S.MapName));
	MetaLines.Add(FString::Printf(TEXT("每队人数: %d"), S.TeamSize));
	MetaLines.Add(FString::Printf(TEXT("结果: %s"), *ResultText));
	MetaLines.Add(FString::Printf(TEXT("总回合: %d  战斗用时: %d 秒  实际用时: %d 秒"), S.Turns, FMath::CeilToInt(S.ElapsedSeconds), FMath::CeilToInt(S.RealSeconds)));
	if (Mode == EGameModeType::PVP)
	{
		MetaLines.Add(FString::Printf(TEXT("对局: 第 %d/3 局  红 %d : %d 蓝"), PvPRoundIndex + 1, PvPWinRed, PvPWinBlue));
	}

	auto WriteCsv = [&MetaLines](const FString& Path, const TCHAR* Title, const TArray<FString>& Headers, const TArray<TArray<FString>>& Rows)
	{
		FString Out = FString::Printf(TEXT("# MutinyUE 赛后结算表 - %s\r\n"), Title);
		for (const FString& M : MetaLines) Out += FString::Printf(TEXT("# %s\r\n"), *M);
		for (int32 c = 0; c < Headers.Num(); ++c)
		{
			if (c > 0) Out += TEXT(",");
			Out += CsvLogField(Headers[c]);
		}
		Out += TEXT("\r\n");
		for (const TArray<FString>& Row : Rows)
		{
			for (int32 c = 0; c < Headers.Num(); ++c)
			{
				if (c > 0) Out += TEXT(",");
				Out += CsvLogField(Row.IsValidIndex(c) ? Row[c] : FString());
			}
			Out += TEXT("\r\n");
		}
		FFileHelper::SaveStringToFile(Out, *Path, FFileHelper::EEncodingOptions::ForceUTF8);
	};
	auto AppendMdTable = [](FString& Md, const FString& Title, const TArray<FString>& Headers, const TArray<TArray<FString>>& Rows)
	{
		Md += FString::Printf(TEXT("\r\n## %s\r\n\r\n| "), *Title);
		for (int32 c = 0; c < Headers.Num(); ++c)
		{
			if (c > 0) Md += TEXT(" | ");
			Md += MdLogField(Headers[c]);
		}
		Md += TEXT(" |\r\n|");
		for (int32 c = 0; c < Headers.Num(); ++c) Md += TEXT(" --- |");
		Md += TEXT("\r\n");
		for (const TArray<FString>& Row : Rows)
		{
			Md += TEXT("| ");
			for (int32 c = 0; c < Headers.Num(); ++c)
			{
				if (c > 0) Md += TEXT(" | ");
				Md += MdLogField(Row.IsValidIndex(c) ? Row[c] : FString());
			}
			Md += TEXT(" |\r\n");
		}
	};

	// ---- Pirate table ----
	const TArray<FString> PHeaders = {
		TEXT("队伍"), TEXT("归属"), TEXT("角色"), TEXT("状态"), TEXT("倒下回合"), TEXT("存活回合"), TEXT("剩余血量"),
		TEXT("对敌伤害"), TEXT("输出占比"), TEXT("直接击杀"), TEXT("间接击杀"), TEXT("助攻"), TEXT("误伤"), TEXT("承受伤害"),
		TEXT("受到敌伤"), TEXT("受到友伤"), TEXT("被击次数"), TEXT("被击飞次数"), TEXT("被巫毒"), TEXT("被海鸥炸"),
		TEXT("出手"), TEXT("命中"), TEXT("命中率"), TEXT("破坏地形"), TEXT("开箱"), TEXT("抛飞次数"), TEXT("抛飞距离"),
		TEXT("单次最高伤害"), TEXT("最常用武器"), TEXT("最高伤害武器"), TEXT("称号")
	};
	TArray<TArray<FString>> PRows;
	for (const FPirateSummary& P : S.Pirates)
	{
		TArray<FString> Row;
		Row.Add(P.TeamLabel);
		Row.Add(P.OwnerLabel);
		Row.Add(P.RoleLabel);
		Row.Add(PirateStatusText(P.bAlive, P.bDrowned));
		Row.Add(P.DeathTurn > 0 ? FString::FromInt(P.DeathTurn) : FString());
		Row.Add(FString::FromInt(P.AliveTurns));
		Row.Add(FString::FromInt(FMath::CeilToInt(P.HpLeft)));
		Row.Add(FString::FromInt(FMath::RoundToInt(P.DamageEnemy)));
		Row.Add(FString::Printf(TEXT("%.0f%%"), P.DamageShare * 100.f));
		Row.Add(FString::FromInt(P.Kills));
		Row.Add(FString::FromInt(P.IndirectKills));
		Row.Add(FString::FromInt(P.Assists));
		Row.Add(FString::FromInt(FMath::RoundToInt(P.DamageFriendly)));
		Row.Add(FString::FromInt(FMath::RoundToInt(P.TakenEnemy + P.TakenFriendly)));
		Row.Add(FString::FromInt(FMath::RoundToInt(P.TakenEnemy)));
		Row.Add(FString::FromInt(FMath::RoundToInt(P.TakenFriendly)));
		Row.Add(FString::FromInt(P.HitsTaken));
		Row.Add(FString::FromInt(P.KnockedCount));
		Row.Add(FString::FromInt(P.VoodooHits));
		Row.Add(FString::FromInt(P.SeagullHits));
		Row.Add(FString::FromInt(P.Shots));
		Row.Add(FString::FromInt(P.ShotHits));
		Row.Add(P.Shots > 0 ? FString::Printf(TEXT("%.1f%%"), P.Accuracy * 100.f) : FString(TEXT("—")));
		Row.Add(FString::FromInt(P.TerrainDestroyed));
		Row.Add(FString::FromInt(P.ChestsOpened));
		Row.Add(FString::FromInt(P.ThrowSelfCount));
		Row.Add(FString::FromInt(FMath::RoundToInt(P.ThrowSelfDistance)));
		Row.Add(FString::FromInt(FMath::RoundToInt(P.MaxSingleHit)));
		Row.Add(P.TopWeapon);
		Row.Add(P.TopDamageWeapon);
		Row.Add(FString::Join(P.Titles, TEXT(" ")));
		PRows.Add(MoveTemp(Row));
	}
	WriteCsv(PiratePath, TEXT("每名海盗"), PHeaders, PRows);

	// ---- Team table ----
	const TArray<FString> THeaders = {
		TEXT("队伍"), TEXT("人数"), TEXT("存活"), TEXT("剩余总血量"), TEXT("总伤害"), TEXT("平均每回合伤害"), TEXT("总承伤"), TEXT("误伤"),
		TEXT("直接击杀"), TEXT("间接击杀"), TEXT("助攻"), TEXT("出手"), TEXT("命中"), TEXT("命中率"),
		TEXT("破坏地形"), TEXT("开箱"), TEXT("抛飞次数"), TEXT("抛飞距离")
	};
	TArray<TArray<FString>> TRows;
	for (int32 t = 0; t < 2; ++t)
	{
		const FTeamSummary& T = S.Teams[t];
		TArray<FString> Row;
		Row.Add(TeamName(static_cast<ETeam>(t)));
		Row.Add(FString::FromInt(T.TotalCount));
		Row.Add(FString::FromInt(T.AliveCount));
		Row.Add(FString::FromInt(FMath::CeilToInt(T.HpLeft)));
		Row.Add(FString::FromInt(FMath::RoundToInt(T.DamageDealt)));
		Row.Add(FString::Printf(TEXT("%.1f"), T.AvgDamagePerTurn));
		Row.Add(FString::FromInt(FMath::RoundToInt(T.DamageTaken)));
		Row.Add(FString::FromInt(FMath::RoundToInt(T.FriendlyDamage)));
		Row.Add(FString::FromInt(T.Kills));
		Row.Add(FString::FromInt(T.IndirectKills));
		Row.Add(FString::FromInt(T.Assists));
		Row.Add(FString::FromInt(T.Shots));
		Row.Add(FString::FromInt(T.ShotHits));
		Row.Add(T.Shots > 0 ? FString::Printf(TEXT("%.1f%%"), T.Accuracy * 100.f) : FString(TEXT("—")));
		Row.Add(FString::FromInt(T.TerrainDestroyed));
		Row.Add(FString::FromInt(T.ChestsOpened));
		Row.Add(FString::FromInt(T.ThrowSelfCount));
		Row.Add(FString::FromInt(FMath::RoundToInt(T.ThrowDistance)));
		TRows.Add(MoveTemp(Row));
	}
	WriteCsv(TeamPath, TEXT("队伍汇总"), THeaders, TRows);

	// ---- Weapon table ----
	const TArray<FString> WHeaders = { TEXT("队伍"), TEXT("海盗"), TEXT("武器"), TEXT("使用次数"), TEXT("命中次数"), TEXT("命中率"), TEXT("对敌伤害") };
	TArray<TArray<FString>> WRows;
	for (const FPirateSummary& P : S.Pirates)
	{
		for (int32 w = 0; w < NumWeapons; ++w)
		{
			if (P.WeaponUses[w] <= 0 && P.WeaponDamage[w] <= 0.f) continue;
			TArray<FString> Row;
			Row.Add(P.TeamLabel);
			Row.Add(P.RoleLabel + TEXT(" [") + P.OwnerLabel + TEXT("]"));
			Row.Add(WeaponInfo(static_cast<EWeapon>(w)).Name);
			Row.Add(FString::FromInt(P.WeaponUses[w]));
			Row.Add(FString::FromInt(P.WeaponHits[w]));
			Row.Add(P.WeaponUses[w] > 0 ? FString::Printf(TEXT("%.1f%%"), 100.f * P.WeaponHits[w] / P.WeaponUses[w]) : FString(TEXT("—")));
			Row.Add(FString::FromInt(FMath::RoundToInt(P.WeaponDamage[w])));
			WRows.Add(MoveTemp(Row));
		}
	}
	for (int32 t = 0; t < 2; ++t)
	{
		const FTeamSummary& T = S.Teams[t];
		for (int32 w = 0; w < NumWeapons; ++w)
		{
			if (T.WeaponUses[w] <= 0 && T.WeaponDamage[w] <= 0.f) continue;
			TArray<FString> Row;
			Row.Add(TeamName(static_cast<ETeam>(t)));
			Row.Add(TEXT("全队合计"));
			Row.Add(WeaponInfo(static_cast<EWeapon>(w)).Name);
			Row.Add(FString::FromInt(T.WeaponUses[w]));
			Row.Add(FString::FromInt(T.WeaponHits[w]));
			Row.Add(T.WeaponUses[w] > 0 ? FString::Printf(TEXT("%.1f%%"), 100.f * T.WeaponHits[w] / T.WeaponUses[w]) : FString(TEXT("—")));
			Row.Add(FString::FromInt(FMath::RoundToInt(T.WeaponDamage[w])));
			WRows.Add(MoveTemp(Row));
		}
	}
	WriteCsv(WeaponPath, TEXT("武器明细"), WHeaders, WRows);

	// ---- Combined Markdown ----
	FString Md;
	Md += TEXT("# MutinyUE 赛后结算统计\r\n\r\n");
	for (const FString& M : MetaLines) Md += FString::Printf(TEXT("- %s\r\n"), *M);
	if (!MatchLogCsvShort.IsEmpty()) Md += FString::Printf(TEXT("- 复盘日志: Saved/%s\r\n"), *MatchLogCsvShort);

	{
		const TArray<FString> Ch = { TEXT("指标"), TEXT("红方"), TEXT("蓝方") };
		TArray<TArray<FString>> Cr;
		const FTeamSummary& A = S.Teams[0];
		const FTeamSummary& B = S.Teams[1];
		auto AddRow = [&Cr](const TCHAR* K, const FString& VA, const FString& VB)
		{
			TArray<FString> Row; Row.Add(K); Row.Add(VA); Row.Add(VB); Cr.Add(MoveTemp(Row));
		};
		AddRow(TEXT("存活人数"), FString::Printf(TEXT("%d/%d"), A.AliveCount, A.TotalCount), FString::Printf(TEXT("%d/%d"), B.AliveCount, B.TotalCount));
		AddRow(TEXT("剩余总血量"), FString::FromInt(FMath::CeilToInt(A.HpLeft)), FString::FromInt(FMath::CeilToInt(B.HpLeft)));
		AddRow(TEXT("总伤害"), FString::FromInt(FMath::RoundToInt(A.DamageDealt)), FString::FromInt(FMath::RoundToInt(B.DamageDealt)));
		AddRow(TEXT("平均每回合伤害"), FString::Printf(TEXT("%.1f"), A.AvgDamagePerTurn), FString::Printf(TEXT("%.1f"), B.AvgDamagePerTurn));
		AddRow(TEXT("总承伤"), FString::FromInt(FMath::RoundToInt(A.DamageTaken)), FString::FromInt(FMath::RoundToInt(B.DamageTaken)));
		AddRow(TEXT("误伤"), FString::FromInt(FMath::RoundToInt(A.FriendlyDamage)), FString::FromInt(FMath::RoundToInt(B.FriendlyDamage)));
		AddRow(TEXT("直接击杀"), FString::FromInt(A.Kills), FString::FromInt(B.Kills));
		AddRow(TEXT("间接击杀"), FString::FromInt(A.IndirectKills), FString::FromInt(B.IndirectKills));
		AddRow(TEXT("助攻"), FString::FromInt(A.Assists), FString::FromInt(B.Assists));
		AddRow(TEXT("出手"), FString::FromInt(A.Shots), FString::FromInt(B.Shots));
		AddRow(TEXT("命中"), FString::FromInt(A.ShotHits), FString::FromInt(B.ShotHits));
		AddRow(TEXT("命中率"), A.Shots > 0 ? FString::Printf(TEXT("%.1f%%"), A.Accuracy * 100.f) : FString(TEXT("—")), B.Shots > 0 ? FString::Printf(TEXT("%.1f%%"), B.Accuracy * 100.f) : FString(TEXT("—")));
		AddRow(TEXT("破坏地形"), FString::FromInt(A.TerrainDestroyed), FString::FromInt(B.TerrainDestroyed));
		AddRow(TEXT("开箱"), FString::FromInt(A.ChestsOpened), FString::FromInt(B.ChestsOpened));
		AddRow(TEXT("抛飞次数"), FString::FromInt(A.ThrowSelfCount), FString::FromInt(B.ThrowSelfCount));
		AddRow(TEXT("抛飞距离"), FString::FromInt(FMath::RoundToInt(A.ThrowDistance)), FString::FromInt(FMath::RoundToInt(B.ThrowDistance)));
		AppendMdTable(Md, TEXT("队伍对比"), Ch, Cr);
	}
	{
		TArray<TArray<FString>> Cr;
		for (const FRecordEntry& E : S.RecordList)
		{
			TArray<FString> Row; Row.Add(E.Label); Row.Add(E.Display); Cr.Add(MoveTemp(Row));
		}
		if (Cr.Num() > 0)
		{
			const TArray<FString> Ch = { TEXT("纪录"), TEXT("内容") };
			AppendMdTable(Md, TEXT("本局关键纪录"), Ch, Cr);
		}
	}
	{
		const TArray<FString> Ch = {
			TEXT("海盗"), TEXT("归属"), TEXT("状态"), TEXT("存活回合"), TEXT("对敌伤害"), TEXT("输出占比"), TEXT("直接击倒"), TEXT("间接击倒"), TEXT("助攻"),
			TEXT("误伤"), TEXT("承伤"), TEXT("出手"), TEXT("命中"), TEXT("命中率"), TEXT("拆船"), TEXT("开箱"), TEXT("抛飞"), TEXT("常用武器"), TEXT("称号")
		};
		for (int32 t = 0; t < 2; ++t)
		{
			TArray<TArray<FString>> Cr;
			for (const FPirateSummary& P : S.Pirates)
			{
				if (static_cast<int32>(P.Team) != t) continue;
				TArray<FString> Row;
				Row.Add(P.RoleLabel + TEXT(" [") + P.OwnerLabel + TEXT("]"));
				Row.Add(P.TeamLabel);
				FString Status = PirateStatusText(P.bAlive, P.bDrowned);
				if (!P.bAlive) Status += FString::Printf(TEXT(" 第%d回合"), P.DeathTurn);
				Row.Add(Status);
				Row.Add(FString::FromInt(P.AliveTurns));
				Row.Add(FString::FromInt(FMath::RoundToInt(P.DamageEnemy)));
				Row.Add(FString::Printf(TEXT("%.0f%%"), P.DamageShare * 100.f));
				Row.Add(FString::FromInt(P.Kills));
				Row.Add(FString::FromInt(P.IndirectKills));
				Row.Add(FString::FromInt(P.Assists));
				Row.Add(FString::FromInt(FMath::RoundToInt(P.DamageFriendly)));
				Row.Add(FString::FromInt(FMath::RoundToInt(P.TakenEnemy + P.TakenFriendly)));
				Row.Add(FString::FromInt(P.Shots));
				Row.Add(FString::FromInt(P.ShotHits));
				Row.Add(P.Shots > 0 ? FString::Printf(TEXT("%.0f%%"), P.Accuracy * 100.f) : FString(TEXT("—")));
				Row.Add(FString::FromInt(P.TerrainDestroyed));
				Row.Add(FString::FromInt(P.ChestsOpened));
				Row.Add(P.ThrowSelfCount > 0 ? FString::Printf(TEXT("%d 次 / %d px"), P.ThrowSelfCount, FMath::RoundToInt(P.ThrowSelfDistance)) : FString(TEXT("—")));
				Row.Add(P.TopWeapon + TEXT(" / ") + P.TopDamageWeapon);
				Row.Add(FString::Join(P.Titles, TEXT(" ")));
				Cr.Add(MoveTemp(Row));
			}
			AppendMdTable(Md, FString::Printf(TEXT("%s个人数据"), *TeamName(static_cast<ETeam>(t))), Ch, Cr);
		}
	}
	{
		const TArray<FString> Ch = {
			TEXT("武器"), TEXT("红方出手"), TEXT("红方命中"), TEXT("红方命中率"), TEXT("红方伤害"), TEXT("蓝方出手"), TEXT("蓝方命中"), TEXT("蓝方命中率"), TEXT("蓝方伤害"), TEXT("合计伤害")
		};
		TArray<TArray<FString>> Cr;
		for (int32 w = 0; w < NumWeapons; ++w)
		{
			const FTeamSummary& A = S.Teams[0];
			const FTeamSummary& B = S.Teams[1];
			if (A.WeaponUses[w] <= 0 && B.WeaponUses[w] <= 0 && A.WeaponDamage[w] <= 0.f && B.WeaponDamage[w] <= 0.f) continue;
			TArray<FString> Row;
			Row.Add(WeaponInfo(static_cast<EWeapon>(w)).Name);
			Row.Add(FString::FromInt(A.WeaponUses[w]));
			Row.Add(FString::FromInt(A.WeaponHits[w]));
			Row.Add(A.WeaponUses[w] > 0 ? FString::Printf(TEXT("%.0f%%"), 100.f * A.WeaponHits[w] / A.WeaponUses[w]) : FString(TEXT("—")));
			Row.Add(FString::FromInt(FMath::RoundToInt(A.WeaponDamage[w])));
			Row.Add(FString::FromInt(B.WeaponUses[w]));
			Row.Add(FString::FromInt(B.WeaponHits[w]));
			Row.Add(B.WeaponUses[w] > 0 ? FString::Printf(TEXT("%.0f%%"), 100.f * B.WeaponHits[w] / B.WeaponUses[w]) : FString(TEXT("—")));
			Row.Add(FString::FromInt(FMath::RoundToInt(B.WeaponDamage[w])));
			Row.Add(FString::FromInt(FMath::RoundToInt(A.WeaponDamage[w] + B.WeaponDamage[w])));
			Cr.Add(MoveTemp(Row));
		}
		if (Cr.Num() > 0) AppendMdTable(Md, TEXT("武器统计"), Ch, Cr);
	}
	{
		TArray<TArray<FString>> Cr;
		for (const FHistoryRecord& H : HistoryRecords)
		{
			TArray<FString> Row;
			Row.Add(H.Label);
			Row.Add(H.Value);
			Row.Add(H.Holder);
			Row.Add(H.Date);
			Row.Add(H.bNewThisRound ? TEXT("NEW") : FString());
			Cr.Add(MoveTemp(Row));
		}
		const TArray<FString> Ch = { TEXT("历史最佳项目"), TEXT("纪录"), TEXT("保持者"), TEXT("日期"), TEXT("新纪录") };
		AppendMdTable(Md, TEXT("历史最佳（本地）"), Ch, Cr);
	}
	FFileHelper::SaveStringToFile(Md, *MdPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	UE_LOG(LogTemp, Display, TEXT("[Review] summary exported: %s"), *PiratePath);
}

void AMutinyGameMode::LoadHistoryRecords()
{
	HistoryRecords.Reset();
	for (int32 i = 0; i < GNumHistoryDefs; ++i)
	{
		FHistoryRecord R;
		R.Key = GHistoryDefs[i].Key;
		R.Label = GHistoryDefs[i].Label;
		R.Value = TEXT("—");
		HistoryRecords.Add(R);
	}
	const FString Path = FPaths::ProjectSavedDir() / TEXT("Stats/Records.csv");
	FString Content;
	if (!FFileHelper::LoadFileToString(Content, *Path)) return;
	TArray<FString> Lines;
	Content.ParseIntoArrayLines(Lines);
	for (int32 i = 1; i < Lines.Num(); ++i)
	{
		TArray<FString> Cols;
		Lines[i].ParseIntoArray(Cols, TEXT(","), false);
		if (Cols.Num() < 4) continue;
		for (FHistoryRecord& R : HistoryRecords)
		{
			if (R.Key == Cols[0])
			{
				R.Num = FCString::Atod(*Cols[1]);
				R.Holder = Cols[2];
				R.Date = Cols[3];
				R.Value = HistoryValueText(R.Key, R.Num);
				break;
			}
		}
	}
}

void AMutinyGameMode::SaveHistoryRecords()
{
	const FString Path = FPaths::ProjectSavedDir() / TEXT("Stats/Records.csv");
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	FString Csv = TEXT("Key,Value,Holder,Date\r\n");
	for (const FHistoryRecord& R : HistoryRecords)
	{
		Csv += FString::Printf(TEXT("%s,%.4f,%s,%s\r\n"), *CsvLogField(R.Key), R.Num, *CsvLogField(R.Holder), *CsvLogField(R.Date));
	}
	FFileHelper::SaveStringToFile(Csv, *Path, FFileHelper::EEncodingOptions::ForceUTF8);
}

void AMutinyGameMode::UpdateHistoryRecords()
{
	if (!LastSummary.bValid) return;
	const FMatchSummary& S = LastSummary;
	for (FHistoryRecord& R : HistoryRecords) R.bNewThisRound = false;

	auto TrySet = [this](const TCHAR* Key, double Value, const FString& Holder)
	{
		if (Value <= 0.0) return;
		for (FHistoryRecord& R : HistoryRecords)
		{
			if (R.Key != Key) continue;
			if (Value > R.Num)
			{
				R.Num = Value;
				R.Value = HistoryValueText(R.Key, Value);
				R.Holder = Holder;
				R.Date = FDateTime::Now().ToString(TEXT("%Y-%m-%d"));
				R.bNewThisRound = true;
			}
			break;
		}
	};

	const FString MapSuffix = S.MapName;
	auto HolderOf = [&MapSuffix](const FPirateSummary* P) -> FString
	{
		if (!P) return TEXT("—");
		return FString::Printf(TEXT("%s · %s"), *P->DisplayName, *MapSuffix);
	};

	if (S.Records.MaxSingleHit > 0.f)
	{
		const FPirateSummary* HolderSummary = S.Pirates.FindByPredicate([&S](const FPirateSummary& P) { return P.PirateId == S.Records.MaxSingleHitPirate; });
		TrySet(TEXT("MaxSingleHit"), S.Records.MaxSingleHit, FString::Printf(TEXT("%s（%s）"), *HolderOf(HolderSummary), WeaponInfo(S.Records.MaxSingleHitWeapon).Name));
	}
	if (S.Records.LongestThrow > 0.f)
	{
		const FPirateSummary* HolderSummary = S.Pirates.FindByPredicate([&S](const FPirateSummary& P) { return P.PirateId == S.Records.LongestThrowPirate; });
		TrySet(TEXT("LongestThrow"), S.Records.LongestThrow, HolderOf(HolderSummary));
	}
	if (S.Records.MaxMultiKill >= 2)
	{
		const FPirateSummary* HolderSummary = S.Pirates.FindByPredicate([&S](const FPirateSummary& P) { return P.PirateId == S.Records.MaxMultiKillPirate; });
		TrySet(TEXT("MaxMultiKill"), static_cast<double>(S.Records.MaxMultiKill), FString::Printf(TEXT("%s（%s）"), *HolderOf(HolderSummary), WeaponInfo(S.Records.MaxMultiKillWeapon).Name));
	}

	const FPirateSummary* BestDmg = nullptr;
	const FPirateSummary* BestKill = nullptr;
	const FPirateSummary* BestAcc = nullptr;
	const FPirateSummary* BestTerrain = nullptr;
	const FPirateSummary* BestFriendly = nullptr;
	for (const FPirateSummary& P : S.Pirates)
	{
		if (P.DamageEnemy > 0.f && (!BestDmg || P.DamageEnemy > BestDmg->DamageEnemy)) BestDmg = &P;
		if (P.TotalKills() > 0 && (!BestKill || P.TotalKills() > BestKill->TotalKills())) BestKill = &P;
		if (P.ShotHits > 0 && P.Shots >= 4 && (!BestAcc || P.Accuracy > BestAcc->Accuracy)) BestAcc = &P;
		if (P.TerrainDestroyed > 0 && (!BestTerrain || P.TerrainDestroyed > BestTerrain->TerrainDestroyed)) BestTerrain = &P;
		if (P.DamageFriendly > 0.f && (!BestFriendly || P.DamageFriendly > BestFriendly->DamageFriendly)) BestFriendly = &P;
	}
	if (BestDmg) TrySet(TEXT("MaxDamage"), BestDmg->DamageEnemy, HolderOf(BestDmg));
	if (BestKill) TrySet(TEXT("MaxKills"), static_cast<double>(BestKill->TotalKills()), HolderOf(BestKill));
	if (BestAcc) TrySet(TEXT("BestAccuracy"), BestAcc->Accuracy * 100.0, HolderOf(BestAcc));
	if (BestTerrain) TrySet(TEXT("MaxTerrain"), static_cast<double>(BestTerrain->TerrainDestroyed), HolderOf(BestTerrain));
	if (BestFriendly) TrySet(TEXT("MaxFriendly"), BestFriendly->DamageFriendly, HolderOf(BestFriendly));

	for (FHistoryRecord& R : HistoryRecords)
	{
		if (R.Key == TEXT("Matches"))
		{
			R.Num += 1.0;
			R.Value = HistoryValueText(R.Key, R.Num);
			R.Holder = TEXT("—");
			R.Date = FDateTime::Now().ToString(TEXT("%Y-%m-%d"));
		}
	}
	SaveHistoryRecords();
}

void AMutinyGameMode::AccumulatePvP()
{
	if (!LastSummary.bValid) return;
	PvPTurns += LastSummary.Turns;
	PvPRealSeconds += LastSummary.RealSeconds;
	for (int32 t = 0; t < 2; ++t)
	{
		const FTeamSummary& Src = LastSummary.Teams[t];
		FTeamSummary& D = PvPCumulative[t];
		D.Team = static_cast<ETeam>(t);
		D.TotalCount += Src.TotalCount;
		D.AliveCount = Src.AliveCount;
		D.HpLeft = Src.HpLeft;
		D.DamageDealt += Src.DamageDealt;
		D.DamageTaken += Src.DamageTaken;
		D.FriendlyDamage += Src.FriendlyDamage;
		D.Kills += Src.Kills;
		D.IndirectKills += Src.IndirectKills;
		D.Assists += Src.Assists;
		D.Shots += Src.Shots;
		D.ShotHits += Src.ShotHits;
		D.Accuracy = D.Shots > 0 ? static_cast<float>(D.ShotHits) / D.Shots : 0.f;
		D.TerrainDestroyed += Src.TerrainDestroyed;
		D.ChestsOpened += Src.ChestsOpened;
		D.ThrowSelfCount += Src.ThrowSelfCount;
		D.ThrowDistance += Src.ThrowDistance;
		D.AvgDamagePerTurn = PvPTurns > 0 ? D.DamageDealt / PvPTurns : 0.f;
		for (int32 w = 0; w < NumWeapons; ++w)
		{
			D.WeaponUses[w] += Src.WeaponUses[w];
			D.WeaponHits[w] += Src.WeaponHits[w];
			D.WeaponDamage[w] += Src.WeaponDamage[w];
		}
	}
	for (const FRecordEntry& E : LastSummary.RecordList)
	{
		FRecordEntry* Existing = PvPRecordList.FindByPredicate([&E](const FRecordEntry& R) { return R.Label == E.Label; });
		if (!Existing)
		{
			PvPRecordList.Add(E);
			continue;
		}
		if (E.Label == TEXT("首杀") || E.Label == TEXT("本局无纪录")) continue;
		if (E.Value > Existing->Value) *Existing = E;
	}
}

void AMutinyGameMode::CaptureAIActionSnapshot(ETeam Team, int32 TargetId)
{
	AITeamSnap = Team;
	AIEnemySnap = Team == ETeam::Red ? ETeam::Blue : ETeam::Red;
	AISnapEnemyHp = Sim.TeamHp(AIEnemySnap);
	AISnapEnemyAlive = Sim.NumAlive(AIEnemySnap);
	AISnapFriendlyHp = Sim.TeamHp(AITeamSnap);
	AISnapFriendlyAlive = Sim.NumAlive(AITeamSnap);
	AISnapSolid = CountTerrainSolid();
	AITargetPirateId = TargetId;
	AISnapTargetPos = FVector2D::ZeroVector;
	if (const FPirate* T = Sim.FindPirate(TargetId)) AISnapTargetPos = T->Pos;
}

void AMutinyGameMode::BeginAIActionReport(int32 ActorId, EWeapon Weapon, bool bPlacementOnly)
{
	AIActionReport = FAIActionReport();
	AIActionReport.bValid = true;
	const FPirate* Actor = Sim.FindPirate(ActorId);
	AIActionReport.Team = Actor ? Actor->Team : CurrentTurn.Team;
	AIActionReport.Weapon = Weapon;
	AIActionReport.ActorId = ActorId;
	AIActionReport.ActorLabel = Actor ? PirateDisplayName(*Actor) : SlotDisplayName(CurrentTurn);
	AIActionReport.WeaponName = FString(WeaponInfo(Weapon).Name);
	AIActionReport.Effect = bPlacementOnly ? TEXT("正在布置...") : TEXT("正在结算...");
	AIActorId = ActorId;
	bAIPlacementOnly = bPlacementOnly;
	bAIActionPending = true;
	ShowBanner(AIActionReport.ActorLabel + TEXT(" 使用【") + AIActionReport.WeaponName + TEXT("】"), 2.4f);
}

void AMutinyGameMode::UpdateAIActionEffect(bool bFinal)
{
	if (!AIActionReport.bValid) return;
	if (AIActionReport.bReposition)
	{
		if (bFinal)
		{
			const FPirate* Moved = Sim.FindPirate(AIActionReport.ActorId);
			if (!Moved || !Moved->bAlive)
			{
				AIActionReport.Effect = TEXT("抛飞落点失败");
			}
			else
			{
				AIActionReport.Effect = FString::Printf(TEXT("沿抛物线抛飞 %.0f 距离，随后开火"), FVector2D::Distance(Moved->Pos, AISnapTargetPos));
			}
		}
		return;
	}
	const float EnemyDmg = FMath::Max(0.f, AISnapEnemyHp - Sim.TeamHp(AIEnemySnap));
	const float FriendlyDmg = FMath::Max(0.f, AISnapFriendlyHp - Sim.TeamHp(AITeamSnap));
	const int32 EnemyKilled = FMath::Max(0, AISnapEnemyAlive - Sim.NumAlive(AIEnemySnap));
	const int32 FriendlyKilled = FMath::Max(0, AISnapFriendlyAlive - Sim.NumAlive(AITeamSnap));
	TArray<FString> Parts;
	if (EnemyDmg >= 1.f) Parts.Add(FString::Printf(TEXT("对敌方造成 %d 伤害"), FMath::RoundToInt(EnemyDmg)));
	if (EnemyKilled > 0) Parts.Add(FString::Printf(TEXT("击倒敌方 %d 人"), EnemyKilled));
	if (FriendlyDmg >= 1.f) Parts.Add(FString::Printf(TEXT("误伤己方 %d"), FMath::RoundToInt(FriendlyDmg)));
	if (FriendlyKilled > 0) Parts.Add(FString::Printf(TEXT("己方阵亡 %d 人"), FriendlyKilled));
	if (AIActionReport.Weapon == EWeapon::Voodoo && AITargetPirateId >= 0)
	{
		if (const FPirate* T = Sim.FindPirate(AITargetPirateId))
		{
			if (FVector2D::Distance(T->Pos, AISnapTargetPos) > 24.f) Parts.Add(TEXT("击飞目标"));
		}
	}
	if (bFinal)
	{
		const int32 TerrainRemoved = FMath::Max(0, AISnapSolid - CountTerrainSolid());
		if (TerrainRemoved > 0) Parts.Add(FString::Printf(TEXT("破坏地形 %d 格"), TerrainRemoved));
	}
	if (bAIPlacementOnly)
	{
		if (Parts.Num() == 0)
		{
			AIActionReport.Effect = FString::Printf(TEXT("已布置【%s】"), *AIActionReport.WeaponName);
		}
		else
		{
			Parts.Insert(FString::Printf(TEXT("布置【%s】"), *AIActionReport.WeaponName), 0);
			AIActionReport.Effect = FString::Join(Parts, TEXT("，"));
		}
		return;
	}
	if (Parts.Num() == 0)
	{
		AIActionReport.Effect = bFinal ? TEXT("未命中目标") : TEXT("正在结算...");
	}
	else
	{
		AIActionReport.Effect = bFinal ? FString::Join(Parts, TEXT("，")) : (TEXT("结算中：") + FString::Join(Parts, TEXT("，")));
	}
}

void AMutinyGameMode::ActionOpenMode(EGameModeType InMode)
{
	Mode = InMode;
	Screen = EAppScreen::Setup;
	if (Mode == EGameModeType::PVP)
	{
		SetupTeamSize = FMath::Clamp(SetupTeamSize, 1, 3);
	}
	else
	{
		SetupTeamSize = FMath::Clamp(SetupTeamSize, 1, MapInfo(SetupMap).Capacity);
	}
	BannerTimer = 0.f;
}

void AMutinyGameMode::ActionBackToMenu()
{
	Screen = EAppScreen::MainMenu;
	BannerTimer = 0.f;
}

void AMutinyGameMode::ActionOpenHowTo()
{
	Screen = EAppScreen::HowTo;
}

void AMutinyGameMode::ActionSetupSelectMap(EMapId Map)
{
	if (Mode == EGameModeType::PVP) return;
	SetupMap = Map;
	SetupTeamSize = FMath::Clamp(SetupTeamSize, 1, MapInfo(SetupMap).Capacity);
}

void AMutinyGameMode::ActionSetupAdjustSize(int32 Delta)
{
	int32 MaxSize = Mode == EGameModeType::PVP ? 3 : MapInfo(SetupMap).Capacity;
	SetupTeamSize = FMath::Clamp(SetupTeamSize + Delta, 1, MaxSize);
}

void AMutinyGameMode::ActionSetupToggleTemp()
{
	if (Mode != EGameModeType::Solo) return;
	// 0 (argmax / 标准) -> 0.5 (中等随机) -> 1.0 (高随机) -> 0
	RlTemperature = RlTemperature < 0.25f ? 0.5f : (RlTemperature < 0.75f ? 1.0f : 0.f);
}

void AMutinyGameMode::ActionToggleRlSpeed()
{
	RlSpeedIndex = (RlSpeedIndex + 1) % 3;
	UE_LOG(LogTemp, Display, TEXT("RL spectate speed: %d (0=normal 1=fast 2=turbo)"), RlSpeedIndex);
}

void AMutinyGameMode::ActionSetupToggleAI()
{
	if (Mode != EGameModeType::Solo) return;
	// 规则 AI（蓝）→ RL 执蓝（你执红）→ RL 执红（你执蓝）→ 观战（RL 红 vs RL 蓝）→ 规则 AI …
	if (!bUseRlAI) { bUseRlAI = true; bRlSpectate = false; RlAiTeam = ETeam::Blue; }
	else if (bRlSpectate) { bUseRlAI = false; bRlSpectate = false; RlAiTeam = ETeam::Blue; }
	else if (RlAiTeam == ETeam::Blue) { RlAiTeam = ETeam::Red; }
	else { bRlSpectate = true; }
	if (bUseRlAI)
	{
		if (bRlSpectate) { EnsureRlPolicy(ETeam::Red); EnsureRlPolicy(ETeam::Blue); }
		else EnsureRlPolicy(RlAiTeam);
	}
}

void AMutinyGameMode::ActionSetupStart()
{
	RlSeriesRed = 0;
	RlSeriesBlue = 0;
	RlSeriesNextTimer = -1.f;
	if (Mode == EGameModeType::PVP)
	{
		StartPvPMatch();
	}
	else
	{
		StartRound(SetupMap, FMath::Clamp(SetupTeamSize, 1, MapInfo(SetupMap).Capacity));
	}
}

void AMutinyGameMode::ActionRoundEndRematch()
{
	if (Mode == EGameModeType::PVP) StartNextPvPRound();
	else StartRound(CurrentMap, CurrentTeamSize);
}

void AMutinyGameMode::ActionRoundEndNext()
{
	if (Mode == EGameModeType::PVP) StartNextPvPRound();
	else StartRound(CurrentMap, CurrentTeamSize);
}

void AMutinyGameMode::ActionMatchEndRematch()
{
	if (Mode == EGameModeType::PVP) StartPvPMatch();
	else StartRound(CurrentMap, CurrentTeamSize);
}

void AMutinyGameMode::ActionQuit()
{
	FPlatformMisc::RequestExit(false);
}

void AMutinyGameMode::StartPvPMatch()
{
	PvPMapOrder = { EMapId::Docks, EMapId::Archipelago, EMapId::Flagship };
	FRandomStream R(static_cast<int32>((FPlatformTime::Cycles64() & 0x7FFFFFFF) ^ 0x5A17));
	for (int32 i = PvPMapOrder.Num() - 1; i > 0; --i)
	{
		int32 j = R.RandRange(0, i);
		PvPMapOrder.Swap(i, j);
	}
	PvPWinRed = 0;
	PvPWinBlue = 0;
	PvPRoundIndex = 0;
	PvPCumulative[0] = FTeamSummary(); PvPCumulative[0].Team = ETeam::Red;
	PvPCumulative[1] = FTeamSummary(); PvPCumulative[1].Team = ETeam::Blue;
	PvPRecordList.Reset();
	PvPTurns = 0;
	PvPRealSeconds = 0.f;
	StartPvPRound();
}

void AMutinyGameMode::StartPvPRound()
{
	if (PvPRoundIndex >= PvPMapOrder.Num())
	{
		Screen = EAppScreen::MatchEnd;
		return;
	}
	EMapId Map = PvPMapOrder[PvPRoundIndex];
	int32 Size = FMath::Clamp(SetupTeamSize, 1, MapInfo(Map).Capacity);
	FRandomStream R(static_cast<int32>((FPlatformTime::Cycles64() & 0x7FFFFFFF) + PvPRoundIndex * 977));
	PvPFirstPlacerTeam = R.RandRange(0, 1) == 0 ? ETeam::Red : ETeam::Blue;
	PvPSecondPlacerTeam = PvPFirstPlacerTeam == ETeam::Red ? ETeam::Blue : ETeam::Red;
	StartRound(Map, Size);
}

void AMutinyGameMode::StartNextPvPRound()
{
	PvPRoundIndex++;
	StartPvPRound();
}

void AMutinyGameMode::StartRound(EMapId Map, int32 TeamSize)
{
	CurrentMap = Map;
	CurrentTeamSize = TeamSize;
	RoundSeedCounter++;
	Sim.InitMatch(Map, TeamSize, 1000 + RoundSeedCounter * 7919 + 17);
	InitTerrainTexture();
	InitMatchLog();

	Screen = EAppScreen::Placement;
	ScreenTime = 0.f;
	RoundWinnerTeam = -1;
	bRoundEndPending = false;
	RoundEndDelay = 0.f;
	BannerTimer = 0.f;

	CameraCenter = FVector2D(Sim.MapW * 0.5f, Sim.MapH * 0.5f);
	CameraTarget = CameraCenter;
	// Frame roughly the same amount of world on every map size as the camera zooms out.
	CameraUserZoom = FMath::Clamp(1920.f / FMath::Max(1920.f, static_cast<float>(Sim.MapW)) / 0.72f, 0.30f, 1.0f);
	bCameraManual = false;
	bWasResolving = false;

	AIActionReport = FAIActionReport();
	bAIActionPending = false;
	AIActorId = -1;
	AITargetPirateId = -1;
	AITurnActorId = -1;
	AITeamActorSlot[0] = 0;
	AITeamActorSlot[1] = 0;
	RlDecision = ERlDecision::SelectActor;
	RlActorId = -1;
	bRlActionDone = false;
	RlStepTimer = 0.f;
	bRlBananaPending = false;
	RlBananaActor = -1;

	SelectedPirateId = -1;
	SelectedWeapon = -1;
	bSelfThrowMode = false;
	bAwaitingVoodooTarget = false;
	VoodooTargetId = -1;
	bDragging = false;
	bSeagullDrawing = false;
	SeagullDrawPath.Reset();
	bAimPreviewValid = false;
	bThrowPreviewValid = false;
	bCannonPreviewValid = false;

	BuildPlacementSlots();
	PlacementSlotIndex = 0;
	CurrentPlacer = PlacementSlots.Num() > 0 ? PlacementSlots[0] : FTurnSlot();
	bPlaceCaptain = Sim.CanPlaceType(CurrentPlacer.Team, true);
	UpdatePlacementGhost();
	AITimer = CurrentPlacer.bAI ? 0.3f : 0.f;
	ShowBanner(TEXT("摆阵阶段：自由布置你的海盗"), 2.0f);
}

void AMutinyGameMode::BuildPlacementSlots()
{
	PlacementSlots.Reset();
	TArray<FTurnSlot> Pattern;
	if (Mode == EGameModeType::Solo)
	{
		// 红方先摆阵、先行动（与训练一致）；AI 可以执红也可以执蓝，观战模式下双方都是 AI。
		if (IsRlSpectate())
		{
			Pattern.Add({ ETeam::Red, -1, true });
			Pattern.Add({ ETeam::Blue, -1, true });
		}
		else if (IsRlSolo() && RlAiTeam == ETeam::Red)
		{
			Pattern.Add({ ETeam::Red, -1, true });
			Pattern.Add({ ETeam::Blue, 0, false });
		}
		else
		{
			Pattern.Add({ ETeam::Red, 0, false });
			Pattern.Add({ ETeam::Blue, -1, true });
		}
	}
	else if (Mode == EGameModeType::Coop)
	{
		Pattern.Add({ ETeam::Blue, -1, true });
		Pattern.Add({ ETeam::Red, 0, false });
		Pattern.Add({ ETeam::Blue, -1, true });
		Pattern.Add({ ETeam::Red, 1, false });
	}
	else
	{
		ETeam A = PvPFirstPlacerTeam;
		ETeam B = PvPSecondPlacerTeam;
		Pattern.Add({ A, A == ETeam::Red ? 0 : 1, false });
		Pattern.Add({ B, B == ETeam::Red ? 0 : 1, false });
	}
	int32 RedCount = 0, BlueCount = 0;
	int32 Idx = 0;
	int32 Guard = 0;
	while ((RedCount < CurrentTeamSize || BlueCount < CurrentTeamSize) && Guard++ < 200)
	{
		const FTurnSlot& Slot = Pattern[Idx % Pattern.Num()];
		Idx++;
		if (Slot.Team == ETeam::Red ? RedCount < CurrentTeamSize : BlueCount < CurrentTeamSize)
		{
			PlacementSlots.Add(Slot);
			if (Slot.Team == ETeam::Red) RedCount++; else BlueCount++;
		}
	}
}

void AMutinyGameMode::UpdatePlacementGhost()
{
	if (Screen != EAppScreen::Placement || CurrentPlacer.bAI)
	{
		bPlacementGhostValid = false;
		return;
	}
	FVector2D Pos;
	bool bOk = Sim.GetPlacementCandidate(CurrentPlacer.Team, MouseWorld, Pos);
	if (bOk && Sim.CanPlaceType(CurrentPlacer.Team, bPlaceCaptain))
	{
		PlacementGhostWorld = Pos;
		bPlacementGhostValid = true;
	}
	else
	{
		PlacementGhostWorld = MouseWorld;
		bPlacementGhostValid = false;
	}
}

void AMutinyGameMode::SetPlacementCaptain(bool bCaptain)
{
	if (Screen != EAppScreen::Placement || CurrentPlacer.bAI) return;
	if (Sim.CanPlaceType(CurrentPlacer.Team, bCaptain))
	{
		bPlaceCaptain = bCaptain;
		UpdatePlacementGhost();
	}
}

void AMutinyGameMode::HandlePlacementClick(const FVector2D& World)
{
	if (Screen != EAppScreen::Placement || CurrentPlacer.bAI) return;
	if (!Sim.CanPlaceType(CurrentPlacer.Team, bPlaceCaptain)) return;
	FVector2D Pos;
	if (!Sim.GetPlacementCandidate(CurrentPlacer.Team, World, Pos))
	{
		ShowBanner(TEXT("这里不能放置：请选择己方半场的可站立地面"), 1.4f);
		return;
	}
	const bool bWasCaptain = bPlaceCaptain;
	if (Sim.PlacePirate(CurrentPlacer.Team, bWasCaptain, Pos))
	{
		LogDirectAction(CurrentPlacer.Team, SlotDisplayName(CurrentPlacer) + TEXT(" · ") + (bWasCaptain ? TEXT("队长") : TEXT("船员")),
			FString::Printf(TEXT("摆阵：%s"), bWasCaptain ? TEXT("队长") : TEXT("船员")),
			FString::Printf(TEXT("(%.0f, %.0f)"), Pos.X, Pos.Y), TEXT("已放置"));
		AdvancePlacement();
	}
}

void AMutinyGameMode::AdvancePlacement()
{
	if (Sim.RemainingPlacements(ETeam::Red) == 0 && Sim.RemainingPlacements(ETeam::Blue) == 0)
	{
		BeginCombat();
		return;
	}
	PlacementSlotIndex++;
	int32 Guard = 0;
	while (PlacementSlotIndex < PlacementSlots.Num() && Guard++ < 100)
	{
		const FTurnSlot& Slot = PlacementSlots[PlacementSlotIndex];
		if (Sim.RemainingPlacements(Slot.Team) > 0) break;
		PlacementSlotIndex++;
	}
	if (PlacementSlotIndex >= PlacementSlots.Num())
	{
		BeginCombat();
		return;
	}
	CurrentPlacer = PlacementSlots[PlacementSlotIndex];
	bPlaceCaptain = Sim.CanPlaceType(CurrentPlacer.Team, true);
	AITimer = CurrentPlacer.bAI ? 0.22f : 0.f;
	bCameraManual = false;
	UpdatePlacementGhost();
}

void AMutinyGameMode::UpdatePlacement(float Dt)
{
	if (CurrentPlacer.bAI)
	{
		AITimer -= Dt;
		if (AITimer <= 0.f)
		{
			AITimer = 0.22f;
			if (IsRlSolo())
			{
				UpdateRlPlacement();
				return;
			}
			bool bCap = Sim.CanPlaceType(CurrentPlacer.Team, true);
			FVector2D Pos;
			auto LogAIPlacement = [this](bool bCapPlaced, const FVector2D& At)
			{
				LogDirectAction(CurrentPlacer.Team, SlotDisplayName(CurrentPlacer) + TEXT(" · ") + (bCapPlaced ? TEXT("队长") : TEXT("船员")),
					FString::Printf(TEXT("摆阵：%s"), bCapPlaced ? TEXT("队长") : TEXT("船员")),
					FString::Printf(TEXT("(%.0f, %.0f)"), At.X, At.Y), TEXT("已放置"));
			};
			if (Sim.ChooseAIPlacement(CurrentPlacer.Team, bCap, Pos) && Sim.PlacePirate(CurrentPlacer.Team, bCap, Pos))
			{
				LogAIPlacement(bCap, Pos);
				AdvancePlacement();
			}
			else
			{
				// Fallback: place anywhere valid.
				TArray<FVector2D> Spots;
				Sim.GetStandablePoints(CurrentPlacer.Team, Spots);
				bool bPlaced = false;
				for (const FVector2D& S : Spots)
				{
					if (Sim.PlacePirate(CurrentPlacer.Team, bCap, S)) { Pos = S; bPlaced = true; break; }
				}
				if (bPlaced) { LogAIPlacement(bCap, Pos); AdvancePlacement(); }
				else
				{
					bCap = !bCap;
					for (const FVector2D& S : Spots) { if (Sim.PlacePirate(CurrentPlacer.Team, bCap, S)) { Pos = S; bPlaced = true; break; } }
					if (bPlaced) { LogAIPlacement(bCap, Pos); AdvancePlacement(); }
					else BeginCombat();
				}
			}
		}
	}
	else
	{
		UpdatePlacementGhost();
	}
}

void AMutinyGameMode::BeginCombat()
{
	Sim.BeginBattle();
	Screen = EAppScreen::Battle;
	ScreenTime = 0.f;
	BattleRealTime = 0.f;
	RoundWinnerTeam = -1;
	bRoundEndPending = false;
	BuildBattleSlots();
	BattleSlotIndex = 0;
	StartBattleTurn();
}

void AMutinyGameMode::BuildBattleSlots()
{
	BattleSlots.Reset();
	if (Mode == EGameModeType::Solo)
	{
		if (IsRlSpectate())
		{
			BattleSlots.Add({ ETeam::Red, -1, true });
			BattleSlots.Add({ ETeam::Blue, -1, true });
		}
		else if (IsRlSolo() && RlAiTeam == ETeam::Red)
		{
			BattleSlots.Add({ ETeam::Red, -1, true });
			BattleSlots.Add({ ETeam::Blue, 0, false });
		}
		else
		{
			BattleSlots.Add({ ETeam::Red, 0, false });
			BattleSlots.Add({ ETeam::Blue, -1, true });
		}
	}
	else if (Mode == EGameModeType::Coop)
	{
		BattleSlots.Add({ ETeam::Blue, -1, true });
		BattleSlots.Add({ ETeam::Red, 0, false });
		BattleSlots.Add({ ETeam::Blue, -1, true });
		BattleSlots.Add({ ETeam::Red, 1, false });
	}
	else
	{
		ETeam First = PvPSecondPlacerTeam; // second placer acts first as compensation
		ETeam Second = PvPFirstPlacerTeam;
		BattleSlots.Add({ First, First == ETeam::Red ? 0 : 1, false });
		BattleSlots.Add({ Second, Second == ETeam::Red ? 0 : 1, false });
	}
}

void AMutinyGameMode::StartBattleTurn()
{
	if (BattleSlots.Num() == 0) return;
	CurrentTurn = BattleSlots[BattleSlotIndex % BattleSlots.Num()];
	Sim.SetCurrentTeam(CurrentTurn.Team);
	SelectedPirateId = -1;
	SelectedWeapon = -1;
	bSelfThrowMode = false;
	bAwaitingVoodooTarget = false;
	VoodooTargetId = -1;
	bDragging = false;
	bSeagullDrawing = false;
	SeagullDrawPath.Reset();
	bAimPreviewValid = false;
	bThrowPreviewValid = false;
	bCannonPreviewValid = false;
	bCameraManual = false;
	AITurnActorId = -1;
	AITimer = CurrentTurn.bAI ? 0.35f : 0.f;
	RlDecision = ERlDecision::SelectActor;
	RlActorId = -1;
	bRlActionDone = false;
	RlStepTimer = 0.35f;
	bRlBananaPending = false;
	RlBananaActor = -1;
	ShowBanner(SlotDisplayName(CurrentTurn) + TEXT(" 回合"), 1.8f);
}

void AMutinyGameMode::AdvanceBattleTurn()
{
	BattleSlotIndex = (BattleSlotIndex + 1) % BattleSlots.Num();
	Sim.TurnNumber++;
	StartBattleTurn();
}

void AMutinyGameMode::FinishBattleTurn()
{
	if (bRoundEndPending) return;
	if (Sim.NumAlive(ETeam::Red) == 0 || Sim.NumAlive(ETeam::Blue) == 0) return;
	Sim.DropTurnChest();
	Sim.ClearActionState();
	AdvanceBattleTurn();
}

void AMutinyGameMode::ResolveRoundEnd()
{
	bRoundEndPending = false;
	// Close any action still pending in the log, then record the round result.
	CommitLogAction();
	if (IsRlSpectate())
	{
		if (RoundWinnerTeam == 0) RlSeriesRed++;
		else if (RoundWinnerTeam == 1) RlSeriesBlue++;
		RlSeriesNextTimer = 3.0f; // 观战：结算展示 3 秒后自动开下一局
	}
	const FString WinnerText = RoundWinnerTeam == 0 ? TEXT("红方胜利") : (RoundWinnerTeam == 1 ? TEXT("蓝方胜利") : TEXT("平局"));
	AppendLogRow(TEXT("—"), TEXT("系统"), TEXT("回合结束"), FString::Printf(TEXT("%s · 共 %d 回合 · 用时 %d 秒"), MapInfo(CurrentMap).Name, Sim.TurnNumber, FMath::CeilToInt(Sim.ElapsedTime)),
		0, 0, 0, 0, 0, WinnerText);
	// Post-game review: build the stats summary, export tables, update all-time records.
	BuildMatchSummary();
	UpdateHistoryRecords();
	if (Mode == EGameModeType::PVP) AccumulatePvP();
	ReviewPage = 0;
	if (Mode == EGameModeType::PVP)
	{
		if (RoundWinnerTeam == 0) PvPWinRed++;
		else if (RoundWinnerTeam == 1) PvPWinBlue++;
		if (PvPWinRed >= 2 || PvPWinBlue >= 2 || PvPRoundIndex >= 2)
		{
			Screen = EAppScreen::MatchEnd;
		}
		else
		{
			Screen = EAppScreen::RoundEnd;
		}
	}
	else
	{
		Screen = EAppScreen::RoundEnd;
	}
	BannerTimer = 0.f;
}

// ---------------------------------------------------------------------------
// Battle update
// ---------------------------------------------------------------------------

void AMutinyGameMode::UpdateBattle(float Dt)
{
	BattleRealTime += Dt;
	Sim.Update(Dt);
	// When a new action starts resolving, hand the camera back to auto-follow so the
	// player can see the shot / explosion they just triggered.
	const bool bResolvingNow = Sim.IsResolving() || Sim.HasActiveSeagull() || Sim.HasActiveWave();
	if (bResolvingNow && !bWasResolving) bCameraManual = false;
	bWasResolving = bResolvingNow;
	if (bAIActionPending && CurrentTurn.bAI) UpdateAIActionEffect(false);

	if (bRoundEndPending)
	{
		RoundEndDelay -= Dt;
		if (RoundEndDelay <= 0.f) ResolveRoundEnd();
		return;
	}

	// Round over?
	int32 RedAlive = Sim.NumAlive(ETeam::Red);
	int32 BlueAlive = Sim.NumAlive(ETeam::Blue);
	if (RedAlive == 0 || BlueAlive == 0)
	{
		if (bAIActionPending)
		{
			UpdateAIActionEffect(true);
			bAIActionPending = false;
		}
		CommitLogAction();
		bRoundEndPending = true;
		RoundEndDelay = 0.75f;
		RoundWinnerTeam = (RedAlive == 0 && BlueAlive == 0) ? 2 : (RedAlive > 0 ? 0 : 1);
		bDragging = false;
		bSeagullDrawing = false;
		bAimPreviewValid = false;
		Sim.WindX = 0.f;
		return;
	}

	bool bEndsTurn = false;
	if (Sim.ConsumeResolution(bEndsTurn))
	{
		Sim.ResolvingActorId = -1;
		if (bAIActionPending)
		{
			UpdateAIActionEffect(true);
			bAIActionPending = false;
		}
		CommitLogAction();
		if (bEndsTurn)
		{
			SelectedPirateId = -1;
			SelectedWeapon = -1;
			bSelfThrowMode = false;
			bDragging = false;
			bSeagullDrawing = false;
			FinishBattleTurn();
		}
		else if (CurrentTurn.bAI)
		{
			// AI parabolic move finished; pause briefly, then the same actor picks a weapon.
			const FPirate* Actor = Sim.FindPirate(IsRlSolo() ? RlActorId : AITurnActorId);
			if (!Actor || !Actor->bAlive)
			{
				Sim.ClearActionState();
				FinishBattleTurn();
				return;
			}
			AITimer = 0.15f;
			if (IsRlSolo())
			{
				RlDecision = ERlDecision::Weapon;
				RlStepTimer = 0.15f;
			}
		}
		else
		{
			// Self throw finished; the same pirate may still use one weapon.
			bSelfThrowMode = false;
			bDragging = false;
			const FPirate* Actor = Sim.FindPirate(SelectedPirateId);
			if (!Actor || !Actor->bAlive)
			{
				SelectedPirateId = -1;
				SelectedWeapon = -1;
				FinishBattleTurn();
				return;
			}
		}
	}

	// Parachute wind steering.
	Sim.WindX = 0.f;
	for (const FProjectile& Pr : Sim.Projectiles)
	{
		if (Pr.bDead || Pr.Kind != EWeapon::Parachute) continue;
		if (CurrentTurn.bAI)
		{
			float Diff = AIWindTargetX - Pr.Pos.X;
			Sim.WindX = FMath::Clamp(Diff / 140.f, -1.f, 1.f) * 170.f;
		}
		else
		{
			float Diff = MouseWorld.X - Pr.Pos.X;
			Sim.WindX = FMath::Clamp(Diff / 160.f, -1.f, 1.f) * 170.f;
		}
		break;
	}

	if (CurrentTurn.bAI)
	{
		if (IsRlSolo())
		{
			UpdateRlAI(Dt);
		}
		else
		{
			bool bBusy = Sim.IsBattleBusy() || Sim.HasActiveSeagull() || Sim.HasActiveBanana();
			if (!bBusy)
			{
				AITimer -= Dt;
				if (AITimer <= 0.f)
				{
					ExecuteAITurn();
				}
			}
		}
	}
	UpdateAimPreview();
}

bool AMutinyGameMode::CanHumanAct() const
{
	return Screen == EAppScreen::Battle && !CurrentTurn.bAI && !bRoundEndPending;
}

int32 AMutinyGameMode::GetCurrentHumanPlayerIndex() const
{
	return CurrentTurn.PlayerIndex;
}

void AMutinyGameMode::EndGoAction()
{
	if (!CanHumanAct()) return;
	if (Sim.IsBattleBusy() || Sim.HasActiveSeagull() || Sim.IsResolving()) return;
	if (Sim.IsPiecesMode())
	{
		Sim.FinishPieces();
		SelectedPirateId = -1;
		SelectedWeapon = -1;
		bSelfThrowMode = false;
		bDragging = false;
		return;
	}
	Sim.ClearActionState();
	SelectedPirateId = -1;
	SelectedWeapon = -1;
	bSelfThrowMode = false;
	bDragging = false;
	LogDirectAction(CurrentTurn.Team, SlotDisplayName(CurrentTurn), TEXT("结束回合"), TEXT(""), TEXT("未出招，直接结束回合"));
	FinishBattleTurn();
}

void AMutinyGameMode::ToggleSelfThrow()
{
	if (!CanHumanAct()) return;
	if (Sim.IsBattleBusy() || Sim.HasActiveSeagull() || Sim.IsResolving()) return;
	if (SelectedPirateId < 0)
	{
		// Hotkey convenience: auto-pick this team's acting pirate (captain first).
		int32 Pick = -1;
		for (const FPirate& P : Sim.Pirates)
		{
			if (!P.bAlive || P.Team != CurrentTurn.Team) continue;
			if (Pick < 0 || P.bCaptain) Pick = P.Id;
		}
		if (Pick < 0) return;
		SelectedPirateId = Pick;
	}
	const FPirate* Actor = Sim.FindPirate(SelectedPirateId);
	if (!Actor || !Actor->bAlive || Actor->Team != CurrentTurn.Team) return;
	if (Actor->bUsedThrowSelf)
	{
		ShowBanner(TEXT("本回合已经抛飞过了"), 1.3f);
		return;
	}
	SelectedWeapon = -1;
	bAwaitingVoodooTarget = false;
	VoodooTargetId = -1;
	bSelfThrowMode = !bSelfThrowMode;
	bDragging = false;
	bCameraManual = false;
	if (bSelfThrowMode) ShowBanner(TEXT("按住鼠标拖拽后松手：把自己沿抛物线抛出去（落地后可再开火）"), 2.0f);
}

void AMutinyGameMode::SelectWeapon(int32 WeaponIndex)
{
	if (!CanHumanAct()) return;
	if (WeaponIndex < 0 || WeaponIndex >= NumWeapons) return;
	if (Sim.IsBattleBusy() || Sim.HasActiveSeagull() || Sim.IsResolving() || Sim.IsPiecesMode()) return;
	if (SelectedPirateId < 0)
	{
		// Hotkey convenience: auto-pick this team's acting pirate (captain first).
		int32 Pick = -1;
		for (const FPirate& P : Sim.Pirates)
		{
			if (!P.bAlive || P.Team != CurrentTurn.Team) continue;
			if (Pick < 0 || P.bCaptain) Pick = P.Id;
		}
		if (Pick < 0) return;
		SelectedPirateId = Pick;
		bCameraManual = false;
	}
	FPirate* Actor = Sim.FindPirate(SelectedPirateId);
	if (!Actor || !Actor->bAlive || Actor->Team != CurrentTurn.Team) return;
	EWeapon W = static_cast<EWeapon>(WeaponIndex);
	int32 Wi = WeaponIndex;
	if (Actor->Ammo[Wi] == 0)
	{
		ShowBanner(TEXT("这种武器已经用完了"), 1.2f);
		return;
	}
	bCameraManual = false;
	if (W == EWeapon::Pieces)
	{
		if (Sim.StartPiecesWeapon(SelectedPirateId))
		{
			BeginLogAction(Actor->Team, ActorLogName(*Actor), WeaponInfo(W).Name, TEXT(""));
			SelectedWeapon = -1;
			bSelfThrowMode = false;
			bAwaitingVoodooTarget = false;
			VoodooTargetId = -1;
			bDragging = false;
			ShowBanner(TEXT("八枚金币：拖拽扔出 1 枚，可连续扔；点“完成投掷”结束回合"), 2.2f);
		}
		return;
	}
	if (WeaponInfo(W).bPlacement)
	{
		if (Sim.StartPlacementWeapon(SelectedPirateId, W))
		{
			BeginLogAction(Actor->Team, ActorLogName(*Actor), WeaponInfo(W).Name, TEXT(""));
			SelectedWeapon = -1;
			bSelfThrowMode = false;
			bAwaitingVoodooTarget = false;
			VoodooTargetId = -1;
			bDragging = false;
			ShowBanner(TEXT("点击地图放置，放完或点“完成”结束回合"), 1.8f);
		}
		return;
	}
	bSelfThrowMode = false;
	SelectedWeapon = Wi;
	bDragging = false;
	bAwaitingVoodooTarget = (W == EWeapon::Voodoo);
	VoodooTargetId = -1;
	if (W == EWeapon::Voodoo) ShowBanner(TEXT("先点击一名敌人锁定目标"), 1.6f);
	else if (W == EWeapon::Seagull) ShowBanner(TEXT("拖拽一条直线定航线，海鸥起飞后左键点击投弹"), 2.0f);
	else if (W == EWeapon::Cannon) ShowBanner(TEXT("点击己方海盗周围 240 范围内摆放船炮"), 2.0f);
	else if (W == EWeapon::Anchor) ShowBanner(TEXT("点击地图选择锚的落点"), 1.5f);
	else if (W == EWeapon::TidalWave) ShowBanner(TEXT("点击战场释放海啸"), 1.5f);
	else ShowBanner(TEXT("按住鼠标拖拽后松手发射（拖得越远力量越大）"), 1.8f);
}

void AMutinyGameMode::FinishPlacementsAction()
{
	if (!CanHumanAct()) return;
	if (Sim.IsPlacing()) Sim.FinishPlacement();
	else if (Sim.IsPiecesMode())
	{
		if (Sim.IsBattleBusy() || Sim.IsResolving()) return;
		Sim.FinishPieces();
		SelectedPirateId = -1;
		SelectedWeapon = -1;
		bDragging = false;
	}
}

void AMutinyGameMode::HandleWorldLeftDown(const FVector2D& World, const FVector2D& InViewSize)
{
	if (!CanHumanAct()) return;
	MouseWorld = World;

	if (Sim.IsPlacing())
	{
		if (Sim.PlacePropAt(World))
		{
			AddLogParam(FString::Printf(TEXT("(%d,%d)"), static_cast<int32>(FMath::RoundToInt(World.X)), static_cast<int32>(FMath::RoundToInt(World.Y))));
		}
		if (!Sim.IsPlacing())
		{
			SelectedPirateId = -1;
			SelectedWeapon = -1;
		}
		return;
	}
	if (Sim.IsCannonAiming())
	{
		FVector2D Muzzle = Sim.ComputeCannonMuzzle();
		FVector2D Dir = World - Muzzle;
		if (Dir.SizeSquared() > 16.f)
		{
			const int32 CannonActorId = Sim.AimingPirateId;
			const FVector2D CannonMuzzle = Muzzle;
			if (Sim.FireCannon(Dir))
			{
				if (const FPirate* CannonActor = Sim.FindPirate(CannonActorId))
				{
					const FVector2D Aim = Dir.GetSafeNormal();
					BeginLogAction(CannonActor->Team, ActorLogName(*CannonActor), TEXT("船炮"),
						FString::Printf(TEXT("炮口(%.0f,%.0f) 方向(%.2f,%.2f)"), CannonMuzzle.X, CannonMuzzle.Y, Aim.X, Aim.Y));
				}
			}
			SelectedWeapon = -1;
			bCannonPreviewValid = false;
			SelectedPirateId = -1;
		}
		return;
	}
	if (Sim.HasActiveSeagull())
	{
		if (Sim.DropSeagullBomb())
		{
			AddLogParam(FString::Printf(TEXT("投弹@(%d,%d)"), static_cast<int32>(FMath::RoundToInt(Sim.Seagull.Pos.X)), static_cast<int32>(FMath::RoundToInt(Sim.Seagull.Pos.Y))));
		}
		return;
	}
	if (Sim.HasActiveBanana(SelectedPirateId) && Sim.IsResolving())
	{
		Sim.DetonateBanana();
		return;
	}
	if (Sim.IsBattleBusy() || Sim.IsResolving()) return;

	// Clicking one of our pirates selects it, unless an aim mode is already active.
	// While aiming, pressing on the pirate itself must start the drag (slingshot), not reset the weapon.
	FPirate* Clicked = Sim.FindPirateAt(World, 14.f);
	const bool bHasActionMode = (SelectedWeapon >= 0) || bSelfThrowMode || bAwaitingVoodooTarget || Sim.IsPiecesMode();
	if (Clicked && Clicked->Team == CurrentTurn.Team && !bHasActionMode)
	{
		if (Clicked->Id == SelectedPirateId)
		{
			// Pressing the already selected pirate with no weapon chosen starts a cherry-bomb drag directly.
			SelectedWeapon = static_cast<int32>(EWeapon::Cherry);
			bDragging = true;
			DragStartWorld = World;
			DragCurrentWorld = World;
			ShowBanner(TEXT("按住拖拽后松手发射（默认樱桃炸弹）"), 1.5f);
			return;
		}
		SelectedPirateId = Clicked->Id;
		SelectedWeapon = -1;
		bSelfThrowMode = false;
		bAwaitingVoodooTarget = false;
		VoodooTargetId = -1;
		bDragging = false;
		bSeagullDrawing = false;
		bCameraManual = false;
		return;
	}
	if (SelectedPirateId < 0) return;
	FPirate* Actor = Sim.FindPirate(SelectedPirateId);
	if (!Actor || !Actor->bAlive || Actor->Team != CurrentTurn.Team) return;

	if (bAwaitingVoodooTarget)
	{
		if (Clicked && Clicked->bAlive && Clicked->Team != CurrentTurn.Team)
		{
			VoodooTargetId = Clicked->Id;
			bAwaitingVoodooTarget = false;
			ShowBanner(TEXT("目标已锁定：拖拽投掷巫毒娃娃"), 1.6f);
		}
		else
		{
			ShowBanner(TEXT("请点击一名敌方海盗作为巫毒目标"), 1.4f);
		}
		return;
	}

	if (Sim.IsPiecesMode())
	{
		bDragging = true;
		DragStartWorld = World;
		DragCurrentWorld = World;
		return;
	}
	if (bSelfThrowMode)
	{
		bDragging = true;
		DragStartWorld = World;
		DragCurrentWorld = World;
		return;
	}
	if (SelectedWeapon >= 0)
	{
		EWeapon W = static_cast<EWeapon>(SelectedWeapon);
		if (W == EWeapon::Anchor)
		{
			if (Sim.UseProjectileWeapon(Actor->Id, W, FVector2D::ZeroVector, World))
			{
				BeginLogAction(Actor->Team, ActorLogName(*Actor), WeaponInfo(W).Name, FString::Printf(TEXT("落点(%.0f,%.0f)"), World.X, World.Y));
				SelectedWeapon = -1;
				SelectedPirateId = -1;
			}
			return;
		}
		if (W == EWeapon::TidalWave)
		{
			if (Sim.UseTidalWave(Actor->Id))
			{
				BeginLogAction(Actor->Team, ActorLogName(*Actor), WeaponInfo(W).Name, TEXT("横扫全场"));
				SelectedWeapon = -1;
				SelectedPirateId = -1;
			}
			return;
		}
		if (W == EWeapon::Cannon)
		{
			if (FVector2D::Distance(World, Actor->Pos) > 245.f)
			{
				ShowBanner(TEXT("船炮必须摆放在海盗周围 240 范围内"), 1.4f);
				return;
			}
			if (Sim.PlaceCannon(Actor->Id, World))
			{
				SelectedWeapon = -1;
				ShowBanner(TEXT("移动鼠标瞄准，点击发射"), 1.5f);
			}
			return;
		}
		if (W == EWeapon::Seagull)
		{
			bSeagullDrawing = true;
			SeagullDrawPath.Reset();
			SeagullDrawPath.Add(Actor->Pos + FVector2D(0.f, -26.f));
			SeagullLastPoint = World;
			return;
		}
		if (WeaponInfo(W).bPlacement) return;
		if (W == EWeapon::Voodoo && VoodooTargetId < 0)
		{
			bAwaitingVoodooTarget = true;
			return;
		}
		bDragging = true;
		DragStartWorld = World;
		DragCurrentWorld = World;
		return;
	}
}

void AMutinyGameMode::HandleWorldLeftUp(const FVector2D& World, const FVector2D& InViewSize)
{
	MouseWorld = World;
	if (!CanHumanAct()) { bDragging = false; bSeagullDrawing = false; return; }

	if (bSeagullDrawing)
	{
		bSeagullDrawing = false;
		FPirate* Actor = Sim.FindPirate(SelectedPirateId);
		if (Actor && Actor->bAlive)
		{
			FVector2D Start = Actor->Pos + FVector2D(0.f, -26.f);
			FVector2D End = World;
			FVector2D Delta = End - Start;
			float Len = Delta.Size();
			if (Len < 40.f)
			{
				// A simple click flies a straight default-distance bombing line.
				End = Start + (Len > 5.f ? Delta * (520.f / Len) : FVector2D(520.f, -60.f));
			}
			TArray<FVector2D> Path;
			Path.Add(Start);
			Path.Add(End);
			if (Sim.LaunchSeagull(Actor->Id, Path, false))
			{
				BeginLogAction(Actor->Team, ActorLogName(*Actor), TEXT("海鸥"), FString::Printf(TEXT("航线(%.0f,%.0f)->(%.0f,%.0f)"), Start.X, Start.Y, End.X, End.Y));
				SelectedWeapon = -1;
				SelectedPirateId = -1;
				ShowBanner(TEXT("海鸥起飞：左键投弹（最多 3 枚）"), 1.6f);
			}
			SeagullDrawPath.Reset();
		}
		return;
	}

	if (!bDragging) return;
	DragCurrentWorld = World;
	bDragging = false;
	FVector2D DragVec = DragCurrentWorld - DragStartWorld;
	float Len = DragVec.Size();
	if (Len < 14.f)
	{
		// Too short: treat as cancel.
		return;
	}
	FPirate* Actor = Sim.FindPirate(SelectedPirateId);
	if (!Actor || !Actor->bAlive || Actor->Team != CurrentTurn.Team) return;

	if (Sim.IsPiecesMode())
	{
		FVector2D Vel = Sim.GetLaunchVelocity(*Actor, EWeapon::Pieces, DragVec);
		if (Sim.ThrowPiece(Vel))
		{
			AddLogParam(FString::Printf(TEXT("#%d v=(%.0f,%.0f)"), 8 - Sim.GetPiecesLeft(), Vel.X, Vel.Y));
			// Keep the thrower selected so the next coin can be thrown immediately.
			SelectedPirateId = Sim.IsPiecesMode() ? Sim.GetPiecesPirateId() : -1;
			SelectedWeapon = -1;
		}
		bAimPreviewValid = false;
		return;
	}

	if (bSelfThrowMode)
	{
		float T = FMath::Clamp((Len - 16.f) / 210.f, 0.f, 1.f);
		float Speed = FMath::Lerp(330.f, 980.f, T);
		FVector2D Vel = -DragVec.GetSafeNormal() * Speed;
		if (Sim.ThrowSelf(Actor->Id, Vel))
		{
			BeginLogAction(Actor->Team, ActorLogName(*Actor), TEXT("抛飞移动"), FString::Printf(TEXT("速度(%.0f,%.0f)"), Vel.X, Vel.Y));
			bSelfThrowMode = false;
			bThrowPreviewValid = false;
		}
		return;
	}

	if (SelectedWeapon >= 0)
	{
		EWeapon W = static_cast<EWeapon>(SelectedWeapon);
		FVector2D Vel = Sim.GetLaunchVelocity(*Actor, W, DragVec);
		FString Param = FString::Printf(TEXT("速度(%.0f,%.0f) 目标(%.0f,%.0f)"), Vel.X, Vel.Y, World.X, World.Y);
		if (W == EWeapon::Voodoo)
		{
			if (const FPirate* VT = Sim.FindPirate(VoodooTargetId))
			{
				Param += FString::Printf(TEXT(" 巫毒目标(%d,%d)"), static_cast<int32>(FMath::RoundToInt(VT->Pos.X)), static_cast<int32>(FMath::RoundToInt(VT->Pos.Y)));
			}
		}
		if (Sim.UseProjectileWeapon(Actor->Id, W, Vel, World, VoodooTargetId))
		{
			BeginLogAction(Actor->Team, ActorLogName(*Actor), WeaponInfo(W).Name, Param);
			SelectedWeapon = -1;
			VoodooTargetId = -1;
			SelectedPirateId = -1;
		}
		bAimPreviewValid = false;
	}
}

void AMutinyGameMode::HandleWorldRightClick()
{
	if (Screen != EAppScreen::Battle) return;
	if (Sim.IsPiecesMode() && !bDragging)
	{
		if (!Sim.IsResolving())
		{
			Sim.FinishPieces();
			SelectedPirateId = -1;
			SelectedWeapon = -1;
		}
		return;
	}
	if (Sim.IsCannonAiming())
	{
		Sim.CancelCannon();
		bCannonPreviewValid = false;
		ShowBanner(TEXT("已取消船炮"), 1.0f);
		return;
	}
	if (bDragging || bSeagullDrawing)
	{
		bDragging = false;
		bSeagullDrawing = false;
		SeagullDrawPath.Reset();
		return;
	}
	SelectedWeapon = -1;
	bSelfThrowMode = false;
	bAwaitingVoodooTarget = false;
	VoodooTargetId = -1;
	bAimPreviewValid = false;
	bThrowPreviewValid = false;
}

void AMutinyGameMode::OnMouseMove(FVector2D Local, const FVector2D& InViewSize)
{
	MouseLocal = Local;
	ViewSize = InViewSize;
	MouseWorld = ScreenToWorld(Local, InViewSize);
	if (Screen == EAppScreen::Battle)
	{
		if (bDragging) DragCurrentWorld = MouseWorld;
		if (bSeagullDrawing)
		{
			SeagullLastPoint = MouseWorld;
		}
	}
	else if (Screen == EAppScreen::Placement)
	{
		UpdatePlacementGhost();
	}
}

void AMutinyGameMode::OnWheel(float Delta)
{
	CameraUserZoom = FMath::Clamp(CameraUserZoom * FMath::Pow(1.12f, Delta), 0.30f, 2.0f);
}

void AMutinyGameMode::PanCamera(const FVector2D& DeltaScreen, const FVector2D& InViewSize)
{
	float Zoom = GetZoom(InViewSize);
	if (Zoom <= 0.001f) return;
	CameraCenter -= DeltaScreen / Zoom;
	CameraTarget = CameraCenter;
	bCameraManual = true;
}

void AMutinyGameMode::CenterCameraOn(const FVector2D& World)
{
	CameraCenter = World;
	CameraTarget = World;
	bCameraManual = true;
}

void AMutinyGameMode::OnViewportSize(const FVector2D& Size)
{
	ViewSize = Size;
}

// ---------------------------------------------------------------------------
// Camera / coordinates
// ---------------------------------------------------------------------------

float AMutinyGameMode::GetZoom(const FVector2D& InViewSize) const
{
	float Base = (InViewSize.Y > 1.f ? InViewSize.Y : 900.f) / 1080.f;
	return FMath::Clamp(CameraUserZoom * Base * 1.08f, 0.32f, 2.6f);
}

FVector2D AMutinyGameMode::WorldToScreen(const FVector2D& World, const FVector2D& InViewSize) const
{
	float Zoom = GetZoom(InViewSize);
	return (World - CameraCenter) * Zoom + InViewSize * 0.5f;
}

FVector2D AMutinyGameMode::ScreenToWorld(const FVector2D& SD, const FVector2D& InViewSize) const
{
	float Zoom = GetZoom(InViewSize);
	if (Zoom <= 0.001f) return CameraCenter;
	return (SD - InViewSize * 0.5f) / Zoom + CameraCenter;
}

void AMutinyGameMode::UpdateCamera(float Dt)
{
	// Keep the camera still while aiming or drawing a seagull route so world
	// coordinates under the cursor stay stable until release.
	if (bDragging || bSeagullDrawing)
	{
		return;
	}
	const float Zoom = FMath::Max(0.001f, GetZoom(ViewSize));
	auto ClampToMap = [this, Zoom](FVector2D In) -> FVector2D
	{
		FVector2D HalfView = ViewSize * 0.5f / Zoom;
		if (Sim.MapW <= HalfView.X * 2.f) In.X = Sim.MapW * 0.5f;
		else In.X = FMath::Clamp(In.X, HalfView.X, Sim.MapW - HalfView.X);
		if (Sim.MapH <= HalfView.Y * 2.f) In.Y = Sim.MapH * 0.5f;
		else In.Y = FMath::Clamp(In.Y, HalfView.Y, Sim.MapH - HalfView.Y);
		return In;
	};

	// Edge-of-screen panning for the large maps.
	if (ViewSize.X > 1.f && ViewSize.Y > 1.f &&
		(Screen == EAppScreen::Placement || Screen == EAppScreen::Battle))
	{
		const float Edge = FMath::Clamp(FMath::Min(ViewSize.X, ViewSize.Y) * 0.045f, 24.f, 48.f);
		float PanX = (MouseLocal.X <= Edge) ? -1.f : ((MouseLocal.X >= ViewSize.X - Edge) ? 1.f : 0.f);
		float PanY = (MouseLocal.Y <= Edge) ? -1.f : ((MouseLocal.Y >= ViewSize.Y - Edge) ? 1.f : 0.f);
		if (PanX != 0.f || PanY != 0.f)
		{
			FVector2D Speed = FVector2D(760.f, 760.f) / Zoom;
			FVector2D Next = ClampToMap(CameraCenter + FVector2D(PanX, PanY) * Speed * Dt);
			CameraCenter = Next;
			CameraTarget = Next;
			bCameraManual = true;
			return;
		}
	}
	// Once the player pans / jumps with the minimap, keep their view instead of snapping back.
	if (bCameraManual)
	{
		CameraCenter = ClampToMap(CameraCenter);
		CameraTarget = CameraCenter;
		return;
	}
	FVector2D Target = CameraCenter;
	if (Screen == EAppScreen::Placement)
	{
		// Center on the placing team's half of the map; gently bias toward the pointer.
		float HalfCenterX = CurrentPlacer.Team == ETeam::Red ? Sim.MapW * 0.25f : Sim.MapW * 0.75f;
		Target = FVector2D(HalfCenterX, FMath::Min(Sim.MapH * 0.5f, Sim.WaterY * 0.62f));
		FVector2D Bias((MouseWorld.X - Target.X) * 0.22f, (MouseWorld.Y - Target.Y) * 0.22f);
		Target += Bias;
	}
	else if (Screen == EAppScreen::Battle)
	{
		if (Sim.HasActiveWave()) Target = Sim.GetCameraFocusPoint();
		else if (Sim.HasActiveSeagull() || Sim.CountActiveProjectiles() > 0) Target = Sim.GetCameraFocusPoint();
		else if (Sim.IsResolving() || Sim.Explosions.Num() > 0)
		{
			if (Sim.Explosions.Num() > 0) Target = Sim.Explosions.Last().Pos;
			else Target = Sim.GetCameraFocusPoint();
		}
		else if (SelectedPirateId >= 0)
		{
			if (const FPirate* P = Sim.FindPirate(SelectedPirateId))
			{
				if (bDragging || SelectedWeapon >= 0 || bSelfThrowMode)
				{
					Target = P->Pos + (MouseWorld - P->Pos) * 0.28f;
				}
				else Target = P->Pos;
			}
		}
		else if (CurrentTurn.Team == ETeam::Red || CurrentTurn.Team == ETeam::Blue)
		{
			Target = FVector2D(Sim.MapW * 0.5f, Sim.MapH * 0.5f);
		}
	}
	else
	{
		Target = CameraCenter;
	}

	CameraTarget = ClampToMap(Target);
	float A = 1.f - FMath::Exp(-5.5f * Dt);
	CameraCenter = FMath::Lerp(CameraCenter, CameraTarget, A);
}

// ---------------------------------------------------------------------------
// Aim previews
// ---------------------------------------------------------------------------

void AMutinyGameMode::UpdateAimPreview()
{
	bAimPreviewValid = false;
	bThrowPreviewValid = false;
	bCannonPreviewValid = false;
	if (Screen != EAppScreen::Battle || CurrentTurn.bAI) return;

	if (Sim.IsCannonAiming())
	{
		FVector2D Muzzle = Sim.ComputeCannonMuzzle();
		FVector2D Dir = MouseWorld - Muzzle;
		if (Dir.SizeSquared() > 25.f)
		{
			CannonPreview = Sim.PreviewCannon(Muzzle, Dir);
			bCannonPreviewValid = CannonPreview.bValid;
		}
		return;
	}
	if (Sim.IsBattleBusy() || Sim.IsResolving() || SelectedPirateId < 0) return;
	FPirate* Actor = Sim.FindPirate(SelectedPirateId);
	if (!Actor || !Actor->bAlive || Actor->Team != CurrentTurn.Team) return;

	if (bDragging)
	{
		FVector2D DragVec = MouseWorld - DragStartWorld;
		if (DragVec.Size() < 10.f) return;
		if (Sim.IsPiecesMode())
		{
			FVector2D Vel = Sim.GetLaunchVelocity(*Actor, EWeapon::Pieces, DragVec);
			AimPreview = Sim.PreviewAction(Actor->Id, EWeapon::Pieces, Vel, MouseWorld);
			bAimPreviewValid = AimPreview.bValid;
		}
		else if (bSelfThrowMode)
		{
			float T = FMath::Clamp((DragVec.Size() - 16.f) / 210.f, 0.f, 1.f);
			float Speed = FMath::Lerp(330.f, 980.f, T);
			FVector2D Vel = -DragVec.GetSafeNormal() * Speed;
			ThrowPreview = Sim.PreviewSelfThrow(Actor->Id, Vel);
			bThrowPreviewValid = ThrowPreview.bValid;
		}
		else if (SelectedWeapon >= 0)
		{
			EWeapon W = static_cast<EWeapon>(SelectedWeapon);
			FVector2D Vel = Sim.GetLaunchVelocity(*Actor, W, DragVec);
			AimPreview = Sim.PreviewAction(Actor->Id, W, Vel, MouseWorld, VoodooTargetId);
			bAimPreviewValid = AimPreview.bValid;
		}
	}
	else if (SelectedWeapon == static_cast<int32>(EWeapon::Anchor))
	{
		AimPreview = Sim.PreviewAction(Actor->Id, EWeapon::Anchor, FVector2D::ZeroVector, MouseWorld);
		bAimPreviewValid = AimPreview.bValid;
	}
}

// ---------------------------------------------------------------------------
// AI placeholder
// ---------------------------------------------------------------------------

float AMutinyGameMode::ScorePreview(const FPreviewResult& P, EWeapon Weapon, int32 ActorId) const
{
	if (!P.bHasImpact) return -5.f;
	const FPirate* Actor = Sim.FindPirate(ActorId);
	if (!Actor) return -100.f;
	float DamageBase = WeaponInfo(Weapon).Damage;
	if (Weapon == EWeapon::Boulder) DamageBase = 20.f;
	if (Weapon == EWeapon::Pieces) DamageBase = WeaponInfo(EWeapon::Cherry).Damage;
	float Radius = P.ExplosionRadius > 1.f ? P.ExplosionRadius : 10.f;
	float Score = 0.f;
	bool bAnyHit = false;
	for (const FPirate& Pir : Sim.Pirates)
	{
		if (!Pir.bAlive) continue;
		float D = FVector2D::Distance(Pir.Pos, P.ImpactPos);
		float Reach = Radius + Pir.Radius * 0.85f;
		if (D > Reach) continue;
		float F = 1.f - FMath::Clamp(D / (Radius + 1.f), 0.f, 1.f);
		// Projectile explosion damage estimate (matches ExplodeAt roughly).
		float Dmg = DamageBase * (0.35f + 0.65f * F);
		if (Sim.IsShieldedByCrate(P.ImpactPos, Pir.Pos)) Dmg *= 0.5f;
		if (Pir.Team != Actor->Team)
		{
			bAnyHit = true;
			Score += Dmg;
			if (Dmg >= Pir.Hp) Score += 45.f;
			// Bonus for blasting enemies toward water.
			if (Pir.Pos.Y > Sim.WaterY - 170.f) Score += 18.f * F;
		}
		else
		{
			Score -= Dmg * 1.6f;
			if (Dmg >= Pir.Hp) Score -= 80.f;
		}
	}
	if (!bAnyHit) Score -= 3.f;
	if (P.bHitWater) Score -= 6.f;
	return Score;
}

bool AMutinyGameMode::FindBestProjectileShot(int32 ActorId, EWeapon Weapon, FVector2D& OutVel, FVector2D& OutTarget, int32& OutVoodooTarget, float& OutScore)
{
	const FPirate* Actor = Sim.FindPirate(ActorId);
	if (!Actor) return false;
	const FWeaponInfo& Info = WeaponInfo(Weapon);
	TArray<const FPirate*> Enemies;
	for (const FPirate& P : Sim.Pirates) if (P.bAlive && P.Team != Actor->Team) Enemies.Add(&P);
	if (Enemies.Num() == 0) return false;
	Enemies.Sort([Actor](const FPirate& A, const FPirate& B)
	{
		return FVector2D::DistSquared(A.Pos, Actor->Pos) < FVector2D::DistSquared(B.Pos, Actor->Pos);
	});
	int32 MaxTargets = FMath::Min(Enemies.Num(), 2);
	static const float Pits[3] = { -0.28f, -0.62f, -1.0f };
	static const float Fracs[2] = { 0.62f, 0.95f };
	bool bFound = false;
	float BestScore = -1e9f;
	for (int32 Ti = 0; Ti < MaxTargets; ++Ti)
	{
		const FPirate* Target = Enemies[Ti];
		FVector2D Start = Actor->Pos + FVector2D(0.f, -24.f);
		float BaseAng = FMath::Atan2(Target->Pos.Y - Start.Y, Target->Pos.X - Start.X);
		for (float Pitch : Pits)
		{
			for (float Frac : Fracs)
			{
				float Speed = FMath::Lerp(Info.MinSpeed, Info.MaxSpeed, Frac);
				float Ang = BaseAng + Pitch;
				FVector2D Vel(FMath::Cos(Ang) * Speed, FMath::Sin(Ang) * Speed);
				FPreviewResult Prev = Sim.PreviewAction(ActorId, Weapon, Vel, Target->Pos);
				float S = ScorePreview(Prev, Weapon, ActorId);
				if (S > BestScore)
				{
					BestScore = S;
					OutVel = Vel;
					OutTarget = Target->Pos;
					OutVoodooTarget = -1;
					bFound = true;
				}
			}
		}
	}
	OutScore = BestScore;
	return bFound;
}

FAIPlan AMutinyGameMode::ComputeAIPlan(int32 ActorId, TArray<const FPirate*>& OutEnemies)
{
	OutEnemies.Reset();
	FAIPlan Best;
	const FPirate* Actor = Sim.FindPirate(ActorId);
	if (!Actor || !Actor->bAlive) return Best;
	for (const FPirate& P : Sim.Pirates) if (P.bAlive && P.Team != Actor->Team) OutEnemies.Add(&P);
	if (OutEnemies.Num() == 0) return Best;
	OutEnemies.Sort([Actor](const FPirate& A, const FPirate& B)
	{
		return FVector2D::DistSquared(A.Pos, Actor->Pos) < FVector2D::DistSquared(B.Pos, Actor->Pos);
	});
	TArray<const FPirate*>& Enemies = OutEnemies;

	// 1) Projectile weapons. Banana is left out on purpose: it only explodes on a manual
	// click or its 5s auto-fuse, which would stall every AI turn that picks it.
	const EWeapon ProjWeapons[] = { EWeapon::Cherry, EWeapon::Dynamite, EWeapon::Rum, EWeapon::Parachute, EWeapon::Boulder };
	for (EWeapon W : ProjWeapons)
	{
		int32 Wi = static_cast<int32>(W);
		if (Wi != static_cast<int32>(EWeapon::Cherry) && Actor->Ammo[Wi] <= 0) continue;
		FVector2D Vel, TPos;
		int32 Dummy = -1;
		float Score = -1e9f;
		if (FindBestProjectileShot(ActorId, W, Vel, TPos, Dummy, Score))
		{
			if (Score > Best.Score)
			{
				Best = FAIPlan();
				Best.Kind = FAIPlan::Projectile;
				Best.Weapon = W;
				Best.Vel = Vel;
				Best.TargetPos = TPos;
				Best.Score = Score;
			}
		}
	}

	// 2) Anchor drop directly above a target.
	if (Actor->Ammo[static_cast<int32>(EWeapon::Anchor)] > 0)
	{
		for (int32 Ti = 0; Ti < FMath::Min(Enemies.Num(), 3); ++Ti)
		{
			const FPirate* Target = Enemies[Ti];
			FVector2D TPos(Target->Pos.X, 0.f);
			FPreviewResult Prev = Sim.PreviewAction(ActorId, EWeapon::Anchor, FVector2D::ZeroVector, TPos);
			float S = ScorePreview(Prev, EWeapon::Anchor, ActorId);
			if (S > Best.Score)
			{
				Best = FAIPlan();
				Best.Kind = FAIPlan::Anchor;
				Best.Weapon = EWeapon::Anchor;
				Best.TargetPos = TPos;
				Best.Score = S;
			}
		}
	}

	// 4) Cannon: place near self and aim directly at target.
	if (Actor->Ammo[static_cast<int32>(EWeapon::Cannon)] > 0)
	{
		for (int32 Ti = 0; Ti < FMath::Min(Enemies.Num(), 2); ++Ti)
		{
			const FPirate* Target = Enemies[Ti];
			FVector2D To = Target->Pos - Actor->Pos;
			FVector2D Dir = To.GetSafeNormal();
			FVector2D PlacePos = Actor->Pos + Dir * 80.f;
			FVector2D Aim = Target->Pos - PlacePos;
			FPreviewResult Prev = Sim.PreviewCannon(PlacePos, Aim);
			float S = ScorePreview(Prev, EWeapon::Cannon, ActorId) + 2.f;
			if (S > Best.Score)
			{
				Best = FAIPlan();
				Best.Kind = FAIPlan::Cannon;
				Best.Weapon = EWeapon::Cannon;
				Best.CannonPos = PlacePos;
				Best.TargetPos = Target->Pos;
				Best.Vel = Aim.GetSafeNormal();
				Best.Score = S;
			}
		}
	}

	// 5) Seagull auto-drop path over the primary target.
	if (Actor->Ammo[static_cast<int32>(EWeapon::Seagull)] > 0)
	{
		const FPirate* Target = Enemies[0];
		float S = 12.f;
		for (const FPirate& P : Sim.Pirates)
		{
			if (!P.bAlive) continue;
			float D = FVector2D::Distance(P.Pos, Target->Pos);
			if (D < 110.f) S += (P.Team != Actor->Team) ? 9.f : -24.f;
		}
		if (S > Best.Score)
		{
			Best = FAIPlan();
			Best.Kind = FAIPlan::Seagull;
			Best.Weapon = EWeapon::Seagull;
			Best.TargetPos = Target->Pos;
			Best.Score = S;
		}
	}

	// 6) Tidal wave only if enemies are in the low band.
	if (Actor->Ammo[static_cast<int32>(EWeapon::TidalWave)] > 0)
	{
		float S = -1.f;
		for (const FPirate& P : Sim.Pirates)
		{
			if (!P.bAlive) continue;
			if (P.Pos.Y > Sim.WaterY - 205.f) S += (P.Team != Actor->Team) ? 46.f : -60.f;
		}
		if (S > Best.Score && S > 4.f)
		{
			Best = FAIPlan();
			Best.Kind = FAIPlan::TidalWave;
			Best.Weapon = EWeapon::TidalWave;
			Best.Score = S;
		}
	}

	// 7) Voodoo doll: fling a target toward the nearest edge.
	if (Actor->Ammo[static_cast<int32>(EWeapon::Voodoo)] > 0)
	{
		const FPirate* Target = Enemies[0];
		float DistLeft = Target->Pos.X;
		float DistRight = Sim.MapW - Target->Pos.X;
		FVector2D ThrowDir(DistLeft < DistRight ? -1.f : 1.f, -0.55f);
		ThrowDir = ThrowDir.GetSafeNormal() * 860.f;
		float S = 7.f;
		if (FMath::Min(DistLeft, DistRight) < 420.f) S += 20.f;
		if (Target->Pos.Y > Sim.WaterY - 200.f) S += 18.f;
		if (S > Best.Score)
		{
			Best = FAIPlan();
			Best.Kind = FAIPlan::Voodoo;
			Best.Weapon = EWeapon::Voodoo;
			Best.Vel = ThrowDir;
			Best.TargetPos = Target->Pos;
			Best.VoodooTarget = Target->Id;
			Best.Score = S;
		}
	}

	return Best;
}

bool AMutinyGameMode::PlanAISelfThrow(int32 ActorId, FVector2D& OutVel, float& OutScore)
{
	const FPirate* Actor = Sim.FindPirate(ActorId);
	if (!Actor || !Actor->bAlive || !Actor->bGrounded || Actor->bUsedThrowSelf) return false;
	const ETeam ActorTeam = Actor->Team;
	const FVector2D OldPos = Actor->Pos;

	auto NearestEnemyDist = [this, ActorTeam](const FVector2D& From)
	{
		float Best = 1e9f;
		for (const FPirate& P : Sim.Pirates)
		{
			if (!P.bAlive || P.Team == ActorTeam) continue;
			Best = FMath::Min(Best, FVector2D::Distance(P.Pos, From));
		}
		return Best;
	};
	// Score a candidate landing spot by the best cherry-bomb attack available from there.
	auto EvalAttackAt = [this, ActorId, OldPos](const FVector2D& Pos) -> float
	{
		FPirate* M = Sim.FindPirate(ActorId);
		if (!M) return -9e9f;
		M->Pos = Pos;
		M->Vel = FVector2D::ZeroVector;
		M->bGrounded = true;
		FVector2D Vel, TPos;
		int32 DummyVoodoo = -1;
		float Score = -9e9f;
		const bool bOk = FindBestProjectileShot(ActorId, EWeapon::Cherry, Vel, TPos, DummyVoodoo, Score);
		if (FPirate* Back = Sim.FindPirate(ActorId))
		{
			Back->Pos = OldPos;
			Back->Vel = FVector2D::ZeroVector;
			Back->bGrounded = true;
		}
		return bOk ? Score : -9e9f;
	};

	// Sample parabolic self-throw arcs using the same speed range as the human slingshot.
	struct FCandidate { FVector2D Vel; FVector2D Land; };
	TArray<FCandidate> Cand;
	const float Elevations[] = { -82.f, -70.f, -58.f, -46.f, -34.f, -20.f };
	const float Fracs[] = { 0.3f, 0.55f, 0.8f, 1.0f };
	for (int32 DirSign = -1; DirSign <= 1; DirSign += 2)
	{
		for (float Elev : Elevations)
		{
			const float Rad = FMath::DegreesToRadians(Elev);
			for (float Frac : Fracs)
			{
				const float Speed = FMath::Lerp(330.f, 980.f, Frac);
				const FVector2D Vel(DirSign * FMath::Cos(Rad) * Speed, FMath::Sin(Rad) * Speed);
				FPreviewResult Prev = Sim.PreviewSelfThrow(ActorId, Vel);
				if (!Prev.bValid || !Prev.bHasImpact || Prev.bHitWater) continue;
				const FVector2D Land = Prev.ImpactPos;
				if (Land.Y + Actor->Radius > Sim.WaterY - 6.f) continue;
				if (FMath::Abs(Land.X - OldPos.X) < 60.f) continue;
				Cand.Add({ Vel, Land });
			}
		}
	}
	if (Cand.Num() == 0) return false;

	const float DistNow = NearestEnemyDist(OldPos);
	// Negative cherry scores mean "no usable shot from here", not "terrible spot".
	const float BaseScore = FMath::Max(0.f, EvalAttackAt(OldPos));
	// Launch when landing somewhere else improves either the attack or the approach to enemies.
	float BestScore = BaseScore + 0.75f;
	bool bFound = false;
	const int32 Stride = FMath::Max(1, Cand.Num() / 16);
	for (int32 i = 0; i < Cand.Num(); i += Stride)
	{
		const FCandidate& C = Cand[i];
		const float AttackRaw = EvalAttackAt(C.Land);
		if (AttackRaw < -1e8f) continue;
		const float Attack = FMath::Max(0.f, AttackRaw);
		const float Approach = FMath::Clamp((DistNow - NearestEnemyDist(C.Land)) * 0.03f, -6.f, 12.f);
		const float Total = Attack + Approach - 0.5f;
		if (Total > BestScore)
		{
			BestScore = Total;
			OutVel = C.Vel;
			OutScore = Total;
			bFound = true;
		}
	}
	return bFound;
}

void AMutinyGameMode::ExecuteAITurn()
{
	if (Screen != EAppScreen::Battle || bRoundEndPending) return;

	// Pick the acting pirate once per AI team turn. It stays the same through its self-throw
	// and the following attack; the cursor rotates across every living pirate (captain first)
	// so the whole crew acts, not just the captain.
	FPirate* Actor = AITurnActorId >= 0 ? Sim.FindPirate(AITurnActorId) : nullptr;
	if (!Actor || !Actor->bAlive)
	{
		AITurnActorId = Sim.PickAIActor(CurrentTurn.Team, AITeamActorSlot[static_cast<int32>(CurrentTurn.Team)]);
		Actor = Sim.FindPirate(AITurnActorId);
		if (!Actor) return;
	}
	const int32 ActorId = Actor->Id;

	// Reposition by flinging itself along a parabola (once per turn), then fire from the landing spot.
	if (!Actor->bUsedThrowSelf)
	{
		FVector2D ThrowVel = FVector2D::ZeroVector;
		float MoveScore = 0.f;
		if (PlanAISelfThrow(ActorId, ThrowVel, MoveScore))
		{
			const FVector2D StartPos = Actor->Pos;
			const FString ActorDisplay = PirateDisplayName(*Actor);
			const ETeam ActorTeam = Actor->Team;
			if (Sim.ThrowSelf(ActorId, ThrowVel))
			{
				CaptureAIActionSnapshot(ActorTeam, -1);
				AISnapTargetPos = StartPos;
				BeginLogAction(ActorTeam, ActorDisplay, TEXT("抛飞移动"), FString::Printf(TEXT("速度(%.0f,%.0f)"), ThrowVel.X, ThrowVel.Y));
				AIActionReport = FAIActionReport();
				AIActionReport.bValid = true;
				AIActionReport.bReposition = true;
				AIActionReport.Team = ActorTeam;
				AIActionReport.ActorId = ActorId;
				AIActionReport.ActorLabel = ActorDisplay;
				AIActionReport.WeaponName = TEXT("抛飞移动");
				AIActionReport.Effect = TEXT("正在沿抛物线抛飞……");
				AIActorId = ActorId;
				bAIActionPending = true;
				ShowBanner(ActorDisplay + TEXT(" 沿抛物线抛飞移动"), 1.8f);
				return;
			}
		}
	}

	TArray<const FPirate*> Enemies;
	FAIPlan Best = ComputeAIPlan(ActorId, Enemies);
	if (Enemies.Num() == 0) return;

	// Snapshot the battlefield before the chosen action so its effect can be summarized.
	const int32 PlannedTargetId = (Best.Kind == FAIPlan::Voodoo) ? Best.VoodooTarget : -1;
	CaptureAIActionSnapshot(Actor->Team, PlannedTargetId);

	// Execute the chosen plan.
	bool bOk = false;
	EWeapon UsedWeapon = Best.Weapon;
	bool bUsedPlacementOnly = false;
	FString ActionParam;
	const FString ActorNameText = PirateDisplayName(*Actor);
	switch (Best.Kind)
	{
	case FAIPlan::Projectile:
	{
		int32 Wi = static_cast<int32>(Best.Weapon);
		if (Wi != static_cast<int32>(EWeapon::Cherry) && Actor->Ammo[Wi] <= 0) break;
		bOk = Sim.UseProjectileWeapon(ActorId, Best.Weapon, Best.Vel, Best.TargetPos);
		if (bOk) ActionParam = FString::Printf(TEXT("速度(%.0f,%.0f) 目标(%.0f,%.0f)"), Best.Vel.X, Best.Vel.Y, Best.TargetPos.X, Best.TargetPos.Y);
		if (Best.Weapon == EWeapon::Parachute) AIWindTargetX = Best.TargetPos.X;
		break;
	}
	case FAIPlan::Anchor:
		bOk = Sim.UseProjectileWeapon(ActorId, EWeapon::Anchor, FVector2D::ZeroVector, Best.TargetPos);
		if (bOk) ActionParam = FString::Printf(TEXT("落点(%.0f,%.0f)"), Best.TargetPos.X, Best.TargetPos.Y);
		break;
	case FAIPlan::Cannon:
		if (Sim.PlaceCannon(ActorId, Best.CannonPos))
		{
			FVector2D Muzzle = Sim.ComputeCannonMuzzle();
			const FVector2D Aim = Best.TargetPos - Muzzle;
			bOk = Sim.FireCannon(Aim);
			if (bOk) ActionParam = FString::Printf(TEXT("炮口(%.0f,%.0f) 目标(%.0f,%.0f)"), Muzzle.X, Muzzle.Y, Best.TargetPos.X, Best.TargetPos.Y);
		}
		break;
	case FAIPlan::Seagull:
	{
		const FPirate* T = Enemies[0];
		TArray<FVector2D> Path;
		FVector2D Start = Actor->Pos + FVector2D(0.f, -26.f);
		FVector2D Dir = (T->Pos - Start).GetSafeNormal();
		if (Dir.IsNearlyZero()) Dir = FVector2D(1.f, 0.f);
		Path.Add(Start);
		Path.Add(T->Pos + Dir * 80.f);
		bOk = Sim.LaunchSeagull(ActorId, Path, true);
		if (bOk) ActionParam = FString::Printf(TEXT("航线(%.0f,%.0f)->(%.0f,%.0f)"), Path[0].X, Path[0].Y, Path[1].X, Path[1].Y);
		break;
	}
	case FAIPlan::TidalWave:
		bOk = Sim.UseTidalWave(ActorId);
		if (bOk) ActionParam = TEXT("横扫全场");
		break;
	case FAIPlan::Voodoo:
		bOk = Sim.UseProjectileWeapon(ActorId, EWeapon::Voodoo, Best.Vel, Best.TargetPos, Best.VoodooTarget);
		if (bOk) ActionParam = FString::Printf(TEXT("速度(%.0f,%.0f) 巫毒目标(%d,%d)"), Best.Vel.X, Best.Vel.Y, static_cast<int32>(FMath::RoundToInt(Best.TargetPos.X)), static_cast<int32>(FMath::RoundToInt(Best.TargetPos.Y)));
		break;
	default:
		break;
	}

	if (!bOk)
	{
		// Guaranteed fallback: a simple cherry bomb lob toward the nearest enemy.
		if (Enemies.Num() > 0 && Actor->bAlive)
		{
			const FPirate* T = Enemies[0];
			FVector2D D = T->Pos - Actor->Pos;
			FVector2D Vel = FVector2D(D.X * 1.3f, -430.f + FMath::Min(0.f, D.Y * 0.6f));
			bOk = Sim.UseProjectileWeapon(ActorId, EWeapon::Cherry, Vel, T->Pos);
			UsedWeapon = EWeapon::Cherry;
			bUsedPlacementOnly = false;
			ActionParam = FString::Printf(TEXT("速度(%.0f,%.0f) 目标(%.0f,%.0f)"), Vel.X, Vel.Y, T->Pos.X, T->Pos.Y);
		}
	}
	if (bOk)
	{
		BeginLogAction(Actor->Team, ActorNameText, FString(WeaponInfo(UsedWeapon).Name), ActionParam);
		BeginAIActionReport(ActorId, UsedWeapon, bUsedPlacementOnly);
		UpdateAIActionEffect(false);
	}
	else
	{
		// Last resort: end the turn so the game never stalls.
		LogDirectAction(Actor->Team, ActorNameText, TEXT("无法行动"), TEXT(""), TEXT("无法行动，结束回合"));
		AIActionReport = FAIActionReport();
		AIActionReport.bValid = true;
		AIActionReport.Team = Actor->Team;
		AIActionReport.Weapon = UsedWeapon;
		AIActionReport.ActorId = ActorId;
		AIActionReport.ActorLabel = ActorNameText;
		AIActionReport.WeaponName = FString(WeaponInfo(UsedWeapon).Name);
		AIActionReport.Effect = TEXT("无法行动，结束回合");
		AIActorId = ActorId;
		bAIActionPending = false;
		Sim.ClearActionState();
		FinishBattleTurn();
	}
}

// ---------------------------------------------------------------------------
// RL AI opponent (trained candidate-scoring policy, see Tools/rl/RL_PLAN.md)
//
// 与训练环境（Tools/rl/sim_shim/mutiny_bridge.cpp + FRlFlow）保持同一套决策语义：
//   战斗回合：选海盗 → 抛飞(或不抛) → 武器(可含 金币/木箱/火药桶/船炮 的多步子决策) → 结束回合
// 观察向量由 MutinyRlObs::Build 生成，与训练逐位一致；候选动作由 MutinyCandidates 生成。
// ---------------------------------------------------------------------------

bool AMutinyGameMode::EnsureRlPolicy(ETeam Side)
{
	FMutinyRlPolicySlot& Slot = RlNets[Side == ETeam::Red ? 0 : 1];
	const int32 Variant = Sim.TeamSize;
	if (Slot.Net.bLoaded && Slot.VariantTeamSize == Variant) return true;
	if (Slot.bLoadTried && Slot.VariantTeamSize == Variant) return false;
	Slot.bLoadTried = true;
	Slot.VariantTeamSize = Variant;
	Slot.Net = FMutinyRlPolicyNet();

	const FString Key = Side == ETeam::Red ? TEXT("red") : TEXT("blue");
	TArray<FString> Tries;
	if (Side == RlAiTeam)
	{
		const FString EnvPath = FPlatformMisc::GetEnvironmentVariable(TEXT("MUTINY_RL_POLICY"));
		if (!EnvPath.IsEmpty()) Tries.Add(EnvPath);
	}
	// 专用权重：Content/RL/policy_<side>_<N>v<N>.bin（目前只有 10v10 单独训练，见 RL_PLAN §18）
	Tries.Add(FPaths::ProjectContentDir() / FString::Printf(TEXT("RL/policy_%s_%dv%d.bin"), *Key, Variant, Variant));
	Tries.Add(FPaths::ProjectContentDir() / FString::Printf(TEXT("RL/policy_%s.bin"), *Key));
	if (Side == ETeam::Red)
	{
		Tries.Add(FPaths::ProjectContentDir() / TEXT("RL/policy.bin"));
		Tries.Add(FPaths::ProjectContentDir() / TEXT("RL/policy_v4.bin"));
	}
	for (const FString& P : Tries)
	{
		if (IFileManager::Get().FileExists(*P) && Slot.Net.Load(P)) return true;
	}
	UE_LOG(LogTemp, Warning, TEXT("RL policy not found for %s side (looked in Content/RL/policy_%s.bin); falling back to the rule-based AI"), *Key, *Key);
	return false;
}

void AMutinyGameMode::RlGenerateCandidates(TArray<FRlCandidate>& Out) const
{
	Out.Reset();
	switch (RlDecision)
	{
	case ERlDecision::Placement: MutinyCandidates::GeneratePlacement(Sim, CurrentPlacer.Team, 0u, Out); break;
	case ERlDecision::SelectActor: MutinyCandidates::GenerateActors(Sim, CurrentTurn.Team, Out); break;
	case ERlDecision::SelfThrow: MutinyCandidates::GenerateSelfThrow(Sim, RlActorId, 0u, Out); break;
	case ERlDecision::Weapon: MutinyCandidates::GenerateWeapons(Sim, RlActorId, 0u, Out); break;
	case ERlDecision::Piece: MutinyCandidates::GeneratePiece(Sim, RlActorId, 0u, Out); break;
	case ERlDecision::PlaceProp: MutinyCandidates::GeneratePlaceProp(Sim, RlActorId, 0u, Out); break;
	case ERlDecision::CannonPos: MutinyCandidates::GenerateCannonPos(Sim, RlActorId, 0u, Out); break;
	case ERlDecision::CannonAim: MutinyCandidates::GenerateCannonAim(Sim, 0u, Out); break;
	default: break;
	}
}

int32 AMutinyGameMode::RlHeuristicPick(const TArray<FRlCandidate>& Cands) const
{
	// 与 mutiny_bridge.cpp 的 mu_heuristic_pick / FRlFlow::HeuristicPick 一致。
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
	return BestIdx >= 0 ? BestIdx : 0;
}

void AMutinyGameMode::RlEndTurn()
{
	if (Screen != EAppScreen::Battle || bRoundEndPending) return;
	Sim.ClearActionState();
	bRlBananaPending = false;
	RlDecision = ERlDecision::SelectActor;
	RlActorId = -1;
	FinishBattleTurn();
}

void AMutinyGameMode::UpdateRlPlacement()
{
	if (!EnsureRlPolicy(CurrentPlacer.Team))
	{
		// 权重缺失时退回规则 AI 的摆阵。
		bool bCap = Sim.CanPlaceType(CurrentPlacer.Team, true);
		FVector2D Pos;
		if (Sim.ChooseAIPlacement(CurrentPlacer.Team, bCap, Pos) && Sim.PlacePirate(CurrentPlacer.Team, bCap, Pos))
		{
			LogDirectAction(CurrentPlacer.Team, SlotDisplayName(CurrentPlacer) + TEXT(" · ") + (bCap ? TEXT("队长") : TEXT("船员")),
				FString::Printf(TEXT("摆阵：%s"), bCap ? TEXT("队长") : TEXT("船员")),
				FString::Printf(TEXT("(%.0f, %.0f)"), Pos.X, Pos.Y), TEXT("已放置"));
			AdvancePlacement();
		}
		else
		{
			BeginCombat();
		}
		return;
	}

	const bool bCap = Sim.CanPlaceType(CurrentPlacer.Team, true);
	TArray<FRlCandidate> Cands;
	MutinyCandidates::GeneratePlacement(Sim, CurrentPlacer.Team, 0u, Cands);

	int32 Idx = -1;
	if (Cands.Num() > 0)
	{
		TArray<float> Obs;
		Obs.SetNumUninitialized(MutinyRlObs::ObsDim);
		MutinyRlObs::Build(Sim, CurrentPlacer.Team == ETeam::Blue ? 1 : 0, -1, CurrentTeamSize, CurrentPlacer.Team, Obs.GetData());
		Idx = RlNetFor(CurrentPlacer.Team).Select(Obs.GetData(), Cands);
	}

	FVector2D Pos = FVector2D::ZeroVector;
	bool bPlaced = Idx >= 0 && Sim.PlacePirate(CurrentPlacer.Team, bCap, Cands[Idx].Pos);
	if (bPlaced)
	{
		Pos = Cands[Idx].Pos;
	}
	else if (Sim.ChooseAIPlacement(CurrentPlacer.Team, bCap, Pos) && Sim.PlacePirate(CurrentPlacer.Team, bCap, Pos))
	{
		bPlaced = true;
	}
	else
	{
		TArray<FVector2D> Spots;
		Sim.GetStandablePoints(CurrentPlacer.Team, Spots);
		for (const FVector2D& S : Spots)
		{
			if (Sim.PlacePirate(CurrentPlacer.Team, bCap, S)) { Pos = S; bPlaced = true; break; }
		}
		if (!bPlaced)
		{
			for (const FVector2D& S : Spots)
			{
				if (Sim.PlacePirate(CurrentPlacer.Team, !bCap, S)) { Pos = S; bPlaced = true; break; }
			}
		}
	}

	if (bPlaced)
	{
		LogDirectAction(CurrentPlacer.Team, SlotDisplayName(CurrentPlacer) + TEXT(" · ") + (bCap ? TEXT("队长") : TEXT("船员")),
			FString::Printf(TEXT("摆阵：%s"), bCap ? TEXT("队长") : TEXT("船员")),
			FString::Printf(TEXT("(%.0f, %.0f)"), Pos.X, Pos.Y), TEXT("已放置"));
		AdvancePlacement();
	}
	else
	{
		BeginCombat();
	}
}

bool AMutinyGameMode::RlApplyCandidate(const FRlCandidate& C)
{
	const ETeam Team = CurrentTurn.Team;
	switch (RlDecision)
	{
	case ERlDecision::SelectActor:
	{
		RlActorId = C.ActorId;
		const FPirate* P = Sim.FindPirate(RlActorId);
		if (!P || !P->bAlive || P->Team != Team)
		{
			RlEndTurn();
			return true;
		}
		RlDecision = (!P->bUsedThrowSelf && P->bGrounded) ? ERlDecision::SelfThrow : ERlDecision::Weapon;
		return true;
	}
	case ERlDecision::SelfThrow:
	{
		if (C.bNoOp)
		{
			RlDecision = ERlDecision::Weapon;
			return true;
		}
		const FPirate* Actor = Sim.FindPirate(RlActorId);
		if (!Actor || !Actor->bAlive) { RlEndTurn(); return true; }
		const FVector2D StartPos = Actor->Pos;
		const FString ActorDisplay = PirateDisplayName(*Actor);
		if (!Sim.ThrowSelf(RlActorId, C.Vel)) return false;
		bRlActionDone = true;
		CaptureAIActionSnapshot(Team, -1);
		AISnapTargetPos = StartPos;
		BeginLogAction(Team, ActorDisplay, TEXT("抛飞移动"), FString::Printf(TEXT("速度(%.0f,%.0f)"), C.Vel.X, C.Vel.Y));
		AddLogParam(RlPickInfo);
		AIActionReport = FAIActionReport();
		AIActionReport.bValid = true;
		AIActionReport.bReposition = true;
		AIActionReport.Team = Team;
		AIActionReport.ActorId = RlActorId;
		AIActionReport.ActorLabel = ActorDisplay;
		AIActionReport.WeaponName = TEXT("抛飞移动");
		AIActionReport.Effect = TEXT("正在沿抛物线抛飞……");
		AIActorId = RlActorId;
		bAIActionPending = true;
		ShowBanner(ActorDisplay + TEXT(" 沿抛物线抛飞移动"), 1.8f);
		return true;
	}
	case ERlDecision::Weapon:
		return RlApplyWeapon(C);
	case ERlDecision::Piece:
	{
		if (C.bEndAction)
		{
			if (!Sim.IsPiecesMode()) return false;
			Sim.FinishPieces();
			bRlActionDone = true;
			return true;
		}
		if (!Sim.ThrowPiece(C.Vel)) return false;
		bRlActionDone = true;
		AddLogParam(FString::Printf(TEXT("#%d v=(%.0f,%.0f)"), 8 - Sim.GetPiecesLeft(), C.Vel.X, C.Vel.Y));
		return true;
	}
	case ERlDecision::PlaceProp:
	{
		if (C.bEndAction)
		{
			if (!Sim.IsPlacing()) return false;
			Sim.FinishPlacement();
			bRlActionDone = true;
			return true;
		}
		if (!Sim.PlacePropAt(C.Pos)) return false;
		bRlActionDone = true;
		AddLogParam(FString::Printf(TEXT("(%d,%d)"), static_cast<int32>(FMath::RoundToInt(C.Pos.X)), static_cast<int32>(FMath::RoundToInt(C.Pos.Y))));
		return true;
	}
	case ERlDecision::CannonPos:
	{
		const FPirate* Actor = Sim.FindPirate(RlActorId);
		if (!Actor || !Actor->bAlive) { RlEndTurn(); return true; }
		CaptureAIActionSnapshot(Team, -1);
		if (!Sim.PlaceCannon(RlActorId, C.Pos)) return false;
		bRlActionDone = true;
		RlDecision = ERlDecision::CannonAim;
		AIActionReport = FAIActionReport();
		AIActionReport.bValid = true;
		AIActionReport.Team = Team;
		AIActionReport.Weapon = EWeapon::Cannon;
		AIActionReport.ActorId = RlActorId;
		AIActionReport.ActorLabel = PirateDisplayName(*Actor);
		AIActionReport.WeaponName = FString(WeaponInfo(EWeapon::Cannon).Name);
		AIActionReport.Effect = TEXT("架设船炮…");
		AIActorId = RlActorId;
		bAIActionPending = true;
		return true;
	}
	case ERlDecision::CannonAim:
	{
		if (!Sim.FireCannon(C.Vel)) return false;
		bRlActionDone = true;
		const FPirate* Actor = Sim.FindPirate(RlActorId);
		const FString ActorName = Actor ? PirateDisplayName(*Actor) : SlotDisplayName(CurrentTurn);
		BeginLogAction(Team, ActorName, FString(WeaponInfo(EWeapon::Cannon).Name), FString::Printf(TEXT("瞄准(%.0f,%.0f)"), C.Vel.X, C.Vel.Y));
		BeginAIActionReport(RlActorId, EWeapon::Cannon, false);
		UpdateAIActionEffect(false);
		return true;
	}
	default:
		return false;
	}
}

bool AMutinyGameMode::RlApplyWeapon(const FRlCandidate& C)
{
	const ETeam Team = CurrentTurn.Team;
	const FPirate* Actor = Sim.FindPirate(RlActorId);
	if (!Actor || !Actor->bAlive || Actor->Team != Team)
	{
		RlEndTurn();
		return true;
	}
	const FString ActorDisplay = PirateDisplayName(*Actor);

	if (C.bEndAction)
	{
		RlEndTurn();
		return true;
	}

	if (C.bModeSwitch)
	{
		// 进入「多步」武器模式：金币 / 木箱 / 火药桶 / 船炮
		switch (C.Weapon)
		{
		case EWeapon::Pieces:
			if (!Sim.StartPiecesWeapon(RlActorId)) return false;
			RlDecision = ERlDecision::Piece;
			break;
		case EWeapon::Crate:
		case EWeapon::Barrel:
			if (!Sim.StartPlacementWeapon(RlActorId, C.Weapon)) return false;
			RlDecision = ERlDecision::PlaceProp;
			break;
		case EWeapon::Cannon:
			RlDecision = ERlDecision::CannonPos;
			return true;
		default:
			return false;
		}
		bRlActionDone = true;
		CaptureAIActionSnapshot(Team, -1);
		BeginLogAction(Team, ActorDisplay, FString(WeaponInfo(C.Weapon).Name), TEXT(""));
		BeginAIActionReport(RlActorId, C.Weapon, C.Weapon != EWeapon::Pieces);
		UpdateAIActionEffect(false);
		return true;
	}

	const EWeapon Used = C.Weapon;
	const int32 TargetId = (Used == EWeapon::Voodoo) ? C.TargetId : -1;
	CaptureAIActionSnapshot(Team, TargetId);

	bool bOk = false;
	FString ActionParam;
	switch (Used)
	{
	case EWeapon::TidalWave:
		bOk = Sim.UseTidalWave(RlActorId);
		if (bOk) ActionParam = TEXT("横扫全场");
		break;
	case EWeapon::Seagull:
	{
		TArray<FVector2D> Path;
		Path.Add(Actor->Pos + FVector2D(0.f, -26.f));
		Path.Add(C.Pos);
		bOk = Sim.LaunchSeagull(RlActorId, Path, true);
		if (bOk) ActionParam = FString::Printf(TEXT("航线(%.0f,%.0f)->(%.0f,%.0f)"), Path[0].X, Path[0].Y, Path[1].X, Path[1].Y);
		break;
	}
	case EWeapon::Anchor:
		bOk = Sim.UseProjectileWeapon(RlActorId, EWeapon::Anchor, FVector2D::ZeroVector, C.Pos);
		if (bOk) ActionParam = FString::Printf(TEXT("落点(%.0f,%.0f)"), C.Pos.X, C.Pos.Y);
		break;
	case EWeapon::Voodoo:
		bOk = Sim.UseProjectileWeapon(RlActorId, EWeapon::Voodoo, C.Vel, C.Pos, C.TargetId);
		if (bOk) ActionParam = FString::Printf(TEXT("速度(%.0f,%.0f) 巫毒目标 %d"), C.Vel.X, C.Vel.Y, C.TargetId);
		break;
	case EWeapon::Parachute:
		bOk = Sim.UseProjectileWeapon(RlActorId, EWeapon::Parachute, C.Vel, C.Pos);
		if (bOk)
		{
			AIWindTargetX = C.Param;
			ActionParam = FString::Printf(TEXT("速度(%.0f,%.0f) 风向目标X=%.0f"), C.Vel.X, C.Vel.Y, C.Param);
		}
		break;
	case EWeapon::Banana:
		bOk = Sim.UseProjectileWeapon(RlActorId, EWeapon::Banana, C.Vel, C.Pos);
		if (bOk)
		{
			ActionParam = FString::Printf(TEXT("速度(%.0f,%.0f)"), C.Vel.X, C.Vel.Y);
			if (C.Param > 0.01f)
			{
				bRlBananaPending = true;
				RlBananaActor = RlActorId;
				RlBananaDelay = C.Param;
				RlBananaElapsed = 0.f;
				ActionParam += FString::Printf(TEXT(" 引爆%.2fs"), C.Param);
			}
		}
		break;
	default:
		bOk = Sim.UseProjectileWeapon(RlActorId, Used, C.Vel, C.Pos);
		if (bOk) ActionParam = FString::Printf(TEXT("速度(%.0f,%.0f) 目标(%.0f,%.0f)"), C.Vel.X, C.Vel.Y, C.Pos.X, C.Pos.Y);
		break;
	}
	if (!bOk) return false;

	bRlActionDone = true;
	BeginLogAction(Team, ActorDisplay, FString(WeaponInfo(Used).Name), ActionParam);
	AddLogParam(RlPickInfo);
	BeginAIActionReport(RlActorId, Used, false);
	UpdateAIActionEffect(false);
	return true;
}

void AMutinyGameMode::UpdateRlAI(float Dt)
{
	if (Screen != EAppScreen::Battle || bRoundEndPending) return;
	if (!CurrentTurn.bAI) return;

	if (!EnsureRlPolicy(CurrentTurn.Team))
	{
		// 权重缺失：退回规则 AI，保证能玩。
		const bool bBusy = Sim.IsBattleBusy() || Sim.HasActiveSeagull() || Sim.HasActiveBanana();
		if (!bBusy)
		{
			AITimer -= Dt;
			if (AITimer <= 0.f)
			{
				AITimer = 0.35f;
				ExecuteAITurn();
			}
		}
		return;
	}

	// 香蕉定时引爆（候选里的 Param）
	if (bRlBananaPending)
	{
		RlBananaElapsed += Dt;
		if (RlBananaElapsed >= RlBananaDelay)
		{
			if (Sim.IsResolving() && Sim.ResolvingActorId == RlBananaActor) Sim.DetonateBanana();
			bRlBananaPending = false;
		}
	}

	// 注意：这里不能用 IsBattleBusy()——它包含 bPlacing / bCannonAiming，
	// 而那正是 RL 自己刚进入的「多步子决策」状态（木箱/火药桶/船炮），
	// 用它会把 AI 自己锁死。真正需要等待的只有物理结算。
	if (Sim.IsResolving() || Sim.HasActiveSeagull() || Sim.HasActiveBanana()) return;

	RlStepTimer -= Dt;
	if (RlStepTimer > 0.f) return;
	// 10v10 一局决策步非常多（数百回合 × 每回合 3~4 步）：加快节奏，否则看一局要十几分钟。
	{
		const float Base = (Sim.TeamSize >= 8) ? 0.08f : 0.22f;
		static const float SpeedMul[3] = { 1.f, 0.35f, 0.08f }; // 正常 / 快 / 极速（G 键切换）
		RlStepTimer = Base * SpeedMul[FMath::Clamp(RlSpeedIndex, 0, 2)];
	}

	const ETeam Team = CurrentTurn.Team;
	TArray<float> Obs;
	Obs.SetNumUninitialized(MutinyRlObs::ObsDim);

	int32 Guard = 0;
	while (Guard++ < 24 && Screen == EAppScreen::Battle && !bRoundEndPending && CurrentTurn.bAI)
	{
		TArray<FRlCandidate> Cands;
		RlGenerateCandidates(Cands);
		if (Cands.Num() == 0)
		{
			RlEndTurn();
			break;
		}

		MutinyRlObs::Build(Sim, Team == ETeam::Blue ? 1 : 0, RlActorId, CurrentTeamSize, Team, Obs.GetData());
		TArray<float> Scores;
		int32 Idx = RlNetFor(Team).Select(Obs.GetData(), Cands, &Scores, RlTemperature);
		if (Idx < 0) Idx = RlHeuristicPick(Cands);
		RlPickInfo.Reset();
		if (Scores.Num() == Cands.Num() && Idx >= 0 && Idx < Scores.Num())
		{
			const float Best = Scores[Idx];
			float Second = -1e30f;
			for (int32 k = 0; k < Scores.Num(); ++k)
			{
				if (k != Idx && Scores[k] > Second) Second = Scores[k];
			}
			RlPickInfo = Scores.Num() > 1 ? FString::Printf(TEXT("RL %.2f / 次选 %.2f"), Best, Second) : FString::Printf(TEXT("RL %.2f"), Best);
		}

		bRlActionDone = false;
		bool bOk = Idx >= 0 && RlApplyCandidate(Cands[Idx]);
		if (!bOk)
		{
			// 策略选中的候选无法执行时退回启发式选择（与 eval.py 一致）。
			const int32 Alt = RlHeuristicPick(Cands);
			bRlActionDone = false;
			bOk = Alt >= 0 && Alt != Idx && RlApplyCandidate(Cands[Alt]);
			if (!bOk)
			{
				RlEndTurn();
				break;
			}
		}

		// 结算中 / 回合已结束 / 已发生一次可见动作 → 等下一帧继续
		if (Screen != EAppScreen::Battle || bRoundEndPending || !CurrentTurn.bAI) break;
		if (Sim.IsResolving() || Sim.HasActiveSeagull() || Sim.HasActiveBanana()) break;
		if (bRlActionDone) break;
	}
}