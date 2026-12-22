#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SoftContactTypes.h"
#include "SoftContactPoseAnimInstance.h"
#include "SoftContactDemoStage.generated.h"

struct FSoftStageUIState;
struct FSoftViewProjection;
struct FSoftGizmoRenderInfo;
struct FSoftRigControlVisual;
struct FSoftWorkbenchSnapshot;

UCLASS()
class SOFTBODYCONTACTDEFORMER_API ASoftContactDemoGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	ASoftContactDemoGameMode();
};

UCLASS()
class SOFTBODYCONTACTDEFORMER_API ASoftContactDemoStage : public AActor
{
	GENERATED_BODY()
public:
	ASoftContactDemoStage();
	~ASoftContactDemoStage();
	void OnConstruction(const FTransform& Transform) override;
	void BeginPlay() override;
	void Tick(float Dt) override;

	FString Readout() const;
	bool IsMetaHuman() const { return Meta; }
	enum class ESlider { None, Depth, Angle, Speed, Timeline, RigFirst, RigLast = 14 };

	bool IsSelected(FKey Key) const;
	void Command(FKey Key);
	void Slide(ESlider Id, float Fraction);
	float Fraction(ESlider Id) const;
	bool ShowPanel() const { return Panel; }
	bool IsPurePreview() const { return bPurePreview; }
	bool IsBlurEnabled() const { return bUseBackgroundBlur; }
	bool IsPoseMode() const { return Animator != nullptr; }
	bool IsAnimationMode() const { return AnimationSet && Animator == nullptr; }
	bool IsRigFocused() const { return bHasSelection && RigFocus; }
	bool HasSelection() const { return bHasSelection; }
	void ClearSelection();
	bool AreHandlesVisible() const { return Handles; }
	bool IsBallCapsule() const { return BallSlotShape == ESoftContactShape::Capsule; }
	bool IsTextEditing() const { return bTextEditing; }
	void SetTextEditing(bool bEditing) { bTextEditing = bEditing; }

	int32 VisibilityMode() const { return View; }
	int32 ToolMode() const { return Mode; }
	int32 SelectedTool() const { return Active; }
	void SelectTool(int32 Index);
	void SetToolVisibility(int32 NewView);
	void ToggleBallCapsule();
	void ToggleRigHandles();
	void ToggleBlur() { bUseBackgroundBlur = !bUseBackgroundBlur; }
	void TogglePurePreview();
	void FocusSelection();

	// Gizmo & selection API
	ESoftGizmoMode GetGizmoMode() const { return GizmoMode; }
	void SetGizmoMode(ESoftGizmoMode NewMode) { GizmoMode = NewMode; }
	ESoftGizmoSpace GetGizmoSpace() const { return GizmoSpace; }
	void ToggleGizmoSpace() { GizmoSpace = (GizmoSpace == ESoftGizmoSpace::Local) ? ESoftGizmoSpace::World : ESoftGizmoSpace::Local; }
	ESoftRigControlId GetSelectedControl() const { return SelectedCtrl; }
	ESoftRigControlId GetHoveredControl() const { return HoveredCtrl; }
	void SelectRigControl(ESoftRigControlId Id);
	void ExecuteRigAction(int32 Id) { RigAction(Id); }
	int32 ActiveGesture() const;
	FString SelectedObjectLabel() const;

	// Numeric & slider accessors for Slate inspector
	float GetSensitivity() const { return DragSensitivity; }
	void SetSensitivity(float V) { DragSensitivity = FMath::Clamp(V, 0.5f, 3.0f); }
	float GetActiveToolDepthMM() const;
	void SetActiveToolDepthMM(float DepthMM);
	float GetActiveToolEulerAxis(int32 AxisIdx) const; // 0=Pitch, 1=Roll, 2=Yaw
	void SetActiveToolEulerAxis(int32 AxisIdx, float Degrees);
	float GetSelectedCtrlRotAxis(int32 AxisIdx) const; // 0=Pitch, 1=Yaw, 2=Roll
	void SetSelectedCtrlRotAxis(int32 AxisIdx, float Degrees);
	float GetFingerCurlPct(int32 FingerIdx) const; // 0=Index..3=Pinky, 4=Thumb
	void SetFingerCurlPct(int32 FingerIdx, float Pct);

