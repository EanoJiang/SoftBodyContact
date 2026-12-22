#pragma once
#include "GameFramework/HUD.h"
#include "SoftContactDemoStage.h"
#include "SoftContactDemoHUD.generated.h"

class SSoftContactWorkbench;

UCLASS()
class SOFTBODYCONTACTDEFORMER_API ASoftContactDemoHUD : public AHUD
{
	GENERATED_BODY()
public:
	void BeginPlay() override;
	void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	void DrawHUD() override;

	// Legacy helper kept for existing SoftUxTest compatibility
	bool Pointer(ASoftContactDemoStage& Stage, FVector2D Pixel, bool Pressed, bool Held);
	bool HasMountedWorkbench() const { return Workbench.IsValid(); }

private:
	void EnsureWorkbenchMounted();
	void UnmountWorkbench();

	TSharedPtr<SSoftContactWorkbench> Workbench;
	TWeakObjectPtr<ASoftContactDemoStage> BoundStage;
};
