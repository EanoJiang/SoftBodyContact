#include "SSoftContactWorkbench.h"
#include "SoftContactDemoStage.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "Styling/CoreStyle.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SBackgroundBlur.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"

namespace
{
	FLinearColor HexColor(uint8 R, uint8 G, uint8 B, float A = 1.f)
	{
		FLinearColor C = FLinearColor::FromSRGBColor(FColor(R, G, B, 255));
		C.A = A;
		return C;
	}

	namespace MacPalette
	{
		inline FLinearColor Blue(float A = 1.f)      { return HexColor(10, 132, 255, A); }
		inline FLinearColor BlueHi(float A = 1.f)    { return HexColor(41, 151, 255, A); }
		inline FLinearColor BlueDeep(float A = 1.f)  { return HexColor(0, 113, 227, A); }
		inline FLinearColor Green(float A = 1.f)     { return HexColor(48, 209, 88, A); }
		inline FLinearColor Orange(float A = 1.f)    { return HexColor(255, 159, 10, A); }
		inline FLinearColor Red(float A = 1.f)       { return HexColor(255, 69, 58, A); }
		inline FLinearColor TextPrimary()            { return HexColor(255, 255, 255, 0.94f); }
		inline FLinearColor TextSecondary()          { return HexColor(235, 235, 245, 0.66f); }
		inline FLinearColor TextTertiary()           { return HexColor(235, 235, 245, 0.42f); }
		inline FLinearColor Hairline()               { return HexColor(255, 255, 255, 0.10f); }
	}

	uint32 PackModifiers(const FPointerEvent& E)
	{
		uint32 M = 0;
		if (E.IsShiftDown()) M |= 1u;
		if (E.IsControlDown()) M |= 2u;
		if (E.IsAltDown()) M |= 4u;
		return M;
	}

