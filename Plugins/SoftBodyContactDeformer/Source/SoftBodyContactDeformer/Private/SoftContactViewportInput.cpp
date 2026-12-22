#include "SoftContactViewportInput.h"
#include "SoftContactPoseAnimInstance.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "CanvasItem.h"
#include "Fonts/SlateFontInfo.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "SceneView.h"
#include "Components/SkeletalMeshComponent.h"

namespace
{
	FLinearColor SRGB(uint8 R, uint8 G, uint8 B, float A = 1.f)
	{
		FLinearColor C = FLinearColor::FromSRGBColor(FColor(R, G, B, 255));
		C.A = A;
		return C;
	}

	double PointToSegmentDistSq(FVector2D P, FVector2D A, FVector2D B)
	{
		const FVector2D AB = B - A;
		const double LenSq = AB.SizeSquared();
		if (LenSq <= 1e-6) return FVector2D::DistSquared(P, A);
		const double T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LenSq, 0.0, 1.0);
		return FVector2D::DistSquared(P, A + AB * T);
	}

	bool PointInConvexQuad2D(FVector2D P, const FVector2D Q[4])
	{
		double Sign = 0.0;
		for (int I = 0; I < 4; ++I)
		{
			const FVector2D E = Q[(I + 1) % 4] - Q[I];
			const FVector2D V = P - Q[I];
			const double Cross = E.X * V.Y - E.Y * V.X;
			if (FMath::Abs(Cross) < 1e-4) continue;
			if (Sign == 0.0) Sign = Cross;
			else if (Sign * Cross < 0.0) return false;
		}
		return Sign != 0.0;
	}

	void DrawFilledTri(UCanvas* Canvas, FVector2D A, FVector2D B, FVector2D C, const FLinearColor& Color)
	{
		if (!Canvas) return;
		FCanvasUVTri Tri;
		Tri.V0_Pos = A; Tri.V1_Pos = B; Tri.V2_Pos = C;
		Tri.V0_UV = FVector2D(0, 0); Tri.V1_UV = FVector2D(1, 0); Tri.V2_UV = FVector2D(0, 1);
		Tri.V0_Color = Tri.V1_Color = Tri.V2_Color = Color;
		FCanvasTriangleItem Item(TArray<FCanvasUVTri>{Tri}, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}

	void DrawFilledQuad(UCanvas* Canvas, const FVector2D Q[4], const FLinearColor& Color)
	{
		DrawFilledTri(Canvas, Q[0], Q[1], Q[2], Color);
		DrawFilledTri(Canvas, Q[0], Q[2], Q[3], Color);
	}

	void DrawFilledCircle2D(UCanvas* Canvas, FVector2D Center, double Radius, const FLinearColor& Color, int32 Segs = 20)
	{
		if (!Canvas || Radius <= 0.5) return;
		TArray<FCanvasUVTri> Tris;
		Tris.Reserve(Segs);
		for (int32 I = 0; I < Segs; ++I)
		{
			const double A0 = 2.0 * PI * double(I) / Segs;
			const double A1 = 2.0 * PI * double(I + 1) / Segs;
			FCanvasUVTri T;
			T.V0_Pos = Center;
			T.V1_Pos = Center + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * Radius;
			T.V2_Pos = Center + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * Radius;
			T.V0_Color = T.V1_Color = T.V2_Color = Color;
			Tris.Add(T);
		}
		FCanvasTriangleItem Item(Tris, GWhiteTexture);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}

	void DrawPillTag(AHUD* HUD, UCanvas* Canvas, FVector2D Pos, const FString& Text, const FLinearColor& Accent, float Dpi)
	{
		if (!HUD || !Canvas || Text.IsEmpty()) return;
		const int32 FontPx = FMath::Max(10, FMath::RoundToInt(11.f * Dpi));
		FSlateFontInfo Font(UEngine::GetMediumFont(), FontPx, TEXT("Bold"));
		float TW = float(Text.Len()) * float(FontPx) * 0.7f, TH = float(FontPx) * 1.35f;
		if (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetRenderer())
		{
			const FVector2D Measured = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font);
			TW = float(Measured.X);
			TH = float(Measured.Y);
		}
		const float PadX = 11.f * Dpi, PadY = 4.f * Dpi;
		const float W = TW + PadX * 2.f + 5.f * Dpi, H = TH + PadY * 2.f;
		const float R = H * 0.5f;
		const float BodyW = FMath::Max(0.f, W - H);
		const float LeftCX = Pos.X - BodyW * 0.5f;
		const float RightCX = Pos.X + BodyW * 0.5f;

		// Soft macOS capsule shadow + frosted dark graphite pill + delicate translucent white glass border
		const FLinearColor ShadowCol = SRGB(0, 0, 0, 0.34f);
		const FLinearColor GlassCol = SRGB(34, 34, 39, 0.86f);
		const FLinearColor RimCol = SRGB(255, 255, 255, 0.20f);
		DrawFilledCircle2D(Canvas, FVector2D(LeftCX, Pos.Y + 1.2f * Dpi), R + 0.8f * Dpi, ShadowCol, 16);
		DrawFilledCircle2D(Canvas, FVector2D(RightCX, Pos.Y + 1.2f * Dpi), R + 0.8f * Dpi, ShadowCol, 16);
		if (BodyW > 0.f) HUD->DrawRect(ShadowCol, LeftCX, Pos.Y - R + 0.4f * Dpi, BodyW, H + 1.6f * Dpi);

		DrawFilledCircle2D(Canvas, FVector2D(LeftCX, Pos.Y), R, GlassCol, 16);
		DrawFilledCircle2D(Canvas, FVector2D(RightCX, Pos.Y), R, GlassCol, 16);
		if (BodyW > 0.f) HUD->DrawRect(GlassCol, LeftCX, Pos.Y - R, BodyW, H);

		// Crisp capsule outline (top/bottom lines + subtle colored status dot on left with breathing room)
		if (BodyW > 0.f)
		{
			HUD->DrawLine(LeftCX, Pos.Y - R, RightCX, Pos.Y - R, RimCol, 1.f * Dpi);
			HUD->DrawLine(LeftCX, Pos.Y + R, RightCX, Pos.Y + R, RimCol, 1.f * Dpi);
		}
		DrawFilledCircle2D(Canvas, FVector2D(LeftCX - R * 0.22f, Pos.Y), 2.6f * Dpi, Accent, 12);

		FCanvasTextItem Item(FVector2D(FMath::RoundToFloat(Pos.X + 4.5f * Dpi), FMath::RoundToFloat(Pos.Y)), FText::FromString(Text), Font, SRGB(255, 255, 255, 0.96f));
		Item.bCentreX = Item.bCentreY = true;
		Item.DisableShadow();
		Canvas->DrawItem(Item);
	}

	void DrawWorldLoop(AHUD* HUD, const FSoftViewProjection& View, const TArray<FVector>& WorldPts, const FLinearColor& Color, float Thickness, bool bClosed = true)
	{
		if (!HUD || WorldPts.Num() < 2) return;
		const int32 Count = WorldPts.Num();
		const int32 Segs = bClosed ? Count : Count - 1;
		for (int32 I = 0; I < Segs; ++I)
		{
			FVector2D A, B;
			if (View.ProjectWorldToScreen(WorldPts[I], A) && View.ProjectWorldToScreen(WorldPts[(I + 1) % Count], B))
			{
				HUD->DrawLine(A.X, A.Y, B.X, B.Y, Color, Thickness);
			}
		}
	}

	void DrawWorldRing(AHUD* HUD, const FSoftViewProjection& View, const FVector& Center, const FVector& U, const FVector& V, double Radius, const FLinearColor& Color, float Thickness, int32 Segs = 32)
	{
		TArray<FVector> Pts;
		Pts.Reserve(Segs);
		for (int32 I = 0; I < Segs; ++I)
		{
			const double Ang = 2.0 * PI * double(I) / Segs;
			Pts.Add(Center + (U * FMath::Cos(Ang) + V * FMath::Sin(Ang)) * Radius);
		}
		DrawWorldLoop(HUD, View, Pts, Color, Thickness, true);
	}

	void DrawWorldPolygon(AHUD* HUD, const FSoftViewProjection& View, const FVector& Center, const FVector& U, const FVector& V, double RadiusU, double RadiusV, int32 Sides, double PhaseRad, const FLinearColor& Color, float Thickness)
	{
		TArray<FVector> Pts;
		Pts.Reserve(Sides);
		for (int32 I = 0; I < Sides; ++I)
		{
			const double Ang = PhaseRad + 2.0 * PI * double(I) / Sides;
			Pts.Add(Center + U * (FMath::Cos(Ang) * RadiusU) + V * (FMath::Sin(Ang) * RadiusV));
		}
		DrawWorldLoop(HUD, View, Pts, Color, Thickness, true);
	}

	void DrawWorldDashedLine(AHUD* HUD, const FSoftViewProjection& View, const FVector& A, const FVector& B, const FLinearColor& Color, float Thickness, float DashPx = 7.f)
	{
		FVector2D P0, P1;
		if (!View.ProjectWorldToScreen(A, P0) || !View.ProjectWorldToScreen(B, P1)) return;
		const FVector2D V = P1 - P0;
		const int32 N = FMath::Clamp(FMath::RoundToInt(V.Size() / FMath::Max(2.f, DashPx * View.DpiScale)), 1, 200);
		for (int32 I = 0; I < N; ++I)
		{
			const FVector2D S = P0 + V * (double(I) / N);
			const FVector2D E = S + V * (0.55 / N);
			HUD->DrawLine(S.X, S.Y, E.X, E.Y, Color, Thickness);
		}
	}

	void DrawWorldBox(AHUD* HUD, const FSoftViewProjection& View, const FVector& Center, const FVector& X, const FVector& Y, const FVector& Z, const FVector& Half, const FLinearColor& Color, float Thickness)
	{
		FVector C[8];
		for (int I = 0; I < 8; ++I)
		{
			C[I] = Center
				+ X * ((I & 1) ? Half.X : -Half.X)
				+ Y * ((I & 2) ? Half.Y : -Half.Y)
				+ Z * ((I & 4) ? Half.Z : -Half.Z);
		}
		static constexpr int Edges[12][2] = {
			{0,1},{1,3},{3,2},{2,0},
			{4,5},{5,7},{7,6},{6,4},
			{0,4},{1,5},{2,6},{3,7}
		};
		for (int E = 0; E < 12; ++E)
		{
			FVector2D A, B;
			if (View.ProjectWorldToScreen(C[Edges[E][0]], A) && View.ProjectWorldToScreen(C[Edges[E][1]], B))
			{
				HUD->DrawLine(A.X, A.Y, B.X, B.Y, Color, Thickness);
			}
		}
	}
}

