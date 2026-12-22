#pragma once
#include "CoreMinimal.h"
#include "SoftContactTypes.h"

class APlayerController;
class AHUD;
class UCanvas;
class USkeletalMeshComponent;
struct FSoftPose;

struct FSoftViewProjection
{
	bool bValid = false;
	FIntRect ViewRect = FIntRect(0, 0, 1, 1);
	FVector ViewOrigin = FVector::ZeroVector;
	FVector Forward = FVector::ForwardVector;
	FVector Right = FVector::RightVector;
	FVector Up = FVector::UpVector;
	FMatrix ViewProj = FMatrix::Identity;
	FMatrix InvViewProj = FMatrix::Identity;
	double M00 = 1.0;
	double M11 = 1.0;
	float DpiScale = 1.0f;

	bool Capture(APlayerController* PC);
	bool BuildPointerRay(FVector2D Pixel, FVector& OutOrigin, FVector& OutDir) const;
	bool ProjectWorldToScreen(const FVector& WorldPos, FVector2D& OutPixel, double* OutDepth = nullptr) const;
	double CmPerPixelAtDepth(double DepthCm, bool bVertical = false) const;
	static bool IntersectPlane(const FVector& RayOrigin, const FVector& RayDir, const FVector& PlanePoint, const FVector& PlaneNormal, FVector& OutHit);
};

enum class ESoftGizmoPart : uint8
{
	None = 0,
	Center,
	AxisX,
	AxisY,
	AxisZ,
	NormalN,
	PlaneXY,
	PlaneYZ,
	PlaneXZ,
	RotX,
	RotY,
	RotZ,
	RotScreen
};

struct FSoftGizmoRenderInfo
{
	bool bVisible = false;
	bool bAllowTranslate = true;
	bool bAllowRotate = true;
	bool bHasContactNormal = false;
	ESoftGizmoMode Mode = ESoftGizmoMode::Translate;
	FVector Origin = FVector::ZeroVector;
	FVector AxisX = FVector::ForwardVector;
	FVector AxisY = FVector::RightVector;
	FVector AxisZ = FVector::UpVector;
	FVector ContactNormal = FVector::ForwardVector;
	ESoftGizmoPart Hovered = ESoftGizmoPart::None;
	ESoftGizmoPart Active = ESoftGizmoPart::None;
	double DragAngleRad = 0.0;
	FVector DragStartDir = FVector::ForwardVector;
	FString DragBadge;
	FString SelectedLabel;
	// Optional limit ghost feedback
	bool bShowGhost = false;
	FVector GhostOrigin = FVector::ZeroVector;
	bool bAtLimit = false;
};

struct FSoftRigControlVisual
{
	ESoftRigControlId Id = ESoftRigControlId::Root;
	FVector Center = FVector::ZeroVector;
	FQuat Orientation = FQuat::Identity;
	FVector AnchorBone = FVector::ZeroVector;
	FVector2D ScreenPos = FVector2D::ZeroVector;
	double ScreenRadius = 14.0;
	double Depth = 0.0;
	bool bValid = false;
	bool bCanTranslate = false;
	bool bCanRotate = false;
	FLinearColor Color = FLinearColor::White;
	FString CodeName;
	FString DisplayName;
};

namespace SoftViewport3D
{
	// Compute screen-constant world length for a logical pixel length at WorldPos
	double WorldLengthForPixels(const FSoftViewProjection& View, const FVector& WorldPos, double LogicalPixels);

	// Hit-test Translate or Rotate 3D Gizmo in screen pixel coordinates
	ESoftGizmoPart HitTestGizmo(const FSoftViewProjection& View, const FSoftGizmoRenderInfo& Gizmo, FVector2D Pixel);

	// Draw Translate (Image #5) or Rotate (Image #6) 3D Gizmo on Canvas
	void DrawGizmo(AHUD* HUD, UCanvas* Canvas, const FSoftViewProjection& View, const FSoftGizmoRenderInfo& Gizmo);

	// Build 18 full-body ControlRig control transforms/colors from posed SkeletalMesh + FSoftPose
	void BuildRigVisuals(USkeletalMeshComponent* Hero, const FSoftPose& Rig, const FSoftViewProjection& View, TArray<FSoftRigControlVisual>& OutControls);

	// Hit-test 18 full-body ControlRig controllers
	ESoftRigControlId HitTestRigControls(const TArray<FSoftRigControlVisual>& Controls, FVector2D Pixel);

	// Draw Image #4-style full-body ControlRig shapes on Canvas
	void DrawRigControls(AHUD* HUD, UCanvas* Canvas, const FSoftViewProjection& View, const TArray<FSoftRigControlVisual>& Controls,
		ESoftRigControlId Selected, ESoftRigControlId Hovered, bool bRigFocus);

	// Utility axis-drag projection along unit world axis passing through Anchor
	bool ProjectRayOntoAxis(const FVector& RayOrigin, const FVector& RayDir, const FVector& Anchor, const FVector& UnitAxis, double& OutS);

	// Metadata helpers for the 18 full-body controllers
	const TCHAR* ControlCodeName(ESoftRigControlId Id);
	const TCHAR* ControlDisplayName(ESoftRigControlId Id);
	bool ControlSupportsTranslate(ESoftRigControlId Id);
	bool ControlSupportsRotate(ESoftRigControlId Id);
}