	class SSoftSceneSurface : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SSoftSceneSurface) {}
			SLATE_ARGUMENT(TWeakObjectPtr<ASoftContactDemoStage>, Stage)
			SLATE_ARGUMENT(TWeakPtr<SSoftContactWorkbench>, Owner)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			StageWeak = InArgs._Stage;
			OwnerWeak = InArgs._Owner;
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&, int32 LayerId, const FWidgetStyle&, bool) const override
		{
			return LayerId;
		}

		FVector2D ToViewportPixel(const FGeometry& Geo, const FPointerEvent& Event) const
		{
			const FVector2D Local = Geo.AbsoluteToLocal(Event.GetScreenSpacePosition());
			const FVector2D LocalSize = Geo.GetLocalSize();
			if (auto* S = StageWeak.Get())
			{
				if (auto* World = S->GetWorld())
				{
					if (auto* PC = World->GetFirstPlayerController())
					{
						int32 VX = 1, VY = 1;
						PC->GetViewportSize(VX, VY);
						if (LocalSize.X > 1e-3 && LocalSize.Y > 1e-3 && VX > 0 && VY > 0)
						{
							return FVector2D(Local.X * double(VX) / LocalSize.X, Local.Y * double(VY) / LocalSize.Y);
						}
					}
				}
			}
			return Local;
		}

		virtual FReply OnMouseButtonDown(const FGeometry& Geo, const FPointerEvent& Event) override
		{
			const FKey Btn = Event.GetEffectingButton();
			if (Btn != EKeys::LeftMouseButton && Btn != EKeys::RightMouseButton && Btn != EKeys::MiddleMouseButton)
			{
				return FReply::Unhandled();
			}
			if (auto* S = StageWeak.Get())
			{
				S->SetTextEditing(false);
				S->HandleScenePointerDown(ToViewportPixel(Geo, Event), Btn, PackModifiers(Event));
			}
			return FReply::Handled().CaptureMouse(SharedThis(this));
		}

		virtual FReply OnMouseMove(const FGeometry& Geo, const FPointerEvent& Event) override
		{
			if (auto* S = StageWeak.Get())
			{
				S->HandleScenePointerMove(ToViewportPixel(Geo, Event),
					Event.IsMouseButtonDown(EKeys::LeftMouseButton),
					Event.IsMouseButtonDown(EKeys::RightMouseButton),
					Event.IsMouseButtonDown(EKeys::MiddleMouseButton),
					PackModifiers(Event));
			}
			return HasMouseCapture() ? FReply::Handled() : FReply::Unhandled();
		}

		virtual FReply OnMouseButtonUp(const FGeometry& Geo, const FPointerEvent& Event) override
		{
			const FKey Btn = Event.GetEffectingButton();
			if (auto* S = StageWeak.Get())
			{
				S->HandleScenePointerUp(ToViewportPixel(Geo, Event), Btn, PackModifiers(Event));
			}
			if (auto Owner = OwnerWeak.Pin()) Owner->ReturnFocusToViewport();
			return HasMouseCapture() ? FReply::Handled().ReleaseMouseCapture() : FReply::Handled();
		}

		virtual FReply OnMouseWheel(const FGeometry& Geo, const FPointerEvent& Event) override
		{
			if (auto* S = StageWeak.Get())
			{
				S->HandleSceneMouseWheel(ToViewportPixel(Geo, Event), Event.GetWheelDelta(), PackModifiers(Event));
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}

		virtual void OnMouseCaptureLost(const FCaptureLostEvent&) override
		{
			if (auto* S = StageWeak.Get()) S->CancelActiveInteraction();
		}

	private:
		TWeakObjectPtr<ASoftContactDemoStage> StageWeak;
		TWeakPtr<SSoftContactWorkbench> OwnerWeak;
	};

	class SSoftPanelCatcher : public SBorder
	{
	public:
		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
		virtual FReply OnMouseButtonDoubleClick(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
		virtual FReply OnMouseWheel(const FGeometry&, const FPointerEvent&) override { return FReply::Handled(); }
	};

	// macOS Sequoia Capsule Toggle Switch
	class SMacToggleSwitch : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SMacToggleSwitch) {}
			SLATE_ATTRIBUTE(bool, IsOn)
			SLATE_EVENT(FSimpleDelegate, OnToggled)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			IsOnAttr = InArgs._IsOn;
			OnToggled = InArgs._OnToggled;
			TrackBrush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 9.5f, HexColor(255, 255, 255, 0.16f), 0.75f);
			ThumbBrush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 7.5f);
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(34.f, 19.f); }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&, FSlateWindowElementList& OutDraw,
			int32 LayerId, const FWidgetStyle&, bool bParentEnabled) const override
		{
			const bool bOn = IsOnAttr.Get(false);
			const float Alpha = bParentEnabled ? 1.f : 0.42f;
			const FLinearColor TrackCol = bOn ? MacPalette::Green(0.95f * Alpha) : HexColor(255, 255, 255, 0.18f * Alpha);
			FSlateDrawElement::MakeBox(OutDraw, LayerId,
				Geo.ToPaintGeometry(FVector2f(34.f, 19.f), FSlateLayoutTransform(FVector2f::ZeroVector)),
				TrackBrush.Get(), ESlateDrawEffect::None, TrackCol);

			const float KnobX = bOn ? 17.f : 2.f;
			FSlateDrawElement::MakeBox(OutDraw, LayerId + 1,
				Geo.ToPaintGeometry(FVector2f(15.f, 15.f), FSlateLayoutTransform(FVector2f(KnobX, 2.8f))),
				ThumbBrush.Get(), ESlateDrawEffect::None, HexColor(0, 0, 0, 0.36f * Alpha));
			FSlateDrawElement::MakeBox(OutDraw, LayerId + 2,
				Geo.ToPaintGeometry(FVector2f(15.f, 15.f), FSlateLayoutTransform(FVector2f(KnobX, 2.0f))),
				ThumbBrush.Get(), ESlateDrawEffect::None, HexColor(255, 255, 255, 0.99f * Alpha));
			return LayerId + 3;
		}

		virtual FReply OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event) override
		{
			if (Event.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				OnToggled.ExecuteIfBound();
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}

	private:
		TAttribute<bool> IsOnAttr;
		FSimpleDelegate OnToggled;
		TSharedPtr<FSlateBrush> TrackBrush;
		TSharedPtr<FSlateBrush> ThumbBrush;
	};

	// macOS Slider: 4px track + Apple Blue active fill + 14px circular white thumb + right-click reset
	class SMacSlider : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SMacSlider)
			: _MinValue(0.f)
			, _MaxValue(1.f)
			, _DefaultValue(0.f)
		{}
			SLATE_ARGUMENT(float, MinValue)
			SLATE_ARGUMENT(float, MaxValue)
			SLATE_ARGUMENT(float, DefaultValue)
			SLATE_ATTRIBUTE(float, Value)
			SLATE_EVENT(FSimpleDelegate, OnBeginEdit)
			SLATE_EVENT(FOnFloatValueChanged, OnValueChanged)
			SLATE_EVENT(FSimpleDelegate, OnEndEdit)
			SLATE_ARGUMENT(TWeakPtr<SSoftContactWorkbench>, Owner)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			MinVal = InArgs._MinValue;
			MaxVal = FMath::Max(MinVal + 1e-4f, InArgs._MaxValue);
			DefaultVal = FMath::Clamp(InArgs._DefaultValue, MinVal, MaxVal);
			ValueAttr = InArgs._Value;
			OnBeginEdit = InArgs._OnBeginEdit;
			OnValueChanged = InArgs._OnValueChanged;
			OnEndEdit = InArgs._OnEndEdit;
			OwnerWeak = InArgs._Owner;

			TrackBrush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 2.f);
			KnobBrush = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 7.f, HexColor(0, 0, 0, 0.14f), 0.5f);
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(120.f, 16.f); }

		float Fraction() const
		{
			const float V = FMath::Clamp(ValueAttr.Get(DefaultVal), MinVal, MaxVal);
			return FMath::Clamp((V - MinVal) / (MaxVal - MinVal), 0.f, 1.f);
		}

		void UpdateFromMouse(const FGeometry& Geo, const FPointerEvent& Event)
		{
			const FVector2D Local = Geo.AbsoluteToLocal(Event.GetScreenSpacePosition());
			const float W = FMath::Max(16.f, float(Geo.GetLocalSize().X));
			const float Pad = 7.f;
			const float T = FMath::Clamp((float(Local.X) - Pad) / FMath::Max(1.f, W - Pad * 2.f), 0.f, 1.f);
			OnValueChanged.ExecuteIfBound(FMath::Lerp(MinVal, MaxVal, T));
		}

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& Geo, const FSlateRect&, FSlateWindowElementList& OutDraw,
			int32 LayerId, const FWidgetStyle&, bool bParentEnabled) const override
		{
			const float W = float(Geo.GetLocalSize().X);
			const float MidY = float(Geo.GetLocalSize().Y) * 0.5f;
			const float Pad = 7.f;
			const float TrackW = FMath::Max(4.f, W - Pad * 2.f);
			const float T = Fraction();
			const float KnobCX = Pad + TrackW * T;
			const float Alpha = bParentEnabled ? 1.f : 0.42f;

			FSlateDrawElement::MakeBox(OutDraw, LayerId,
				Geo.ToPaintGeometry(FVector2f(TrackW, 4.f), FSlateLayoutTransform(FVector2f(Pad, MidY - 2.f))),
				TrackBrush.Get(), ESlateDrawEffect::None, HexColor(255, 255, 255, 0.17f * Alpha));

			if (T > 0.002f)
			{
				FSlateDrawElement::MakeBox(OutDraw, LayerId + 1,
					Geo.ToPaintGeometry(FVector2f(FMath::Max(4.f, TrackW * T), 4.f), FSlateLayoutTransform(FVector2f(Pad, MidY - 2.f))),
					TrackBrush.Get(), ESlateDrawEffect::None, MacPalette::Blue(0.96f * Alpha));
			}

			const float R = (bDragging || IsHovered()) ? 7.2f : 6.4f;
			FSlateDrawElement::MakeBox(OutDraw, LayerId + 2,
				Geo.ToPaintGeometry(FVector2f(R * 2.f + 1.2f, R * 2.f + 1.2f), FSlateLayoutTransform(FVector2f(KnobCX - R - 0.6f, MidY - R + 0.7f))),
				KnobBrush.Get(), ESlateDrawEffect::None, HexColor(0, 0, 0, 0.44f * Alpha));
			FSlateDrawElement::MakeBox(OutDraw, LayerId + 3,
				Geo.ToPaintGeometry(FVector2f(R * 2.f, R * 2.f), FSlateLayoutTransform(FVector2f(KnobCX - R, MidY - R))),
				KnobBrush.Get(), ESlateDrawEffect::None, HexColor(255, 255, 255, 0.99f * Alpha));
			return LayerId + 4;
		}

		virtual FReply OnMouseButtonDown(const FGeometry& Geo, const FPointerEvent& Event) override
		{
			if (Event.GetEffectingButton() == EKeys::RightMouseButton)
			{
				OnBeginEdit.ExecuteIfBound();
				OnValueChanged.ExecuteIfBound(DefaultVal);
				OnEndEdit.ExecuteIfBound();
				if (auto Owner = OwnerWeak.Pin()) Owner->ReturnFocusToViewport();
				return FReply::Handled();
			}
			if (Event.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				bDragging = true;
				OnBeginEdit.ExecuteIfBound();
				UpdateFromMouse(Geo, Event);
				return FReply::Handled().CaptureMouse(SharedThis(this));
			}
			return FReply::Unhandled();
		}

		virtual FReply OnMouseMove(const FGeometry& Geo, const FPointerEvent& Event) override
		{
			if (bDragging && HasMouseCapture())
			{
				UpdateFromMouse(Geo, Event);
				return FReply::Handled();
			}
			return FReply::Unhandled();
		}

		virtual FReply OnMouseButtonUp(const FGeometry&, const FPointerEvent& Event) override
		{
			if (bDragging && Event.GetEffectingButton() == EKeys::LeftMouseButton)
			{
				bDragging = false;
				OnEndEdit.ExecuteIfBound();
				if (auto Owner = OwnerWeak.Pin()) Owner->ReturnFocusToViewport();
				return FReply::Handled().ReleaseMouseCapture();
			}
			return FReply::Unhandled();
		}

		virtual void OnMouseCaptureLost(const FCaptureLostEvent&) override
		{
			if (bDragging) { bDragging = false; OnEndEdit.ExecuteIfBound(); }
		}

	private:
		float MinVal = 0.f, MaxVal = 1.f, DefaultVal = 0.f;
		bool bDragging = false;
		TAttribute<float> ValueAttr;
		FSimpleDelegate OnBeginEdit;
		FOnFloatValueChanged OnValueChanged;
		FSimpleDelegate OnEndEdit;
		TWeakPtr<SSoftContactWorkbench> OwnerWeak;
		TSharedPtr<FSlateBrush> TrackBrush;
		TSharedPtr<FSlateBrush> KnobBrush;
	};
}

SSoftContactWorkbench::~SSoftContactWorkbench() = default;

FSlateFontInfo SSoftContactWorkbench::Font(float Size, bool bBold) const
{
	return FSlateFontInfo(UEngine::GetMediumFont(), FMath::Max(8, FMath::RoundToInt(Size)), bBold ? TEXT("Bold") : TEXT("Regular"));
}