bool FSoftViewProjection::Capture(APlayerController* PC)
{
	bValid = false;
	if (!PC) return false;
	ULocalPlayer* LP = PC->GetLocalPlayer();
	UGameViewportClient* GVC = LP ? LP->ViewportClient : nullptr;
	FViewport* Viewport = GVC ? GVC->Viewport : nullptr;
	if (!LP || !GVC || !Viewport) return false;

	FSceneViewProjectionData ProjData;
	if (!LP->GetProjectionData(Viewport, ProjData)) return false;

	ViewRect = ProjData.GetConstrainedViewRect();
	if (ViewRect.Width() <= 0 || ViewRect.Height() <= 0) return false;

	ViewOrigin = ProjData.ViewOrigin;
	ViewProj = ProjData.ComputeViewProjectionMatrix();
	InvViewProj = ViewProj.Inverse();

	const FMatrix InvViewRot = ProjData.ViewRotationMatrix.GetTransposed();
	// In UE ViewRotationMatrix: Row0 = Right, Row1 = Up, Row2 = Forward
	Right = FVector(ProjData.ViewRotationMatrix.M[0][0], ProjData.ViewRotationMatrix.M[1][0], ProjData.ViewRotationMatrix.M[2][0]).GetSafeNormal();
	Up = FVector(ProjData.ViewRotationMatrix.M[0][1], ProjData.ViewRotationMatrix.M[1][1], ProjData.ViewRotationMatrix.M[2][1]).GetSafeNormal();
	Forward = FVector(ProjData.ViewRotationMatrix.M[0][2], ProjData.ViewRotationMatrix.M[1][2], ProjData.ViewRotationMatrix.M[2][2]).GetSafeNormal();
	(void)InvViewRot;

	M00 = FMath::Abs(ProjData.ProjectionMatrix.M[0][0]);
	M11 = FMath::Abs(ProjData.ProjectionMatrix.M[1][1]);
	if (M00 <= 1e-6 || M11 <= 1e-6) return false;

	DpiScale = FMath::Clamp(GVC->GetDPIScale(), 0.75f, 3.0f);
	bValid = true;
	return true;
}

bool FSoftViewProjection::BuildPointerRay(FVector2D Pixel, FVector& OutOrigin, FVector& OutDir) const
{
	if (!bValid || ViewRect.Width() <= 0 || ViewRect.Height() <= 0) return false;
	const double U = (Pixel.X - double(ViewRect.Min.X)) / double(ViewRect.Width());
	const double V = (Pixel.Y - double(ViewRect.Min.Y)) / double(ViewRect.Height());
	const double NdcX = U * 2.0 - 1.0;
	const double NdcY = 1.0 - V * 2.0;

	const FVector4 NearH = InvViewProj.TransformFVector4(FVector4(NdcX, NdcY, 1.0, 1.0));
	const FVector4 FarH = InvViewProj.TransformFVector4(FVector4(NdcX, NdcY, 0.01, 1.0));
	if (FMath::Abs(NearH.W) <= 1e-7 || FMath::Abs(FarH.W) <= 1e-7) return false;

	const FVector NearP(NearH.X / NearH.W, NearH.Y / NearH.W, NearH.Z / NearH.W);
	const FVector FarP(FarH.X / FarH.W, FarH.Y / FarH.W, FarH.Z / FarH.W);
	OutOrigin = ViewOrigin;
	OutDir = (FarP - NearP).GetSafeNormal();
	return !OutDir.IsNearlyZero();
}

bool FSoftViewProjection::ProjectWorldToScreen(const FVector& WorldPos, FVector2D& OutPixel, double* OutDepth) const
{
	if (!bValid) return false;
	const FVector4 Clip = ViewProj.TransformFVector4(FVector4(WorldPos, 1.0));
	if (Clip.W <= 1e-3) return false;
	const double InvW = 1.0 / Clip.W;
	const double NdcX = Clip.X * InvW;
	const double NdcY = Clip.Y * InvW;
	OutPixel.X = double(ViewRect.Min.X) + (NdcX * 0.5 + 0.5) * double(ViewRect.Width());
	OutPixel.Y = double(ViewRect.Min.Y) + (0.5 - NdcY * 0.5) * double(ViewRect.Height());
	if (OutDepth) *OutDepth = (WorldPos - ViewOrigin) | Forward;
	return true;
}

double FSoftViewProjection::CmPerPixelAtDepth(double DepthCm, bool bVertical) const
{
	if (!bValid) return 0.05;
	const double Z = FMath::Max(1.0, DepthCm);
	if (bVertical) return (2.0 * Z) / (double(ViewRect.Height()) * M11);
	return (2.0 * Z) / (double(ViewRect.Width()) * M00);
}

bool FSoftViewProjection::IntersectPlane(const FVector& RayOrigin, const FVector& RayDir, const FVector& PlanePoint, const FVector& PlaneNormal, FVector& OutHit)
{
	const double Denom = RayDir | PlaneNormal;
	if (FMath::Abs(Denom) < 1e-4) return false;
	const double T = ((PlanePoint - RayOrigin) | PlaneNormal) / Denom;
	if (T <= 0.0 || !FMath::IsFinite(T)) return false;
	OutHit = RayOrigin + RayDir * T;
	return true;
}

namespace SoftViewport3D
{
	double WorldLengthForPixels(const FSoftViewProjection& View, const FVector& WorldPos, double LogicalPixels)
	{
		const double Depth = FMath::Max(8.0, (WorldPos - View.ViewOrigin) | View.Forward);
		return LogicalPixels * double(View.DpiScale) * View.CmPerPixelAtDepth(Depth, false);
	}

