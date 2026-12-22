#pragma once
#include "CoreMinimal.h"
#include "Styling/SlateTypes.h"
#include "Widgets/SCompoundWidget.h"
#include "SoftContactTypes.h"

class ASoftContactDemoStage;
struct FSlateBrush;

class SSoftContactWorkbench : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSoftContactWorkbench) {}
		SLATE_ARGUMENT(TWeakObjectPtr<ASoftContactDemoStage>, Stage)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	~SSoftContactWorkbench();

	void SetBlurEnabled(bool bEnable);
	void ReturnFocusToViewport();

private:
	enum class EInspectorTab : uint8
	{
		Pose = 0,
		Tool,
		Display
	};

	struct FSegmentOption
	{
		FString Label;
		FString Tooltip;
		TFunction<bool()> IsActive;
		TFunction<void()> OnClick;
		TFunction<bool()> IsEnabled;
	};

	struct FMacButtonSet
	{
		TSharedPtr<FSlateBrush> Normal;
		TSharedPtr<FSlateBrush> Hovered;
		TSharedPtr<FSlateBrush> Pressed;
		TSharedPtr<FSlateBrush> Disabled;
	};

	TWeakObjectPtr<ASoftContactDemoStage> StageWeak;
	EInspectorTab ActiveTab = EInspectorTab::Pose;
	bool bBlurEnabled = true;

	// Minimal macOS frosted-glass brushes
	TSharedPtr<FSlateBrush> WindowOuterRimBrush;
	TSharedPtr<FSlateBrush> WindowGlassBrush;
	TSharedPtr<FSlateBrush> WindowSolidBrush;
	TSharedPtr<FSlateBrush> PillOuterRimBrush;
	TSharedPtr<FSlateBrush> PillGlassBrush;
	TSharedPtr<FSlateBrush> PillSolidBrush;
	TSharedPtr<FSlateBrush> GroupCardBrush;
	TSharedPtr<FSlateBrush> SegTroughBrush;
	TSharedPtr<FSlateBrush> KeycapBrush;
	TSharedPtr<FSlateBrush> StatusDotBrush;
	TSharedPtr<FSlateBrush> BarBgBrush;
	TSharedPtr<FSlateBrush> BarFillBrush;
	TSharedPtr<FSlateBrush> DividerBrush;
	TSharedPtr<FSlateBrush> TrafficRedBrush;
	TSharedPtr<FSlateBrush> TrafficAmberBrush;
	TSharedPtr<FSlateBrush> TrafficGreenBrush;

	FMacButtonSet MacPillIdle;
	FMacButtonSet MacPillActive;
	FMacButtonSet MacSegIdle;
	FMacButtonSet MacSegActiveBlue;
	FMacButtonSet MacSegActiveGlass;

	TSharedRef<SWidget> BuildTopToolbar();
	TSharedRef<SWidget> BuildRightInspector();
	TSharedRef<SWidget> BuildBottomDock();
	TSharedRef<SWidget> BuildCompactGauge();
	TSharedRef<SWidget> BuildPoseTab();
	TSharedRef<SWidget> BuildToolTab();
	TSharedRef<SWidget> BuildDisplayTab();

	TSharedRef<SWidget> MakeTrafficDot(const TSharedPtr<FSlateBrush>& Brush, const FString& Tooltip, TFunction<void()> OnClick);
	TSharedRef<SWidget> MakeActionButton(const FString& Label, TFunction<bool()> IsActive, TFunction<void()> OnClick,
		TFunction<bool()> IsEnabledFn = nullptr, float MinWidth = 0.f, float Height = 26.f, const FString& Tooltip = FString());
	TSharedRef<SWidget> MakeSegmentedControl(const TArray<FSegmentOption>& Options, bool bBlueHighlight = true, float Height = 24.f, float MinSegWidth = 0.f);
	TSharedRef<SWidget> MakeSwitchRow(const FString& Label, TFunction<bool()> IsOn, TFunction<void()> OnToggle,
		TFunction<bool()> IsEnabledFn = nullptr, const FString& Tooltip = FString());
	TSharedRef<SWidget> MakeSliderRow(const FString& Label, const FString& Unit, float MinVal, float MaxVal, float DefaultVal,
		TFunction<float()> Getter, TFunction<void(float)> Setter, TFunction<void()> OnBeginEdit = nullptr, TFunction<void()> OnEndEdit = nullptr, int32 Decimals = 1);
	TSharedRef<SWidget> MakeKeycapHint(const FString& Keys, const FString& Action);
	TSharedRef<SWidget> MakeGlassSurface(TSharedRef<SWidget> Content, float CornerRadius, FMargin InnerPadding, bool bIsPill);
	TSharedRef<SWidget> MakeHairlineDivider(bool bVertical = false);
	FSlateFontInfo Font(float Size, bool bBold = false) const;
};