void SSoftContactWorkbench::SetBlurEnabled(bool bEnable)
{
	bBlurEnabled = bEnable;
}

void SSoftContactWorkbench::ReturnFocusToViewport()
{
	if (!FSlateApplication::IsInitialized()) return;
	auto* S = StageWeak.Get();
	if (!S || S->IsTextEditing()) return;
	UWorld* World = S->GetWorld();
	UGameViewportClient* GVC = World ? World->GetGameViewport() : nullptr;
	if (!GVC) return;
	TSharedPtr<SWidget> ViewportWidget = GVC->GetGameViewportWidget();
	if (!ViewportWidget.IsValid()) return;
	FSlateApplication::Get().SetUserFocus(0, ViewportWidget, EFocusCause::SetDirectly);
}

void SSoftContactWorkbench::Construct(const FArguments& InArgs)
{
	StageWeak = InArgs._Stage;
	if (auto* S = StageWeak.Get()) bBlurEnabled = S->IsBlurEnabled();

	// Minimal macOS Sequoia Vibrancy Glass Brushes
	WindowOuterRimBrush = MakeShared<FSlateRoundedBoxBrush>(HexColor(0, 0, 0, 0.36f), 17.f, HexColor(0, 0, 0, 0.48f), 1.f);
	WindowGlassBrush    = MakeShared<FSlateRoundedBoxBrush>(HexColor(34, 34, 38, 0.72f), 16.f, HexColor(255, 255, 255, 0.16f), 1.f);
	WindowSolidBrush    = MakeShared<FSlateRoundedBoxBrush>(HexColor(30, 30, 34, 0.94f), 16.f, HexColor(255, 255, 255, 0.14f), 1.f);

	PillOuterRimBrush   = MakeShared<FSlateRoundedBoxBrush>(HexColor(0, 0, 0, 0.34f), 19.f, HexColor(0, 0, 0, 0.45f), 1.f);
	PillGlassBrush      = MakeShared<FSlateRoundedBoxBrush>(HexColor(38, 38, 43, 0.74f), 18.f, HexColor(255, 255, 255, 0.17f), 1.f);
	PillSolidBrush      = MakeShared<FSlateRoundedBoxBrush>(HexColor(34, 34, 38, 0.94f), 18.f, HexColor(255, 255, 255, 0.14f), 1.f);

	GroupCardBrush      = MakeShared<FSlateRoundedBoxBrush>(HexColor(255, 255, 255, 0.048f), 10.f, HexColor(255, 255, 255, 0.075f), 1.f);
	SegTroughBrush      = MakeShared<FSlateRoundedBoxBrush>(HexColor(0, 0, 0, 0.28f), 8.f, HexColor(255, 255, 255, 0.06f), 0.75f);
	KeycapBrush         = MakeShared<FSlateRoundedBoxBrush>(HexColor(255, 255, 255, 0.10f), 5.f, HexColor(255, 255, 255, 0.14f), 0.75f);
	StatusDotBrush      = MakeShared<FSlateRoundedBoxBrush>(MacPalette::Green(1.f), 4.f);
	BarBgBrush          = MakeShared<FSlateRoundedBoxBrush>(HexColor(255, 255, 255, 0.13f), 3.f);
	BarFillBrush        = MakeShared<FSlateRoundedBoxBrush>(FLinearColor::White, 3.f);
	DividerBrush        = MakeShared<FSlateColorBrush>(MacPalette::Hairline());

	TrafficRedBrush     = MakeShared<FSlateRoundedBoxBrush>(HexColor(255, 95, 87, 0.98f), 5.75f, HexColor(0, 0, 0, 0.24f), 0.6f);
	TrafficAmberBrush   = MakeShared<FSlateRoundedBoxBrush>(HexColor(254, 188, 46, 0.98f), 5.75f, HexColor(0, 0, 0, 0.24f), 0.6f);
	TrafficGreenBrush   = MakeShared<FSlateRoundedBoxBrush>(HexColor(40, 200, 64, 0.98f), 5.75f, HexColor(0, 0, 0, 0.24f), 0.6f);

	auto MakeBrushSet = [](FLinearColor Norm, FLinearColor NormOut, FLinearColor Hov, FLinearColor HovOut, FLinearColor Press, float Rad) -> FMacButtonSet
	{
		FMacButtonSet S;
		S.Normal   = MakeShared<FSlateRoundedBoxBrush>(Norm, Rad, NormOut, 0.85f);
		S.Hovered  = MakeShared<FSlateRoundedBoxBrush>(Hov, Rad, HovOut, 0.85f);
		S.Pressed  = MakeShared<FSlateRoundedBoxBrush>(Press, Rad, HovOut, 0.85f);
		S.Disabled = MakeShared<FSlateRoundedBoxBrush>(HexColor(255, 255, 255, 0.025f), Rad, HexColor(255, 255, 255, 0.04f), 0.75f);
		return S;
	};

	MacPillIdle = MakeBrushSet(
		HexColor(255, 255, 255, 0.085f), HexColor(255, 255, 255, 0.10f),
		HexColor(255, 255, 255, 0.15f),  HexColor(255, 255, 255, 0.18f),
		HexColor(255, 255, 255, 0.06f),  7.f);
	MacPillActive = MakeBrushSet(
		MacPalette::Blue(0.95f),         HexColor(135, 198, 255, 0.35f),
		MacPalette::BlueHi(0.98f),       HexColor(165, 214, 255, 0.45f),
		MacPalette::BlueDeep(0.98f),     7.f);
	MacSegIdle = MakeBrushSet(
		FLinearColor(0, 0, 0, 0),        FLinearColor(0, 0, 0, 0),
		HexColor(255, 255, 255, 0.08f),  FLinearColor(0, 0, 0, 0),
		HexColor(255, 255, 255, 0.04f),  6.f);
	MacSegActiveBlue = MakeBrushSet(
		MacPalette::Blue(0.96f),         HexColor(140, 200, 255, 0.34f),
		MacPalette::BlueHi(0.98f),       HexColor(165, 214, 255, 0.42f),
		MacPalette::BlueDeep(0.98f),     6.f);
	MacSegActiveGlass = MakeBrushSet(
		HexColor(102, 102, 110, 0.78f),  HexColor(255, 255, 255, 0.22f),
		HexColor(116, 116, 124, 0.84f),  HexColor(255, 255, 255, 0.28f),
		HexColor(90, 90, 98, 0.80f),     6.f);

	ChildSlot
	[
		SNew(SOverlay)

		// Layer 0: Fullscreen transparent 3D scene pointer capture
		+ SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Fill)
		[
			SNew(SSoftSceneSurface).Stage(StageWeak).Owner(SharedThis(this))
		]

		// Layer 1: Minimal floating macOS Top Pill
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(FMargin(14.f, 12.f, 14.f, 0.f))
		[
			SNew(SBox)
			.Visibility_Lambda([this]()
			{
				auto* S = StageWeak.Get();
				return (S && !S->IsPurePreview()) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
			})
			[
				BuildTopToolbar()
			]
		]

		// Layer 2: Compact auto-height macOS 3-Tab Floating Palette (268 px, zero scrolling!)
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(FMargin(0.f, 68.f, 14.f, 0.f))
		[
			SNew(SBox)
			.WidthOverride(268.f)
			.Visibility_Lambda([this]()
			{
				auto* S = StageWeak.Get();
				return (S && !S->IsPurePreview() && S->ShowPanel()) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
			})
			[
				BuildRightInspector()
			]
		]

		// Layer 3: Collapsed quick-expand pill
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(FMargin(0.f, 68.f, 14.f, 0.f))
		[
			SNew(SBox)
			.Visibility_Lambda([this]()
			{
				auto* S = StageWeak.Get();
				return (S && !S->IsPurePreview() && !S->ShowPanel()) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
			})
			[
				MakeGlassSurface(
					MakeActionButton(TEXT("面板  L"), []() { return false; },
						[this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::L); }, nullptr, 72.f, 24.f),
					18.f, FMargin(6.f, 5.f), true)
			]
		]

		// Layer 4: Minimal floating Bottom Pill
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(14.f, 0.f, 14.f, 12.f))
		[
			SNew(SBox)
			.Visibility_Lambda([this]()
			{
				auto* S = StageWeak.Get();
				return (S && !S->IsPurePreview()) ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
			})
			[
				BuildBottomDock()
			]
		]

		// Layer 5: Floating HUD Toast
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(0.f, 0.f, 0.f, 62.f))
		[
			SNew(SBox)
			.Visibility_Lambda([this]()
			{
				auto* S = StageWeak.Get();
				return (S && !S->IsPurePreview() && !S->ToastText().IsEmpty()) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
			})
			[
				MakeGlassSurface(
					SNew(STextBlock)
					.Text_Lambda([this]() { auto* S = StageWeak.Get(); return S ? FText::FromString(S->ToastText()) : FText::GetEmpty(); })
					.Font(Font(10.2f, true))
					.ColorAndOpacity(MacPalette::TextPrimary()),
					18.f, FMargin(14.f, 6.f), true)
			]
		]
	];
}