	bool ProjectRayOntoAxis(const FVector& RayOrigin, const FVector& RayDir, const FVector& Anchor, const FVector& UnitAxis, double& OutS)
	{
		const double B = UnitAxis | RayDir;
		const double Denom = 1.0 - B * B;
		if (Denom < 0.01) return false;
		const FVector W = RayOrigin - Anchor;
		OutS = ((UnitAxis | W) - B * (RayDir | W)) / Denom;
		return FMath::IsFinite(OutS);
	}

	ESoftGizmoPart HitTestGizmo(const FSoftViewProjection& View, const FSoftGizmoRenderInfo& Gizmo, FVector2D Pixel)
	{
		if (!View.bValid || !Gizmo.bVisible) return ESoftGizmoPart::None;
		FVector2D Center2D;
		if (!View.ProjectWorldToScreen(Gizmo.Origin, Center2D)) return ESoftGizmoPart::None;

		const double HitTol = 9.0 * double(View.DpiScale);
		const double HitTolSq = HitTol * HitTol;

		if (Gizmo.Mode == ESoftGizmoMode::Translate && Gizmo.bAllowTranslate)
		{
			const double CenterRad = 12.0 * double(View.DpiScale);
			if (FVector2D::DistSquared(Pixel, Center2D) <= CenterRad * CenterRad)
			{
				return ESoftGizmoPart::Center;
			}

			const double Len = WorldLengthForPixels(View, Gizmo.Origin, 84.0);
			const double P0 = Len * 0.24, P1 = Len * 0.46;

			// 1. Planar squares (XY, YZ, XZ)
			auto TestPlane = [&](const FVector& A, const FVector& B) -> bool
			{
				FVector2D Q[4];
				if (!View.ProjectWorldToScreen(Gizmo.Origin + A * P0 + B * P0, Q[0])) return false;
				if (!View.ProjectWorldToScreen(Gizmo.Origin + A * P1 + B * P0, Q[1])) return false;
				if (!View.ProjectWorldToScreen(Gizmo.Origin + A * P1 + B * P1, Q[2])) return false;
				if (!View.ProjectWorldToScreen(Gizmo.Origin + A * P0 + B * P1, Q[3])) return false;
				return PointInConvexQuad2D(Pixel, Q);
			};
			if (TestPlane(Gizmo.AxisX, Gizmo.AxisY)) return ESoftGizmoPart::PlaneXY;
			if (TestPlane(Gizmo.AxisY, Gizmo.AxisZ)) return ESoftGizmoPart::PlaneYZ;
			if (TestPlane(Gizmo.AxisX, Gizmo.AxisZ)) return ESoftGizmoPart::PlaneXZ;

			// 2. Axis arrows + Golden Normal arrow N
			struct FAxisCand { ESoftGizmoPart Part; FVector Dir; double Length; };
			TArray<FAxisCand, TInlineAllocator<4>> Axes = {
				{ESoftGizmoPart::AxisX, Gizmo.AxisX, Len},
				{ESoftGizmoPart::AxisY, Gizmo.AxisY, Len},
				{ESoftGizmoPart::AxisZ, Gizmo.AxisZ, Len}
			};
			if (Gizmo.bHasContactNormal && !Gizmo.ContactNormal.IsNearlyZero())
			{
				Axes.Add({ESoftGizmoPart::NormalN, Gizmo.ContactNormal.GetSafeNormal(), Len * 0.92});
			}

			ESoftGizmoPart BestPart = ESoftGizmoPart::None;
			double BestDistSq = HitTolSq;
			for (const auto& Ax : Axes)
			{
				FVector2D Tip2D;
				if (!View.ProjectWorldToScreen(Gizmo.Origin + Ax.Dir * Ax.Length, Tip2D)) continue;
				const double D2 = PointToSegmentDistSq(Pixel, Center2D, Tip2D);
				if (D2 < BestDistSq)
				{
					BestDistSq = D2;
					BestPart = Ax.Part;
				}
			}
			return BestPart;
		}

		if (Gizmo.Mode == ESoftGizmoMode::Rotate && Gizmo.bAllowRotate)
		{
			const double RadiusW = WorldLengthForPixels(View, Gizmo.Origin, 64.0);
			const FVector ToCam = (View.ViewOrigin - Gizmo.Origin).GetSafeNormal();

			auto TestRing = [&](const FVector& U, const FVector& V, double R, bool bFrontOnly) -> double
			{
				double BestD2 = MAX_dbl;
				constexpr int32 Segs = 48;
				FVector2D Prev = FVector2D::ZeroVector;
				bool bPrevOk = false;
				for (int32 I = 0; I <= Segs; ++I)
				{
					const double Ang = 2.0 * PI * double(I) / Segs;
					const FVector Dir = U * FMath::Cos(Ang) + V * FMath::Sin(Ang);
					const FVector Pt = Gizmo.Origin + Dir * R;
					FVector2D Cur;
					const bool bCurOk = View.ProjectWorldToScreen(Pt, Cur) && (!bFrontOnly || (Dir | ToCam) >= -0.18);
					if (bPrevOk && bCurOk)
					{
						BestD2 = FMath::Min(BestD2, PointToSegmentDistSq(Pixel, Prev, Cur));
					}
					Prev = Cur;
					bPrevOk = bCurOk;
				}
				return BestD2;
			};

			ESoftGizmoPart BestPart = ESoftGizmoPart::None;
			double BestDistSq = HitTolSq;

			const double DX = TestRing(Gizmo.AxisY, Gizmo.AxisZ, RadiusW, true);
			if (DX < BestDistSq) { BestDistSq = DX; BestPart = ESoftGizmoPart::RotX; }
			const double DY = TestRing(Gizmo.AxisZ, Gizmo.AxisX, RadiusW, true);
			if (DY < BestDistSq) { BestDistSq = DY; BestPart = ESoftGizmoPart::RotY; }
			const double DZ = TestRing(Gizmo.AxisX, Gizmo.AxisY, RadiusW, true);
			if (DZ < BestDistSq) { BestDistSq = DZ; BestPart = ESoftGizmoPart::RotZ; }

			// Outer white screen-space rotation ring
			const double ScreenR = RadiusW * 1.18;
			const double DScreen = TestRing(View.Right, View.Up, ScreenR, false);
			if (DScreen < BestDistSq) { BestDistSq = DScreen; BestPart = ESoftGizmoPart::RotScreen; }

			return BestPart;
		}

		return ESoftGizmoPart::None;
	}

