#pragma once
#include "CoreMinimal.h"
#include "SoftContactViewportInput.h"
#include "SoftContactEditHistory.h"
#include "SoftContactHandProbes.h"

class USkeletalMesh;

enum class ESoftViewportGesture : uint8
{
	None = 0,
	Pan,
	Orbit,
	Zoom,
	GizmoDrag,
	DirectDrag
};

struct FSoftStageUIState
{
	ESoftViewportGesture Gesture = ESoftViewportGesture::None;
	ESoftGizmoPart HoveredGizmo = ESoftGizmoPart::None;
	ESoftGizmoPart ActiveGizmo = ESoftGizmoPart::None;

	FSoftViewProjection CachedView;
	FSoftViewProjection DragStartView;
	FVector2D DragStartPixel = FVector2D::ZeroVector;
	FVector2D LastPixel = FVector2D::ZeroVector;
	FVector DragStartCenter = FVector::ZeroVector;
	FVector DragStartPlaneHit = FVector::ZeroVector;
	FVector DragOriginW = FVector::ZeroVector;
	FVector DragAxisW = FVector::UpVector;
	FVector DragPlaneNormalW = FVector::UpVector;
	FVector DragStartDirW = FVector::ForwardVector;
	FVector LastPlaneHitW = FVector::ZeroVector;
	double LastAxisS = 0.0;
	double DragAccumAngleRad = 0.0;
	double LastRingAngleRad = 0.0;
	double DragStartDist = 60.0;
	bool bMovedPastDeadzone = false;
	bool bBlankLmbDown = false;
	bool bPendingUndo = false;
	FString DragBadge;

	FSoftWorkbenchSnapshot DragBefore;
	FSoftWorkbenchSnapshot GestureBefore;
	TArray<FSoftRigControlVisual> RigVisuals;
	FSoftEditHistory History;

	// Auto-extracted 64-probe sets per hand (zero hardcoded vertex IDs, rebuilt on mesh/LOD change)
	TWeakObjectPtr<USkeletalMesh> ProbeMesh;
	FSoftHandProbeSet HandProbes[2];
	double LastConstraintMs = 0.0;
};