	// Anti-penetration limit settings & live gauge readouts
	const FSoftLimitSettings& GetLimitSettings() const { return LimitSettings; }
	void ToggleLimitExternal() { LimitSettings.bLimitExternal = !LimitSettings.bLimitExternal; }
	void ToggleLimitSelf() { LimitSettings.bLimitSelf = !LimitSettings.bLimitSelf; }
	void ToggleStrictSurface() { LimitSettings.bStrictSurface = !LimitSettings.bStrictSurface; }
	void ToggleWristYield() { LimitSettings.bAllowWristYield = !LimitSettings.bAllowWristYield; }
	void SetExternalMaxMM(float V) { LimitSettings.ExternalMaxMM = FMath::Clamp(V, 0.f, 50.f); }
	void SetSelfMaxMM(float V) { LimitSettings.SelfMaxMM = FMath::Clamp(V, 0.f, 50.f); }
	void SetExternalSafeRatio(float V) { LimitSettings.ExternalSafeRatio = FMath::Clamp(V, 0.f, 1.f); }
	void SetSelfSafeRatio(float V) { LimitSettings.SelfSafeRatio = FMath::Clamp(V, 0.f, 1.f); }

	FString LimitPairLabel() const;
	FString LimitMetricLabel() const;
	FString LimitReasonLabel() const;
	float LimitRatio() const;
	bool IsAtContactLimit() const { return LastLimitResult.Reason == ESoftLimitReason::Limited || LastLimitResult.Reason == ESoftLimitReason::Reach; }
	FString ToastText() const { return ToastTimer > 0.f ? ToastMsg : FString(); }

	// Undo / Redo & A/B pose slots
	void BeginUndoGesture();
	void EndUndoGesture();
	void Undo();
	void Redo();
	bool CanUndo() const;
	bool CanRedo() const;
	void SavePoseSlot(int32 SlotIdx);
	void LoadPoseSlot(int32 SlotIdx);
	bool HasPoseSlot(int32 SlotIdx) const;

	// Unified Slate Scene Surface pointer handlers
	void HandleScenePointerDown(FVector2D Pixel, FKey Button, uint32 Modifiers);
	void HandleScenePointerMove(FVector2D Pixel, bool bLeftDown, bool bRightDown, bool bMidDown, uint32 Modifiers);
	void HandleScenePointerUp(FVector2D Pixel, FKey Button, uint32 Modifiers);
	void HandleSceneMouseWheel(FVector2D Pixel, float WheelDelta, uint32 Modifiers);
	void CancelActiveInteraction();

	// 3D Viewport overlay helpers called by HUD
	void UpdateCachedView(const FSoftViewProjection& InView);
	void RebuildRigVisuals(const FSoftViewProjection& InView);
	const TArray<FSoftRigControlVisual>& GetRigVisuals() const;
	bool BuildActiveGizmoInfo(FSoftGizmoRenderInfo& OutInfo) const;

	int32 LastFrame() const { return FrameCount; }

private:
	friend class ASoftContactDemoHUD;

	TSharedPtr<FSoftStageUIState> UIState;

	UPROPERTY() TObjectPtr<USoftContactPoseAnimInstance> Animator;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> ControlBalls;
	bool RigFocus = false, bHasSelection = true, Handles = true, RigTest = false;
	int Ctrl = 0, Gesture[2] = {-1, -1};
	ESoftRigControlId SelectedCtrl = ESoftRigControlId::HandL;
	ESoftRigControlId HoveredCtrl = ESoftRigControlId::Count;
	ESoftGizmoMode GizmoMode = ESoftGizmoMode::Translate;
	ESoftGizmoSpace GizmoSpace = ESoftGizmoSpace::Local;
	ESoftContactShape BallSlotShape = ESoftContactShape::Sphere;

	bool bTextEditing = false;
	bool bPurePreview = false;
	bool bUseBackgroundBlur = true;
	bool bInvertPan = false;
	bool bShiftWheelHintShown = false;
	FString ToastMsg;
	float ToastTimer = 0.f;

	// Saved camera reset framing
	FVector SavedResetCenter = FVector::ZeroVector;
	FRotator SavedResetOrbit = FRotator::ZeroRotator;
	float SavedResetDistance = 60.f;

	FSoftLimitSettings LimitSettings;
	FSoftLimitResult LastLimitResult;
	bool bShowLimitGhost = false;
	FVector LimitGhostWorld = FVector::ZeroVector;

	FVector HitCS{}, NormalCS{};
	int TipVertex = -1;
	bool RigPass = true;
	FVector LastTip{}, LastPit{};
	double LastPitMM = 0;