	void DrawGizmo(AHUD* HUD, UCanvas* Canvas, const FSoftViewProjection& View, const FSoftGizmoRenderInfo& Gizmo)
	{
		if (!HUD || !Canvas || !View.bValid || !Gizmo.bVisible) return;
		FVector2D Center2D;
		if (!View.ProjectWorldToScreen(Gizmo.Origin, Center2D)) return;

		const float Dpi = View.DpiScale;
		const FLinearColor ColX = SRGB(240, 68, 56, 1.f);
		const FLinearColor ColY = SRGB(50, 213, 131, 1.f);
		const FLinearColor ColZ = SRGB(46, 144, 250, 1.f);
		const FLinearColor ColN = SRGB(253, 176, 34, 1.f);
		const FLinearColor ColHot = SRGB(255, 232, 102, 1.f);
		const FLinearColor ColWhite = SRGB(243, 245, 247, 0.96f);
		const FLinearColor ColMint = SRGB(10, 132, 255, 1.f); // macOS System Blue highlight for selected tags & pivot

		auto PickColor = [&](ESoftGizmoPart Part, const FLinearColor& Base) -> FLinearColor
		{
			if (Gizmo.Active == Part) return ColHot;
			if (Gizmo.Active != ESoftGizmoPart::None) { FLinearColor Dim = Base; Dim.A *= 0.30f; return Dim; }
			if (Gizmo.Hovered == Part) return ColHot;
			return Base;
		};

		// Limit feedback dashed ghost + damping arc
		if (Gizmo.bShowGhost && FVector::DistSquared(Gizmo.Origin, Gizmo.GhostOrigin) > 0.0025)
		{
			const FLinearColor GhostCol = Gizmo.bAtLimit ? SRGB(255, 132, 111, 0.92f) : SRGB(255, 194, 102, 0.85f);
			DrawWorldDashedLine(HUD, View, Gizmo.Origin, Gizmo.GhostOrigin, GhostCol, 2.0f * Dpi, 6.f);
			FVector2D Ghost2D;
			if (View.ProjectWorldToScreen(Gizmo.GhostOrigin, Ghost2D))
			{
				constexpr int32 Segs = 20;
				const double R = 10.0 * Dpi;
				for (int32 I = 0; I < Segs; I += 2)
				{
					const double A0 = 2.0 * PI * double(I) / Segs;
					const double A1 = 2.0 * PI * double(I + 1) / Segs;
					HUD->DrawLine(Ghost2D.X + FMath::Cos(A0) * R, Ghost2D.Y + FMath::Sin(A0) * R,
						Ghost2D.X + FMath::Cos(A1) * R, Ghost2D.Y + FMath::Sin(A1) * R, GhostCol, 1.8f * Dpi);
				}
			}
		}

		if (Gizmo.Mode == ESoftGizmoMode::Translate && Gizmo.bAllowTranslate)
		{
			const double Len = WorldLengthForPixels(View, Gizmo.Origin, 84.0);
			const double P0 = Len * 0.24, P1 = Len * 0.46;

			// 1. Planar squares (XY=Blue, YZ=Red, XZ=Green — matching UE/Image #5)
			auto DrawPlane = [&](ESoftGizmoPart Part, const FVector& A, const FVector& B, const FLinearColor& Base)
			{
				FVector2D Q[4];
				if (!View.ProjectWorldToScreen(Gizmo.Origin + A * P0 + B * P0, Q[0])) return;
				if (!View.ProjectWorldToScreen(Gizmo.Origin + A * P1 + B * P0, Q[1])) return;
				if (!View.ProjectWorldToScreen(Gizmo.Origin + A * P1 + B * P1, Q[2])) return;
				if (!View.ProjectWorldToScreen(Gizmo.Origin + A * P0 + B * P1, Q[3])) return;
				const FLinearColor C = PickColor(Part, Base);
				FLinearColor Fill = C; Fill.A *= (Gizmo.Hovered == Part || Gizmo.Active == Part) ? 0.55f : 0.30f;
				DrawFilledQuad(Canvas, Q, Fill);
				for (int K = 0; K < 4; ++K)
				{
					HUD->DrawLine(Q[K].X, Q[K].Y, Q[(K + 1) % 4].X, Q[(K + 1) % 4].Y, C, 1.6f * Dpi);
				}
			};
			DrawPlane(ESoftGizmoPart::PlaneXY, Gizmo.AxisX, Gizmo.AxisY, ColZ);
			DrawPlane(ESoftGizmoPart::PlaneYZ, Gizmo.AxisY, Gizmo.AxisZ, ColX);
			DrawPlane(ESoftGizmoPart::PlaneXZ, Gizmo.AxisX, Gizmo.AxisZ, ColY);

			// 2. Axis shafts + filled cone arrowheads
			auto DrawArrow = [&](ESoftGizmoPart Part, const FVector& Dir, double AxisLen, const FLinearColor& Base, const TCHAR* Label, bool bDoubleHead = false)
			{
				FVector2D Tip2D;
				if (!View.ProjectWorldToScreen(Gizmo.Origin + Dir * AxisLen, Tip2D)) return;
				const FVector2D Delta = Tip2D - Center2D;
				const double PixLen = Delta.Size();
				const FLinearColor C = PickColor(Part, Base);
				const float Thick = (Gizmo.Active == Part || Gizmo.Hovered == Part) ? 3.4f * Dpi : 2.5f * Dpi;

				if (PixLen < 12.0 * Dpi)
				{
					DrawFilledCircle2D(Canvas, Tip2D, 5.0 * Dpi, C, 12);
					return;
				}
				const FVector2D Dir2D = Delta / PixLen;
				const FVector2D Perp(-Dir2D.Y, Dir2D.X);
				const double HeadLen = 15.0 * Dpi;
				const double HeadHalfW = 5.8 * Dpi;
				const FVector2D ShaftEnd = Tip2D - Dir2D * (HeadLen * 0.85);
				HUD->DrawLine(Center2D.X, Center2D.Y, ShaftEnd.X, ShaftEnd.Y, C, Thick);
				DrawFilledTri(Canvas, Tip2D, Tip2D - Dir2D * HeadLen + Perp * HeadHalfW, Tip2D - Dir2D * HeadLen - Perp * HeadHalfW, C);

				if (bDoubleHead)
				{
					const FVector2D InnerBase = Center2D + Dir2D * (14.0 * Dpi);
					DrawFilledTri(Canvas, InnerBase, InnerBase + Dir2D * (HeadLen * 0.72) + Perp * (HeadHalfW * 0.75),
						InnerBase + Dir2D * (HeadLen * 0.72) - Perp * (HeadHalfW * 0.75), C);
				}

				if (Label && *Label)
				{
					const FVector2D TxtPos = Tip2D + Dir2D * (10.0 * Dpi);
					FSlateFontInfo Font(UEngine::GetMediumFont(), FMath::Max(9, FMath::RoundToInt(10.5f * Dpi)), TEXT("Bold"));
					FCanvasTextItem Item(FVector2D(FMath::RoundToFloat(TxtPos.X), FMath::RoundToFloat(TxtPos.Y)), FText::FromString(Label), Font, C);
					Item.bCentreX = Item.bCentreY = true;
					Item.DisableShadow();
					Canvas->DrawItem(Item);
				}
			};

			// Sort axes back-to-front so closer arrows draw cleanly on top
			struct FDrawAxis { ESoftGizmoPart Part; FVector Dir; double Len; FLinearColor Col; const TCHAR* Name; bool bDbl; double Depth; };
			TArray<FDrawAxis, TInlineAllocator<4>> DrawAxes;
			auto PushAxis = [&](ESoftGizmoPart Part, const FVector& Dir, double L, const FLinearColor& C, const TCHAR* Name, bool bDbl = false)
			{
				const double D = ((Gizmo.Origin + Dir * L) - View.ViewOrigin) | View.Forward;
				DrawAxes.Add({Part, Dir, L, C, Name, bDbl, D});
			};
			PushAxis(ESoftGizmoPart::AxisX, Gizmo.AxisX, Len, ColX, TEXT("X"));
			PushAxis(ESoftGizmoPart::AxisY, Gizmo.AxisY, Len, ColY, TEXT("Y"));
			PushAxis(ESoftGizmoPart::AxisZ, Gizmo.AxisZ, Len, ColZ, TEXT("Z"));
			if (Gizmo.bHasContactNormal && !Gizmo.ContactNormal.IsNearlyZero())
			{
				const FVector NDir = Gizmo.ContactNormal.GetSafeNormal();
				const bool bCollinearWithXYZ =
					FMath::Abs(NDir | Gizmo.AxisX) > 0.96 ||
					FMath::Abs(NDir | Gizmo.AxisY) > 0.96 ||
					FMath::Abs(NDir | Gizmo.AxisZ) > 0.96;
				if (!bCollinearWithXYZ)
				{
					PushAxis(ESoftGizmoPart::NormalN, NDir, Len * 0.92, ColN, TEXT("N"), true);
				}
			}
			DrawAxes.Sort([](const FDrawAxis& A, const FDrawAxis& B) { return A.Depth > B.Depth; });
			for (const auto& Ax : DrawAxes) DrawArrow(Ax.Part, Ax.Dir, Ax.Len, Ax.Col, Ax.Name, Ax.bDbl);

			// 3. Center free-drag circle
			const FLinearColor CenterCol = PickColor(ESoftGizmoPart::Center, ColWhite);
			DrawFilledCircle2D(Canvas, Center2D, 6.5 * Dpi, SRGB(15, 18, 22, 0.72f), 18);
			constexpr int32 Segs = 24;
			const double CR = 9.5 * Dpi;
			for (int32 I = 0; I < Segs; ++I)
			{
				const double A0 = 2.0 * PI * double(I) / Segs;
				const double A1 = 2.0 * PI * double(I + 1) / Segs;
				HUD->DrawLine(Center2D.X + FMath::Cos(A0) * CR, Center2D.Y + FMath::Sin(A0) * CR,
					Center2D.X + FMath::Cos(A1) * CR, Center2D.Y + FMath::Sin(A1) * CR, CenterCol, 2.0f * Dpi);
			}
		}
		else if (Gizmo.Mode == ESoftGizmoMode::Rotate && Gizmo.bAllowRotate)
		{
			const double RadiusW = WorldLengthForPixels(View, Gizmo.Origin, 64.0);
			const FVector ToCam = (View.ViewOrigin - Gizmo.Origin).GetSafeNormal();

			// Draw 3D great circles with front/back hemisphere shading (exact Image #6 look!)
			auto DrawRotRing = [&](ESoftGizmoPart Part, const FVector& U, const FVector& V, double R, const FLinearColor& Base, bool bShadeBack)
			{
				const FLinearColor FrontCol = PickColor(Part, Base);
				FLinearColor BackCol = SRGB(128, 134, 144, 0.42f);
				if (Gizmo.Active != ESoftGizmoPart::None && Gizmo.Active != Part) BackCol.A = 0.14f;
				const float FrontThick = (Gizmo.Active == Part || Gizmo.Hovered == Part) ? 3.5f * Dpi : 2.5f * Dpi;
				const float BackThick = 1.4f * Dpi;

				constexpr int32 Segs = 64;
				for (int32 I = 0; I < Segs; ++I)
				{
					const double A0 = 2.0 * PI * double(I) / Segs;
					const double A1 = 2.0 * PI * double(I + 1) / Segs;
					const FVector D0 = U * FMath::Cos(A0) + V * FMath::Sin(A0);
					const FVector D1 = U * FMath::Cos(A1) + V * FMath::Sin(A1);
					const FVector Mid = (D0 + D1).GetSafeNormal();
					const bool bFront = !bShadeBack || ((Mid | ToCam) >= -0.04);
					FVector2D P0, P1;
					if (View.ProjectWorldToScreen(Gizmo.Origin + D0 * R, P0) && View.ProjectWorldToScreen(Gizmo.Origin + D1 * R, P1))
					{
						HUD->DrawLine(P0.X, P0.Y, P1.X, P1.Y, bFront ? FrontCol : BackCol, bFront ? FrontThick : BackThick);
					}
				}
			};

			// Subtle sphere silhouette circle
			DrawWorldRing(HUD, View, Gizmo.Origin, View.Right, View.Up, RadiusW, SRGB(170, 178, 190, 0.28f), 1.2f * Dpi, 56);
			DrawRotRing(ESoftGizmoPart::RotX, Gizmo.AxisY, Gizmo.AxisZ, RadiusW, ColX, true);
			DrawRotRing(ESoftGizmoPart::RotY, Gizmo.AxisZ, Gizmo.AxisX, RadiusW, ColY, true);
			DrawRotRing(ESoftGizmoPart::RotZ, Gizmo.AxisX, Gizmo.AxisY, RadiusW, ColZ, true);
			// Outer white screen-space ring
			DrawRotRing(ESoftGizmoPart::RotScreen, View.Right, View.Up, RadiusW * 1.18, ColWhite, false);

			// Active rotation swept angle sector preview
			if ((Gizmo.Active == ESoftGizmoPart::RotX || Gizmo.Active == ESoftGizmoPart::RotY ||
				Gizmo.Active == ESoftGizmoPart::RotZ || Gizmo.Active == ESoftGizmoPart::RotScreen) &&
				FMath::Abs(Gizmo.DragAngleRad) > 1e-3)
			{
				const FVector Axis =
					Gizmo.Active == ESoftGizmoPart::RotX ? Gizmo.AxisX :
					Gizmo.Active == ESoftGizmoPart::RotY ? Gizmo.AxisY :
					Gizmo.Active == ESoftGizmoPart::RotZ ? Gizmo.AxisZ : (-View.Forward);
				const double WedgeR = (Gizmo.Active == ESoftGizmoPart::RotScreen) ? RadiusW * 1.18 : RadiusW;
				const FVector StartDir = FVector::VectorPlaneProject(Gizmo.DragStartDir, Axis).GetSafeNormal();
				if (!StartDir.IsNearlyZero())
				{
					const int32 Steps = FMath::Clamp(FMath::CeilToInt(FMath::Abs(Gizmo.DragAngleRad) / 0.08), 4, 48);
					const FLinearColor WedgeCol = SRGB(255, 232, 102, 0.28f);
					for (int32 K = 0; K < Steps; ++K)
					{
						const double T0 = Gizmo.DragAngleRad * (double(K) / Steps);
						const double T1 = Gizmo.DragAngleRad * (double(K + 1) / Steps);
						FVector2D PA, PB;
						if (View.ProjectWorldToScreen(Gizmo.Origin + FQuat(Axis, T0).RotateVector(StartDir) * WedgeR, PA) &&
							View.ProjectWorldToScreen(Gizmo.Origin + FQuat(Axis, T1).RotateVector(StartDir) * WedgeR, PB))
						{
							DrawFilledTri(Canvas, Center2D, PA, PB, WedgeCol);
						}
					}
				}
			}

			DrawFilledCircle2D(Canvas, Center2D, 3.5 * Dpi, ColMint, 12);
		}

		// Selected label & live drag numeric badge
		if (!Gizmo.DragBadge.IsEmpty())
		{
			DrawPillTag(HUD, Canvas, Center2D + FVector2D(0.0, -76.0 * Dpi), Gizmo.DragBadge, Gizmo.bAtLimit ? SRGB(255, 132, 111) : ColHot, Dpi);
		}
		else if (!Gizmo.SelectedLabel.IsEmpty())
		{
			DrawPillTag(HUD, Canvas, Center2D + FVector2D(0.0, 26.0 * Dpi), Gizmo.SelectedLabel, ColMint, Dpi);
		}
	}

