#include "Game/SMutinyViewport.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Fonts/FontMeasure.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/CoreStyle.h"
#include "Brushes/SlateColorBrush.h"
#include "Widgets/SNullWidget.h"
#include "Misc/Paths.h"

namespace
{
	const FLinearColor CText(0.96f, 0.95f, 0.89f, 1.f);
	const FLinearColor CGold(0.95f, 0.76f, 0.31f, 1.f);
	const FLinearColor CGoldDim(0.72f, 0.55f, 0.22f, 1.f);
	const FLinearColor CPanel(0.055f, 0.085f, 0.15f, 0.94f);
	const FLinearColor CPanel2(0.10f, 0.15f, 0.25f, 0.95f);
	const FLinearColor CDark(0.02f, 0.03f, 0.06f, 1.f);
	const FLinearColor CMuted(0.66f, 0.72f, 0.80f, 1.f);
	const FLinearColor CRed(0.851f, 0.290f, 0.227f, 1.f);
	const FLinearColor CBlue(0.227f, 0.482f, 0.851f, 1.f);
	const FLinearColor CGreen(0.40f, 0.78f, 0.38f, 1.f);
	const FLinearColor CTeal(0.35f, 0.82f, 0.78f, 1.f);
	const FLinearColor CPurple(0.72f, 0.42f, 0.92f, 1.f);

	FLinearColor WithAlpha(const FLinearColor& C, float A) { return FLinearColor(C.R, C.G, C.B, C.A * A); }
	FLinearColor Lighten(const FLinearColor& C, float F) { return FLinearColor(FMath::Min(1.f, C.R + F), FMath::Min(1.f, C.G + F), FMath::Min(1.f, C.B + F), C.A); }

	// Weapon hotkeys in EWeapon order: 1-9, 0, then Q W E R.
	const FKey GWeaponHotkeyKeys[NumWeapons] = {
		EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five,
		EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine, EKeys::Zero,
		EKeys::Q, EKeys::W, EKeys::E, EKeys::R
	};
	const TCHAR* GWeaponHotkeyNames[NumWeapons] = {
		TEXT("1"), TEXT("2"), TEXT("3"), TEXT("4"), TEXT("5"),
		TEXT("6"), TEXT("7"), TEXT("8"), TEXT("9"), TEXT("0"),
		TEXT("Q"), TEXT("W"), TEXT("E"), TEXT("R")
	};
}

// ---------------------------------------------------------------------------
// Construction / helpers
// ---------------------------------------------------------------------------

void SMutinyViewport::Construct(const FArguments& InArgs)
{
	GM = InArgs._GameMode;
	SetCanTick(true);
	SetVisibility(EVisibility::Visible);
	ChildSlot[SNullWidget::NullWidget];
	if (GM.IsValid())
	{
		GM->EnsureTextures();
		// Pre-cache all brushes so pointers stay stable while drawing.
		Brushes.Reserve(GM->SpriteTextures.Num() + GM->BackgroundTextures.Num() + 8);
		for (const auto& Pair : GM->BackgroundTextures) GetBrush(Pair.Key);
		for (const auto& Pair : GM->SpriteTextures) GetBrush(Pair.Key);
	}
}

void SMutinyViewport::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	Invalidate(EInvalidateWidgetReason::Paint);
}

FVector2D SMutinyViewport::LocalFromEvent(const FGeometry& Geo, const FPointerEvent& Ev) const
{
	return FVector2D(Geo.AbsoluteToLocal(Ev.GetScreenSpacePosition()));
}

const FSlateBrush* SMutinyViewport::GetBrush(FName Name) const
{
	if (Brushes.Contains(Name)) return Brushes.Find(Name);
	if (!GM.IsValid()) return nullptr;
	UTexture2D* Tex = GM->GetSprite(Name);
	if (!Tex) Tex = GM->GetBackground(Name);
	if (!Tex) return nullptr;
	FSlateBrush B;
	B.SetResourceObject(Tex);
	B.ImageSize = FVector2f(static_cast<float>(Tex->GetSizeX()), static_cast<float>(Tex->GetSizeY()));
	B.DrawAs = ESlateBrushDrawType::Image;
	B.Tiling = ESlateBrushTileType::NoTile;
	B.Margin = FMargin(0.f);
	const FSlateBrush& Added = Brushes.Add(Name, B);
	return &Added;
}

const FSlateBrush* SMutinyViewport::GetTerrainBrush() const
{
	if (!GM.IsValid() || !GM->TerrainTexture) return nullptr;
	if (TerrainBrushTex.Get() != GM->TerrainTexture)
	{
		TerrainBrushTex = GM->TerrainTexture;
		TerrainBrush = FSlateBrush();
		TerrainBrush.SetResourceObject(GM->TerrainTexture);
		TerrainBrush.ImageSize = FVector2f(static_cast<float>(GM->TerrainTexW), static_cast<float>(GM->TerrainTexH));
		TerrainBrush.DrawAs = ESlateBrushDrawType::Image;
		TerrainBrush.Tiling = ESlateBrushTileType::NoTile;
		TerrainBrush.Margin = FMargin(0.f);
	}
	return &TerrainBrush;
}

FVector2D SMutinyViewport::MeasureText(const FString& Text, float FontSize, bool bBold) const
{
	FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(FName(bBold ? TEXT("Bold") : TEXT("Regular")), FontSize);
	TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	return FVector2D(Measure->Measure(Text, Font));
}

void SMutinyViewport::DrawBox(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Color) const
{
	if (Size.X <= 0.f || Size.Y <= 0.f || Color.A <= 0.001f) return;
	FSlateColorBrush Brush(FLinearColor::White);
	FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(FVector2f(static_cast<float>(Size.X), static_cast<float>(Size.Y)), FSlateLayoutTransform(FVector2f(static_cast<float>(Pos.X), static_cast<float>(Pos.Y)))), &Brush, ESlateDrawEffect::None, Color);
}

void SMutinyViewport::DrawFrame(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Color, float Thick) const
{
	DrawBox(Out, Layer, Geo, Pos, FVector2D(Size.X, Thick), Color);
	DrawBox(Out, Layer, Geo, FVector2D(Pos.X, Pos.Y + Size.Y - Thick), FVector2D(Size.X, Thick), Color);
	DrawBox(Out, Layer, Geo, Pos, FVector2D(Thick, Size.Y), Color);
	DrawBox(Out, Layer, Geo, FVector2D(Pos.X + Size.X - Thick, Pos.Y), FVector2D(Thick, Size.Y), Color);
}

void SMutinyViewport::DrawText(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FString& Text, const FVector2D& Pos, float FontSize, const FLinearColor& Color, bool bBold, float AlignX) const
{
	if (Text.IsEmpty()) return;
	FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(FName(bBold ? TEXT("Bold") : TEXT("Regular")), FontSize);
	Font.OutlineSettings.OutlineSize = 1;
	Font.OutlineSettings.OutlineColor = FLinearColor(0.02f, 0.03f, 0.05f, 0.85f);
	FVector2D DrawPos = Pos;
	if (AlignX != 0.f)
	{
		FVector2D M = MeasureText(Text, FontSize, bBold);
		DrawPos.X -= M.X * AlignX;
	}
	FSlateDrawElement::MakeText(Out, Layer, Geo.ToPaintGeometry(FVector2f(4000.f, FontSize * 2.2f), FSlateLayoutTransform(FVector2f(static_cast<float>(DrawPos.X), static_cast<float>(DrawPos.Y)))), Text, Font, ESlateDrawEffect::None, Color);
}

void SMutinyViewport::DrawTextCentered(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FString& Text, const FVector2D& Center, float FontSize, const FLinearColor& Color, bool bBold) const
{
	FVector2D M = MeasureText(Text, FontSize, bBold);
	FVector2D Pos(Center.X - M.X * 0.5f, Center.Y - M.Y * 0.5f);
	DrawText(Out, Layer, Geo, Text, Pos, FontSize, Color, bBold, 0.f);
}

void SMutinyViewport::DrawTexture(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FSlateBrush* Brush, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Tint) const
{
	if (!Brush) return;
	FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(FVector2f(static_cast<float>(Size.X), static_cast<float>(Size.Y)), FSlateLayoutTransform(FVector2f(static_cast<float>(Pos.X), static_cast<float>(Pos.Y)))), Brush, ESlateDrawEffect::None, Tint);
}

void SMutinyViewport::DrawSprite(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, FName Sprite, const FVector2D& Center, const FVector2D& Size, const FLinearColor& Tint) const
{
	const FSlateBrush* Brush = GetBrush(Sprite);
	if (!Brush) return;
	DrawTexture(Out, Layer, Geo, Brush, FVector2D(Center.X - Size.X * 0.5f, Center.Y - Size.Y * 0.5f), Size, Tint);
}

void SMutinyViewport::DrawRotatedTexture(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FSlateBrush* Brush, const FVector2D& Center, const FVector2D& Size, float AngleRad, const FLinearColor& Tint) const
{
	if (!Brush) return;
	FSlateDrawElement::MakeRotatedBox(Out, Layer, Geo.ToPaintGeometry(FVector2f(static_cast<float>(Size.X), static_cast<float>(Size.Y)), FSlateLayoutTransform(FVector2f(static_cast<float>(Center.X - Size.X * 0.5f), static_cast<float>(Center.Y - Size.Y * 0.5f)))), Brush, ESlateDrawEffect::None, AngleRad, TOptional<FVector2f>(FVector2f(0.5f, 0.5f)), FSlateDrawElement::RelativeToElement, Tint);
}

void SMutinyViewport::DrawCircle(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2D& Center, float Radius, const FLinearColor& Color, float Thick, int32 Segments) const
{
	if (Radius <= 0.5f) return;
	TArray<FVector2f> Pts;
	Pts.Reserve(Segments + 1);
	for (int32 i = 0; i <= Segments; ++i)
	{
		float A = (static_cast<float>(i) / Segments) * 2.f * PI;
		Pts.Add(FVector2f(static_cast<float>(Center.X + FMath::Cos(A) * Radius), static_cast<float>(Center.Y + FMath::Sin(A) * Radius)));
	}
	FSlateDrawElement::MakeLines(Out, Layer, Geo.ToPaintGeometry(), MoveTemp(Pts), ESlateDrawEffect::None, Color, true, Thick);
}

