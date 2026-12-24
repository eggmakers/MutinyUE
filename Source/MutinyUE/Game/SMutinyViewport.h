#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Styling/SlateBrush.h"
#include "Game/MutinyGameMode.h"

class SMutinyViewport : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMutinyViewport) {}
		SLATE_ARGUMENT(TWeakObjectPtr<AMutinyGameMode>, GameMode)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect, FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FReply OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent) override;
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

private:
	TWeakObjectPtr<AMutinyGameMode> GM;

	mutable TMap<FName, FSlateBrush> Brushes;
	mutable FSlateBrush TerrainBrush;
	mutable TWeakObjectPtr<UTexture2D> TerrainBrushTex;

	mutable FVector2D MouseLocal = FVector2D::ZeroVector;
	mutable bool bHasMouseLocal = false;
	bool bPanning = false;
	FVector2D LastPanLocal = FVector2D::ZeroVector;

	const FSlateBrush* GetBrush(FName Name) const;
	const FSlateBrush* GetTerrainBrush() const;
	TArray<FUIButton> BuildButtons(const FVector2D& Size) const;
	TArray<FBox2D> GetWeaponSlotRects(const FVector2D& Size) const;
	FBox2D GetMinimapRect(const FVector2D& Size) const;
	FBox2D GetWeaponPanelRect(const FVector2D& Size) const;
	void DispatchAction(FName Action);
	FVector2D LocalFromEvent(const FGeometry& Geo, const FPointerEvent& Ev) const;

	// Drawing helpers.
	void DrawBox(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Color) const;
	void DrawFrame(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Color, float Thick = 2.f) const;
	void DrawText(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FString& Text, const FVector2D& Pos, float FontSize, const FLinearColor& Color, bool bBold = false, float AlignX = 0.f) const;
	void DrawTextCentered(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FString& Text, const FVector2D& Center, float FontSize, const FLinearColor& Color, bool bBold = false) const;
	FVector2D MeasureText(const FString& Text, float FontSize, bool bBold) const;
	void DrawSprite(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, FName Sprite, const FVector2D& Center, const FVector2D& Size, const FLinearColor& Tint = FLinearColor::White) const;
	void DrawTexture(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FSlateBrush* Brush, const FVector2D& Pos, const FVector2D& Size, const FLinearColor& Tint = FLinearColor::White) const;
	void DrawRotatedTexture(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FSlateBrush* Brush, const FVector2D& Center, const FVector2D& Size, float AngleRad, const FLinearColor& Tint = FLinearColor::White) const;
	void DrawCircle(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2D& Center, float Radius, const FLinearColor& Color, float Thick = 2.f, int32 Segments = 36) const;
	void DrawDashedPolyline(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const TArray<FVector2D>& Points, const FLinearColor& Color, float Thick = 2.5f, float DashLen = 10.f, float GapLen = 7.f) const;
	void DrawWorldBackground(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geo, const FVector2D& Size, EMapId Map) const;
	void DrawWorld(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const;
	void DrawBattleHUD(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const;
	void DrawPlacementHUD(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const;
	void DrawButtons(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size, const TArray<FUIButton>& Buttons) const;
	void DrawMainMenu(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const;
	void DrawSetup(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const;
	void DrawHowTo(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const;
	void DrawRoundEnd(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const;
	void DrawMatchEnd(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const;
	void DrawReviewScreen(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size) const;
	void DrawReviewOverview(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size, float CX, float CY, float CW, float CH) const;
	void DrawReviewTeam(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size, ETeam Team, float CX, float CY, float CW, float CH) const;
	void DrawReviewWeapons(FSlateWindowElementList& Out, int32& Layer, const FGeometry& Geo, const FVector2D& Size, float CX, float CY, float CW, float CH) const;
};