	const TCHAR* ControlCodeName(ESoftRigControlId Id)
	{
		switch (Id)
		{
		case ESoftRigControlId::Root: return TEXT("root");
		case ESoftRigControlId::Pelvis: return TEXT("pelvis");
		case ESoftRigControlId::SpineLower: return TEXT("spine_01");
		case ESoftRigControlId::SpineUpper: return TEXT("spine_03");
		case ESoftRigControlId::Neck: return TEXT("neck");
		case ESoftRigControlId::Head: return TEXT("head");
		case ESoftRigControlId::ClavicleL: return TEXT("clavicle_l");
		case ESoftRigControlId::ClavicleR: return TEXT("clavicle_r");
		case ESoftRigControlId::ShoulderL: return TEXT("upperarm_l");
		case ESoftRigControlId::ShoulderR: return TEXT("upperarm_r");
		case ESoftRigControlId::ElbowL: return TEXT("elbow_l");
		case ESoftRigControlId::ElbowR: return TEXT("elbow_r");
		case ESoftRigControlId::HandL: return TEXT("hand_l");
		case ESoftRigControlId::HandR: return TEXT("hand_r");
		case ESoftRigControlId::KneeL: return TEXT("knee_l");
		case ESoftRigControlId::KneeR: return TEXT("knee_r");
		case ESoftRigControlId::FootL: return TEXT("foot_l");
		case ESoftRigControlId::FootR: return TEXT("foot_r");
		default:
		{
			int32 Side = 0, Finger = 0, Joint = 0;
			if (SoftContact::DecodeFingerControl(Id, Side, Finger, Joint))
			{
				static const TCHAR* CodeTable[2][5][3] = {
					{
						{TEXT("thumb_01_l"), TEXT("thumb_02_l"), TEXT("thumb_03_l")},
						{TEXT("index_01_l"), TEXT("index_02_l"), TEXT("index_03_l")},
						{TEXT("middle_01_l"), TEXT("middle_02_l"), TEXT("middle_03_l")},
						{TEXT("ring_01_l"), TEXT("ring_02_l"), TEXT("ring_03_l")},
						{TEXT("pinky_01_l"), TEXT("pinky_02_l"), TEXT("pinky_03_l")}
					},
					{
						{TEXT("thumb_01_r"), TEXT("thumb_02_r"), TEXT("thumb_03_r")},
						{TEXT("index_01_r"), TEXT("index_02_r"), TEXT("index_03_r")},
						{TEXT("middle_01_r"), TEXT("middle_02_r"), TEXT("middle_03_r")},
						{TEXT("ring_01_r"), TEXT("ring_02_r"), TEXT("ring_03_r")},
						{TEXT("pinky_01_r"), TEXT("pinky_02_r"), TEXT("pinky_03_r")}
					}
				};
				return CodeTable[Side][Finger][Joint];
			}
			return TEXT("");
		}
		}
	}