void SMutinyViewport::DrawDashedPolyline(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const TArray<FVector2D>& Points, const FLinearColor& Color, float Thick, float DashLen, float GapLen) const
{
	if (Points.Num() < 2) return;
	TArray<FVector2f> Current;
	bool bInDash = true;
	float Left = DashLen;
	auto Flush = [&]()
	{
		if (Current.Num() >= 2)
		{
			FSlateDrawElement::MakeLines(Out, Layer, Geo.ToPaintGeometry(), Current, ESlateDrawEffect::None, Color, true, Thick);
		}
		Current.Reset();
	};
	for (int32 i = 1; i < Points.Num(); ++i)
	{
		FVector2D A = Points[i - 1];
		FVector2D B = Points[i];
		FVector2D D = B - A;
		float SegLen = D.Size();
		if (SegLen < 0.01f) continue;
		FVector2D Dir = D / SegLen;
		float Rem = SegLen;
		FVector2D Cur = A;
		while (Rem > 0.001f)
		{
			float Take = FMath::Min(Rem, Left);
			FVector2D Next = Cur + Dir * Take;
			if (bInDash)
			{
				if (Current.Num() == 0) Current.Add(FVector2f(static_cast<float>(Cur.X), static_cast<float>(Cur.Y)));
				Current.Add(FVector2f(static_cast<float>(Next.X), static_cast<float>(Next.Y)));
			}
			Cur = Next;
			Rem -= Take;
			Left -= Take;
			if (Left <= 0.001f)
			{
				if (bInDash) Flush();
				bInDash = !bInDash;
				Left = bInDash ? DashLen : GapLen;
			}
		}
	}
	Flush();
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

FBox2D SMutinyViewport::GetWeaponPanelRect(const FVector2D& Size) const
{
	float W = FMath::Min(Size.X - 24.f, 1240.f);
	float H = 136.f;
	return FBox2D(FVector2D((Size.X - W) * 0.5f, Size.Y - H - 12.f), FVector2D((Size.X + W) * 0.5f, Size.Y - 12.f));
}

FBox2D SMutinyViewport::GetMinimapRect(const FVector2D& Size) const
{
	float W = FMath::Clamp(Size.X * 0.145f, 180.f, 240.f);
	float H = W * 0.5625f;
	if (GM.IsValid() && GM->Sim.MapW > 0)
	{
		H = W * static_cast<float>(GM->Sim.MapH) / static_cast<float>(GM->Sim.MapW);
	}
	return FBox2D(FVector2D(16.f, 16.f), FVector2D(16.f + W, 16.f + H));
}

TArray<FBox2D> SMutinyViewport::GetWeaponSlotRects(const FVector2D& Size) const
{
	TArray<FBox2D> Rects;
	Rects.SetNum(NumWeapons);
	FBox2D Panel = GetWeaponPanelRect(Size);
	float AreaStart = Panel.Min.X + 132.f;
	float AreaEnd = Panel.Max.X - 126.f;
	float Gap = 4.f;
	float Slot = FMath::FloorToFloat(FMath::Min(56.f, (AreaEnd - AreaStart - Gap * (NumWeapons - 1)) / NumWeapons));
	Slot = FMath::Max(Slot, 26.f);
	float Total = Slot * NumWeapons + Gap * (NumWeapons - 1);
	float X0 = AreaStart + (AreaEnd - AreaStart - Total) * 0.5f;
	float Y0 = Panel.Min.Y + (Panel.GetSize().Y - Slot) * 0.5f - 6.f;
	for (int32 i = 0; i < NumWeapons; ++i)
	{
		float X = X0 + i * (Slot + Gap);
		Rects[i] = FBox2D(FVector2D(X, Y0), FVector2D(X + Slot, Y0 + Slot));
	}
	return Rects;
}

TArray<FUIButton> SMutinyViewport::BuildButtons(const FVector2D& Size) const
{
	TArray<FUIButton> Out;
	if (!GM.IsValid()) return Out;
	auto Add = [&](float X, float Y, float W, float H, const FString& Label, FName Action, bool bEnabled = true, bool bPrimary = false, bool bCustom = false, const TCHAR* Shortcut = nullptr, FKey Key = FKey())
	{
		FUIButton B;
		B.Rect = FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H));
		B.Label = Label;
		B.Action = Action;
		B.bEnabled = bEnabled;
		B.bPrimary = bPrimary;
		B.bCustom = bCustom;
		if (Shortcut) B.Shortcut = Shortcut;
		B.ShortcutKey = Key;
		Out.Add(B);
	};

	switch (GM->Screen)
	{
	case EAppScreen::MainMenu:
	{
		float BW = FMath::Clamp(Size.X * 0.26f, 330.f, 430.f);
		float BH = 60.f;
		float Gap = 14.f;
		int32 N = 5;
		float Total = N * BH + (N - 1) * Gap;
		float StartY = FMath::Clamp(Size.Y * 0.46f, 260.f, Size.Y - Total - 30.f);
		float X = (Size.X - BW) * 0.5f;
		Add(X, StartY, BW, BH, TEXT("单人打 AI"), FName("Menu_Solo"), true, true, false, TEXT("1"), EKeys::One);
		Add(X, StartY + (BH + Gap), BW, BH, TEXT("双人合作打 AI"), FName("Menu_Coop"), true, false, false, TEXT("2"), EKeys::Two);
		Add(X, StartY + (BH + Gap) * 2, BW, BH, TEXT("红蓝热座对战（三局两胜）"), FName("Menu_PVP"), true, false, false, TEXT("3"), EKeys::Three);
		Add(X, StartY + (BH + Gap) * 3, BW, BH, TEXT("操作说明"), FName("Menu_HowTo"), true, false, false, TEXT("4"), EKeys::Four);
		Add(X, StartY + (BH + Gap) * 4, BW, BH, TEXT("退出游戏"), FName("Menu_Quit"), true, false, false, TEXT("5"), EKeys::Five);
		break;
	}
	case EAppScreen::Setup:
	{
		Add(26.f, 24.f, 140.f, 42.f, TEXT("返回"), FName("Menu"), true, false, false, TEXT("Esc"), EKeys::Escape);
		if (GM->Mode != EGameModeType::PVP)
		{
			float CardW = FMath::Clamp((Size.X - 150.f - 48.f) / 3.f, 270.f, 390.f);
			float CardH = CardW * 0.60f;
			float TotalW = 3.f * CardW + 48.f;
			float X0 = (Size.X - TotalW) * 0.5f;
			float Y = 140.f;
			const EMapId Maps[3] = { EMapId::Docks, EMapId::Archipelago, EMapId::Flagship };
			const FName Acts[3] = { FName("Map_Docks"), FName("Map_Archipelago"), FName("Map_Flagship") };
			const TCHAR* MapKeyLabels[3] = { TEXT("1"), TEXT("2"), TEXT("3") };
			const FKey MapKeyCodes[3] = { EKeys::One, EKeys::Two, EKeys::Three };
			for (int32 i = 0; i < 3; ++i)
			{
				Add(X0 + i * (CardW + 24.f), Y, CardW, CardH, FString(), Acts[i], true, false, true, MapKeyLabels[i], MapKeyCodes[i]);
			}
		}
		float RowY = (GM->Mode == EGameModeType::PVP) ? 400.f : (140.f + FMath::Clamp((Size.X - 150.f - 48.f) / 3.f, 270.f, 390.f) * 0.60f + 70.f);
		float CX = Size.X * 0.5f;
		Add(CX - 340.f, RowY, 48.f, 48.f, TEXT("-"), FName("Setup_SizeMinus"), true, false, false, TEXT("-"), EKeys::Hyphen);
		Add(CX + 292.f, RowY, 48.f, 48.f, TEXT("+"), FName("Setup_SizePlus"), true, false, false, TEXT("="), EKeys::Equals);
		if (GM->Mode == EGameModeType::Solo)
		{
			FString AiLabel = TEXT("AI 对手：规则 AI（AI 执蓝 / 你执红）");
			if (GM->bRlSpectate) AiLabel = TEXT("观战：RL 红方 vs RL 蓝方（AI 自动对打）");
			else if (GM->bUseRlAI)
			{
				AiLabel = GM->RlAiTeam == ETeam::Blue
					? FString(TEXT("AI 对手：RL 策略执蓝（你执红）"))
					: FString(TEXT("AI 对手：RL 策略执红（你执蓝）"));
			}
			Add(CX - 170.f, RowY - 62.f, 340.f, 44.f, AiLabel, FName("Setup_ToggleAI"), true, false, false, TEXT("R"), EKeys::R);
		}
		Add(CX - 150.f, RowY + 84.f, 300.f, 62.f, TEXT("开始对局"), FName("Setup_Start"), true, true, false, TEXT("Enter"), EKeys::Enter);
		break;
	}
	case EAppScreen::HowTo:
	{
		Add((Size.X - 220.f) * 0.5f, Size.Y - 78.f, 220.f, 52.f, TEXT("返回"), FName("Menu"), true, true, false, TEXT("Esc"), EKeys::Escape);
		break;
	}
	case EAppScreen::Placement:
	{
		Add(Size.X - 156.f, 20.f, 136.f, 38.f, TEXT("返回菜单"), FName("Menu"), true, false, false, TEXT("Esc"), EKeys::Escape);
		if (!GM->CurrentPlacer.bAI)
		{
			float PW = FMath::Min(Size.X - 40.f, 760.f);
			float PH = 112.f;
			float PX = (Size.X - PW) * 0.5f;
			float PY = Size.Y - PH - 12.f;
			ETeam T = GM->CurrentPlacer.Team;
			bool bCanCap = GM->Sim.CanPlaceType(T, true);
			bool bCanCrew = GM->Sim.CanPlaceType(T, false);
			int32 CrewLeft = GM->Sim.CrewCount() - (GM->Sim.NumPlaced(T) - GM->Sim.NumCaptainsPlaced(T));
			Add(PX + 30.f, PY + 36.f, 190.f, 52.f, FString::Printf(TEXT("队长 %s"), bCanCap ? TEXT("(剩1)") : TEXT("(已放)")), FName("Place_Captain"), bCanCap, GM->bPlaceCaptain && bCanCap, false, TEXT("1"), EKeys::One);
			Add(PX + 240.f, PY + 36.f, 190.f, 52.f, FString::Printf(TEXT("船员 (剩%d)"), FMath::Max(0, CrewLeft)), FName("Place_Crew"), bCanCrew, !GM->bPlaceCaptain && bCanCrew, false, TEXT("2"), EKeys::Two);
		}
		break;
	}
	case EAppScreen::Battle:
	{
		if (GM->CanHumanAct())
		{
			FBox2D Panel = GetWeaponPanelRect(Size);
			float AX = Panel.Max.X - 124.f;
			float AY = Panel.Min.Y + 14.f;
			bool bBusy = GM->Sim.IsBattleBusy() || GM->Sim.IsResolving() || GM->Sim.HasActiveSeagull();
			if (GM->Sim.IsPlacing())
			{
				Add(AX, AY + 30.f, 110.f, 50.f, TEXT("完成放置"), FName("Battle_FinishPlace"), true, true, false, TEXT("空格"), EKeys::SpaceBar);
			}
			else if (GM->Sim.IsPiecesMode())
			{
				Add(AX, AY + 30.f, 110.f, 50.f, TEXT("完成投掷"), FName("Battle_FinishPlace"), !bBusy, true, false, TEXT("空格"), EKeys::SpaceBar);
			}
			else
			{
				const FPirate* Actor = GM->SelectedPirateId >= 0 ? GM->Sim.FindPirate(GM->SelectedPirateId) : nullptr;
				bool bCanThrow = Actor && Actor->bAlive && !Actor->bUsedThrowSelf && !bBusy;
				Add(AX, AY + 14.f, 110.f, 42.f, Actor && Actor->bUsedThrowSelf ? TEXT("已抛飞") : TEXT("抛飞移动"), FName("Battle_SelfThrow"), bCanThrow, false, false, TEXT("F"), EKeys::F);
				Add(AX, AY + 64.f, 110.f, 42.f, TEXT("结束回合"), FName("Battle_EndGo"), !bBusy, false, false, TEXT("空格"), EKeys::SpaceBar);
				if (GM->SelectedPirateId < 0)
				{
					// End-turn is still reachable without selecting a pirate.
				}
			}
		}
		break;
	}
	case EAppScreen::RoundEnd:
	case EAppScreen::MatchEnd:
	{
		// Review page tabs (top-right).
		const float TabW = 118.f, TabH = 32.f, TabGap = 6.f;
		const float TabsX = Size.X - 24.f - (4.f * TabW + 3.f * TabGap);
		const float TabsY = 26.f;
		const TCHAR* TabNames[4] = { TEXT("总览"), TEXT("红方战绩"), TEXT("蓝方战绩"), TEXT("武器统计") };
		for (int32 i = 0; i < 4; ++i)
		{
			Add(TabsX + i * (TabW + TabGap), TabsY, TabW, TabH, TabNames[i], FName(*FString::Printf(TEXT("Review_Page%d"), i)), true, GM->ReviewPage == i);
		}
		// Bottom action buttons.
		const float BW = 230.f, BH = 48.f;
		const float CX = Size.X * 0.5f;
		const float Y = Size.Y - BH - 14.f;
		if (GM->Screen == EAppScreen::RoundEnd)
		{
			Add(CX - BW - 12.f, Y, BW, BH, GM->Mode == EGameModeType::PVP ? TEXT("下一局") : TEXT("再来一局"), FName("Round_Next"), true, true, false, TEXT("Enter"), EKeys::Enter);
		}
		else
		{
			Add(CX - BW - 12.f, Y, BW, BH, TEXT("再来一场"), FName("Match_Rematch"), true, true, false, TEXT("Enter"), EKeys::Enter);
		}
		Add(CX + 12.f, Y, BW, BH, TEXT("返回菜单"), FName("Menu"), true, false, false, TEXT("Esc"), EKeys::Escape);
		break;
	}
	default: break;
	}
	return Out;
}

void SMutinyViewport::DispatchAction(FName Action)
{
	if (!GM.IsValid()) return;
	if (Action == FName("Menu")) { GM->ActionBackToMenu(); return; }
	if (Action == FName("Menu_Solo")) { GM->ActionOpenMode(EGameModeType::Solo); return; }
	if (Action == FName("Menu_Coop")) { GM->ActionOpenMode(EGameModeType::Coop); return; }
	if (Action == FName("Menu_PVP")) { GM->ActionOpenMode(EGameModeType::PVP); return; }
	if (Action == FName("Menu_HowTo")) { GM->ActionOpenHowTo(); return; }
	if (Action == FName("Menu_Quit")) { GM->ActionQuit(); return; }
	if (Action == FName("Map_Docks")) { GM->ActionSetupSelectMap(EMapId::Docks); return; }
	if (Action == FName("Map_Archipelago")) { GM->ActionSetupSelectMap(EMapId::Archipelago); return; }
	if (Action == FName("Map_Flagship")) { GM->ActionSetupSelectMap(EMapId::Flagship); return; }
	if (Action == FName("Setup_SizeMinus")) { GM->ActionSetupAdjustSize(-1); return; }
	if (Action == FName("Setup_SizePlus")) { GM->ActionSetupAdjustSize(1); return; }
	if (Action == FName("Setup_ToggleAI")) { GM->ActionSetupToggleAI(); return; }
	if (Action == FName("Setup_Start")) { GM->ActionSetupStart(); return; }
	if (Action == FName("Place_Captain")) { GM->SetPlacementCaptain(true); return; }
	if (Action == FName("Place_Crew")) { GM->SetPlacementCaptain(false); return; }
	if (Action == FName("Battle_FinishPlace")) { GM->FinishPlacementsAction(); return; }
	if (Action == FName("Battle_SelfThrow")) { GM->ToggleSelfThrow(); return; }
	if (Action == FName("Battle_EndGo")) { GM->EndGoAction(); return; }
	if (Action == FName("Round_Next")) { GM->ActionRoundEndNext(); return; }
	if (Action == FName("Match_Rematch")) { GM->ActionMatchEndRematch(); return; }
	if (Action == FName("Review_Page0")) { GM->ActionSetReviewPage(0); return; }
	if (Action == FName("Review_Page1")) { GM->ActionSetReviewPage(1); return; }
	if (Action == FName("Review_Page2")) { GM->ActionSetReviewPage(2); return; }
	if (Action == FName("Review_Page3")) { GM->ActionSetReviewPage(3); return; }
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

FReply SMutinyViewport::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!GM.IsValid()) return FReply::Unhandled();
	FVector2D Size(MyGeometry.GetLocalSize());
	MouseLocal = LocalFromEvent(MyGeometry, MouseEvent);
	bHasMouseLocal = true;
	GM->OnMouseMove(MouseLocal, Size);

	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		TArray<FUIButton> Buttons = BuildButtons(Size);
		for (const FUIButton& B : Buttons)
		{
			if (B.Rect.IsInside(MouseLocal))
			{
				if (B.bEnabled) DispatchAction(B.Action);
				return FReply::Handled();
			}
		}
		if (GM->Screen == EAppScreen::Battle)
		{
			if (GM->CanHumanAct())
			{
				FBox2D Mini = GetMinimapRect(Size);
				if (Mini.IsInside(MouseLocal))
				{
					FVector2D Uv((MouseLocal.X - Mini.Min.X) / FMath::Max(1.f, static_cast<float>(Mini.GetSize().X)), (MouseLocal.Y - Mini.Min.Y) / FMath::Max(1.f, static_cast<float>(Mini.GetSize().Y)));
					GM->CenterCameraOn(FVector2D(Uv.X * GM->Sim.MapW, Uv.Y * GM->Sim.MapH));
					return FReply::Handled();
				}
				if (GM->SelectedPirateId >= 0 && !GM->Sim.IsBattleBusy() && !GM->Sim.IsResolving() && !GM->Sim.IsPiecesMode())
				{
					TArray<FBox2D> Slots = GetWeaponSlotRects(Size);
					for (int32 i = 0; i < Slots.Num(); ++i)
					{
						if (Slots[i].IsInside(MouseLocal)) { GM->SelectWeapon(i); return FReply::Handled(); }
					}
				}
				FBox2D Panel = GetWeaponPanelRect(Size);
				if (Panel.IsInside(MouseLocal)) return FReply::Handled();
			}
			FVector2D World = GM->ScreenToWorld(MouseLocal, Size);
			GM->HandleWorldLeftDown(World, Size);
			return FReply::Handled().CaptureMouse(SharedThis(this));
		}
		if (GM->Screen == EAppScreen::Placement)
		{
			FVector2D World = GM->ScreenToWorld(MouseLocal, Size);
			GM->HandlePlacementClick(World);
			return FReply::Handled();
		}
		return FReply::Handled();
	}
	if (MouseEvent.GetEffectingButton() == EKeys::RightMouseButton)
	{
		if (GM->Screen == EAppScreen::Battle) GM->HandleWorldRightClick();
		return FReply::Handled();
	}
	if (MouseEvent.GetEffectingButton() == EKeys::MiddleMouseButton)
	{
		bPanning = true;
		LastPanLocal = MouseLocal;
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	return FReply::Unhandled();
}

FReply SMutinyViewport::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!GM.IsValid()) return FReply::Unhandled();
	FVector2D Size(MyGeometry.GetLocalSize());
	MouseLocal = LocalFromEvent(MyGeometry, MouseEvent);
	bHasMouseLocal = true;
	if (MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		if (GM->Screen == EAppScreen::Battle)
		{
			FVector2D World = GM->ScreenToWorld(MouseLocal, Size);
			GM->HandleWorldLeftUp(World, Size);
		}
		return FReply::Handled().ReleaseMouseCapture();
	}
	if (MouseEvent.GetEffectingButton() == EKeys::MiddleMouseButton)
	{
		bPanning = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}

FReply SMutinyViewport::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!GM.IsValid()) return FReply::Unhandled();
	FVector2D Size(MyGeometry.GetLocalSize());
	MouseLocal = LocalFromEvent(MyGeometry, MouseEvent);
	bHasMouseLocal = true;
	GM->OnMouseMove(MouseLocal, Size);
	if (bPanning)
	{
		GM->PanCamera(MouseLocal - LastPanLocal, Size);
		LastPanLocal = MouseLocal;
		return FReply::Handled();
	}
	return FReply::Handled();
}

FReply SMutinyViewport::OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent)
{
	if (!GM.IsValid()) return FReply::Unhandled();
	GM->OnWheel(MouseEvent.GetWheelDelta());
	return FReply::Handled();
}

FReply SMutinyViewport::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	if (!GM.IsValid()) return FReply::Unhandled();
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape)
	{
		if (GM->Screen == EAppScreen::MainMenu) return FReply::Handled();
		if (GM->Screen == EAppScreen::Battle)
		{
			GM->HandleWorldRightClick();
		}
		else
		{
			GM->ActionBackToMenu();
		}
		return FReply::Handled();
	}
	if (Key == EKeys::SpaceBar && GM->Screen == EAppScreen::Battle)
	{
		if (GM->Sim.IsPlacing()) GM->FinishPlacementsAction();
		else GM->EndGoAction();
		return FReply::Handled();
	}
	if (GM->Screen == EAppScreen::Battle)
	{
		if (Key == EKeys::Enter)
		{
			if (GM->Sim.IsPlacing()) GM->FinishPlacementsAction();
			else GM->EndGoAction();
			return FReply::Handled();
		}
		if (Key == EKeys::F)
		{
			GM->ToggleSelfThrow();
			return FReply::Handled();
		}
		for (int32 i = 0; i < NumWeapons; ++i)
		{
			if (Key == GWeaponHotkeyKeys[i])
			{
				GM->SelectWeapon(i);
				return FReply::Handled();
			}
		}
	}
	if (GM->Screen == EAppScreen::RoundEnd || GM->Screen == EAppScreen::MatchEnd)
	{
		if (Key == EKeys::Left) { GM->ActionStepReviewPage(-1); return FReply::Handled(); }
		if (Key == EKeys::Right || Key == EKeys::Tab) { GM->ActionStepReviewPage(1); return FReply::Handled(); }
	}
	if (GM->Screen == EAppScreen::Setup && Key == EKeys::T)
	{
		GM->ActionSetupToggleTemp();
		return FReply::Handled();
	}
	// 观战加速档：正常 → 快 → 极速 → 正常（10v10 一局决策步非常多，慢速看一局要十几分钟）
	if (Key == EKeys::G && GM->IsRlSpectate() && GM->Screen == EAppScreen::Battle)
	{
		GM->ActionToggleRlSpeed();
		return FReply::Handled();
	}
	// Button shortcuts for the current screen.
	TArray<FUIButton> Buttons = BuildButtons(FVector2D(MyGeometry.GetLocalSize()));
	for (const FUIButton& B : Buttons)
	{
		if (B.bEnabled && B.ShortcutKey.IsValid() && B.ShortcutKey == Key)
		{
			DispatchAction(B.Action);
			return FReply::Handled();
		}
	}
	return FReply::Unhandled();
}

// ---------------------------------------------------------------------------
// Paint
// ---------------------------------------------------------------------------

