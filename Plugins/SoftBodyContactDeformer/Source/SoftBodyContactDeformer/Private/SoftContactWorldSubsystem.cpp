#include "SoftContactWorldSubsystem.h"
#include "SoftContactColliderComponent.h"

void USoftContactWorldSubsystem::RegisterCollider(USoftContactColliderComponent* Collider)
{
	Colliders.AddUnique(Collider);
}

void USoftContactWorldSubsystem::UnregisterCollider(USoftContactColliderComponent* Collider)
{
	Colliders.Remove(Collider);
}

void USoftContactWorldSubsystem::GetActiveColliders(TArray<USoftContactColliderComponent*>& Out) const
{
	Out.Reset();
	for (auto Weak : Colliders)
		if (auto* C = Weak.Get(); C && C->bActive && C->IsRegistered()) Out.Add(C);
}