	const TCHAR* ControlDisplayName(ESoftRigControlId Id)
	{
		switch (Id)
		{
		case ESoftRigControlId::Root: return TEXT("根节点 (Root)");
		case ESoftRigControlId::Pelvis: return TEXT("骨盆 (Pelvis)");
		case ESoftRigControlId::SpineLower: return TEXT("下脊柱 (Spine Lower)");
		case ESoftRigControlId::SpineUpper: return TEXT("上胸腔 (Spine Upper)");
		case ESoftRigControlId::Neck: return TEXT("颈部 (Neck)");
		case ESoftRigControlId::Head: return TEXT("头部 (Head)");
		case ESoftRigControlId::ClavicleL: return TEXT("左锁骨 (Clavicle L)");
		case ESoftRigControlId::ClavicleR: return TEXT("右锁骨 (Clavicle R)");
		case ESoftRigControlId::ShoulderL: return TEXT("左肩部 (Shoulder L)");
		case ESoftRigControlId::ShoulderR: return TEXT("右肩部 (Shoulder R)");
		case ESoftRigControlId::ElbowL: return TEXT("左肘极向 (Elbow L)");
		case ESoftRigControlId::ElbowR: return TEXT("右肘极向 (Elbow R)");
		case ESoftRigControlId::HandL: return TEXT("左手 IK (Hand L)");
		case ESoftRigControlId::HandR: return TEXT("右手 IK (Hand R)");
		case ESoftRigControlId::KneeL: return TEXT("左膝极向 (Knee L)");
		case ESoftRigControlId::KneeR: return TEXT("右膝极向 (Knee R)");
		case ESoftRigControlId::FootL: return TEXT("左脚 IK (Foot L)");
		case ESoftRigControlId::FootR: return TEXT("右脚 IK (Foot R)");
		default:
		{
			int32 Side = 0, Finger = 0, Joint = 0;
			if (SoftContact::DecodeFingerControl(Id, Side, Finger, Joint))
			{
				static const TCHAR* NameTable[2][5][3] = {
					{
						{TEXT("左拇指1"), TEXT("左拇指2"), TEXT("左拇指3")},
						{TEXT("左食指1"), TEXT("左食指2"), TEXT("左食指3")},
						{TEXT("左中指1"), TEXT("左中指2"), TEXT("左中指3")},
						{TEXT("左无名指1"), TEXT("左无名指2"), TEXT("左无名指3")},
						{TEXT("左小指1"), TEXT("左小指2"), TEXT("左小指3")}
					},
					{
						{TEXT("右拇指1"), TEXT("右拇指2"), TEXT("右拇指3")},
						{TEXT("右食指1"), TEXT("右食指2"), TEXT("右食指3")},
						{TEXT("右中指1"), TEXT("右中指2"), TEXT("右中指3")},
						{TEXT("右无名指1"), TEXT("右无名指2"), TEXT("右无名指3")},
						{TEXT("右小指1"), TEXT("右小指2"), TEXT("右小指3")}
					}
				};
				return NameTable[Side][Finger][Joint];
			}
			return TEXT("");
		}
		}
	}

	bool ControlSupportsTranslate(ESoftRigControlId Id)
	{
		switch (Id)
		{
		case ESoftRigControlId::Root:
		case ESoftRigControlId::Pelvis:
		case ESoftRigControlId::ElbowL:
		case ESoftRigControlId::ElbowR:
		case ESoftRigControlId::HandL:
		case ESoftRigControlId::HandR:
		case ESoftRigControlId::KneeL:
		case ESoftRigControlId::KneeR:
		case ESoftRigControlId::FootL:
		case ESoftRigControlId::FootR:
			return true;
		default:
			return false;
		}
	}

	bool ControlSupportsRotate(ESoftRigControlId Id)
	{
		switch (Id)
		{
		case ESoftRigControlId::ElbowL:
		case ESoftRigControlId::ElbowR:
		case ESoftRigControlId::KneeL:
		case ESoftRigControlId::KneeR:
			return false;
		default:
			return true;
		}
	}