TSharedRef<SWidget> SSoftContactWorkbench::MakeGlassSurface(TSharedRef<SWidget> Content, float CornerRadius, FMargin InnerPadding, bool bIsPill)
{
	const FSlateBrush* OuterRim = bIsPill ? PillOuterRimBrush.Get() : WindowOuterRimBrush.Get();

	TSharedRef<SWidget> InnerGlass = SNew(SSoftPanelCatcher)
		.BorderImage_Lambda([this, bIsPill]()
		{
			auto* S = StageWeak.Get();
			const bool BlurOn = S && S->IsBlurEnabled();
			if (bIsPill) return BlurOn ? PillGlassBrush.Get() : PillSolidBrush.Get();
			return BlurOn ? WindowGlassBrush.Get() : WindowSolidBrush.Get();
		})
		.Padding(InnerPadding)
		[
			Content
		];

	return SNew(SBorder)
		.BorderImage(OuterRim)
		.Padding(FMargin(1.f))
		[
			SNew(SBackgroundBlur)
			.Padding(FMargin(0.f))
			.BlurStrength_Lambda([this, bIsPill]()
			{
				auto* S = StageWeak.Get();
				return (S && S->IsBlurEnabled()) ? (bIsPill ? 12.0f : 10.0f) : 0.0f;
			})
			.CornerRadius(FVector4(CornerRadius, CornerRadius, CornerRadius, CornerRadius))
			.bApplyAlphaToBlur(true)
			.LowQualityFallbackBrush(bIsPill ? PillSolidBrush.Get() : WindowSolidBrush.Get())
			[
				InnerGlass
			]
		];
}

TSharedRef<SWidget> SSoftContactWorkbench::MakeHairlineDivider(bool bVertical)
{
	if (bVertical)
	{
		return SNew(SBox).WidthOverride(1.f).HeightOverride(16.f)[SNew(SBorder).BorderImage(DividerBrush.Get())];
	}
	return SNew(SBox).HeightOverride(1.f)[SNew(SBorder).BorderImage(DividerBrush.Get())];
}

TSharedRef<SWidget> SSoftContactWorkbench::MakeTrafficDot(const TSharedPtr<FSlateBrush>& Brush, const FString& Tooltip, TFunction<void()> OnClick)
{
	auto Btn = SNew(SButton)
		.IsFocusable(false)
		.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
		.ContentPadding(FMargin(0.f))
		.OnClicked_Lambda([this, OnClick]()
		{
			if (OnClick) OnClick();
			ReturnFocusToViewport();
			return FReply::Handled();
		})
		[
			SNew(SBox).WidthOverride(11.f).HeightOverride(11.f)
			[
				SNew(SBorder).BorderImage(Brush.Get()).Padding(0.f)
			]
		];
	if (!Tooltip.IsEmpty()) Btn->SetToolTipText(FText::FromString(Tooltip));
	return Btn;
}

TSharedRef<SWidget> SSoftContactWorkbench::MakeActionButton(const FString& Label, TFunction<bool()> IsActive, TFunction<void()> OnClick,
	TFunction<bool()> IsEnabledFn, float MinWidth, float Height, const FString& Tooltip)
{
	TSharedPtr<SButton> Btn;
	SAssignNew(Btn, SButton)
		.IsFocusable(false)
		.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
		.ContentPadding(FMargin(0.f))
		.IsEnabled_Lambda([IsEnabledFn]() { return IsEnabledFn ? IsEnabledFn() : true; })
		.OnClicked_Lambda([this, OnClick]()
		{
			if (OnClick) OnClick();
			ReturnFocusToViewport();
			return FReply::Handled();
		});

	TWeakPtr<SButton> WeakBtn = Btn;
	Btn->SetContent(
		SNew(SBorder)
		.BorderImage_Lambda([this, IsActive, IsEnabledFn, WeakBtn]() -> const FSlateBrush*
		{
			const bool bEnabled = !IsEnabledFn || IsEnabledFn();
			const bool bOn = IsActive && IsActive();
			const FMacButtonSet& Set = bOn ? MacPillActive : MacPillIdle;
			if (!bEnabled) return Set.Disabled.Get();
			if (auto P = WeakBtn.Pin())
			{
				if (P->IsPressed()) return Set.Pressed.Get();
				if (P->IsHovered()) return Set.Hovered.Get();
			}
			return Set.Normal.Get();
		})
		.Padding(FMargin(6.f, 2.f))
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(STextBlock)
			.Text(FText::FromString(Label))
			.Font(Font(10.2f, false))
			.ColorAndOpacity_Lambda([IsActive, IsEnabledFn]()
			{
				if (IsEnabledFn && !IsEnabledFn()) return FSlateColor(MacPalette::TextTertiary());
				return (IsActive && IsActive()) ? FSlateColor(FLinearColor::White) : FSlateColor(MacPalette::TextPrimary());
			})
		]
	);

	if (!Tooltip.IsEmpty()) Btn->SetToolTipText(FText::FromString(Tooltip));
	if (MinWidth > 0.f || Height > 0.f)
	{
		auto Box = SNew(SBox)[Btn.ToSharedRef()];
		if (MinWidth > 0.f) Box->SetMinDesiredWidth(MinWidth);
		if (Height > 0.f) Box->SetHeightOverride(Height);
		return Box;
	}
	return Btn.ToSharedRef();
}

