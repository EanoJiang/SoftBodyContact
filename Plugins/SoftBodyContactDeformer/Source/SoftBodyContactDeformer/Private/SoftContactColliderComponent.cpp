#include "SoftContactColliderComponent.h"
#include "SoftContactWorldSubsystem.h"
#include "Engine/World.h"

void USoftContactColliderComponent::OnRegister()
{
	Super::OnRegister();
	if (bAutoRegisterCollider && GetWorld())
		if (auto* System = GetWorld()->GetSubsystem<USoftContactWorldSubsystem>()) System->RegisterCollider(this);
}

void USoftContactColliderComponent::OnUnregister()
{
	if (GetWorld())
		if (auto* System = GetWorld()->GetSubsystem<USoftContactWorldSubsystem>()) System->UnregisterCollider(this);
	Super::OnUnregister();
}
