#pragma once
#include "Components/SceneComponent.h"
#include "SoftContactTypes.h"
#include "SoftContactColliderComponent.generated.h"

UCLASS(ClassGroup=(Deformation), meta=(BlueprintSpawnableComponent))
class SOFTBODYCONTACTDEFORMER_API USoftContactColliderComponent : public USceneComponent
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	ESoftContactShape Shape = ESoftContactShape::Sphere;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float Radius = 5.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	FVector BoxHalfExtents = FVector(5);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float CapsuleHalfHeight = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float BevelRadius = .25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float Strength = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float SoftBandCm = 2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	bool bActive = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact", meta=(DisplayName="Auto Register"))
	bool bAutoRegisterCollider = true;
protected:
	void OnRegister() override;
	void OnUnregister() override;
};