	void BuildRigVisuals(USkeletalMeshComponent* Hero, const FSoftPose& Rig, const FSoftViewProjection& View, TArray<FSoftRigControlVisual>& OutControls)
	{
		OutControls.Reset();
		if (!Hero || !Rig.Valid) return;

		const FTransform CompX = Hero->GetComponentTransform();
		const auto& BoneCS = Hero->GetComponentSpaceTransforms();
		auto BoneWorld = [&](int BoneIdx) -> FTransform
		{
			if (BoneCS.IsValidIndex(BoneIdx)) return BoneCS[BoneIdx] * CompX;
			return CompX;
		};
		auto ToWorld = [&](const FVector& CS) -> FVector { return CompX.TransformPosition(CS); };

		const FLinearColor Yellow = SRGB(255, 226, 74, 0.92f);
		const FLinearColor Orange = SRGB(255, 146, 43, 0.92f);
		const FLinearColor Red = SRGB(240, 68, 56, 0.94f);
		const FLinearColor Blue = SRGB(46, 144, 250, 0.94f);

		auto Add = [&](ESoftRigControlId Id, const FVector& Center, const FQuat& Ori, const FVector& Anchor, const FLinearColor& Color, double WorldRad)
		{
			FSoftRigControlVisual V;
			V.Id = Id;
			V.Center = Center;
			V.Orientation = Ori;
			V.AnchorBone = Anchor;
			V.Color = Color;
			V.bCanTranslate = ControlSupportsTranslate(Id);
			V.bCanRotate = ControlSupportsRotate(Id);
			V.CodeName = ControlCodeName(Id);
			V.DisplayName = ControlDisplayName(Id);
			FVector2D Edge2D;
			if (View.ProjectWorldToScreen(Center, V.ScreenPos, &V.Depth))
			{
				V.bValid = true;
				if (View.ProjectWorldToScreen(Center + View.Right * WorldRad, Edge2D))
				{
					V.ScreenRadius = FMath::Clamp(FVector2D::Distance(V.ScreenPos, Edge2D), 9.0 * View.DpiScale, 42.0 * View.DpiScale);
				}
				else
				{
					V.ScreenRadius = 14.0 * View.DpiScale;
				}
			}
			OutControls.Add(V);
		};

		const FVector WorldFront = CompX.TransformVectorNoScale(Rig.Front).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		const FQuat BodyBasis = FRotationMatrix::MakeFromXZ(WorldFront, FVector::UpVector).ToQuat();

		// Build skeleton-agnostic orthonormal frame whose X axis is the true anatomical limb direction (works for Hero16 & MetaHuman!)
		auto LimbBasis = [&](const FVector& From, const FVector& To) -> FQuat
		{
			const FVector Dir = (To - From).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			return FRotationMatrix::MakeFromXZ(Dir, WorldFront).ToQuat();
		};

		// Root at feet on ground plane
		const FVector RootPos = CompX.TransformPosition(Rig.RootOffset + FVector(0, 0, 0.6));
		Add(ESoftRigControlId::Root, RootPos, BodyBasis, RootPos, Yellow, 28.0);

		// Pelvis
		if (Rig.PelvisBone >= 0)
		{
			const FTransform T = BoneWorld(Rig.PelvisBone);
			Add(ESoftRigControlId::Pelvis, T.GetLocation(), BodyBasis, T.GetLocation(), Orange, 16.0);
		}
		// SpineLower / SpineUpper — always use true torso vertical tangent so boxes wrap horizontally on EVERY skeleton!
		if (!Rig.SpineLower.IsEmpty())
		{
			const FTransform T = BoneWorld(Rig.SpineLower[0]);
			const FVector TopPos = !Rig.SpineUpper.IsEmpty() ? BoneWorld(Rig.SpineUpper[0]).GetLocation() : (T.GetLocation() + FVector(0, 0, 20.0));
			const FVector TorsoUp = (TopPos - T.GetLocation()).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			const FQuat SpineQ = FRotationMatrix::MakeFromZX(TorsoUp, WorldFront).ToQuat();
			Add(ESoftRigControlId::SpineLower, T.GetLocation(), SpineQ, T.GetLocation(), Orange, 13.0);
		}
		if (!Rig.SpineUpper.IsEmpty())
		{
			const FTransform T = BoneWorld(Rig.SpineUpper.Last());
			const FVector BotPos = !Rig.SpineLower.IsEmpty() ? BoneWorld(Rig.SpineLower[0]).GetLocation() : (T.GetLocation() - FVector(0, 0, 20.0));
			const FVector TorsoUp = (T.GetLocation() - BotPos).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			const FQuat SpineQ = FRotationMatrix::MakeFromZX(TorsoUp, WorldFront).ToQuat();
			Add(ESoftRigControlId::SpineUpper, T.GetLocation(), SpineQ, T.GetLocation(), Yellow, 14.0);
		}
		// Neck & Head
		if (!Rig.NeckBones.IsEmpty())
		{
			const FTransform T = BoneWorld(Rig.NeckBones[0]);
			Add(ESoftRigControlId::Neck, T.GetLocation(), BodyBasis, T.GetLocation(), Yellow, 7.0);
		}
		if (Rig.HeadBone >= 0)
		{
			const FTransform T = BoneWorld(Rig.HeadBone);
			Add(ESoftRigControlId::Head, T.GetLocation() + FVector(0, 0, 17.0), BodyBasis, T.GetLocation(), Yellow, 9.5);
		}

		// Arms L/R — limb rings always perpendicular to true bone vector (Hero16 Y-axis & MetaHuman X-axis unified!)
		for (int S = 0; S < 2; ++S)
		{
			const auto& A = Rig.Arm[S];
			const FLinearColor C = S ? Blue : Red;
			if (A.Clav >= 0)
			{
				const FTransform T = BoneWorld(A.Clav);
				const FVector UpPos = T.GetLocation() + FVector(0, 0, 6.5) + CompX.TransformVectorNoScale(Rig.Right) * (S ? 4.0 : -4.0);
				Add(S ? ESoftRigControlId::ClavicleR : ESoftRigControlId::ClavicleL, UpPos, BodyBasis, T.GetLocation(), C, 6.0);
			}
			if (A.Upper >= 0 && A.Lower >= 0)
			{
				const FTransform TU = BoneWorld(A.Upper);
				const FTransform TL = BoneWorld(A.Lower);
				const FQuat UpperQ = LimbBasis(TU.GetLocation(), TL.GetLocation());
				const FVector MidU = FMath::Lerp(TU.GetLocation(), TL.GetLocation(), 0.14);
				Add(S ? ESoftRigControlId::ShoulderR : ESoftRigControlId::ShoulderL, MidU, UpperQ, TU.GetLocation(), C, 6.5);

				const FTransform TH = BoneWorld(A.Hand);
				const FQuat LowerQ = LimbBasis(TL.GetLocation(), TH.GetLocation());
				const FVector PoleW = A.Enabled ? ToWorld(A.Pole) : (TL.GetLocation() + CompX.TransformVectorNoScale(-Rig.Front * 12.0 + Rig.Right * (S ? 6.0 : -6.0)));
				Add(S ? ESoftRigControlId::ElbowR : ESoftRigControlId::ElbowL, PoleW, LowerQ, TL.GetLocation(), C, 5.5);

				const FVector HandW = A.Enabled ? ToWorld(A.Target) : TH.GetLocation();
				Add(S ? ESoftRigControlId::HandR : ESoftRigControlId::HandL, HandW, LowerQ, TH.GetLocation(), C, 5.0);

				// 15 individual 3D finger phalanx joint rings per hand (5 fingers x 3 joints = 30 total, exact Image #1 ControlRig style!)
				const int32 BaseFingerId = int32(ESoftRigControlId::Thumb01L) + S * 15;
				for (int F = 0; F < 5; ++F)
				{
					for (int J = 0; J < 3; ++J)
					{
						const int B = A.Digit[F][J];
						if (!BoneCS.IsValidIndex(B)) continue;
						const FVector JPos = BoneWorld(B).GetLocation();
						FVector NextPos;
						if (J < 2 && BoneCS.IsValidIndex(A.Digit[F][J + 1]))
						{
							NextPos = BoneWorld(A.Digit[F][J + 1]).GetLocation();
						}
						else if (J > 0 && BoneCS.IsValidIndex(A.Digit[F][J - 1]))
						{
							NextPos = JPos + (JPos - BoneWorld(A.Digit[F][J - 1]).GetLocation());
						}
						else
						{
							NextPos = JPos + WorldFront * 2.0;
						}
						const FQuat PhalanxQ = LimbBasis(JPos, NextPos);
						const FVector RingCenter = FMath::Lerp(JPos, NextPos, 0.12);
						const double RingRad = (J == 0) ? 0.95 : (J == 1) ? 0.80 : 0.65;
						const ESoftRigControlId FId = ESoftRigControlId(BaseFingerId + F * 3 + J);
						Add(FId, RingCenter, PhalanxQ, JPos, C, RingRad);
						// Finger rings stay crisp and compact when zoomed out (no oversized blobs!)
						if (!OutControls.IsEmpty() && OutControls.Last().Id == FId)
						{
							FVector2D EdgeF;
							if (View.ProjectWorldToScreen(RingCenter + View.Right * RingRad, EdgeF))
							{
								OutControls.Last().ScreenRadius = FMath::Clamp(FVector2D::Distance(OutControls.Last().ScreenPos, EdgeF), 2.5 * View.DpiScale, 26.0 * View.DpiScale);
							}
						}
					}
				}
			}
		}

		// Legs L/R
		for (int S = 0; S < 2; ++S)
		{
			const auto& L = Rig.Leg[S];
			const FLinearColor C = S ? Blue : Red;
			if (L.Thigh < 0 || L.Calf < 0 || L.Foot < 0) continue;
			const FTransform TC = BoneWorld(L.Calf);
			const FTransform TF = BoneWorld(L.Foot);
			const FVector KneePoleW = L.Enabled ? ToWorld(L.Pole) : (TC.GetLocation() + CompX.TransformVectorNoScale(Rig.Front * 24.0));
			Add(S ? ESoftRigControlId::KneeR : ESoftRigControlId::KneeL, KneePoleW, BodyBasis, TC.GetLocation(), C, 4.2);
			const FVector FootW = L.Enabled ? ToWorld(L.Target) : TF.GetLocation();
			Add(S ? ESoftRigControlId::FootR : ESoftRigControlId::FootL, FootW, BodyBasis, TF.GetLocation(), C, 8.5);
		}
	}

	ESoftRigControlId HitTestRigControls(const TArray<FSoftRigControlVisual>& Controls, FVector2D Pixel)
	{
		ESoftRigControlId Best = ESoftRigControlId::Count;
		double BestScore = MAX_dbl;
		for (const auto& C : Controls)
		{
			if (!C.bValid) continue;
			int32 S, F, J;
			const bool bFinger = SoftContact::DecodeFingerControl(C.Id, S, F, J);
			const double Dist = FVector2D::Distance(Pixel, C.ScreenPos);
			const double HitR = bFinger ? FMath::Max(7.0, C.ScreenRadius * 1.25) : FMath::Max(14.0, C.ScreenRadius * 1.15);
			if (Dist <= HitR)
			{
				// Prioritize smaller/precise controls (finger phalanges when zoomed in, hands/knees/elbows over Root)
				const double Penalty = (C.Id == ESoftRigControlId::Root) ? 20.0 : (bFinger && C.ScreenRadius < 5.0) ? 8.0 : 0.0;
				const double Score = Dist + Penalty;
				if (Score < BestScore)
				{
					BestScore = Score;
					Best = C.Id;
				}
			}
		}
		return Best;
	}