TSharedRef<SWidget> SSoftContactWorkbench::MakeSegmentedControl(const TArray<FSegmentOption>& Options, bool bBlueHighlight, float Height, float MinSegWidth)
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 I = 0; I < Options.Num(); ++I)
	{
		const FSegmentOption Opt = Options[I];
		TSharedPtr<SButton> SegBtn;
		SAssignNew(SegBtn, SButton)
			.IsFocusable(false)
			.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
			.ContentPadding(FMargin(0.f))
			.IsEnabled_Lambda([IsEnabled = Opt.IsEnabled]() { return IsEnabled ? IsEnabled() : true; })
			.OnClicked_Lambda([this, OnClick = Opt.OnClick]()
			{
				if (OnClick) OnClick();
				ReturnFocusToViewport();
				return FReply::Handled();
			});

		TWeakPtr<SButton> WeakSeg = SegBtn;
		SegBtn->SetContent(
			SNew(SBorder)
			.BorderImage_Lambda([this, IsActive = Opt.IsActive, IsEnabled = Opt.IsEnabled, bBlueHighlight, WeakSeg]() -> const FSlateBrush*
			{
				const bool bEnabled = !IsEnabled || IsEnabled();
				const bool bOn = IsActive && IsActive();
				const FMacButtonSet& Set = bOn ? (bBlueHighlight ? MacSegActiveBlue : MacSegActiveGlass) : MacSegIdle;
				if (!bEnabled) return Set.Disabled.Get();
				if (auto P = WeakSeg.Pin())
				{
					if (P->IsPressed()) return Set.Pressed.Get();
					if (P->IsHovered()) return Set.Hovered.Get();
				}
				return Set.Normal.Get();
			})
			.Padding(FMargin(6.f, 2.f))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Opt.Label))
				.Font(Font(10.f, false))
				.ColorAndOpacity_Lambda([IsActive = Opt.IsActive, IsEnabled = Opt.IsEnabled]()
				{
					if (IsEnabled && !IsEnabled()) return FSlateColor(MacPalette::TextTertiary());
					return (IsActive && IsActive()) ? FSlateColor(FLinearColor::White) : FSlateColor(MacPalette::TextSecondary());
				})
			]
		);

		if (!Opt.Tooltip.IsEmpty()) SegBtn->SetToolTipText(FText::FromString(Opt.Tooltip));
		TSharedRef<SWidget> Wrapped = MinSegWidth > 0.f ? StaticCastSharedRef<SWidget>(SNew(SBox).MinDesiredWidth(MinSegWidth)[SegBtn.ToSharedRef()]) : SegBtn.ToSharedRef();
		if (MinSegWidth > 0.f) Row->AddSlot().AutoWidth().Padding(I > 0 ? FMargin(2.f, 0.f, 0.f, 0.f) : FMargin(0.f))[Wrapped];
		else Row->AddSlot().FillWidth(1.f).Padding(I > 0 ? FMargin(2.f, 0.f, 0.f, 0.f) : FMargin(0.f))[Wrapped];
	}

	return SNew(SBorder)
		.BorderImage(SegTroughBrush.Get())
		.Padding(FMargin(2.f))
		[
			SNew(SBox).HeightOverride(Height)[Row]
		];
}

TSharedRef<SWidget> SSoftContactWorkbench::MakeSwitchRow(const FString& Label, TFunction<bool()> IsOn, TFunction<void()> OnToggle,
	TFunction<bool()> IsEnabledFn, const FString& Tooltip)
{
	auto RowBtn = SNew(SButton)
		.IsFocusable(false)
		.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
		.ContentPadding(FMargin(2.f, 5.f))
		.IsEnabled_Lambda([IsEnabledFn]() { return IsEnabledFn ? IsEnabledFn() : true; })
		.OnClicked_Lambda([this, OnToggle]()
		{
			if (OnToggle) OnToggle();
			ReturnFocusToViewport();
			return FReply::Handled();
		})
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Label))
				.Font(Font(10.5f, false))
				.ColorAndOpacity_Lambda([IsEnabledFn]()
				{
					return (IsEnabledFn && !IsEnabledFn()) ? FSlateColor(MacPalette::TextTertiary()) : FSlateColor(MacPalette::TextPrimary());
				})
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(8.f, 0.f, 0.f, 0.f)
			[
				SNew(SMacToggleSwitch)
				.IsOn_Lambda([IsOn]() { return IsOn && IsOn(); })
				.OnToggled_Lambda([this, OnToggle]()
				{
					if (OnToggle) OnToggle();
					ReturnFocusToViewport();
				})
			]
		];
	if (!Tooltip.IsEmpty()) RowBtn->SetToolTipText(FText::FromString(Tooltip));
	return RowBtn;
}

TSharedRef<SWidget> SSoftContactWorkbench::MakeSliderRow(const FString& Label, const FString& Unit, float MinVal, float MaxVal, float DefaultVal,
	TFunction<float()> Getter, TFunction<void(float)> Setter, TFunction<void()> OnBeginEdit, TFunction<void()> OnEndEdit, int32 Decimals)
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f, 0.f, 2.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Label))
				.Font(Font(10.2f, false))
				.ColorAndOpacity(MacPalette::TextSecondary())
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text_Lambda([Getter, Decimals, Unit]()
				{
					const float V = Getter ? Getter() : 0.f;
					FString Num = Decimals == 0 ? FString::Printf(TEXT("%.0f"), V)
						: Decimals == 2 ? FString::Printf(TEXT("%.2f"), V)
						: FString::Printf(TEXT("%.1f"), V);
					return FText::FromString(Unit.IsEmpty() ? Num : (Num + TEXT(" ") + Unit));
				})
				.Font(Font(10.f, true))
				.ColorAndOpacity(MacPalette::TextPrimary())
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 3.f)
		[
			SNew(SMacSlider)
			.MinValue(MinVal)
			.MaxValue(MaxVal)
			.DefaultValue(DefaultVal)
			.Owner(SharedThis(this))
			.Value_Lambda([Getter]() { return Getter ? Getter() : 0.f; })
			.OnBeginEdit_Lambda([OnBeginEdit]() { if (OnBeginEdit) OnBeginEdit(); })
			.OnValueChanged_Lambda([Setter](float V) { if (Setter) Setter(V); })
			.OnEndEdit_Lambda([OnEndEdit]() { if (OnEndEdit) OnEndEdit(); })
		];
}

TSharedRef<SWidget> SSoftContactWorkbench::MakeKeycapHint(const FString& Keys, const FString& Action)
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 4.f, 0.f)
		[
			SNew(SBorder).BorderImage(KeycapBrush.Get()).Padding(FMargin(5.f, 1.5f))
			[
				SNew(STextBlock).Text(FText::FromString(Keys)).Font(Font(9.f, true)).ColorAndOpacity(MacPalette::TextPrimary())
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 10.f, 0.f)
		[
			SNew(STextBlock).Text(FText::FromString(Action)).Font(Font(9.4f, false)).ColorAndOpacity(MacPalette::TextSecondary())
		];
}