int32 SMutinyViewport::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	if (!GM.IsValid()) return LayerId;
	FVector2D Size(AllottedGeometry.GetLocalSize());
	GM->OnViewportSize(Size);
	if (FSlateApplication::IsInitialized())
	{
		FVector2D Cursor = FVector2D(FSlateApplication::Get().GetCursorPos());
		FVector2D CursorLocal = FVector2D(AllottedGeometry.AbsoluteToLocal(Cursor));
		// On some DPI-scaled setups the queried cursor lands outside the viewport even though the
		// mouse is inside. Only trust it when in bounds, otherwise keep the local mouse-event position.
		if (CursorLocal.X >= 0.f && CursorLocal.Y >= 0.f && CursorLocal.X <= Size.X && CursorLocal.Y <= Size.Y)
		{
			MouseLocal = CursorLocal;
			bHasMouseLocal = true;
		}
		else if (!bHasMouseLocal)
		{
			MouseLocal = Size * 0.5f;
			bHasMouseLocal = true;
		}
	}
	GM->OnMouseMove(MouseLocal, Size);

	int32 Layer = LayerId;
	TArray<FUIButton> Buttons = BuildButtons(Size);

	switch (GM->Screen)
	{
	case EAppScreen::MainMenu:
		DrawWorldBackground(OutDrawElements, Layer, AllottedGeometry, Size, EMapId::Docks);
		DrawMainMenu(OutDrawElements, Layer, AllottedGeometry, Size);
		DrawButtons(OutDrawElements, Layer, AllottedGeometry, Size, Buttons);
		break;
	case EAppScreen::Setup:
	{
		// Backdrop on its own layer so the selected map's thumbnail (same texture as the
		// backdrop) is not swallowed by Slate's batching of the backdrop quad.
		DrawWorldBackground(OutDrawElements, LayerId, AllottedGeometry, Size, GM->Mode == EGameModeType::PVP ? EMapId::Archipelago : GM->SetupMap);
		int32 ContentLayer = LayerId + 1;
		DrawSetup(OutDrawElements, ContentLayer, AllottedGeometry, Size);
		DrawButtons(OutDrawElements, ContentLayer, AllottedGeometry, Size, Buttons);
		Layer = ContentLayer + 1;
		break;
	}
	case EAppScreen::HowTo:
		DrawWorldBackground(OutDrawElements, Layer, AllottedGeometry, Size, EMapId::Flagship);
		DrawHowTo(OutDrawElements, Layer, AllottedGeometry, Size);
		DrawButtons(OutDrawElements, Layer, AllottedGeometry, Size, Buttons);
		break;
	case EAppScreen::Placement:
		DrawWorldBackground(OutDrawElements, Layer, AllottedGeometry, Size, GM->CurrentMap);
		DrawWorld(OutDrawElements, Layer, AllottedGeometry, Size);
		DrawPlacementHUD(OutDrawElements, Layer, AllottedGeometry, Size);
		DrawButtons(OutDrawElements, Layer, AllottedGeometry, Size, Buttons);
		break;
	case EAppScreen::Battle:
		DrawWorldBackground(OutDrawElements, Layer, AllottedGeometry, Size, GM->CurrentMap);
		DrawWorld(OutDrawElements, Layer, AllottedGeometry, Size);
		DrawBattleHUD(OutDrawElements, Layer, AllottedGeometry, Size);
		DrawButtons(OutDrawElements, Layer, AllottedGeometry, Size, Buttons);
		break;
	case EAppScreen::RoundEnd:
		DrawWorldBackground(OutDrawElements, Layer, AllottedGeometry, Size, GM->CurrentMap);
		DrawWorld(OutDrawElements, Layer, AllottedGeometry, Size);
		DrawBox(OutDrawElements, Layer++, AllottedGeometry, FVector2D::ZeroVector, Size, FLinearColor(0.02f, 0.03f, 0.06f, 0.72f));
		DrawRoundEnd(OutDrawElements, Layer, AllottedGeometry, Size);
		DrawButtons(OutDrawElements, Layer, AllottedGeometry, Size, Buttons);
		break;
	case EAppScreen::MatchEnd:
		DrawWorldBackground(OutDrawElements, Layer, AllottedGeometry, Size, GM->CurrentMap);
		DrawBox(OutDrawElements, Layer++, AllottedGeometry, FVector2D::ZeroVector, Size, FLinearColor(0.02f, 0.03f, 0.06f, 0.72f));
		DrawMatchEnd(OutDrawElements, Layer, AllottedGeometry, Size);
		DrawButtons(OutDrawElements, Layer, AllottedGeometry, Size, Buttons);
		break;
	}
	return Layer + 1;
}

void SMutinyViewport::DrawWorldBackground(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2D& Size, EMapId Map) const
{
	const FMapInfo& MI = MapInfo(Map);
	const FSlateBrush* Bg = GetBrush(FName(MI.Background));
	if (Bg)
	{
		DrawTexture(Out, Layer, Geo, Bg, FVector2D::ZeroVector, Size, FLinearColor::White);
	}
	else
	{
		DrawBox(Out, Layer, Geo, FVector2D::ZeroVector, Size, FLinearColor(0.2f, 0.45f, 0.65f, 1.f));
	}

	// Slowly drifting cloud layer for a bit of life.
	const FSlateBrush* Cloud = GetBrush(FName("cloud"));
	if (Cloud)
	{
		float CloudW = Size.X * 0.16f;
		float CloudH = CloudW * 120.f / 260.f;
		for (int32 i = 0; i < 3; ++i)
		{
			float Speed = 7.f + i * 3.f;
			float X = FMath::Fmod(static_cast<float>(GM->ScreenTime) * Speed + i * Size.X * 0.43f, Size.X + CloudW) - CloudW;
			float Y = Size.Y * (0.06f + 0.055f * i);
			DrawTexture(Out, Layer, Geo, Cloud, FVector2D(X, Y), FVector2D(CloudW, CloudH), FLinearColor(1.f, 1.f, 1.f, 0.30f));
		}
	}
}

// ---------------------------------------------------------------------------
// World rendering
// ---------------------------------------------------------------------------

