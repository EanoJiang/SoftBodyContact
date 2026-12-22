#include "SoftContactDemoHUD.h"
#include "SSoftContactWorkbench.h"
#include "SoftContactViewportInput.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "RHI.h"

void ASoftContactDemoHUD::BeginPlay()
{
	Super::BeginPlay();
	EnsureWorkbenchMounted();
}

void ASoftContactDemoHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnmountWorkbench();
	Super::EndPlay(EndPlayReason);
}

void ASoftContactDemoHUD::EnsureWorkbenchMounted()
{
	if (Workbench.IsValid()) return;
	if (GUsingNullRHI || !FSlateApplication::IsInitialized()) return;
	UWorld* World = GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer) return;

	const bool bNoUI = FParse::Param(FCommandLine::Get(), TEXT("SoftNoUI"));
	const bool bShowUI = FParse::Param(FCommandLine::Get(), TEXT("SoftShowUI"));
	const bool bLegacyQA = FParse::Param(FCommandLine::Get(), TEXT("SoftContactQA"));
	const bool bWave8QA = FParse::Param(FCommandLine::Get(), TEXT("SoftWave8QA"));
	if (bNoUI || (bLegacyQA && !bShowUI) || (bWave8QA && !bShowUI)) return;

	if (!BoundStage.IsValid())
	{
		for (TActorIterator<ASoftContactDemoStage> It(World); It; ++It)
		{
			BoundStage = *It;
			break;
		}
	}
	if (!BoundStage.IsValid()) return;

	UGameViewportClient* GVC = World->GetGameViewport();
	if (!GVC) return;

	Workbench = SNew(SSoftContactWorkbench).Stage(BoundStage);
	GVC->AddViewportWidgetContent(Workbench.ToSharedRef(), 10);
}

void ASoftContactDemoHUD::UnmountWorkbench()
{
	if (!Workbench.IsValid()) return;
	if (UWorld* World = GetWorld())
	{
		if (UGameViewportClient* GVC = World->GetGameViewport())
		{
			GVC->RemoveViewportWidgetContent(Workbench.ToSharedRef());
		}
	}
	Workbench.Reset();
}

bool ASoftContactDemoHUD::Pointer(ASoftContactDemoStage&, FVector2D, bool, bool)
{
	// Slate SSoftContactWorkbench owns all UI pointer hits; return false for legacy polling compatibility.
	return false;
}

void ASoftContactDemoHUD::DrawHUD()
{
	Super::DrawHUD();
	EnsureWorkbenchMounted();

	const bool bNoUI = FParse::Param(FCommandLine::Get(), TEXT("SoftNoUI"));
	const bool bShowUI = FParse::Param(FCommandLine::Get(), TEXT("SoftShowUI"));
	const bool bLegacyQA = FParse::Param(FCommandLine::Get(), TEXT("SoftContactQA"));
	if (bNoUI || (bLegacyQA && !bShowUI)) return;

	UWorld* World = GetWorld();
	if (!World || !Canvas || !PlayerOwner) return;

	if (!BoundStage.IsValid())
	{
		for (TActorIterator<ASoftContactDemoStage> It(World); It; ++It)
		{
			BoundStage = *It;
			break;
		}
	}
	ASoftContactDemoStage* Stage = BoundStage.Get();
	if (!Stage || Stage->IsPurePreview()) return;

	FSoftViewProjection View;
	if (!View.Capture(PlayerOwner)) return;
	Stage->UpdateCachedView(View);

	// 1. Draw always-visible full-body ControlRig controllers (when toggled ON and in Pose Mode)
	if (Stage->AreHandlesVisible() && Stage->IsPoseMode())
	{
		Stage->RebuildRigVisuals(View);
		SoftViewport3D::DrawRigControls(this, Canvas, View, Stage->GetRigVisuals(),
			Stage->GetSelectedControl(), Stage->GetHoveredControl(), Stage->IsRigFocused());
	}

	// 2. Draw complete 3D Translate (W) or 3D Rotate (E) Gizmo for selected ControlRig controller OR Sphere/Cube/Capsule
	FSoftGizmoRenderInfo Gizmo;
	if (Stage->BuildActiveGizmoInfo(Gizmo))
	{
		SoftViewport3D::DrawGizmo(this, Canvas, View, Gizmo);
	}
}