	void SetupSceneVisuals(bool bIsRuntime);
	void FixStudioLightPriorities();
	void RefreshBallVisualMesh();
	FSoftWorkbenchSnapshot CaptureSnapshot() const;
	void ApplySnapshot(const FSoftWorkbenchSnapshot& Snap);
	void ShowToast(const FString& Msg, float Seconds = 2.6f) { ToastMsg = Msg; ToastTimer = Seconds; }

	void EnsureHandProbes();
	void RigAction(int Id);
	void RigPreset(int Id);
	void RefreshRig();
	void RigCheck();
	void DragRig(double X, double Y, int Width, double DepthCm);
	FVector Handle(int I) const;
	FVector GetControlWorldOrigin(ESoftRigControlId Id) const;
	FQuat GetControlWorldRotation(ESoftRigControlId Id) const;
	void TranslateControlWorld(ESoftRigControlId Id, const FVector& DeltaWorld);
	void RotateControlWorld(ESoftRigControlId Id, const FVector& WorldAxis, double AngleRad);
	void ApplyToolDeltaWorld(int32 ToolIdx, const FVector& DeltaWorld);
	void ApplyToolRotationWorld(int32 ToolIdx, const FVector& WorldAxis, double AngleRad);
	void ApplyContactNormalPush(double DeltaCm);
	TArray<FVector3f> Skinned() const;
	float& RigValue(int I) const;
	static FVector2D Limits(int I);
	bool RigShot() const { return Capture.StartsWith(TEXT("W7_")); }
	bool Wave8QA = false;
	int32 Wave8ShotIdx = 0;
	int32 Wave8Wait = 0;
	FString Wave8OutputDir;
	FString Wave8Case;
	void TickWave8QA();
	void TickWave8Phase2QA();
	bool bWave8GpuPending = false;
	TArray<FVector3f> Wave8GpuPositions;
	void RequestWave8GpuCheck();

	UPROPERTY() TObjectPtr<class UDirectionalLightComponent> KeyLight;
	UPROPERTY() TObjectPtr<class UDirectionalLightComponent> FillLight;
	UPROPERTY() TObjectPtr<class UDirectionalLightComponent> RimLight;
	UPROPERTY() TObjectPtr<class USkyLightComponent> SkyLight;
	void FollowCamera();
	void MoveTool(double DX, double DY, double Dist, int32 ViewH);
	void Push(float Wheel, float Keys);
	void TestControls();
	bool UxTest = false, Panel = true, Orbiting = false, MouseValid = false;
	FVector2D LastMouse;
	float Depth[2] = {}, Angle = 0, DragSensitivity = 1.5f, Duration = 0;
	int32 FrameCount = 179;
	FString Capture;

	UPROPERTY() TObjectPtr<USkeletalMeshComponent> Hero;
	UPROPERTY() TObjectPtr<USkeletalMeshComponent> Face;
	UPROPERTY() TObjectPtr<class USoftContactBodyComponent> Body;
	UPROPERTY() TObjectPtr<class UCameraComponent> Camera;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Skin;
	UPROPERTY() TObjectPtr<UMaterialInterface> Cutout;
	UPROPERTY() TArray<TObjectPtr<class USoftContactColliderComponent>> Tools;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Shapes;
	UPROPERTY() TObjectPtr<UStaticMesh> MeshSphere;
	UPROPERTY() TObjectPtr<UStaticMesh> MeshRoundedBox;
	UPROPERTY() TObjectPtr<UStaticMesh> MeshCapsule;
	FVector Center, Front, Surface[2];
	FRotator Orbit;
	float Distance = 60;
	void Pose(int32 Part, bool Peak);
	bool Meta = false, Original = false;
	bool ArmCut = false, QA = false, Dragging = false, AnimationSet = false, Playing = false;
	int32 Scene = -1, Frames = 0, Mode = 1, Active = 0, Preset = 4;
	int32 View = 0;
	UPROPERTY() TObjectPtr<USkeletalMesh> High;
	UPROPERTY() TObjectPtr<USkeletalMesh> Low;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> ToolMaterials;
#if WITH_EDITOR
	bool Waiting = false;
	int32 WaitFrames = 0;
	TArray<FVector3f> Baseline, Normals;
	void ReadGPU(bool Reference);
	void Measure(const TArray<FVector3f>& Positions);
#endif
	void Configure(int32 Shot);
	void UpdateDisplay();
	void Control(float Dt);
	void Morph(FString Key, bool Enable);
};