void SMutinyViewport::DrawWorld(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const
{
	if (!GM.IsValid()) return;
	const MutinySim& Sim = GM->Sim;
	const float Zoom = GM->GetZoom(Size);
	auto W2S = [&](const FVector2D& W) { return GM->WorldToScreen(W, Size); };

	// Placement half overlay.
	if (GM->Screen == EAppScreen::Placement)
	{
		ETeam Team = GM->CurrentPlacer.Team;
		const FLinearColor TeamC = Team == ETeam::Red ? CRed : CBlue;
		float HalfX = Sim.MapW * 0.5f;
		if (Team == ETeam::Red)
		{
			FVector2D A = W2S(FVector2D(0.f, 0.f));
			FVector2D B = W2S(FVector2D(HalfX, static_cast<float>(Sim.MapH)));
			DrawBox(Out, Layer, Geo, A, B - A, WithAlpha(TeamC, 0.07f));
		}
		else
		{
			FVector2D A = W2S(FVector2D(HalfX, 0.f));
			FVector2D B = W2S(FVector2D(static_cast<float>(Sim.MapW), static_cast<float>(Sim.MapH)));
			DrawBox(Out, Layer, Geo, A, B - A, WithAlpha(TeamC, 0.07f));
		}
	}

	// Terrain texture.
	const FSlateBrush* WorldTerrainBrush = GetTerrainBrush();
	if (WorldTerrainBrush)
	{
		FVector2D Origin = W2S(FVector2D(0.f, 0.f));
		DrawTexture(Out, Layer, Geo, WorldTerrainBrush, Origin, FVector2D(Sim.MapW * Zoom, Sim.MapH * Zoom), FLinearColor::White);
	}

	// Water.
	FVector2D WaterTop = W2S(FVector2D(0.f, static_cast<float>(Sim.WaterY)));
	FLinearColor SeaCol;
	if (Sim.MapId == EMapId::Docks) SeaCol = FLinearColor(0.11f, 0.42f, 0.62f, 0.56f);
	else if (Sim.MapId == EMapId::Archipelago) SeaCol = FLinearColor(0.10f, 0.36f, 0.48f, 0.58f);
	else SeaCol = FLinearColor(0.06f, 0.16f, 0.30f, 0.68f);
	DrawBox(Out, Layer, Geo, FVector2D(0.f, WaterTop.Y), FVector2D(Size.X, FMath::Max(0.f, Size.Y - WaterTop.Y)), SeaCol);

	// Foam lines.
	{
		TArray<FVector2f> Foam;
		FVector2D W0 = GM->ScreenToWorld(FVector2D(0.f, WaterTop.Y), Size);
		FVector2D W1 = GM->ScreenToWorld(FVector2D(Size.X, WaterTop.Y), Size);
		float X0 = FMath::Max(0.f, static_cast<float>(W0.X));
		float X1 = FMath::Min(static_cast<float>(Sim.MapW), static_cast<float>(W1.X));
		int32 Samples = 70;
		for (int32 i = 0; i <= Samples; ++i)
		{
			float T = static_cast<float>(i) / Samples;
			float X = FMath::Lerp(X0, X1, T);
			float Y = Sim.WaterY + FMath::Sin(X * 0.012f + Sim.ElapsedTime * 2.2f) * 4.f + FMath::Sin(X * 0.004f - Sim.ElapsedTime * 1.3f) * 5.f;
			Foam.Add(FVector2f(static_cast<float>(GM->WorldToScreen(FVector2D(X, Y), Size).X), static_cast<float>(GM->WorldToScreen(FVector2D(X, Y), Size).Y)));
		}
		FSlateDrawElement::MakeLines(Out, Layer, Geo.ToPaintGeometry(), Foam, ESlateDrawEffect::None, FLinearColor(0.85f, 0.96f, 1.f, 0.55f), true, 2.5f);
		Foam.Reset();
		for (int32 i = 0; i <= Samples; ++i)
		{
			float T = static_cast<float>(i) / Samples;
			float X = FMath::Lerp(X0, X1, T);
			float Y = Sim.WaterY + 42.f + FMath::Sin(X * 0.007f + Sim.ElapsedTime * 1.2f) * 7.f;
			Foam.Add(FVector2f(static_cast<float>(GM->WorldToScreen(FVector2D(X, Y), Size).X), static_cast<float>(GM->WorldToScreen(FVector2D(X, Y), Size).Y)));
		}
		FSlateDrawElement::MakeLines(Out, Layer, Geo.ToPaintGeometry(), Foam, ESlateDrawEffect::None, FLinearColor(0.7f, 0.9f, 1.f, 0.22f), true, 2.f);
	}
	++Layer;

	// Fires.
	for (const FFireZone& F : Sim.Fires)
	{
		FVector2D S = W2S(F.Pos);
		int32 Frame = static_cast<int32>(FMath::Fmod(F.Age * 8.f, 4.f));
		FName Sprite(*FString::Printf(TEXT("fire_%d"), Frame));
		float Sz = FMath::Clamp(F.Radius * 2.4f * Zoom, 46.f, 180.f);
		DrawCircle(Out, Layer, Geo, S, F.Radius * Zoom, FLinearColor(1.f, 0.55f, 0.2f, 0.25f + 0.1f * FMath::Sin(F.Age * 9.f)), 2.f, 28);
		DrawSprite(Out, Layer, Geo, Sprite, S, FVector2D(Sz, Sz), FLinearColor(1.f, 0.95f, 0.9f, 0.95f));
	}

	// Chests.
	for (const FChest& C : Sim.Chests)
	{
		FVector2D S = W2S(C.Pos);
		float Sz = 58.f * Zoom;
		DrawSprite(Out, Layer, Geo, FName("chest"), S, FVector2D(Sz, Sz));
	}
	++Layer;

	// Props.
	for (const FProp& Pr : Sim.Props)
	{
		if (Pr.bDead) continue;
		FVector2D S = W2S(Pr.Pos);
		FName Sprite = FName("crate");
		float Sz = 52.f;
		if (Pr.Kind == EPropKind::Barrel) { Sprite = FName("barrel"); Sz = 50.f; }
		else if (Pr.Kind == EPropKind::Cannon) { Sprite = FName("cannon"); Sz = 66.f; }
		FLinearColor Tint = Pr.bTriggered ? FLinearColor(2.f, 0.8f, 0.5f, 1.f) : FLinearColor::White;
		DrawSprite(Out, Layer, Geo, Sprite, S, FVector2D(Sz * Zoom, Sz * Zoom), Tint);
	}

	// Dead pirates (skulls).
	for (const FPirate& P : Sim.Pirates)
	{
		if (!P.bAlive && !P.bDrowned)
		{
			FVector2D S = W2S(P.Pos);
			float Sz = 52.f * Zoom;
			DrawSprite(Out, Layer, Geo, FName("skeleton"), S, FVector2D(Sz, Sz), FLinearColor(1.f, 1.f, 1.f, 0.95f));
		}
	}

	// Voodoo target highlight.
	if (GM->bAwaitingVoodooTarget)
	{
		for (const FPirate& P : Sim.Pirates)
		{
			if (P.bAlive && P.Team != Sim.CurrentTurnTeam)
			{
				FVector2D S = W2S(P.Pos);
				DrawCircle(Out, Layer, Geo, S, (P.Radius + 16.f) * Zoom, WithAlpha(CPurple, 0.9f), 2.5f, 28);
			}
		}
	}

	// Pirates.
	for (const FPirate& P : Sim.Pirates)
	{
		if (!P.bAlive) continue;
		FVector2D ScreenPos = W2S(P.Pos);
		const TCHAR* TeamStr = P.Team == ETeam::Red ? TEXT("red") : TEXT("blue");
		const TCHAR* RoleStr = P.bCaptain ? TEXT("captain") : TEXT("pirate");
		int32 Frame = static_cast<int32>(FMath::Fmod(P.AnimTime * 3.2f + P.Id * 0.73f, 4.0f));
		FName Sprite(*FString::Printf(TEXT("%s_%s_%d"), RoleStr, TeamStr, Frame));
		FVector2D Anchor = W2S(FVector2D(P.Pos.X, P.Pos.Y + P.Radius - 42.f));
		float Sz = 88.f * Zoom;
		FLinearColor Tint = FLinearColor::White;
		if (P.HitFlash > 0.f) Tint = FLinearColor(2.2f, 1.7f, 1.5f, 1.f);
		if (P.Id == GM->SelectedPirateId)
		{
			float Pulse = 1.f + 0.06f * FMath::Sin(Sim.ElapsedTime * 7.f);
			DrawCircle(Out, Layer, Geo, ScreenPos, (P.Radius + 12.f) * Zoom * Pulse, CGold, 2.5f, 32);
		}
		// Shadow.
		DrawSprite(Out, Layer, Geo, Sprite, Anchor, FVector2D(Sz, Sz), Tint);

		// Health bar above head.
		float BarW = FMath::Clamp(54.f * Zoom, 38.f, 82.f);
		float BarH = FMath::Clamp(6.f * Zoom, 5.f, 9.f);
		float BX = ScreenPos.X - BarW * 0.5f;
		float BY = Anchor.Y - Sz * 0.5f - 10.f;
		DrawBox(Out, Layer, Geo, FVector2D(BX - 1.f, BY - 1.f), FVector2D(BarW + 2.f, BarH + 2.f), FLinearColor(0.02f, 0.03f, 0.06f, 0.9f));
		float Frac = FMath::Clamp(P.Hp / P.MaxHp, 0.f, 1.f);
		FLinearColor HpCol = FMath::Lerp(FLinearColor(0.88f, 0.25f, 0.2f, 1.f), FLinearColor(0.35f, 0.82f, 0.38f, 1.f), Frac);
		DrawBox(Out, Layer, Geo, FVector2D(BX, BY), FVector2D(BarW * Frac, BarH), HpCol);
		FLinearColor TeamCol = P.Team == ETeam::Red ? CRed : CBlue;
		DrawBox(Out, Layer, Geo, FVector2D(BX - 5.f, BY - 1.f), FVector2D(3.f, BarH + 2.f), TeamCol);
		if (P.bCaptain)
		{
			DrawCircle(Out, Layer, Geo, FVector2D(BX + BarW + 6.f, BY + BarH * 0.5f), 4.f, CGold, 2.f, 12);
		}
		if (P.Id == GM->SelectedPirateId)
		{
			FString Label = FString::Printf(TEXT("%s · %d"), P.bCaptain ? TEXT("队长") : TEXT("船员"), FMath::CeilToInt(P.Hp));
			DrawTextCentered(Out, Layer, Geo, Label, FVector2D(ScreenPos.X, BY - 14.f), FMath::Clamp(15.f * Zoom, 12.f, 19.f), CText, true);
		}
		if (GM->bAIActionPending && P.Id == GM->AIActorId)
		{
			float Pulse = 1.f + 0.07f * FMath::Sin(Sim.ElapsedTime * 10.f);
			DrawCircle(Out, Layer, Geo, ScreenPos, (P.Radius + 18.f) * Zoom * Pulse, CTeal, 3.f, 32);
			FString AITag = FString::Printf(TEXT("AI 行动【%s】"), *GM->AIActionReport.WeaponName);
			DrawTextCentered(Out, Layer, Geo, AITag, FVector2D(ScreenPos.X, BY - 34.f), FMath::Clamp(15.f * Zoom, 12.f, 19.f), CTeal, true);
		}
	}

	// Seagull.
	if (Sim.Seagull.bActive)
	{
		FVector2D S = W2S(Sim.Seagull.Pos);
		float Sz = 66.f * Zoom;
		DrawSprite(Out, Layer, Geo, FName("seagull"), S + FVector2D(0.f, FMath::Sin(Sim.ElapsedTime * 9.f) * 4.f * Zoom), FVector2D(Sz, Sz));
	}

	// Tidal wave.
	if (Sim.Wave.bActive)
	{
		FVector2D S = W2S(FVector2D(Sim.Wave.X, Sim.WaterY - Sim.Wave.Height * 0.52f));
		float Sz = Sim.Wave.Height * 1.25f * Zoom;
		DrawSprite(Out, Layer, Geo, FName("wave"), S, FVector2D(Sz, Sz), FLinearColor::White);
	}

	// Projectiles.
	for (const FProjectile& Pr : Sim.Projectiles)
	{
		if (Pr.bDead) continue;
		FName Sprite = FName("cherry");
		float Ws = 38.f;
		switch (Pr.Kind)
		{
		case EWeapon::Cherry: Sprite = FName("cherry"); Ws = 38.f; break;
		case EWeapon::Dynamite: Sprite = FName("dynamite"); Ws = 44.f; break;
		case EWeapon::Rum: Sprite = FName("rum"); Ws = 38.f; break;
		case EWeapon::Banana: Sprite = FName("banana"); Ws = 42.f; break;
		case EWeapon::Parachute: Sprite = FName("parachute"); Ws = 62.f; break;
		case EWeapon::Seagull: Sprite = FName("cherry"); Ws = 30.f; break;
		case EWeapon::Pieces: Sprite = FName("coins"); Ws = 24.f; break;
		case EWeapon::Cannon: Sprite = FName("cannonball"); Ws = 28.f; break;
		case EWeapon::Anchor: Sprite = FName("anchor"); Ws = 96.f; break;
		case EWeapon::Voodoo: Sprite = FName("voodoo"); Ws = 42.f; break;
		case EWeapon::Boulder: Sprite = FName("boulder"); Ws = 90.f; break;
		default: break;
		}
		FVector2D S = W2S(Pr.Pos);
		float Sz = Ws * Zoom;
		if (Pr.Kind == EWeapon::Boulder || Pr.Kind == EWeapon::Cannon)
		{
			const FSlateBrush* B = GetBrush(Sprite);
			DrawRotatedTexture(Out, Layer, Geo, B, S, FVector2D(Sz, Sz), Pr.Age * 6.f, FLinearColor::White);
		}
		else
		{
			DrawSprite(Out, Layer, Geo, Sprite, S, FVector2D(Sz, Sz));
		}
		if (Pr.Kind == EWeapon::Banana && GM->CanHumanAct())
		{
			DrawCircle(Out, Layer, Geo, S, 26.f * Zoom * (1.f + 0.08f * FMath::Sin(Sim.ElapsedTime * 9.f)), CGold, 2.5f, 24);
		}
	}

	// Seagull drawing path.
	if (GM->bSeagullDrawing)
	{
		TArray<FVector2D> Path;
		for (const FVector2D& P : GM->SeagullDrawPath) Path.Add(W2S(P));
		Path.Add(GM->MouseWorld.IsNearlyZero() ? W2S(GM->Sim.Pirates[0].Pos) : W2S(GM->MouseWorld));
		DrawDashedPolyline(Out, Layer, Geo, Path, CGold, 3.f, 12.f, 8.f);
		DrawSprite(Out, Layer, Geo, FName("seagull"), Path.Last(), FVector2D(48.f, 48.f), FLinearColor(1.f, 1.f, 1.f, 0.75f));
	}

	// Explosions.
	for (const FExplosionFx& Fx : Sim.Explosions)
	{
		float T = FMath::Clamp(Fx.Age / Fx.Duration, 0.f, 1.f);
		int32 Frame = FMath::Clamp(static_cast<int32>(T * 4.f), 0, 3);
		FName Sprite(*FString::Printf(TEXT("explosion_%d"), Frame));
		FVector2D S = W2S(Fx.Pos);
		float Sz = FMath::Max(40.f, Fx.Radius * 2.7f) * Zoom;
		DrawSprite(Out, Layer, Geo, Sprite, S, FVector2D(Sz, Sz), FLinearColor(1.f, 1.f, 1.f, 1.f - 0.35f * T));
	}

	// Splashes.
	for (const FSplashFx& Sx : Sim.Splashes)
	{
		float T = FMath::Clamp(Sx.Age / Sx.Duration, 0.f, 1.f);
		int32 Frame = FMath::Clamp(static_cast<int32>(T * 3.f), 0, 2);
		FName Sprite(*FString::Printf(TEXT("splash_%d"), Frame));
		FVector2D S = W2S(Sx.Pos + FVector2D(0.f, -18.f));
		float Sz = 84.f * Zoom;
		DrawSprite(Out, Layer, Geo, Sprite, S, FVector2D(Sz, Sz), FLinearColor(1.f, 1.f, 1.f, 1.f - 0.4f * T));
	}

	// Placement ghost.
	if (GM->Screen == EAppScreen::Placement && !GM->CurrentPlacer.bAI)
	{
		bool bCap = GM->bPlaceCaptain;
		ETeam Team = GM->CurrentPlacer.Team;
		FVector2D Pos = GM->bPlacementGhostValid ? GM->PlacementGhostWorld : GM->MouseWorld;
		FVector2D S = W2S(Pos);
		FName Sprite(*FString::Printf(TEXT("%s_%s_0"), bCap ? TEXT("captain") : TEXT("pirate"), Team == ETeam::Red ? TEXT("red") : TEXT("blue")));
		FLinearColor Tint = GM->bPlacementGhostValid ? FLinearColor(0.65f, 1.f, 0.65f, 0.78f) : FLinearColor(1.f, 0.45f, 0.4f, 0.72f);
		float Sz = 88.f * Zoom;
		DrawSprite(Out, Layer, Geo, Sprite, W2S(FVector2D(Pos.X, Pos.Y + 20.f - 42.f)), FVector2D(Sz, Sz), Tint);
		DrawCircle(Out, Layer, Geo, S, 28.f * Zoom, GM->bPlacementGhostValid ? CGreen : CRed, 2.5f, 28);
		DrawTextCentered(Out, Layer, Geo, GM->bPlacementGhostValid ? TEXT("可放置") : TEXT("不可放置"), FVector2D(S.X, S.Y - 60.f * Zoom), FMath::Clamp(15.f * Zoom, 12.f, 18.f), GM->bPlacementGhostValid ? CGreen : CRed, true);
	}

	// Placement weapons ghost.
	if (GM->Screen == EAppScreen::Battle && Sim.IsPlacing())
	{
		FVector2D S = W2S(GM->MouseWorld);
		FName Sprite = FName("crate");
		float Radius = 18.f;
		if (Sim.PlacingWeapon == EWeapon::Barrel) { Sprite = FName("barrel"); Radius = 95.f; }
		DrawCircle(Out, Layer, Geo, S, Radius * Zoom, WithAlpha(CGold, 0.8f), 2.f, 36);
		DrawSprite(Out, Layer, Geo, Sprite, S, FVector2D(48.f * Zoom, 48.f * Zoom), FLinearColor(1.f, 1.f, 1.f, 0.68f));
	}

	// Trajectory previews.
	auto DrawPreview = [&](const FPreviewResult& Prev, const FLinearColor& Col)
	{
		TArray<FVector2D> ScreenPts;
		for (const FVector2D& P : Prev.Points) ScreenPts.Add(W2S(P));
		DrawDashedPolyline(Out, Layer, Geo, ScreenPts, Col, 2.6f, 11.f, 7.f);
		if (Prev.bHasImpact)
		{
			FVector2D IS = W2S(Prev.ImpactPos);
			FLinearColor CircleCol = Prev.bHitWater ? FLinearColor(0.45f, 0.8f, 1.f, 0.9f) : Col;
			if (Prev.ExplosionRadius > 2.f)
			{
				DrawCircle(Out, Layer, Geo, IS, Prev.ExplosionRadius * Zoom, CircleCol, 2.2f, 36);
			}
			DrawCircle(Out, Layer, Geo, IS, 4.f, Col, 2.f, 12);
		}
	};
	if (GM->bAimPreviewValid) DrawPreview(GM->AimPreview, WithAlpha(CGold, 0.92f));
	if (GM->bThrowPreviewValid) DrawPreview(GM->ThrowPreview, WithAlpha(CTeal, 0.92f));
	if (GM->bCannonPreviewValid) DrawPreview(GM->CannonPreview, WithAlpha(FLinearColor(1.f, 0.55f, 0.25f, 1.f), 0.95f));

	// Anchor straight drop line.
	if (GM->CanHumanAct() && !GM->Sim.IsBattleBusy() && GM->SelectedWeapon == static_cast<int32>(EWeapon::Anchor) && GM->SelectedPirateId >= 0)
	{
		TArray<FVector2D> LinePts;
		LinePts.Add(W2S(FVector2D(GM->MouseWorld.X, 0.f)));
		LinePts.Add(W2S(GM->MouseWorld));
		DrawDashedPolyline(Out, Layer, Geo, LinePts, WithAlpha(CGold, 0.7f), 2.2f, 10.f, 7.f);
	}

	// Floating combat text.
	for (const FFloatText& T : Sim.FloatTexts)
	{
		float A = 1.f - FMath::Clamp(T.Age / T.Duration, 0.f, 1.f);
		FLinearColor Col = T.Color; Col.A = A;
		FVector2D S = W2S(T.Pos);
		float FSize = FMath::Clamp(15.f * Zoom + 6.f, 13.f, 26.f);
		DrawTextCentered(Out, Layer, Geo, T.Text, S, FSize, Col, true);
	}
	++Layer;
}

// ---------------------------------------------------------------------------
// HUD
// ---------------------------------------------------------------------------

void SMutinyViewport::DrawBattleHUD(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const
{
	if (!GM.IsValid()) return;
	const MutinySim& Sim = GM->Sim;

	// Minimap.
	FBox2D Mini = GetMinimapRect(Size);
	DrawBox(Out, Layer, Geo, FVector2D(Mini.Min.X - 4.f, Mini.Min.Y - 4.f), FVector2D(Mini.GetSize().X + 8.f, Mini.GetSize().Y + 8.f), FLinearColor(0.02f, 0.03f, 0.06f, 0.86f));
	if (GM->AIActionReport.bValid)
	{
		const FAIActionReport& Rep = GM->AIActionReport;
		const float PW = 390.f;
		const float PH = 102.f;
		const float PX = 16.f;
		const float PY = Mini.Max.Y + 14.f;
		const FLinearColor TeamCol = Rep.Team == ETeam::Red ? CRed : CBlue;
		DrawBox(Out, Layer, Geo, FVector2D(PX + 3.f, PY + 3.f), FVector2D(PW, PH), FLinearColor(0, 0, 0, 0.35f));
		DrawBox(Out, Layer, Geo, FVector2D(PX, PY), FVector2D(PW, PH), CPanel);
		DrawFrame(Out, Layer, Geo, FVector2D(PX, PY), FVector2D(PW, PH), WithAlpha(GM->bAIActionPending ? CTeal : CGold, 0.5f), 2.f);
		DrawBox(Out, Layer, Geo, FVector2D(PX, PY), FVector2D(6.f, PH), TeamCol);
		DrawText(Out, Layer, Geo, GM->bAIActionPending ? TEXT("AI 行动中") : TEXT("AI 行动记录"), FVector2D(PX + 54.f, PY + 10.f), 12.5f, GM->bAIActionPending ? CTeal : CMuted, true);
		if (Rep.bReposition)
		{
			const FPirate* RepActor = Sim.FindPirate(Rep.ActorId);
			const FName Spr = RepActor
				? FName(*FString::Printf(TEXT("%s_%s_0"), RepActor->bCaptain ? TEXT("captain") : TEXT("pirate"), RepActor->Team == ETeam::Red ? TEXT("red") : TEXT("blue")))
				: FName("cherry");
			DrawSprite(Out, Layer, Geo, Spr, FVector2D(PX + 32.f, PY + 58.f), FVector2D(48.f, 48.f));
		}
		else
		{
			const FWeaponInfo& WI = WeaponInfo(Rep.Weapon);
			DrawSprite(Out, Layer, Geo, FName(WI.Sprite), FVector2D(PX + 32.f, PY + 58.f), FVector2D(44.f, 44.f));
		}
		const FString Line1 = Rep.bReposition
			? (Rep.ActorLabel + TEXT(" ") + Rep.WeaponName)
			: (Rep.ActorLabel + TEXT(" 使用【") + Rep.WeaponName + TEXT("】"));
		DrawText(Out, Layer, Geo, Line1, FVector2D(PX + 58.f, PY + 30.f), 15.f, CText, true);
		const FString EffectText = Rep.Effect.IsEmpty() ? TEXT("准备中...") : Rep.Effect;
		const float MaxW = PW - 70.f;
		const float EffectFont = 13.f;
		const FLinearColor EffectCol = GM->bAIActionPending ? CGold : CMuted;
		TArray<FString> Clauses;
		EffectText.ParseIntoArray(Clauses, TEXT("，"), false);
		FString Line;
		int32 LineIdx = 0;
		for (const FString& Clause : Clauses)
		{
			const FString Try = Line.IsEmpty() ? Clause : Line + TEXT("，") + Clause;
			if (!Line.IsEmpty() && MeasureText(Try, EffectFont, false).X > MaxW)
			{
				DrawText(Out, Layer, Geo, Line, FVector2D(PX + 58.f, PY + 55.f + LineIdx * 17.f), EffectFont, EffectCol, false);
				++LineIdx;
				Line = Clause;
				if (LineIdx >= 2) break;
			}
			else
			{
				Line = Try;
			}
		}
		if (!Line.IsEmpty() && LineIdx < 2)
		{
			DrawText(Out, Layer, Geo, Line, FVector2D(PX + 58.f, PY + 55.f + LineIdx * 17.f), EffectFont, EffectCol, false);
		}
	}
	const FSlateBrush* TB = GetTerrainBrush();
	if (TB) DrawTexture(Out, Layer, Geo, TB, Mini.Min, FVector2D(Mini.GetSize().X, Mini.GetSize().Y), FLinearColor(1.f, 1.f, 1.f, 0.72f));
	auto MapToMini = [&](const FVector2D& W)
	{
		return FVector2D(Mini.Min.X + (W.X / Sim.MapW) * Mini.GetSize().X, Mini.Min.Y + (W.Y / Sim.MapH) * Mini.GetSize().Y);
	};
	for (const FPirate& P : Sim.Pirates)
	{
		if (!P.bAlive) continue;
		FVector2D M = MapToMini(P.Pos);
		FLinearColor C = P.Team == ETeam::Red ? CRed : CBlue;
		float D = (P.Id == GM->SelectedPirateId) ? 7.f : 5.f;
		DrawBox(Out, Layer, Geo, FVector2D(M.X - D * 0.5f, M.Y - D * 0.5f), FVector2D(D, D), C);
		if (P.bCaptain) DrawFrame(Out, Layer, Geo, FVector2D(M.X - D * 0.5f - 1.f, M.Y - D * 0.5f - 1.f), FVector2D(D + 2.f, D + 2.f), CGold, 1.f);
	}
	for (const FChest& C : Sim.Chests)
	{
		FVector2D M = MapToMini(C.Pos);
		DrawBox(Out, Layer, Geo, FVector2D(M.X - 2.5f, M.Y - 2.5f), FVector2D(5.f, 5.f), CGold);
	}
	for (const FProp& P : Sim.Props)
	{
		if (P.bDead) continue;
		FVector2D M = MapToMini(P.Pos);
		if (P.Kind == EPropKind::Barrel)
		{
			DrawBox(Out, Layer, Geo, FVector2D(M.X - 1.5f, M.Y - 1.5f), FVector2D(3.f, 3.f), FLinearColor(1.f, 0.5f, 0.2f, 1.f));
		}
	}
	// Camera view rectangle.
	FVector2D V0 = GM->ScreenToWorld(FVector2D::ZeroVector, Size);
	FVector2D V1 = GM->ScreenToWorld(Size, Size);
	FVector2D M0 = MapToMini(V0);
	FVector2D M1 = MapToMini(V1);
	DrawFrame(Out, Layer, Geo, M0, M1 - M0, FLinearColor(1.f, 1.f, 1.f, 0.65f), 1.5f);
	DrawFrame(Out, Layer, Geo, Mini.Min, FVector2D(Mini.GetSize().X, Mini.GetSize().Y), WithAlpha(CGold, 0.7f), 2.f);

	// Top-center turn panel.
	{
		float W = 460.f, H = 66.f;
		float X = (Size.X - W) * 0.5f, Y = 14.f;
		DrawBox(Out, Layer, Geo, FVector2D(X + 3.f, Y + 3.f), FVector2D(W, H), FLinearColor(0, 0, 0, 0.35f));
		DrawBox(Out, Layer, Geo, FVector2D(X, Y), FVector2D(W, H), CPanel);
		DrawFrame(Out, Layer, Geo, FVector2D(X, Y), FVector2D(W, H), WithAlpha(CGold, 0.45f), 2.f);
		FLinearColor TeamCol = GM->CurrentTurn.Team == ETeam::Red ? CRed : CBlue;
		DrawBox(Out, Layer, Geo, FVector2D(X, Y), FVector2D(7.f, H), TeamCol);
		FString Main;
		if (GM->CurrentTurn.bAI)
		{
			const FString AiLabel = GM->SlotDisplayName(GM->CurrentTurn);
			if (GM->bAIActionPending)
			{
				Main = AiLabel + TEXT(" 行动中...");
			}
			else
			{
				int32 Dots = 1 + static_cast<int32>(GM->ScreenTime * 2.5f) % 3;
				Main = AiLabel + TEXT(" 思考中") + FString::ChrN(Dots, TEXT('.'));
			}
		}
		else
		{
			Main = GM->SlotDisplayName(GM->CurrentTurn) + TEXT(" 回合");
		}
		DrawTextCentered(Out, Layer, Geo, Main, FVector2D(X + W * 0.5f, Y + 22.f), 22.f, CText, true);
		FString Sub;
		if (GM->Mode == EGameModeType::PVP)
		{
			Sub = FString::Printf(TEXT("第 %d/3 局 · 红 %d : 蓝 %d · 第 %d 回合"), GM->PvPRoundIndex + 1, GM->PvPWinRed, GM->PvPWinBlue, Sim.TurnNumber);
		}
		else if (GM->Mode == EGameModeType::Coop)
		{
			Sub = FString::Printf(TEXT("双人合作 · 第 %d 回合 · 玩家1/玩家2轮流操作红方"), Sim.TurnNumber);
		}
		else if (GM->IsRlSpectate())
		{
			Sub = FString::Printf(TEXT("观战 · RL 红 %d : %d RL 蓝 · 第 %d 回合%s%s"),
				GM->RlSeriesRed, GM->RlSeriesBlue, Sim.TurnNumber,
				GM->RlTemperature > 0.f ? *FString::Printf(TEXT(" · 温度 %.1f"), GM->RlTemperature) : TEXT(""),
				GM->RlSpeedIndex > 0 ? *FString::Printf(TEXT(" · 速度 %s [G]"), GM->RlSpeedIndex == 1 ? TEXT("快") : TEXT("极速")) : TEXT(""));
		}
		else if (GM->IsRlSolo())
		{
			Sub = FString::Printf(TEXT("单人打 RL 强化学习 AI（AI 执%s / 你执%s）· 第 %d 回合"),
				GM->RlAiTeam == ETeam::Blue ? TEXT("蓝") : TEXT("红"),
				GM->RlHumanTeam() == ETeam::Blue ? TEXT("蓝") : TEXT("红"), Sim.TurnNumber);
		}
		else
		{
			Sub = FString::Printf(TEXT("单人打 AI · 第 %d 回合"), Sim.TurnNumber);
		}
		DrawTextCentered(Out, Layer, Geo, Sub, FVector2D(X + W * 0.5f, Y + 48.f), 13.5f, CMuted, false);
	}

	// Top-right team health panel.
	{
		float W = 306.f, H = 108.f;
		float X = Size.X - W - 16.f, Y = 16.f;
		DrawBox(Out, Layer, Geo, FVector2D(X, Y), FVector2D(W, H), CPanel);
		DrawFrame(Out, Layer, Geo, FVector2D(X, Y), FVector2D(W, H), WithAlpha(CGold, 0.35f), 2.f);
		for (int32 t = 0; t < 2; ++t)
		{
			ETeam Team = static_cast<ETeam>(t);
			float Hp = Sim.TeamHp(Team);
			float MaxHp = FMath::Max(1.f, Sim.TeamMaxHp(Team));
			float FY = Y + 14.f + t * 42.f;
			FLinearColor Col = Team == ETeam::Red ? CRed : CBlue;
			DrawText(Out, Layer, Geo, Team == ETeam::Red ? TEXT("红方") : TEXT("蓝方"), FVector2D(X + 12.f, FY), 16.f, Col, true);
			DrawText(Out, Layer, Geo, FString::Printf(TEXT("%d/%d"), FMath::CeilToInt(Hp), FMath::CeilToInt(MaxHp)), FVector2D(X + W - 12.f, FY), 15.f, CText, true, 1.f);
			DrawBox(Out, Layer, Geo, FVector2D(X + 56.f, FY + 4.f), FVector2D(W - 68.f, 13.f), FLinearColor(0.02f, 0.03f, 0.06f, 0.9f));
			DrawBox(Out, Layer, Geo, FVector2D(X + 56.f, FY + 4.f), FVector2D((W - 68.f) * FMath::Clamp(Hp / MaxHp, 0.f, 1.f), 13.f), Col);
		}
		FString Alive = FString::Printf(TEXT("红 %d 人 · 蓝 %d 人"), Sim.NumAlive(ETeam::Red), Sim.NumAlive(ETeam::Blue));
		DrawTextCentered(Out, Layer, Geo, Alive, FVector2D(X + W * 0.5f, Y + H - 13.f), 13.5f, CMuted, false);
	}

	// Banner.
	if (GM->BannerTimer > 0.f && !GM->BannerText.IsEmpty())
	{
		float Alpha = FMath::Clamp(GM->BannerTimer / 0.4f, 0.f, 1.f);
		FVector2D M = MeasureText(GM->BannerText, 26.f, true);
		float W = M.X + 60.f, H = 46.f;
		float X = (Size.X - W) * 0.5f, Y = 96.f;
		DrawBox(Out, Layer, Geo, FVector2D(X, Y), FVector2D(W, H), FLinearColor(0.03f, 0.05f, 0.09f, 0.86f * Alpha));
		DrawFrame(Out, Layer, Geo, FVector2D(X, Y), FVector2D(W, H), WithAlpha(CGold, 0.65f * Alpha), 2.f);
		DrawTextCentered(Out, Layer, Geo, GM->BannerText, FVector2D(Size.X * 0.5f, Y + H * 0.5f), 26.f, WithAlpha(CText, Alpha), true);
	}

	// Bottom contextual prompt.
	if (GM->Sim.IsPlacing())
	{
		FString T = FString::Printf(TEXT("左键放置 %s，剩余 %d 个；点“完成放置”结束回合"), WeaponInfo(GM->Sim.PlacingWeapon).Name, GM->Sim.PlacementsLeft);
		DrawTextCentered(Out, Layer, Geo, T, FVector2D(Size.X * 0.5f, Size.Y - 166.f), 18.f, CGold, true);
	}
	else if (Sim.IsPiecesMode())
	{
		FString T = FString::Printf(TEXT("八枚金币：剩余 %d/8 枚，可连续拖拽投出，或点“完成投掷”结束回合"), Sim.GetPiecesLeft());
		DrawTextCentered(Out, Layer, Geo, T, FVector2D(Size.X * 0.5f, Size.Y - 166.f), 18.f, CGold, true);
	}
	else if (Sim.IsCannonAiming())
	{
		DrawTextCentered(Out, Layer, Geo, TEXT("船炮已就位：移动鼠标瞄准，左键发射，右键取消"), FVector2D(Size.X * 0.5f, Size.Y - 166.f), 18.f, CGold, true);
	}
	else if (Sim.HasActiveSeagull() && !Sim.Seagull.bAutoDrop)
	{
		DrawTextCentered(Out, Layer, Geo, FString::Printf(TEXT("海鸥飞行中：左键点击投弹（剩余 %d 枚）"), Sim.Seagull.BombsLeft), FVector2D(Size.X * 0.5f, Size.Y - 166.f), 18.f, CGold, true);
	}
	else if (Sim.HasActiveBanana(GM->SelectedPirateId) && Sim.IsResolving() && GM->CanHumanAct())
	{
		DrawTextCentered(Out, Layer, Geo, TEXT("香蕉已经蹦出来了：左键引爆！"), FVector2D(Size.X * 0.5f, Size.Y - 166.f), 18.f, CGold, true);
	}

	if (!GM->CanHumanAct())
	{
		// AI turn / resolving: compact hint only.
		return;
	}

	if (GM->SelectedPirateId < 0)
	{
		if (Sim.IsPiecesMode()) return;
		FString Hint;
		if (Sim.IsBattleBusy() || Sim.IsResolving()) Hint = TEXT("正在结算...");
		else Hint = TEXT("点击一名己方海盗开始行动（或按武器快捷键 1~0 / Q W E R 自动选中）  ·  F 抛飞移动（抛物线）  ·  中键拖动视野  ·  滚轮缩放");
		DrawTextCentered(Out, Layer, Geo, Hint, FVector2D(Size.X * 0.5f, Size.Y - 54.f), 20.f, CText, true);
		return;
	}

	// Weapon panel.
	FBox2D Panel = GetWeaponPanelRect(Size);
	if (GM->SelectedWeapon < 0 && !GM->bSelfThrowMode && !Sim.IsPlacing() && !Sim.IsPiecesMode() && !Sim.IsCannonAiming() && !Sim.IsBattleBusy() && !Sim.IsResolving())
	{
		DrawTextCentered(Out, Layer, Geo, TEXT("点选武器（或按快捷键 1~0 / Q W E R）→ 按住鼠标拖拽松手发射  ·  点“抛飞移动 [F]”把自己沿抛物线甩出去走位"), FVector2D(Size.X * 0.5f, Panel.Min.Y - 26.f), 17.f, CGold, true);
	}
	DrawBox(Out, Layer, Geo, FVector2D(Panel.Min.X + 3.f, Panel.Min.Y + 3.f), FVector2D(Panel.GetSize().X, Panel.GetSize().Y), FLinearColor(0, 0, 0, 0.35f));
	DrawBox(Out, Layer, Geo, Panel.Min, FVector2D(Panel.GetSize().X, Panel.GetSize().Y), CPanel);
	DrawFrame(Out, Layer, Geo, Panel.Min, FVector2D(Panel.GetSize().X, Panel.GetSize().Y), WithAlpha(CGold, 0.45f), 2.f);

	const FPirate* Actor = Sim.FindPirate(GM->SelectedPirateId);
	if (Actor)
	{
		// Selected pirate card.
		FName Sprite(*FString::Printf(TEXT("%s_%s_0"), Actor->bCaptain ? TEXT("captain") : TEXT("pirate"), Actor->Team == ETeam::Red ? TEXT("red") : TEXT("blue")));
		DrawSprite(Out, Layer, Geo, Sprite, FVector2D(Panel.Min.X + 60.f, Panel.Min.Y + 64.f), FVector2D(84.f, 84.f));
		DrawText(Out, Layer, Geo, Actor->bCaptain ? TEXT("队长") : TEXT("船员"), FVector2D(Panel.Min.X + 106.f, Panel.Min.Y + 18.f), 19.f, CGold, true);
		DrawText(Out, Layer, Geo, FString::Printf(TEXT("HP %d/%d"), FMath::CeilToInt(Actor->Hp), FMath::CeilToInt(Actor->MaxHp)), FVector2D(Panel.Min.X + 106.f, Panel.Min.Y + 48.f), 15.f, CText, false);
		DrawBox(Out, Layer, Geo, FVector2D(Panel.Min.X + 106.f, Panel.Min.Y + 78.f), FVector2D(70.f, 9.f), FLinearColor(0.02f, 0.03f, 0.06f, 0.9f));
		DrawBox(Out, Layer, Geo, FVector2D(Panel.Min.X + 106.f, Panel.Min.Y + 78.f), FVector2D(70.f * FMath::Clamp(Actor->Hp / Actor->MaxHp, 0.f, 1.f), 9.f), CGreen);
		DrawText(Out, Layer, Geo, Actor->bUsedThrowSelf ? TEXT("抛飞：已用") : TEXT("抛飞：可用 [F]"), FVector2D(Panel.Min.X + 106.f, Panel.Min.Y + 94.f), 12.5f, Actor->bUsedThrowSelf ? CMuted : CTeal, false);
	}

	bool bBusy = Sim.IsBattleBusy() || Sim.IsResolving() || Sim.HasActiveSeagull() || Sim.IsPiecesMode();
	TArray<FBox2D> Slots = GetWeaponSlotRects(Size);
	int32 HoverIndex = -1;
	for (int32 i = 0; i < Slots.Num(); ++i)
	{
		FBox2D R = Slots[i];
		bool bHover = R.IsInside(MouseLocal);
		if (bHover) HoverIndex = i;
		EWeapon W = static_cast<EWeapon>(i);
		const FWeaponInfo& Info = WeaponInfo(W);
		int32 Ammo = Actor ? Actor->Ammo[i] : 0;
		bool bAvailable = Ammo != 0 && !bBusy;
		bool bSelected = GM->SelectedWeapon == i;
		FLinearColor Bg = bSelected ? FLinearColor(0.35f, 0.27f, 0.08f, 0.96f) : (bHover && bAvailable ? CPanel2 : FLinearColor(0.07f, 0.11f, 0.19f, 0.95f));
		DrawBox(Out, Layer, Geo, FVector2D(R.Min.X, R.Min.Y), FVector2D(R.GetSize().X, R.GetSize().Y), Bg);
		DrawFrame(Out, Layer, Geo, FVector2D(R.Min.X, R.Min.Y), FVector2D(R.GetSize().X, R.GetSize().Y), bSelected ? CGold : WithAlpha(bAvailable ? CGold : CMuted, bAvailable ? 0.38f : 0.16f), bSelected ? 2.5f : 1.5f);
		FLinearColor IconTint = bAvailable ? FLinearColor::White : FLinearColor(0.45f, 0.48f, 0.53f, 0.55f);
		float IconSize = R.GetSize().X * 0.72f;
		DrawSprite(Out, Layer, Geo, FName(Info.Sprite), FVector2D((R.Min.X + R.Max.X) * 0.5f, (R.Min.Y + R.Max.Y) * 0.5f - 2.f), FVector2D(IconSize, IconSize), IconTint);
		FString AmmoText = (W == EWeapon::Cherry) ? TEXT("∞") : FString::FromInt(Ammo);
		DrawText(Out, Layer, Geo, AmmoText, FVector2D(R.Max.X - 4.f, R.Max.Y - 18.f), 14.f, bAvailable ? CText : CMuted, true, 1.f);
		DrawText(Out, Layer, Geo, GWeaponHotkeyNames[i], FVector2D(R.Min.X + 4.f, R.Min.Y + 2.f), 12.5f, bAvailable ? CGold : CMuted, true);
	}
	if (HoverIndex >= 0 && !bBusy)
	{
		EWeapon W = static_cast<EWeapon>(HoverIndex);
		const FWeaponInfo& Info = WeaponInfo(W);
		int32 Ammo = Actor ? Actor->Ammo[HoverIndex] : 0;
		FString TipW = FString::Printf(TEXT("%s  %s  [%s]"), Info.Name, W == EWeapon::Cherry ? TEXT("∞") : *FString::Printf(TEXT("×%d"), Ammo), GWeaponHotkeyNames[HoverIndex]);
		FVector2D TipSize1 = MeasureText(TipW, 17.f, true);
		FVector2D TipSize2 = MeasureText(Info.Desc, 13.5f, false);
		float TW = FMath::Max(TipSize1.X, TipSize2.X) + 28.f;
		float TH = 64.f;
		float TX = FMath::Clamp(MouseLocal.X - TW * 0.5f, 10.f, Size.X - TW - 10.f);
		float TY = FMath::Max(10.f, Panel.Min.Y - TH - 10.f);
		DrawBox(Out, Layer, Geo, FVector2D(TX, TY), FVector2D(TW, TH), FLinearColor(0.03f, 0.05f, 0.09f, 0.96f));
		DrawFrame(Out, Layer, Geo, FVector2D(TX, TY), FVector2D(TW, TH), WithAlpha(CGold, 0.6f), 1.5f);
		DrawText(Out, Layer, Geo, TipW, FVector2D(TX + 14.f, TY + 9.f), 17.f, CGold, true);
		DrawText(Out, Layer, Geo, Info.Desc, FVector2D(TX + 14.f, TY + 35.f), 13.5f, CText, false);
	}
}

void SMutinyViewport::DrawPlacementHUD(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const
{
	if (!GM.IsValid()) return;
	const MutinySim& Sim = GM->Sim;

	float W = 560.f, H = 86.f;
	float X = (Size.X - W) * 0.5f, Y = 14.f;
	DrawBox(Out, Layer, Geo, FVector2D(X, Y), FVector2D(W, H), CPanel);
	DrawFrame(Out, Layer, Geo, FVector2D(X, Y), FVector2D(W, H), WithAlpha(CGold, 0.45f), 2.f);
	FLinearColor TeamCol = GM->CurrentPlacer.Team == ETeam::Red ? CRed : CBlue;
	DrawBox(Out, Layer, Geo, FVector2D(X, Y), FVector2D(7.f, H), TeamCol);
	DrawTextCentered(Out, Layer, Geo, FString::Printf(TEXT("摆阵阶段 · %s"), *GM->SlotDisplayName(GM->CurrentPlacer)), FVector2D(X + W * 0.5f, Y + 24.f), 23.f, CText, true);
	FString Counts = FString::Printf(TEXT("红方 %d/%d  ·  蓝方 %d/%d  ·  每队 1 队长 + %d 船员"), Sim.NumPlaced(ETeam::Red), Sim.TeamSize, Sim.NumPlaced(ETeam::Blue), Sim.TeamSize, Sim.CrewCount());
	DrawTextCentered(Out, Layer, Geo, Counts, FVector2D(X + W * 0.5f, Y + 52.f), 13.5f, CMuted, false);
	FString Order;
	if (GM->IsRlSpectate()) Order = TEXT("观战：RL 红方先摆阵先行动，RL 蓝方后手（与训练口径一致）");
	else if (GM->IsRlSolo() && GM->RlAiTeam == ETeam::Red) Order = TEXT("摆阵顺序：RL AI → 玩家；行动顺序：RL AI 先手（与训练一致）");
	else if (GM->IsRlSolo()) Order = TEXT("摆阵顺序：玩家 → RL AI；行动顺序：玩家先手（RL 执蓝后手）");
	else if (GM->Mode == EGameModeType::Solo) Order = TEXT("摆阵顺序：玩家 → AI；行动顺序：玩家先手");
	else if (GM->Mode == EGameModeType::Coop) Order = TEXT("摆阵顺序：AI → P1 → AI → P2；行动顺序：AI 先手");
	else Order = TEXT("随机决定先摆阵方；后摆阵方在战斗中先行动");
	DrawTextCentered(Out, Layer, Geo, Order, FVector2D(X + W * 0.5f, Y + 70.f), 12.5f, CGoldDim, false);

	if (!GM->CurrentPlacer.bAI)
	{
		float PW = FMath::Min(Size.X - 40.f, 760.f);
		float PH = 112.f;
		float PX = (Size.X - PW) * 0.5f;
		float PY = Size.Y - PH - 12.f;
		DrawBox(Out, Layer, Geo, FVector2D(PX, PY), FVector2D(PW, PH), CPanel);
		DrawFrame(Out, Layer, Geo, FVector2D(PX, PY), FVector2D(PW, PH), WithAlpha(CGold, 0.45f), 2.f);
		DrawText(Out, Layer, Geo, TEXT("选择要放置的单位（1 队长 / 2 船员），再点击己方半场的地面（绿色可放，红色不可）"), FVector2D(PX + 30.f, PY + 10.f), 13.5f, CMuted, false);
		// Remaining crew count is shown on the buttons.
	}
	else
	{
		int32 Dots = 1 + static_cast<int32>(GM->ScreenTime * 2.5f) % 3;
		FString T = FString(TEXT("AI 正在摆阵")) + FString::ChrN(Dots, TEXT('.'));
		DrawTextCentered(Out, Layer, Geo, T, FVector2D(Size.X * 0.5f, Size.Y - 40.f), 20.f, CText, true);
	}

	if (GM->BannerTimer > 0.f && !GM->BannerText.IsEmpty())
	{
		float Alpha = FMath::Clamp(GM->BannerTimer / 0.4f, 0.f, 1.f);
		FVector2D M = MeasureText(GM->BannerText, 24.f, true);
		float BW = M.X + 54.f, BH = 44.f;
		float BX = (Size.X - BW) * 0.5f, BY = 112.f;
		DrawBox(Out, Layer, Geo, FVector2D(BX, BY), FVector2D(BW, BH), FLinearColor(0.03f, 0.05f, 0.09f, 0.86f * Alpha));
		DrawFrame(Out, Layer, Geo, FVector2D(BX, BY), FVector2D(BW, BH), WithAlpha(CGold, 0.65f * Alpha), 2.f);
		DrawTextCentered(Out, Layer, Geo, GM->BannerText, FVector2D(Size.X * 0.5f, BY + BH * 0.5f), 24.f, WithAlpha(CText, Alpha), true);
	}
}

void SMutinyViewport::DrawButtons(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size, const TArray<FUIButton>& Buttons) const
{
	for (const FUIButton& B : Buttons)
	{
		if (B.bCustom) continue;
		FVector2D Pos = B.Rect.Min;
		FVector2D BS = B.Rect.GetSize();
		bool bHover = B.bEnabled && B.Rect.IsInside(MouseLocal);
		FLinearColor Fill;
		FLinearColor Border;
		FLinearColor TextCol;
		if (!B.bEnabled)
		{
			Fill = FLinearColor(0.08f, 0.10f, 0.15f, 0.75f);
			Border = FLinearColor(0.3f, 0.33f, 0.4f, 0.5f);
			TextCol = CMuted;
		}
		else if (B.bPrimary)
		{
			Fill = bHover ? Lighten(CGold, 0.10f) : CGold;
			Border = bHover ? FLinearColor(1.f, 0.95f, 0.75f, 1.f) : CGoldDim;
			TextCol = FLinearColor(0.08f, 0.07f, 0.04f, 1.f);
		}
		else
		{
			Fill = bHover ? CPanel2 : FLinearColor(0.07f, 0.11f, 0.19f, 0.95f);
			Border = bHover ? CGold : WithAlpha(CGold, 0.45f);
			TextCol = CText;
		}
		DrawBox(Out, Layer, Geo, Pos + FVector2D(3.f, 3.f), BS, FLinearColor(0, 0, 0, 0.35f));
		DrawBox(Out, Layer, Geo, Pos, BS, Fill);
		DrawFrame(Out, Layer, Geo, Pos, BS, Border, 2.f);
		float FontSize = FMath::Clamp(BS.Y * 0.42f, 14.f, 25.f);
		if (!B.Label.IsEmpty())
		{
			FString FullLabel = B.Label;
			// Small glyph buttons (- / +) are already the key itself.
			if (!B.Shortcut.IsEmpty() && BS.X >= 80.f)
			{
				FullLabel += FString::Printf(TEXT(" [%s]"), *B.Shortcut);
				while (FontSize > 10.f && MeasureText(FullLabel, FontSize, true).X > BS.X - 10.f)
				{
					FontSize -= 1.f;
				}
			}
			DrawTextCentered(Out, Layer, Geo, FullLabel, Pos + BS * 0.5f, FontSize, TextCol, true);
		}
	}
	++Layer;
}

// ---------------------------------------------------------------------------
// Menus
// ---------------------------------------------------------------------------

void SMutinyViewport::DrawMainMenu(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const
{
	if (!GM.IsValid()) return;
	DrawBox(Out, Layer, Geo, FVector2D::ZeroVector, Size, FLinearColor(0.02f, 0.04f, 0.10f, 0.42f));
	// Title
	float TitleY = Size.Y * 0.16f;
	DrawTextCentered(Out, Layer, Geo, TEXT("MUTINY UE"), FVector2D(Size.X * 0.5f, TitleY), FMath::Clamp(Size.Y * 0.095f, 58.f, 96.f), CGold, true);
	DrawTextCentered(Out, Layer, Geo, TEXT("海盗军团抢宝藏 · 回合制弹道对决"), FVector2D(Size.X * 0.5f, TitleY + Size.Y * 0.10f), FMath::Clamp(Size.Y * 0.030f, 20.f, 30.f), CText, true);
	DrawTextCentered(Out, Layer, Geo, TEXT("拖拽瞄准 · 爆破地形 · 把对手炸进海里"), FVector2D(Size.X * 0.5f, TitleY + Size.Y * 0.145f), FMath::Clamp(Size.Y * 0.020f, 14.f, 19.f), CMuted, false);

	// Flanking captains.
	float SpriteSz = FMath::Clamp(Size.Y * 0.32f, 200.f, 320.f);
	float Bob = FMath::Sin(static_cast<float>(GM->ScreenTime) * 2.0f) * 6.f;
	DrawSprite(Out, Layer, Geo, FName("captain_red_0"), FVector2D(Size.X * 0.17f, Size.Y * 0.56f + Bob), FVector2D(SpriteSz, SpriteSz));
	DrawSprite(Out, Layer, Geo, FName("captain_blue_0"), FVector2D(Size.X * 0.83f, Size.Y * 0.56f - Bob), FVector2D(SpriteSz, SpriteSz));
	DrawSprite(Out, Layer, Geo, FName("chest"), FVector2D(Size.X * 0.10f, Size.Y * 0.82f), FVector2D(SpriteSz * 0.42f, SpriteSz * 0.42f), FLinearColor(1.f, 1.f, 1.f, 0.92f));
	DrawSprite(Out, Layer, Geo, FName("cannon"), FVector2D(Size.X * 0.90f, Size.Y * 0.82f), FVector2D(SpriteSz * 0.46f, SpriteSz * 0.46f), FLinearColor(1.f, 1.f, 1.f, 0.92f));

	DrawTextCentered(Out, Layer, Geo, TEXT("UE 5.9 C++ 原型 · 14 种武器 · 可破坏地形 · AI / 合作 / 本地对战"), FVector2D(Size.X * 0.5f, Size.Y - 26.f), 13.5f, CMuted, false);
	++Layer;
}

void SMutinyViewport::DrawSetup(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const
{
	if (!GM.IsValid()) return;
	DrawBox(Out, Layer, Geo, FVector2D::ZeroVector, Size, FLinearColor(0.02f, 0.04f, 0.10f, 0.58f));
	FString ModeTitle = TEXT("单人打 AI");
	if (GM->Mode == EGameModeType::Coop) ModeTitle = TEXT("双人合作打 AI");
	else if (GM->Mode == EGameModeType::PVP) ModeTitle = TEXT("红蓝热座对战");
	DrawTextCentered(Out, Layer, Geo, TEXT("对局设置 · ") + ModeTitle, FVector2D(Size.X * 0.5f, 66.f), 34.f, CGold, true);

	if (GM->Mode != EGameModeType::PVP)
	{
		float CardW = FMath::Clamp((Size.X - 150.f - 48.f) / 3.f, 270.f, 390.f);
		float CardH = CardW * 0.60f;
		float TotalW = 3.f * CardW + 48.f;
		float X0 = (Size.X - TotalW) * 0.5f;
		float Y = 140.f;
		const EMapId Maps[3] = { EMapId::Docks, EMapId::Archipelago, EMapId::Flagship };
		for (int32 i = 0; i < 3; ++i)
		{
			const FMapInfo& MI = MapInfo(Maps[i]);
			float X = X0 + i * (CardW + 24.f);
			bool bSel = GM->SetupMap == Maps[i];
			DrawBox(Out, Layer, Geo, FVector2D(X + 3.f, Y + 3.f), FVector2D(CardW, CardH), FLinearColor(0, 0, 0, 0.4f));
			DrawBox(Out, Layer, Geo, FVector2D(X, Y), FVector2D(CardW, CardH), bSel ? FLinearColor(0.12f, 0.17f, 0.27f, 0.98f) : FLinearColor(0.06f, 0.09f, 0.15f, 0.94f));
			// Thumbnail.
			float ThumbH = CardH * 0.62f;
			if (const FSlateBrush* ThumbBrush = GetBrush(FName(MI.Background)))
			{
				DrawTexture(Out, Layer, Geo, ThumbBrush, FVector2D(X + 8.f, Y + 8.f), FVector2D(CardW - 16.f, ThumbH - 8.f), FLinearColor(1.f, 1.f, 1.f, bSel ? 1.f : 0.8f));
			}
			DrawFrame(Out, Layer, Geo, FVector2D(X, Y), FVector2D(CardW, CardH), bSel ? CGold : WithAlpha(CMuted, 0.35f), bSel ? 3.f : 1.5f);
			// Hotkey badge.
			{
				FString KeyStr = FString::FromInt(i + 1);
				FVector2D KeyPos(X + 14.f, Y + 14.f);
				DrawBox(Out, Layer, Geo, KeyPos, FVector2D(26.f, 24.f), FLinearColor(0.03f, 0.05f, 0.09f, 0.86f));
				DrawFrame(Out, Layer, Geo, KeyPos, FVector2D(26.f, 24.f), WithAlpha(CGold, 0.7f), 1.5f);
				DrawTextCentered(Out, Layer, Geo, KeyStr, KeyPos + FVector2D(13.f, 12.f), 14.f, CGold, true);
			}
			DrawTextCentered(Out, Layer, Geo, MI.Name, FVector2D(X + CardW * 0.5f, Y + ThumbH + 20.f), 23.f, bSel ? CGold : CText, true);
			DrawTextCentered(Out, Layer, Geo, MI.Subtitle, FVector2D(X + CardW * 0.5f, Y + ThumbH + 46.f), 13.5f, CMuted, false);
			if (bSel) DrawTextCentered(Out, Layer, Geo, TEXT("已选择"), FVector2D(X + CardW * 0.5f, Y + CardH - 12.f), 12.f, CGold, true);
		}
	}
	else
	{
		float PW = FMath::Min(Size.X - 80.f, 1040.f);
		float PH = 230.f;
		float PX = (Size.X - PW) * 0.5f, PY = 140.f;
		DrawBox(Out, Layer, Geo, FVector2D(PX, PY), FVector2D(PW, PH), CPanel);
		DrawFrame(Out, Layer, Geo, FVector2D(PX, PY), FVector2D(PW, PH), WithAlpha(CGold, 0.45f), 2.f);
		DrawText(Out, Layer, Geo, TEXT("三局两胜 · 红蓝热座对战"), FVector2D(PX + 30.f, PY + 20.f), 25.f, CGold, true);
		TArray<FString> Lines;
		Lines.Add(TEXT("• 每局系统从 3 张地图中随机抽取且三局不重复：双船对峙 / 群岛栈桥 / 旗舰堡垒"));
		Lines.Add(TEXT("• 每局开始前重新摆阵，系统随机决定先摆阵方；后摆阵的一方在战斗中先行动"));
		Lines.Add(TEXT("• 双方武器配置完全对称：每队 1 名队长 + 若干船员，每回合可先抛飞移动一次，再使用一件武器"));
		Lines.Add(TEXT("• 先赢 2 局者获胜；同归于尽则该局平局，继续下一张地图"));
		for (int32 i = 0; i < Lines.Num(); ++i)
		{
			DrawText(Out, Layer, Geo, Lines[i], FVector2D(PX + 34.f, PY + 68.f + i * 32.f), 16.f, CText, false);
		}
	}

	// Team size selector label.
	float RowY = (GM->Mode == EGameModeType::PVP) ? 400.f : (140.f + FMath::Clamp((Size.X - 150.f - 48.f) / 3.f, 270.f, 390.f) * 0.60f + 70.f);
	float CX = Size.X * 0.5f;
	int32 MaxSize = GM->Mode == EGameModeType::PVP ? 3 : MapInfo(GM->SetupMap).Capacity;
	DrawTextCentered(Out, Layer, Geo, FString::Printf(TEXT("每队 %d 人  (1 队长 + %d 船员，可调范围 1~%d)"), GM->SetupTeamSize, FMath::Max(0, GM->SetupTeamSize - 1), MaxSize), FVector2D(CX, RowY + 24.f), 21.f, CText, true);
	if (GM->Mode == EGameModeType::PVP)
	{
		DrawTextCentered(Out, Layer, Geo, TEXT("热座模式跨图对战，人数上限取最小地图容量 3"), FVector2D(CX, RowY - 26.f), 13.5f, CMuted, false);
	}
	else if (GM->Mode == EGameModeType::Solo)
	{
		FString Note = TEXT("规则 AI 执蓝方，你执红方；按 [R] 可切换 RL 策略（执蓝 / 执红）与观战模式");
		if (GM->bRlSpectate) Note = TEXT("观战模式：RL 红方（先手）vs RL 蓝方，双方自动出招，你只管看；按 [R] 再切换");
		else if (GM->bUseRlAI)
		{
			const FString AiTeamText = GM->RlAiTeam == ETeam::Blue ? TEXT("蓝方") : TEXT("红方");
			const FString HumanTeamText = GM->RlAiTeam == ETeam::Blue ? TEXT("红方") : TEXT("蓝方");
			Note = FString::Printf(TEXT("RL 强化学习策略执%s，你执%s；按 [R] 再切换"), *AiTeamText, *HumanTeamText);
		}
		if (GM->bUseRlAI)
		{
			Note += GM->RlTemperature > 0.f
				? FString::Printf(TEXT(" · 采样温度 %.1f [T]"), GM->RlTemperature)
				: FString(TEXT(" · 采样温度 标准 [T]"));
		}
		DrawTextCentered(Out, Layer, Geo, Note, FVector2D(CX, RowY + 66.f), 13.5f, GM->bUseRlAI ? CGold : CMuted, false);
	}

	// Rules summary footer.
	FString Hint = TEXT("1/2/3 选图  ·  - / = 调人数  ·  Enter 开始对局  ·  Esc 返回  ·  对局中武器快捷键 1~0 / Q W E R");
	DrawTextCentered(Out, Layer, Geo, Hint, FVector2D(CX, Size.Y - 24.f), 13.5f, CMuted, false);
	++Layer;
}

void SMutinyViewport::DrawHowTo(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const
{
	DrawBox(Out, Layer, Geo, FVector2D::ZeroVector, Size, FLinearColor(0.02f, 0.04f, 0.10f, 0.66f));
	DrawTextCentered(Out, Layer, Geo, TEXT("操作说明"), FVector2D(Size.X * 0.5f, 58.f), 36.f, CGold, true);
	float PW = FMath::Min(Size.X - 80.f, 1180.f);
	float PH = FMath::Min(Size.Y - 170.f, 620.f);
	float PX = (Size.X - PW) * 0.5f, PY = 100.f;
	DrawBox(Out, Layer, Geo, FVector2D(PX, PY), FVector2D(PW, PH), CPanel);
	DrawFrame(Out, Layer, Geo, FVector2D(PX, PY), FVector2D(PW, PH), WithAlpha(CGold, 0.4f), 2.f);

	const float ColL = PX + 30.f;
	const float ColR = PX + PW * 0.53f;
	const float LineH = 27.f;
	float Y = PY + 24.f;
	DrawText(Out, Layer, Geo, TEXT("基本操作"), FVector2D(ColL, Y), 21.f, CGold, true);
	Y += 34.f;
	TArray<FString> L;
	L.Add(TEXT("• 摆阵：轮流在己方半场放置海盗，可自由选择先放队长还是船员"));
	L.Add(TEXT("• 选中海盗：点击己方海盗，底部打开武器面板"));
	L.Add(TEXT("• 抛物线移动（抛飞）：每回合一次，选中海盗后点“抛飞移动 [F]”，按住鼠标拖拽松手把自己沿抛物线甩出去"));
	L.Add(TEXT("• 落地后本回合仍可再用一件武器开火（先抛飞走位，再攻击）"));
	L.Add(TEXT("• 使用武器：选择武器后按住拖拽，松手发射（拖得越远力量越大）"));
	L.Add(TEXT("• 结束回合：点“结束回合”或按空格，不行动直接换边"));
	L.Add(TEXT("• 取消选择/瞄准：右键；鼠标贴屏幕边缘平移视野，中键拖动，滚轮缩放，点小地图跳转"));
	L.Add(TEXT("• 快捷键：菜单/按钮有数字或 Enter/Esc；武器 1~9、0、Q W E R；F 抛飞移动；空格结束回合/完成"));
	L.Add(TEXT("• 宝箱：每回合结束从天上落下，海盗碰到即开，最多补到 3 发"));
	L.Add(TEXT("• 胜负：击倒或淹死对方全部海盗；掉进海里会直接溺水"));
	L.Add(TEXT("• 复盘日志：每局自动把每一步行动记录成表格，保存到 Saved/ReplayLogs/*.csv 与同名 .md"));
	for (const FString& S : L) { DrawText(Out, Layer, Geo, S, FVector2D(ColL, Y), 15.f, CText, false); Y += LineH; }

	float Y2 = PY + 24.f;
	DrawText(Out, Layer, Geo, TEXT("模式与规则"), FVector2D(ColR, Y2), 21.f, CGold, true);
	Y2 += 34.f;
	TArray<FString> R;
	R.Add(TEXT("• 单人打 AI：玩家先摆阵先行动，对战规则 AI（AI 每回合可先沿抛物线抛飞走位再开火）"));
	R.Add(TEXT("• 单人打 RL AI：设置页按 R 循环切换「规则 AI / RL 执蓝 / RL 执红 / 观战（RL 红 vs RL 蓝）」，按 T 切采样温度（标准 / 0.5 / 1.0）"));
	R.Add(TEXT("• 双人合作打 AI：玩家1/玩家2轮流操作红方，AI 先摆阵先行动"));
	R.Add(TEXT("• 红蓝热座对战：三局两胜，每局随机不重复地图，后摆阵方先行动"));
	R.Add(TEXT("• 地形可破坏：爆炸会炸出坑洞，失去支撑的海盗会掉落"));
	R.Add(TEXT("• 特殊操作：船炮先点周围摆放再瞄准发射（发射后消失）；海鸥先拖直线定航线，起飞后左键投弹（最多3枚）；"));
	R.Add(TEXT("  八枚金币每次拖拽投 1 枚（每枚伤害同樱桃），可连续投，点“完成投掷”结束；香蕉再次点击引爆；"));
	R.Add(TEXT("  巫毒娃娃先点敌人再投掷；木箱/火药桶点地图放置"));
	R.Add(TEXT("• 海啸横扫低处，会冲走水里和低处的海盗并熄灭火焰"));
	R.Add(TEXT("• 乌龙伤害：爆炸、火焰、海啸对敌我双方都有效，小心队友"));
	for (const FString& S : R) { DrawText(Out, Layer, Geo, S, FVector2D(ColR, Y2), 15.f, CText, false); Y2 += LineH; }

	DrawText(Out, Layer, Geo, TEXT("14 件武器"), FVector2D(ColR, Y2 + 8.f), 21.f, CGold, true);
	Y2 += 42.f;
	for (int32 i = 0; i < NumWeapons; ++i)
	{
		const FWeaponInfo& W = WeaponInfo(static_cast<EWeapon>(i));
		DrawText(Out, Layer, Geo, FString::Printf(TEXT("[%s] %s：%s"), GWeaponHotkeyNames[i], W.Name, W.Desc), FVector2D(ColR, Y2), 13.5f, CMuted, false);
		Y2 += 23.f;
		if (Y2 > PY + PH - 18.f) break;
	}
	++Layer;
}

void SMutinyViewport::DrawRoundEnd(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const
{
	DrawReviewScreen(Out, Layer, Geo, Size);
}

void SMutinyViewport::DrawMatchEnd(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const
{
	DrawReviewScreen(Out, Layer, Geo, Size);
}

void SMutinyViewport::DrawReviewScreen(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const
{
	if (!GM.IsValid()) return;
	const FMatchSummary& S = GM->LastSummary;
	if (!S.bValid) return;
	const bool bMatchEnd = GM->Screen == EAppScreen::MatchEnd;
	const float PX = 18.f, PY = 14.f;
	const float PW = Size.X - 36.f, PH = Size.Y - 28.f;
	DrawBox(Out, Layer, Geo, FVector2D(PX, PY), FVector2D(PW, PH), FLinearColor(0.035f, 0.05f, 0.09f, 0.96f));
	DrawFrame(Out, Layer, Geo, FVector2D(PX, PY), FVector2D(PW, PH), WithAlpha(CGold, 0.55f), 2.5f);

	FString Title;
	FLinearColor TitleCol = CGold;
	if (bMatchEnd)
	{
		if (GM->PvPWinRed > GM->PvPWinBlue) { Title = TEXT("红方赢得比赛!"); TitleCol = CRed; }
		else if (GM->PvPWinBlue > GM->PvPWinRed) { Title = TEXT("蓝方赢得比赛!"); TitleCol = CBlue; }
		else { Title = TEXT("比赛平局!"); TitleCol = CText; }
	}
	else
	{
		if (GM->RoundWinnerTeam == 0) { Title = TEXT("红方胜利!"); TitleCol = CRed; }
		else if (GM->RoundWinnerTeam == 1) { Title = TEXT("蓝方胜利!"); TitleCol = CBlue; }
		else { Title = TEXT("平局!"); TitleCol = CText; }
	}
	DrawText(Out, Layer, Geo, Title, FVector2D(PX + 24.f, PY + 14.f), 32.f, TitleCol, true);
	FString Sub;
	if (bMatchEnd)
	{
		Sub = FString::Printf(TEXT("三局两胜 最终比分  红方 %d : %d 蓝方  ·  最后一局：%s · 每队 %d 人 · 总回合 %d"), GM->PvPWinRed, GM->PvPWinBlue, *S.MapName, S.TeamSize, S.Turns);
	}
	else
	{
		Sub = FString::Printf(TEXT("%s  ·  %s  ·  每队 %d 人  ·  总回合 %d  ·  战斗用时 %d 秒  ·  实际用时 %d 秒"), *S.ModeName, *S.MapName, S.TeamSize, S.Turns, FMath::CeilToInt(S.ElapsedSeconds), FMath::CeilToInt(S.RealSeconds));
	}
	DrawText(Out, Layer, Geo, Sub, FVector2D(PX + 26.f, PY + 56.f), 14.5f, CMuted, false);

	const float CX = PX + 24.f;
	const float CY = PY + 88.f;
	const float CW = PW - 48.f;
	const float CB = Size.Y - 68.f;
	const float CH = CB - CY;
	switch (GM->ReviewPage)
	{
	case 0: DrawReviewOverview(Out, Layer, Geo, Size, CX, CY, CW, CH); break;
	case 1: DrawReviewTeam(Out, Layer, Geo, Size, ETeam::Red, CX, CY, CW, CH); break;
	case 2: DrawReviewTeam(Out, Layer, Geo, Size, ETeam::Blue, CX, CY, CW, CH); break;
	case 3: DrawReviewWeapons(Out, Layer, Geo, Size, CX, CY, CW, CH); break;
	default: break;
	}
	DrawText(Out, Layer, Geo, TEXT("Tab / ← → 或点击右上角页签切换复盘页面"), FVector2D(CX + 4.f, CB + 16.f), 12.5f, CMuted, false);
	++Layer;
}

void SMutinyViewport::DrawReviewOverview(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size, float CX, float CY, float CW, float CH) const
{
	if (!GM.IsValid()) return;
	const FMatchSummary& S = GM->LastSummary;
	const bool bUsePvP = GM->Screen == EAppScreen::MatchEnd;
	const FTeamSummary& TR = bUsePvP ? GM->PvPCumulative[0] : S.Teams[0];
	const FTeamSummary& TB = bUsePvP ? GM->PvPCumulative[1] : S.Teams[1];
	const float LX = CX;
	const float LW = CW * 0.63f;
	const float RX = CX + LW + 18.f;
	const float RW = CW - LW - 18.f;

	// --- Team cards ---
	const float CardW = (LW - 14.f) * 0.5f;
	const float CardH = 150.f;
	auto DrawCard = [&](float X, const TCHAR* TeamLabelText, const FTeamSummary& T, const FLinearColor& TeamCol)
	{
		DrawBox(Out, Layer, Geo, FVector2D(X, CY), FVector2D(CardW, CardH), WithAlpha(CPanel2, 0.75f));
		DrawFrame(Out, Layer, Geo, FVector2D(X, CY), FVector2D(CardW, CardH), WithAlpha(TeamCol, 0.7f), 2.f);
		DrawText(Out, Layer, Geo, TeamLabelText, FVector2D(X + 14.f, CY + 8.f), 20.f, TeamCol, true);
		const FString Head = bUsePvP
			? FString::Printf(TEXT("三局累计 · 共 %d 人次"), T.TotalCount)
			: FString::Printf(TEXT("存活 %d/%d · 剩余血量 %d"), T.AliveCount, T.TotalCount, FMath::CeilToInt(T.HpLeft));
		DrawText(Out, Layer, Geo, Head, FVector2D(X + CardW - 14.f, CY + 14.f), 13.f, CText, false, 1.f);
		float Y = CY + 42.f;
		DrawText(Out, Layer, Geo, FString::Printf(TEXT("总伤害 %d  ·  平均每回合 %d"), FMath::RoundToInt(T.DamageDealt), FMath::RoundToInt(T.AvgDamagePerTurn)), FVector2D(X + 14.f, Y), 13.5f, CText, false); Y += 21.f;
		DrawText(Out, Layer, Geo, FString::Printf(TEXT("总承伤 %d（含误伤 %d）"), FMath::RoundToInt(T.DamageTaken), FMath::RoundToInt(T.FriendlyDamage)), FVector2D(X + 14.f, Y), 13.5f, CText, false); Y += 21.f;
		const FString AccStr = T.Shots > 0 ? FString::Printf(TEXT("%.0f%%"), T.Accuracy * 100.f) : FString(TEXT("—"));
		DrawText(Out, Layer, Geo, FString::Printf(TEXT("出手 %d  ·  命中 %d  ·  命中率 %s"), T.Shots, T.ShotHits, *AccStr), FVector2D(X + 14.f, Y), 13.5f, CText, false); Y += 21.f;
		DrawText(Out, Layer, Geo, FString::Printf(TEXT("直接击倒 %d  ·  间接击倒 %d  ·  助攻 %d"), T.Kills, T.IndirectKills, T.Assists), FVector2D(X + 14.f, Y), 13.5f, CText, false); Y += 21.f;
		DrawText(Out, Layer, Geo, FString::Printf(TEXT("破坏地形 %d 格  ·  开箱 %d  ·  抛飞 %d 次 / %d px"), T.TerrainDestroyed, T.ChestsOpened, T.ThrowSelfCount, FMath::RoundToInt(T.ThrowDistance)), FVector2D(X + 14.f, Y), 13.5f, CText, false);
	};
	DrawCard(LX, TEXT("红方"), TR, CRed);
	DrawCard(LX + CardW + 14.f, TEXT("蓝方"), TB, CBlue);

	// --- Comparison bars ---
	float BY = CY + CardH + 12.f;
	DrawText(Out, Layer, Geo, bUsePvP ? TEXT("三局累计对比") : TEXT("队伍对比"), FVector2D(LX, BY), 16.f, CGold, true);
	BY += 26.f;
	struct FCompRow { const TCHAR* Label; float R; float B; FString RT; FString BT; };
	auto AccText = [](const FTeamSummary& T) { return T.Shots > 0 ? FString::Printf(TEXT("%.0f%%"), T.Accuracy * 100.f) : FString(TEXT("—")); };
	TArray<FCompRow> Comps;
	Comps.Add({ TEXT("总伤害"), TR.DamageDealt, TB.DamageDealt, FString::FromInt(FMath::RoundToInt(TR.DamageDealt)), FString::FromInt(FMath::RoundToInt(TB.DamageDealt)) });
	Comps.Add({ TEXT("总承伤"), TR.DamageTaken, TB.DamageTaken, FString::FromInt(FMath::RoundToInt(TR.DamageTaken)), FString::FromInt(FMath::RoundToInt(TB.DamageTaken)) });
	Comps.Add({ TEXT("命中率"), TR.Accuracy * 100.f, TB.Accuracy * 100.f, AccText(TR), AccText(TB) });
	Comps.Add({ TEXT("破坏地形"), static_cast<float>(TR.TerrainDestroyed), static_cast<float>(TB.TerrainDestroyed), FString::FromInt(TR.TerrainDestroyed), FString::FromInt(TB.TerrainDestroyed) });
	Comps.Add({ TEXT("误伤"), TR.FriendlyDamage, TB.FriendlyDamage, FString::FromInt(FMath::RoundToInt(TR.FriendlyDamage)), FString::FromInt(FMath::RoundToInt(TB.FriendlyDamage)) });
	const float BarH = 11.f;
	const float MidX = LX + LW * 0.5f;
	const float HalfW = FMath::Max(40.f, LW * 0.5f - 78.f);
	for (const FCompRow& C : Comps)
	{
		const float RowMax = FMath::Max3(1.f, C.R, C.B);
		DrawTextCentered(Out, Layer, Geo, C.Label, FVector2D(MidX, BY + 8.f), 12.5f, CText, true);
		const float RL = HalfW * (C.R / RowMax);
		const float BL = HalfW * (C.B / RowMax);
		if (RL > 1.f) DrawBox(Out, Layer, Geo, FVector2D(MidX - 48.f - RL, BY + 2.f), FVector2D(RL, BarH), WithAlpha(CRed, 0.85f));
		if (BL > 1.f) DrawBox(Out, Layer, Geo, FVector2D(MidX + 48.f, BY + 2.f), FVector2D(BL, BarH), WithAlpha(CBlue, 0.85f));
		DrawText(Out, Layer, Geo, C.RT, FVector2D(MidX - 54.f, BY), 12.f, CRed, true, 1.f);
		DrawText(Out, Layer, Geo, C.BT, FVector2D(MidX + 54.f, BY), 12.f, CBlue, true, 0.f);
		BY += 24.f;
	}

	// --- Key records ---
	float RY = BY + 8.f;
	DrawText(Out, Layer, Geo, bUsePvP ? TEXT("三局关键纪录") : TEXT("本局关键纪录"), FVector2D(LX, RY), 16.f, CGold, true);
	RY += 26.f;
	const TArray<FRecordEntry>& Recs = (bUsePvP && GM->PvPRecordList.Num() > 0) ? GM->PvPRecordList : S.RecordList;
	if (Recs.Num() == 0)
	{
		DrawText(Out, Layer, Geo, TEXT("这一局没有产生纪录"), FVector2D(LX + 4.f, RY), 13.f, CMuted, false);
	}
	for (int32 i = 0; i < Recs.Num() && i < 8; ++i)
	{
		const float ColX = LX + (i % 2) * (LW * 0.5f);
		const float RowY = RY + (i / 2) * 23.f;
		DrawText(Out, Layer, Geo, FString::Printf(TEXT("• %s：%s"), *Recs[i].Label, *Recs[i].Display), FVector2D(ColX + 4.f, RowY), 13.f, CText, false);
	}
	const int32 RecRows = FMath::Max(1, (Recs.Num() + 1) / 2);
	float MY = RY + RecRows * 23.f + 10.f;
	if (bUsePvP)
	{
		DrawText(Out, Layer, Geo, FString::Printf(TEXT("最后一局 MVP：%s"), *S.MvpName), FVector2D(LX, MY), 16.f, CGold, true);
	}
	else
	{
		DrawText(Out, Layer, Geo, FString::Printf(TEXT("MVP：%s"), *S.MvpName), FVector2D(LX, MY), 17.f, CGold, true);
		if (!S.MvpTitle.IsEmpty()) DrawText(Out, Layer, Geo, FString::Printf(TEXT("称号：%s"), *S.MvpTitle), FVector2D(LX + 380.f, MY + 3.f), 13.f, CText, false);
	}
	float PathY = MY + 30.f;
	if (!S.SummaryCsvShort.IsEmpty())
	{
		DrawText(Out, Layer, Geo, FString::Printf(TEXT("结算表：Saved/%s"), *S.SummaryCsvShort), FVector2D(LX, PathY), 12.5f, CGold, false);
		DrawText(Out, Layer, Geo, TEXT("（同目录还有 _summary_team / _summary_weapons .csv 和 _summary.md，表格式可直接查看）"), FVector2D(LX + 6.f, PathY + 17.f), 11.5f, CMuted, false);
	}
	if (!S.LogCsvShort.IsEmpty())
	{
		DrawText(Out, Layer, Geo, FString::Printf(TEXT("复盘日志：Saved/%s（同名 .md 可直接查看）"), *S.LogCsvShort), FVector2D(LX, PathY + 36.f), 12.f, CMuted, false);
	}

	// --- History records panel (right) ---
	DrawBox(Out, Layer, Geo, FVector2D(RX, CY), FVector2D(RW, CH), WithAlpha(CPanel2, 0.5f));
	DrawFrame(Out, Layer, Geo, FVector2D(RX, CY), FVector2D(RW, CH), WithAlpha(CGold, 0.25f), 1.5f);
	DrawText(Out, Layer, Geo, TEXT("历史最佳（Saved/Stats/Records.csv）"), FVector2D(RX + 14.f, CY + 10.f), 14.f, CGold, true);
	float HY = CY + 40.f;
	for (const FHistoryRecord& H : GM->HistoryRecords)
	{
		if (HY > CY + CH - 40.f) break;
		DrawText(Out, Layer, Geo, H.Label, FVector2D(RX + 14.f, HY), 12.5f, H.bNewThisRound ? CGold : CMuted, false);
		DrawText(Out, Layer, Geo, H.Value, FVector2D(RX + RW - 14.f, HY - 1.f), 13.5f, H.bNewThisRound ? CGold : CText, true, 1.f);
		FString Holder = H.Holder;
		if (H.bNewThisRound) Holder = TEXT("NEW!  ") + Holder;
		DrawText(Out, Layer, Geo, Holder, FVector2D(RX + 14.f, HY + 16.f), 10.5f, H.bNewThisRound ? CGold : CMuted, false);
		HY += 38.f;
	}
}

void SMutinyViewport::DrawReviewTeam(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size, ETeam Team, float CX, float CY, float CW, float CH) const
{
	if (!GM.IsValid()) return;
	const FMatchSummary& S = GM->LastSummary;
	const bool bMatchEnd = GM->Screen == EAppScreen::MatchEnd;
	const FLinearColor TeamCol = Team == ETeam::Red ? CRed : CBlue;
	TArray<const FPirateSummary*> Rows;
	for (const FPirateSummary& P : S.Pirates)
	{
		if (P.Team == Team) Rows.Add(&P);
	}
	Rows.Sort([](const FPirateSummary& A, const FPirateSummary& B)
	{
		if (!FMath::IsNearlyEqual(A.DamageEnemy, B.DamageEnemy)) return A.DamageEnemy > B.DamageEnemy;
		return A.PirateId < B.PirateId;
	});
	DrawText(Out, Layer, Geo, FString::Printf(TEXT("%s战绩榜%s  （按对敌伤害排序）"), Team == ETeam::Red ? TEXT("红方") : TEXT("蓝方"), bMatchEnd ? TEXT(" · 最后一局") : TEXT("")), FVector2D(CX, CY), 18.f, TeamCol, true);

	const float HeadY = CY + 32.f;
	const float RowsY = CY + 60.f;
	const float RowH = 44.f;
	struct FColDef { float Frac; const TCHAR* Label; };
	const FColDef Cols[] = {
		{ 0.0f, TEXT("海盗 / 称号 / 武器明细") }, { 0.215f, TEXT("状态") }, { 0.325f, TEXT("对敌伤害") }, { 0.385f, TEXT("击倒") },
		{ 0.435f, TEXT("间接") }, { 0.485f, TEXT("助攻") }, { 0.53f, TEXT("承伤") }, { 0.585f, TEXT("误伤") },
		{ 0.635f, TEXT("出手") }, { 0.675f, TEXT("命中") }, { 0.71f, TEXT("命中率") }, { 0.755f, TEXT("拆船") },
		{ 0.80f, TEXT("开箱") }, { 0.84f, TEXT("抛飞/距离") }, { 0.91f, TEXT("常用武器") }
	};
	DrawBox(Out, Layer, Geo, FVector2D(CX, HeadY), FVector2D(CW, 24.f), WithAlpha(TeamCol, 0.25f));
	for (const FColDef& C : Cols)
	{
		DrawText(Out, Layer, Geo, C.Label, FVector2D(CX + CW * C.Frac + (C.Frac > 0.f ? 0.f : 8.f), HeadY + 4.f), 12.f, CText, true);
	}

	float MaxDmg = 1.f;
	for (const FPirateSummary* P : Rows) MaxDmg = FMath::Max(MaxDmg, P->DamageEnemy);
	float Y = RowsY;
	const int32 MaxRows = FMath::Max(1, FMath::FloorToInt((CY + CH - 24.f - RowsY) / RowH));
	for (int32 i = 0; i < Rows.Num() && i < MaxRows; ++i)
	{
		const FPirateSummary& P = *Rows[i];
		const bool bMvp = P.Titles.Contains(FString(TEXT("MVP")));
		DrawBox(Out, Layer, Geo, FVector2D(CX, Y), FVector2D(CW, RowH - 3.f), (i % 2 == 0) ? FLinearColor(0.07f, 0.11f, 0.19f, 0.75f) : FLinearColor(0.05f, 0.08f, 0.14f, 0.75f));
		const float BarW = CW * 0.55f * FMath::Clamp(P.DamageEnemy / MaxDmg, 0.f, 1.f);
		if (BarW > 1.f) DrawBox(Out, Layer, Geo, FVector2D(CX, Y), FVector2D(BarW, RowH - 3.f), WithAlpha(CGreen, 0.14f));
		if (bMvp) DrawFrame(Out, Layer, Geo, FVector2D(CX, Y), FVector2D(CW, RowH - 3.f), WithAlpha(CGold, 0.85f), 1.5f);

		DrawBox(Out, Layer, Geo, FVector2D(CX + 8.f, Y + 13.f), FVector2D(8.f, 8.f), TeamCol);
		// Keep both text lines inside the name column so they never run under the number cells.
		const float NameColW = CW * 0.205f - 26.f;
		auto FitCol = [NameColW](FString Txt, float FontSize) -> FString
		{
			const int32 MaxChars = FMath::Max(6, FMath::FloorToInt(NameColW / FontSize));
			if (Txt.Len() > MaxChars) Txt = Txt.Left(MaxChars - 1) + TEXT("…");
			return Txt;
		};
		FString NameLine = FString::Printf(TEXT("%s · %s [%s]"), *P.TeamLabel, *P.RoleLabel, *P.OwnerLabel);
		if (P.Titles.Num() > 0) NameLine += TEXT("  ") + FString::Join(P.Titles, TEXT(" "));
		DrawText(Out, Layer, Geo, FitCol(NameLine, 13.f), FVector2D(CX + 22.f, Y + 5.f), 13.f, P.bAlive ? CText : CMuted, true);
		const FString WeaponLine = P.WeaponLines.Num() > 0 ? FString(TEXT("武器：")) + FString::Join(P.WeaponLines, TEXT(" · ")) : FString(TEXT("武器：未使用"));
		DrawText(Out, Layer, Geo, FitCol(WeaponLine, 11.f), FVector2D(CX + 22.f, Y + 23.f), 11.f, CMuted, false);

		auto Cell = [&](float Frac, const FString& Txt, const FLinearColor& Col, bool bBold = false)
		{
			DrawText(Out, Layer, Geo, Txt, FVector2D(CX + CW * Frac, Y + 12.f), 13.f, Col, bBold);
		};
		if (P.bAlive) Cell(0.215f, FString::Printf(TEXT("存活 %d HP"), FMath::CeilToInt(P.HpLeft)), CGreen);
		else Cell(0.215f, FString::Printf(TEXT("%s T%d"), P.bDrowned ? TEXT("溺水") : TEXT("阵亡"), P.DeathTurn), CRed);
		Cell(0.325f, FString::FromInt(FMath::RoundToInt(P.DamageEnemy)), P.DamageEnemy > 0.f ? CText : CMuted, true);
		Cell(0.385f, FString::FromInt(P.Kills), P.Kills > 0 ? CText : CMuted);
		Cell(0.435f, FString::FromInt(P.IndirectKills), P.IndirectKills > 0 ? CTeal : CMuted);
		Cell(0.485f, FString::FromInt(P.Assists), P.Assists > 0 ? CText : CMuted);
		Cell(0.53f, FString::FromInt(FMath::RoundToInt(P.TakenEnemy + P.TakenFriendly)), CText);
		Cell(0.585f, FString::FromInt(FMath::RoundToInt(P.DamageFriendly)), P.DamageFriendly > 0.f ? FLinearColor(1.f, 0.5f, 0.4f, 1.f) : CMuted);
		Cell(0.635f, FString::FromInt(P.Shots), CText);
		Cell(0.675f, FString::FromInt(P.ShotHits), CText);
		Cell(0.71f, P.Shots > 0 ? FString::Printf(TEXT("%.0f%%"), P.Accuracy * 100.f) : FString(TEXT("—")), CText);
		Cell(0.755f, FString::FromInt(P.TerrainDestroyed), P.TerrainDestroyed > 0 ? CText : CMuted);
		Cell(0.80f, FString::FromInt(P.ChestsOpened), P.ChestsOpened > 0 ? CText : CMuted);
		Cell(0.84f, P.ThrowSelfCount > 0 ? FString::Printf(TEXT("%d次/%d"), P.ThrowSelfCount, FMath::RoundToInt(P.ThrowSelfDistance)) : FString(TEXT("—")), P.ThrowSelfCount > 0 ? CTeal : CMuted);
		Cell(0.91f, P.TopWeapon, CMuted);
		Y += RowH;
	}
	DrawText(Out, Layer, Geo, TEXT("口径：击倒=以伤害打死 · 间接=被你的伤害/击飞打落水或摔死 · 助攻=曾伤害过后来阵亡的敌人 · 命中=一次出手对至少一名敌人造成伤害（金币按枚、海鸥按整只） · 误伤含自伤"), FVector2D(CX + 4.f, CY + CH - 18.f), 11.5f, CMuted, false);
}

void SMutinyViewport::DrawReviewWeapons(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size, float CX, float CY, float CW, float CH) const
{
	if (!GM.IsValid()) return;
	const FMatchSummary& S = GM->LastSummary;
	const bool bMatchEnd = GM->Screen == EAppScreen::MatchEnd;
	const FTeamSummary& TR = S.Teams[0];
	const FTeamSummary& TB = S.Teams[1];
	DrawText(Out, Layer, Geo, FString::Printf(TEXT("武器统计%s"), bMatchEnd ? TEXT(" · 最后一局") : TEXT("")), FVector2D(CX, CY), 18.f, CGold, true);

	struct WCol { float Frac; const TCHAR* Label; FLinearColor Col; };
	const WCol Cols[] = {
		{ 0.0f, TEXT("武器"), CText },
		{ 0.24f, TEXT("红方出手"), CRed }, { 0.315f, TEXT("红方命中"), CRed }, { 0.385f, TEXT("红方命中率"), CRed }, { 0.465f, TEXT("红方伤害"), CRed },
		{ 0.56f, TEXT("蓝方出手"), CBlue }, { 0.635f, TEXT("蓝方命中"), CBlue }, { 0.70f, TEXT("蓝方命中率"), CBlue }, { 0.785f, TEXT("蓝方伤害"), CBlue },
		{ 0.88f, TEXT("合计伤害"), CGold }
	};
	const float HeadY = CY + 32.f;
	const float RowsY = CY + 60.f;
	const float RowH = 29.f;
	DrawBox(Out, Layer, Geo, FVector2D(CX, HeadY), FVector2D(CW, 24.f), WithAlpha(CGold, 0.18f));
	for (const WCol& C : Cols)
	{
		DrawText(Out, Layer, Geo, C.Label, FVector2D(CX + CW * C.Frac + (C.Frac > 0.f ? 0.f : 8.f), HeadY + 4.f), 12.f, C.Col, true);
	}

	float Y = RowsY;
	auto DrawRow = [&](const FString& WName, int32 RU, int32 RHit, float RAcc, float RDmg, int32 BU, int32 BHit, float BAcc, float BDmg, bool bTotal)
	{
		DrawBox(Out, Layer, Geo, FVector2D(CX, Y), FVector2D(CW, RowH - 2.f), bTotal ? WithAlpha(CGold, 0.15f) : FLinearColor(0.06f, 0.09f, 0.15f, 0.65f));
		auto C = [&](int32 Idx, const FString& Txt, const FLinearColor& Col, bool bBold = false)
		{
			DrawText(Out, Layer, Geo, Txt, FVector2D(CX + CW * Cols[Idx].Frac, Y + 6.f), 13.f, Col, bBold);
		};
		C(0, WName, bTotal ? CGold : CText, true);
		C(1, FString::FromInt(RU), RU > 0 ? CRed : CMuted);
		C(2, FString::FromInt(RHit), RHit > 0 ? CRed : CMuted);
		C(3, RU > 0 ? FString::Printf(TEXT("%.0f%%"), RAcc * 100.f) : FString(TEXT("—")), RU > 0 ? CRed : CMuted);
		C(4, FString::FromInt(FMath::RoundToInt(RDmg)), RDmg > 0.f ? CRed : CMuted, true);
		C(5, FString::FromInt(BU), BU > 0 ? CBlue : CMuted);
		C(6, FString::FromInt(BHit), BHit > 0 ? CBlue : CMuted);
		C(7, BU > 0 ? FString::Printf(TEXT("%.0f%%"), BAcc * 100.f) : FString(TEXT("—")), BU > 0 ? CBlue : CMuted);
		C(8, FString::FromInt(FMath::RoundToInt(BDmg)), BDmg > 0.f ? CBlue : CMuted, true);
		C(9, FString::FromInt(FMath::RoundToInt(RDmg + BDmg)), (RDmg + BDmg) > 0.f ? CGold : CMuted, true);
		Y += RowH;
	};
	for (int32 w = 0; w < NumWeapons; ++w)
	{
		if (TR.WeaponUses[w] <= 0 && TB.WeaponUses[w] <= 0 && TR.WeaponDamage[w] <= 0.f && TB.WeaponDamage[w] <= 0.f) continue;
		const float RA = TR.WeaponUses[w] > 0 ? static_cast<float>(TR.WeaponHits[w]) / TR.WeaponUses[w] : 0.f;
		const float BA = TB.WeaponUses[w] > 0 ? static_cast<float>(TB.WeaponHits[w]) / TB.WeaponUses[w] : 0.f;
		DrawRow(WeaponInfo(static_cast<EWeapon>(w)).Name, TR.WeaponUses[w], TR.WeaponHits[w], RA, TR.WeaponDamage[w], TB.WeaponUses[w], TB.WeaponHits[w], BA, TB.WeaponDamage[w], false);
	}
	DrawRow(TEXT("全部武器合计"), TR.Shots, TR.ShotHits, TR.Accuracy, TR.DamageDealt, TB.Shots, TB.ShotHits, TB.Accuracy, TB.DamageDealt, true);
	DrawText(Out, Layer, Geo, TEXT("口径：一次出手=一次武器使用（八枚金币按枚、海鸥按整只、火药桶按个）；命中=该次出手对至少一名敌人造成伤害；木箱为掩体道具不计入出手。"), FVector2D(CX + 4.f, CY + CH - 18.f), 11.5f, CMuted, false);
}