	void DrawRigControls(AHUD* HUD, UCanvas* Canvas, const FSoftViewProjection& View, const TArray<FSoftRigControlVisual>& Controls,
		ESoftRigControlId Selected, ESoftRigControlId Hovered, bool bRigFocus)
	{
		if (!HUD || !Canvas || !View.bValid) return;
		const float Dpi = View.DpiScale;
		const FLinearColor Mint = SRGB(10, 132, 255, 1.f); // macOS System Blue selected controller highlight
		const FLinearColor HoverGlow = SRGB(255, 240, 150, 1.f);

		for (const auto& C : Controls)
		{
			if (!C.bValid) continue;
			const bool bSel = bRigFocus && C.Id == Selected;
			const bool bHot = C.Id == Hovered;
			FLinearColor Col = bSel ? Mint : bHot ? HoverGlow : C.Color;
			const float Thick = (bSel ? 2.8f : bHot ? 2.4f : 1.75f) * Dpi;

			const FVector X = C.Orientation.GetAxisX();
			const FVector Y = C.Orientation.GetAxisY();
			const FVector Z = C.Orientation.GetAxisZ();

			switch (C.Id)
			{
			case ESoftRigControlId::Root:
			{
				// Large yellow floor hexagon + inner square + forward chevron (exact Image #4!)
				DrawWorldPolygon(HUD, View, C.Center, X, Y, 44.0, 44.0, 6, 0.0, Col, Thick);
				DrawWorldPolygon(HUD, View, C.Center, X, Y, 26.0, 26.0, 4, PI * 0.25, Col, Thick * 0.85f);
				TArray<FVector> Arrow = {
					C.Center + Y * -12.0 + X * 8.0,
					C.Center + X * 22.0,
					C.Center + Y * 12.0 + X * 8.0
				};
				DrawWorldLoop(HUD, View, Arrow, Col, Thick * 0.9f, false);
				break;
			}
			case ESoftRigControlId::Pelvis:
			{
				// Orange outer hexagon + yellow horizontal ring (Image #4!)
				DrawWorldPolygon(HUD, View, C.Center, X, Y, 21.0, 22.0, 6, 0.0, Col, Thick);
				DrawWorldRing(HUD, View, C.Center - FVector(0, 0, 5.5), X, Y, 19.5, bSel ? Mint : SRGB(255, 220, 70, 0.88f), Thick * 0.9f, 32);
				break;
			}
			case ESoftRigControlId::SpineLower:
			case ESoftRigControlId::SpineUpper:
			{
				// SpineQ has X=Front, Y=Right, Z=TorsoUp -> horizontal 3D rounded box wrapping around waist/chest!
				const double R = (C.Id == ESoftRigControlId::SpineUpper) ? 14.5 : 13.5;
				DrawWorldPolygon(HUD, View, C.Center, X, Y, R * 0.85, R * 1.15, 4, PI * 0.25, Col, Thick);
				break;
			}
			case ESoftRigControlId::Neck:
			{
				DrawWorldRing(HUD, View, C.Center, X, Y, 7.6, Col, Thick, 28);
				DrawWorldRing(HUD, View, C.Center + FVector(0, 0, 2.2), X, Y, 7.2, Col, Thick * 0.75f, 28);
				break;
			}
			case ESoftRigControlId::Head:
			{
				DrawWorldRing(HUD, View, C.Center, X, Y, 10.5, Col, Thick, 32);
				break;
			}
			case ESoftRigControlId::ClavicleL:
			case ESoftRigControlId::ClavicleR:
			{
				const double S = (C.Id == ESoftRigControlId::ClavicleR) ? 1.0 : -1.0;
				const FVector Out = (C.Center - C.AnchorBone).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
				const FVector Side = FVector::CrossProduct(FVector::UpVector, View.Forward).GetSafeNormal();
				(void)Out; (void)Side;
				TArray<FVector> Arc = {
					C.Center - Y * (5.0 * S),
					C.Center + FVector(0, 0, 2.0),
					C.Center + Y * (6.0 * S)
				};
				DrawWorldLoop(HUD, View, Arc, Col, Thick * 1.1f, false);
				DrawFilledCircle2D(Canvas, C.ScreenPos, (bSel ? 5.5 : 4.0) * Dpi, Col, 14);
				break;
			}
			case ESoftRigControlId::ShoulderL:
			case ESoftRigControlId::ShoulderR:
			{
				DrawWorldRing(HUD, View, C.Center, Y, Z, 7.5, Col, Thick, 26);
				break;
			}
			case ESoftRigControlId::ElbowL:
			case ESoftRigControlId::ElbowR:
			{
				// Ring around elbow bone + dashed pole line + pole handle dot
				DrawWorldRing(HUD, View, C.AnchorBone, Y, Z, 6.2, Col, Thick * 0.85f, 24);
				DrawWorldDashedLine(HUD, View, C.AnchorBone, C.Center, FLinearColor(Col.R, Col.G, Col.B, 0.55f), 1.3f * Dpi, 6.f);
				DrawFilledCircle2D(Canvas, C.ScreenPos, (bSel ? 6.5 : 4.8) * Dpi, Col, 16);
				break;
			}
			case ESoftRigControlId::HandL:
			case ESoftRigControlId::HandR:
			{
				// Wrist ring + center crosshair when selected (Image #4 & #5!)
				DrawWorldRing(HUD, View, C.Center, Y, Z, 5.2, Col, Thick, 28);
				if (bSel)
				{
					DrawWorldRing(HUD, View, C.Center, Y, Z, 6.6, SRGB(255, 255, 255, 0.75f), 1.3f * Dpi, 28);
				}
				break;
			}
			case ESoftRigControlId::KneeL:
			case ESoftRigControlId::KneeR:
			{
				// Solid red/blue knee pole ball + clean guide line to knee (exact Image #4!)
				DrawWorldDashedLine(HUD, View, C.AnchorBone, C.Center, FLinearColor(Col.R, Col.G, Col.B, 0.65f), 1.4f * Dpi, 5.f);
				DrawFilledCircle2D(Canvas, C.ScreenPos, (bSel ? 8.0 : 6.2) * Dpi, Col, 18);
				if (bSel || bHot)
				{
					DrawWorldRing(HUD, View, C.Center, View.Right, View.Up, WorldLengthForPixels(View, C.Center, 10.0), SRGB(243, 245, 247, 0.95f), 1.5f * Dpi, 20);
				}
				break;
			}
			case ESoftRigControlId::FootL:
			case ESoftRigControlId::FootR:
			{
				// 3D wire box around foot + ankle ring (exact Image #4!)
				DrawWorldBox(HUD, View, C.Center + X * 4.5 - FVector(0, 0, 3.0), X, Y, Z, FVector(11.0, 5.2, 4.5), Col, Thick * 0.85f);
				DrawWorldRing(HUD, View, C.Center + FVector(0, 0, 2.0), X, Y, 6.8, Col, Thick, 24);
				break;
			}
			default:
			{
				int32 FSide = 0, FFinger = 0, FJoint = 0;
				if (SoftContact::DecodeFingerControl(C.Id, FSide, FFinger, FJoint))
				{
					// Individual 3D perpendicular finger phalanx ring (Red Left / Blue Right, exact Image #1 style!)
					const double RingR = (FJoint == 0) ? 0.95 : (FJoint == 1) ? 0.80 : 0.65;
					const float FThick = (bSel ? 2.4f : bHot ? 2.1f : (C.ScreenRadius < 5.0 ? 1.25f : 1.50f)) * Dpi;
					DrawWorldRing(HUD, View, C.Center, Y, Z, RingR, Col, FThick, C.ScreenRadius < 5.0 ? 12 : 20);
					if (bSel)
					{
						DrawWorldRing(HUD, View, C.Center, Y, Z, RingR * 1.25, SRGB(255, 255, 255, 0.85f), 1.2f * Dpi, 20);
					}
				}
				break;
			}
			}

			if (bHot && !bSel)
			{
				DrawPillTag(HUD, Canvas, C.ScreenPos + FVector2D(0.0, -24.0 * Dpi),
					FString::Printf(TEXT("%s  %s"), *C.CodeName, *C.DisplayName), Col, Dpi);
			}
		}
	}
}