TSharedRef<SWidget> SSoftContactWorkbench::BuildTopToolbar()
{
	TArray<FSegmentOption> GizmoSegs = {
		{TEXT("W 平移"), TEXT("3D 平移 Gizmo (W)"),
			[this]() { auto* S = StageWeak.Get(); return S && S->GetGizmoMode() == ESoftGizmoMode::Translate; },
			[this]() { if (auto* S = StageWeak.Get()) S->SetGizmoMode(ESoftGizmoMode::Translate); }, nullptr},
		{TEXT("E 旋转"), TEXT("3D 旋转 Gizmo (E)"),
			[this]() { auto* S = StageWeak.Get(); return S && S->GetGizmoMode() == ESoftGizmoMode::Rotate; },
			[this]() { if (auto* S = StageWeak.Get()) S->SetGizmoMode(ESoftGizmoMode::Rotate); }, nullptr}
	};

	TArray<FSegmentOption> CamSegs = {
		{TEXT("腰腹"), TEXT("腰腹机位 (4)"), [this]() { auto* S = StageWeak.Get(); return S && S->IsSelected(EKeys::Four); }, [this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::Four); }, nullptr},
		{TEXT("上臂"), TEXT("上臂机位 (5)"), [this]() { auto* S = StageWeak.Get(); return S && S->IsSelected(EKeys::Five); }, [this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::Five); }, nullptr},
		{TEXT("大腿"), TEXT("大腿机位 (6)"), [this]() { auto* S = StageWeak.Get(); return S && S->IsSelected(EKeys::Six); },  [this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::Six); },  nullptr},
		{TEXT("全身"), TEXT("全身机位 (7)"), [this]() { auto* S = StageWeak.Get(); return S && S->IsSelected(EKeys::Seven); }, [this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::Seven); }, nullptr}
	};

	return MakeGlassSurface(
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4.f, 0.f, 6.f, 0.f)
		[
			SNew(SBox).WidthOverride(7.f).HeightOverride(7.f)[SNew(SBorder).BorderImage(StatusDotBrush.Get())]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
		[
			SNew(STextBlock)
			.Text_Lambda([this]() { auto* S = StageWeak.Get(); return FText::FromString((S && S->IsMetaHuman()) ? TEXT("MetaHuman") : TEXT("Hero16")); })
			.Font(Font(11.f, true))
			.ColorAndOpacity(MacPalette::TextPrimary())
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)[MakeHairlineDivider(true)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
		[
			MakeSegmentedControl(GizmoSegs, true, 22.f, 48.f)
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
		[
			MakeSegmentedControl(CamSegs, false, 22.f, 36.f)
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)[MakeHairlineDivider(true)]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 4.f, 0.f)
		[
			MakeActionButton(TEXT("控制器"),
				[this]() { auto* S = StageWeak.Get(); return S && S->AreHandlesVisible(); },
				[this]() { if (auto* S = StageWeak.Get()) S->ToggleRigHandles(); }, nullptr, 52.f, 24.f, TEXT("显示 / 隐藏全身控制器"))
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 4.f, 0.f)
		[
			MakeActionButton(TEXT("R 复位"), []() { return false; },
				[this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::R); }, nullptr, 46.f, 24.f, TEXT("复位镜头 (R)"))
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
		[
			MakeActionButton(TEXT("L"), [this]() { auto* S = StageWeak.Get(); return S && !S->ShowPanel(); },
				[this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::L); }, nullptr, 26.f, 24.f, TEXT("收起 / 展开面板 (L)"))
		],
		18.f, FMargin(10.f, 6.f), true);
}

TSharedRef<SWidget> SSoftContactWorkbench::BuildCompactGauge()
{
	return SNew(SBorder)
		.BorderImage(GroupCardBrush.Get())
		.Padding(FMargin(10.f, 8.f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(0.f, 0.f, 6.f, 0.f)
				[
					SNew(STextBlock)
					.Clipping(EWidgetClipping::ClipToBounds)
					.Text_Lambda([this]() { auto* S = StageWeak.Get(); return S ? FText::FromString(S->LimitPairLabel()) : FText::FromString(TEXT("未选中")); })
					.Font(Font(10.2f, true))
					.ColorAndOpacity(MacPalette::TextPrimary())
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Text_Lambda([this]() { auto* S = StageWeak.Get(); return S ? FText::FromString(S->LimitMetricLabel()) : FText::FromString(TEXT("0.0 / 18.0 mm")); })
					.Font(Font(10.2f, true))
					.ColorAndOpacity_Lambda([this]()
					{
						auto* S = StageWeak.Get();
						const float Ratio = S ? S->LimitRatio() : 0.f;
						if (S && S->IsAtContactLimit()) return FSlateColor(MacPalette::Red());
						if (Ratio >= 0.85f) return FSlateColor(MacPalette::Orange());
						return FSlateColor(MacPalette::BlueHi());
					})
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
			[
				SNew(SBox).HeightOverride(5.f)
				[
					SNew(SBorder).BorderImage(BarBgBrush.Get()).Padding(0.f)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([this]() { auto* S = StageWeak.Get(); return FMath::Clamp(S ? S->LimitRatio() : 0.f, 0.001f, 1.f); }))
						[
							SNew(SBorder).BorderImage(BarFillBrush.Get())
							.BorderBackgroundColor_Lambda([this]()
							{
								auto* S = StageWeak.Get();
								const float Ratio = S ? S->LimitRatio() : 0.f;
								if (S && S->IsAtContactLimit()) return MacPalette::Red();
								if (Ratio >= 0.85f) return MacPalette::Orange();
								return MacPalette::Blue();
							})
						]
						+ SHorizontalBox::Slot().FillWidth(TAttribute<float>::CreateLambda([this]() { auto* S = StageWeak.Get(); return FMath::Clamp(1.f - (S ? S->LimitRatio() : 0.f), 0.001f, 1.f); }))
						[
							SNew(SSpacer)
						]
					]
				]
			]
		];
}

TSharedRef<SWidget> SSoftContactWorkbench::BuildPoseTab()
{
	TArray<FSegmentOption> GestureSegs = {
		{TEXT("食指"), TEXT("食指"), [this]() { auto* S = StageWeak.Get(); return S && S->ActiveGesture() == 10; }, [this]() { if (auto* S = StageWeak.Get()) S->ExecuteRigAction(10); }, nullptr},
		{TEXT("双指"), TEXT("双指"), [this]() { auto* S = StageWeak.Get(); return S && S->ActiveGesture() == 11; }, [this]() { if (auto* S = StageWeak.Get()) S->ExecuteRigAction(11); }, nullptr},
		{TEXT("贴掌"), TEXT("贴掌"), [this]() { auto* S = StageWeak.Get(); return S && S->ActiveGesture() == 12; }, [this]() { if (auto* S = StageWeak.Get()) S->ExecuteRigAction(12); }, nullptr},
		{TEXT("握拳"), TEXT("握拳"), [this]() { auto* S = StageWeak.Get(); return S && S->ActiveGesture() == 13; }, [this]() { if (auto* S = StageWeak.Get()) S->ExecuteRigAction(13); }, nullptr},
		{TEXT("张开"), TEXT("张开"), [this]() { auto* S = StageWeak.Get(); return S && S->ActiveGesture() == 14; }, [this]() { if (auto* S = StageWeak.Get()) S->ExecuteRigAction(14); }, nullptr}
	};

	return SNew(SVerticalBox)
		.Visibility_Lambda([this]() { return ActiveTab == EInspectorTab::Pose ? EVisibility::Visible : EVisibility::Collapsed; })
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
		[
			SNew(SBorder).BorderImage(GroupCardBrush.Get()).Padding(FMargin(10.f, 8.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 5.f)
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("快捷姿势"))).Font(Font(10.f, true)).ColorAndOpacity(MacPalette::TextSecondary())
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 4.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 4.f, 0.f)[MakeActionButton(TEXT("食指戳腹"), []() { return false; }, [this]() { if (auto* S = StageWeak.Get()) S->ExecuteRigAction(2); }, nullptr, 0.f, 26.f)]
					+ SHorizontalBox::Slot().FillWidth(1.f)[MakeActionButton(TEXT("双指戳臂"), []() { return false; }, [this]() { if (auto* S = StageWeak.Get()) S->ExecuteRigAction(3); }, nullptr, 0.f, 26.f)]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 4.f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 4.f, 0.f)[MakeActionButton(TEXT("掌压大腿"), []() { return false; }, [this]() { if (auto* S = StageWeak.Get()) S->ExecuteRigAction(4); }, nullptr, 0.f, 26.f)]
					+ SHorizontalBox::Slot().FillWidth(1.f)[MakeActionButton(TEXT("双手托胸"), []() { return false; }, [this]() { if (auto* S = StageWeak.Get()) S->ExecuteRigAction(15); }, nullptr, 0.f, 26.f)]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 0.f)
				[
					MakeActionButton(TEXT("复原站姿"), []() { return false; }, [this]() { if (auto* S = StageWeak.Get()) S->ExecuteRigAction(5); }, nullptr, 0.f, 25.f)
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
		[
			SNew(SBorder).BorderImage(GroupCardBrush.Get()).Padding(FMargin(10.f, 8.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 5.f)
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("手势预设"))).Font(Font(10.f, true)).ColorAndOpacity(MacPalette::TextSecondary())
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeSegmentedControl(GestureSegs, false, 23.f)
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(GroupCardBrush.Get()).Padding(FMargin(10.f, 6.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeSwitchRow(TEXT("常驻全身与指节控制器"),
						[this]() { auto* S = StageWeak.Get(); return S && S->AreHandlesVisible(); },
						[this]() { if (auto* S = StageWeak.Get()) S->ToggleRigHandles(); })
				]
				+ SVerticalBox::Slot().AutoHeight()[MakeHairlineDivider(false)]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeSwitchRow(TEXT("手部防穿模限位"),
						[this]() { auto* S = StageWeak.Get(); return S && S->GetLimitSettings().bLimitSelf; },
						[this]() { if (auto* S = StageWeak.Get()) S->ToggleLimitSelf(); })
				]
				+ SVerticalBox::Slot().AutoHeight()[MakeHairlineDivider(false)]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeSliderRow(TEXT("最大压深上限"), TEXT("mm"), 4.f, 40.f, 18.f,
						[this]() { auto* S = StageWeak.Get(); return S ? S->GetLimitSettings().SelfMaxMM : 18.f; },
						[this](float V) { if (auto* S = StageWeak.Get()) S->SetSelfMaxMM(V); }, nullptr, nullptr, 1)
				]
			]
		];
}

