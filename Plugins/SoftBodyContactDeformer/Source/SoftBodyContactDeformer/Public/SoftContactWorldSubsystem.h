#pragma once
#include "Subsystems/WorldSubsystem.h"
#include "SoftContactWorldSubsystem.generated.h"

class USoftContactColliderComponent;

UCLASS()
class SOFTBODYCONTACTDEFORMER_API USoftContactWorldSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	void RegisterCollider(USoftContactColliderComponent* Collider);
	void UnregisterCollider(USoftContactColliderComponent* Collider);
	void GetActiveColliders(TArray<USoftContactColliderComponent*>& Out) const;
private:
	TArray<TWeakObjectPtr<USoftContactColliderComponent>> Colliders;
};