TSharedRef<SWidget> SSoftContactWorkbench::BuildToolTab()
{
	TArray<FSegmentOption> ShapeSegs = {
		{TEXT("无"), TEXT("关闭外物 (0)"),
			[this]() { auto* S = StageWeak.Get(); return S && S->ToolMode() == 0; },
			[this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::Zero); }, nullptr},
		{TEXT("球体"), TEXT("启用球体 (1)"),
			[this]() { auto* S = StageWeak.Get(); return S && S->ToolMode() == 1 && !S->IsBallCapsule(); },
			[this]() { if (auto* S = StageWeak.Get()) { if (S->IsBallCapsule()) S->ToggleBallCapsule(); S->Command(EKeys::One); } }, nullptr},
		{TEXT("立方体"), TEXT("启用圆角立方体 (2)"),
			[this]() { auto* S = StageWeak.Get(); return S && S->ToolMode() == 2; },
			[this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::Two); }, nullptr},
		{TEXT("胶囊"), TEXT("启用胶囊体"),
			[this]() { auto* S = StageWeak.Get(); return S && S->ToolMode() == 1 && S->IsBallCapsule(); },
			[this]() { if (auto* S = StageWeak.Get()) { if (!S->IsBallCapsule()) S->ToggleBallCapsule(); S->Command(EKeys::One); } }, nullptr}
	};

	TArray<FSegmentOption> VisSegs = {
		{TEXT("实体"), TEXT("实体显示"), [this]() { auto* S = StageWeak.Get(); return S && S->VisibilityMode() == 0; }, [this]() { if (auto* S = StageWeak.Get()) S->SetToolVisibility(0); }, nullptr},
		{TEXT("半透"), TEXT("半透显示"), [this]() { auto* S = StageWeak.Get(); return S && S->VisibilityMode() == 1; }, [this]() { if (auto* S = StageWeak.Get()) S->SetToolVisibility(1); }, nullptr},
		{TEXT("隐藏"), TEXT("隐藏物体"), [this]() { auto* S = StageWeak.Get(); return S && S->VisibilityMode() == 2; }, [this]() { if (auto* S = StageWeak.Get()) S->SetToolVisibility(2); }, nullptr}
	};

	return SNew(SVerticalBox)
		.Visibility_Lambda([this]() { return ActiveTab == EInspectorTab::Tool ? EVisibility::Visible : EVisibility::Collapsed; })
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
		[
			SNew(SBorder).BorderImage(GroupCardBrush.Get()).Padding(FMargin(10.f, 8.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
				[
					MakeSegmentedControl(ShapeSegs, true, 24.f)
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 5.f, 0.f)[MakeSegmentedControl(VisSegs, false, 23.f)]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[MakeActionButton(TEXT("重置"), []() { return false; }, [this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::X); }, nullptr, 44.f, 26.f)]
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(GroupCardBrush.Get()).Padding(FMargin(10.f, 6.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeSwitchRow(TEXT("外物防穿模限位"),
						[this]() { auto* S = StageWeak.Get(); return S && S->GetLimitSettings().bLimitExternal; },
						[this]() { if (auto* S = StageWeak.Get()) S->ToggleLimitExternal(); })
				]
				+ SVerticalBox::Slot().AutoHeight()[MakeHairlineDivider(false)]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeSliderRow(TEXT("法向压深"), TEXT("mm"), -25.f, 35.f, 0.f,
						[this]() { auto* S = StageWeak.Get(); return S ? S->GetActiveToolDepthMM() : 0.f; },
						[this](float V) { if (auto* S = StageWeak.Get()) S->SetActiveToolDepthMM(V); },
						[this]() { if (auto* S = StageWeak.Get()) S->BeginUndoGesture(); },
						[this]() { if (auto* S = StageWeak.Get()) S->EndUndoGesture(); }, 1)
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeSliderRow(TEXT("最大压深上限"), TEXT("mm"), 4.f, 40.f, 18.f,
						[this]() { auto* S = StageWeak.Get(); return S ? S->GetLimitSettings().ExternalMaxMM : 18.f; },
						[this](float V) { if (auto* S = StageWeak.Get()) S->SetExternalMaxMM(V); }, nullptr, nullptr, 1)
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					MakeSliderRow(TEXT("操控灵敏度"), TEXT("x"), 0.5f, 3.0f, 1.5f,
						[this]() { auto* S = StageWeak.Get(); return S ? S->GetSensitivity() : 1.5f; },
						[this](float V) { if (auto* S = StageWeak.Get()) S->SetSensitivity(V); }, nullptr, nullptr, 2)
				]
			]
		];
}

TSharedRef<SWidget> SSoftContactWorkbench::BuildDisplayTab()
{
	TArray<FSegmentOption> SolverSegs = {
		{TEXT("MeshToMesh"), TEXT("网格级双向求解 (T)"), [this]() { auto* S = StageWeak.Get(); return S && !S->IsSelected(EKeys::T); }, [this]() { if (auto* S = StageWeak.Get(); S && S->IsSelected(EKeys::T)) S->Command(EKeys::T); }, nullptr},
		{TEXT("GpuSdf"),     TEXT("纯 GPU 极速 (T)"),     [this]() { auto* S = StageWeak.Get(); return S && S->IsSelected(EKeys::T); },  [this]() { if (auto* S = StageWeak.Get(); S && !S->IsSelected(EKeys::T)) S->Command(EKeys::T); }, nullptr}
	};

	TArray<FSegmentOption> DensitySegs = {
		{TEXT("SubD1 高模"), TEXT("细分高模 (J)"), [this]() { auto* S = StageWeak.Get(); return S && !S->IsSelected(EKeys::J); }, [this]() { if (auto* S = StageWeak.Get(); S && S->IsSelected(EKeys::J)) S->Command(EKeys::J); }, nullptr},
		{TEXT("基础原模"),   TEXT("基础原模 (J)"), [this]() { auto* S = StageWeak.Get(); return S && S->IsSelected(EKeys::J); },  [this]() { if (auto* S = StageWeak.Get(); S && !S->IsSelected(EKeys::J)) S->Command(EKeys::J); }, nullptr}
	};

	return SNew(SVerticalBox)
		.Visibility_Lambda([this]() { return ActiveTab == EInspectorTab::Display ? EVisibility::Visible : EVisibility::Collapsed; })
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
		[
			SNew(SBorder).BorderImage(GroupCardBrush.Get()).Padding(FMargin(10.f, 8.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 5.f)[MakeSegmentedControl(SolverSegs, true, 23.f)]
				+ SVerticalBox::Slot().AutoHeight()[MakeSegmentedControl(DensitySegs, false, 23.f)]
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(GroupCardBrush.Get()).Padding(FMargin(10.f, 6.f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[MakeSwitchRow(TEXT("四边面网格线 (G)"), [this]() { auto* S = StageWeak.Get(); return S && S->IsSelected(EKeys::G); }, [this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::G); })]
				+ SVerticalBox::Slot().AutoHeight()[MakeHairlineDivider(false)]
				+ SVerticalBox::Slot().AutoHeight()[MakeSwitchRow(TEXT("形变热图 (H)"), [this]() { auto* S = StageWeak.Get(); return S && S->IsSelected(EKeys::H); }, [this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::H); })]
				+ SVerticalBox::Slot().AutoHeight()[MakeHairlineDivider(false)]
				+ SVerticalBox::Slot().AutoHeight()[MakeSwitchRow(TEXT("隐藏施压臂 (U)"), [this]() { auto* S = StageWeak.Get(); return S && S->IsSelected(EKeys::U); }, [this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::U); })]
				+ SVerticalBox::Slot().AutoHeight()[MakeHairlineDivider(false)]
				+ SVerticalBox::Slot().AutoHeight()[MakeSwitchRow(TEXT("实时软组织挤压 (C)"), [this]() { auto* S = StageWeak.Get(); return S && S->IsSelected(EKeys::C); }, [this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::C); })]
				+ SVerticalBox::Slot().AutoHeight()[MakeHairlineDivider(false)]
				+ SVerticalBox::Slot().AutoHeight()[MakeSwitchRow(TEXT("官方材质 (K)"), [this]() { auto* S = StageWeak.Get(); return S && S->IsSelected(EKeys::K); }, [this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::K); }, [this]() { auto* S = StageWeak.Get(); return S && S->IsMetaHuman(); })]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 2.f)
				[
					MakeActionButton(TEXT("纯净预览 (Shift+L)"), [this]() { auto* S = StageWeak.Get(); return S && S->IsPurePreview(); },
						[this]() { if (auto* S = StageWeak.Get()) S->TogglePurePreview(); }, nullptr, 0.f, 25.f)
				]
			]
		];
}

TSharedRef<SWidget> SSoftContactWorkbench::BuildRightInspector()
{
	TArray<FSegmentOption> Tabs = {
		{TEXT("摆姿"), TEXT("全身 ControlRig 摆姿与手势"), [this]() { return ActiveTab == EInspectorTab::Pose; },    [this]() { ActiveTab = EInspectorTab::Pose; }, nullptr},
		{TEXT("外物"), TEXT("球体 / 立方体 / 胶囊挤压"),   [this]() { return ActiveTab == EInspectorTab::Tool; },    [this]() { ActiveTab = EInspectorTab::Tool; }, nullptr},
		{TEXT("显示"), TEXT("网格线 / 热图 / 求解设置"),   [this]() { return ActiveTab == EInspectorTab::Display; }, [this]() { ActiveTab = EInspectorTab::Display; }, nullptr}
	};

	return MakeGlassSurface(
		SNew(SVerticalBox)
		// Clean macOS Traffic-Light Titlebar
		+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(11.f, 9.f, 10.f, 8.f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 6.f, 0.f)
			[
				MakeTrafficDot(TrafficRedBrush, TEXT("收起面板 (L)"), [this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::L); })
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 6.f, 0.f)
			[
				MakeTrafficDot(TrafficAmberBrush, TEXT("纯净预览 (Shift+L)"), [this]() { if (auto* S = StageWeak.Get()) S->TogglePurePreview(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 10.f, 0.f)
			[
				MakeTrafficDot(TrafficGreenBrush, TEXT("复位镜头 (R)"), [this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::R); })
			]
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Text(FText::FromString(TEXT("SoftBody"))).Font(Font(11.f, true)).ColorAndOpacity(MacPalette::TextPrimary())
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				MakeActionButton(TEXT("撤销"), []() { return false; },
					[this]() { if (auto* S = StageWeak.Get()) S->Undo(); },
					[this]() { auto* S = StageWeak.Get(); return S && S->CanUndo(); }, 38.f, 20.f, TEXT("撤销 (Ctrl+Z)"))
			]
		]
		+ SVerticalBox::Slot().AutoHeight()[MakeHairlineDivider(false)]
		// 3-Tab macOS Segmented Switcher
		+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(10.f, 9.f, 10.f, 8.f))
		[
			MakeSegmentedControl(Tabs, true, 24.f)
		]
		// Compact Live Contact Gauge
		+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(10.f, 0.f, 10.f, 8.f))
		[
			BuildCompactGauge()
		]
		// Active Tab Content (auto-height, zero scrolling!)
		+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(10.f, 0.f, 10.f, 10.f))
		[
			SNew(SOverlay)
			+ SOverlay::Slot()[BuildPoseTab()]
			+ SOverlay::Slot()[BuildToolTab()]
			+ SOverlay::Slot()[BuildDisplayTab()]
		],
		16.f, FMargin(0.f), false);
}

TSharedRef<SWidget> SSoftContactWorkbench::BuildBottomDock()
{
	return MakeGlassSurface(
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SHorizontalBox)
			.Visibility_Lambda([this]() { auto* S = StageWeak.Get(); return (S && !S->IsAnimationMode()) ? EVisibility::Visible : EVisibility::Collapsed; })
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 10.f, 0.f)
			[
				MakeActionButton(TEXT("Space 动画"), []() { return false; },
					[this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::SpaceBar); }, nullptr, 76.f, 22.f)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 10.f, 0.f)[MakeHairlineDivider(true)]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[MakeKeycapHint(TEXT("Shift+拖"), TEXT("平移"))]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[MakeKeycapHint(TEXT("W/E"), TEXT("移动/旋转"))]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[MakeKeycapHint(TEXT("Ctrl+滚轮"), TEXT("压深"))]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[MakeKeycapHint(TEXT("点空白"), TEXT("取消选中"))]
		]
		+ SOverlay::Slot()
		[
			SNew(SHorizontalBox)
			.Visibility_Lambda([this]() { auto* S = StageWeak.Get(); return (S && S->IsAnimationMode()) ? EVisibility::Visible : EVisibility::Collapsed; })
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 6.f, 0.f)
			[
				MakeActionButton(TEXT("Space 播/停"), [this]() { auto* S = StageWeak.Get(); return S && S->IsSelected(EKeys::SpaceBar); },
					[this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::SpaceBar); }, nullptr, 80.f, 22.f)
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 10.f, 0.f)
			[
				SNew(SBox).WidthOverride(300.f)
				[
					SNew(SMacSlider)
					.MinValue(0.f).MaxValue(1.f).DefaultValue(0.f).Owner(SharedThis(this))
					.Value_Lambda([this]() { auto* S = StageWeak.Get(); return S ? S->Fraction(ASoftContactDemoStage::ESlider::Timeline) : 0.f; })
					.OnValueChanged_Lambda([this](float V) { if (auto* S = StageWeak.Get()) S->Slide(ASoftContactDemoStage::ESlider::Timeline, V); })
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				MakeActionButton(TEXT("B 回摆姿"), []() { return false; },
					[this]() { if (auto* S = StageWeak.Get()) S->Command(EKeys::B); }, nullptr, 68.f, 22.f)
			]
		],
		18.f, FMargin(10.f, 6.f), true);
}
