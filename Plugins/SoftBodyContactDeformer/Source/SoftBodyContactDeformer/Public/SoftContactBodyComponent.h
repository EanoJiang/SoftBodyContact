#pragma once
#include "Components/ActorComponent.h"
#include "SoftContactTypes.h"
#include "SoftContactBodyComponent.generated.h"

class USoftContactColliderComponent;

UCLASS(ClassGroup=(Deformation), meta=(BlueprintSpawnableComponent))
class SOFTBODYCONTACTDEFORMER_API USoftContactBodyComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	USoftContactBodyComponent();
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	FSoftContactSolverSettings SolverSettings;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	bool bUseVertexColorMaterial = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	bool bAutoLoadHeroProfile = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	FString HeroProfileRelativePath = TEXT("Hero/Data/profile.bin");
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	TArray<FString> ExcludedMaterialSlotKeywords;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	TArray<TObjectPtr<USoftContactColliderComponent>> ManualColliders;
	USkeletalMeshComponent* TargetMesh() const;
	FSoftContactLodPtr GetCachedLodData(int32 LodIndex);
	float LastSkinMs=0,LastSolveMs=0,LastPeakDeltaMM=0;
    int32 LastSelfContactPairs=0,LastExternalHits=0;
    void CopyFrameSnapshot(FSoftContactSolverSettings& Settings, TArray<FSoftContactColliderDesc>& Out,TArray<FVector4f>& Delta) const;
	UFUNCTION(BlueprintCallable, Category="Soft Contact")
	void ForceSyncFrameSnapshot();
	void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick) override;
private:
	void RefreshSnapshot(float DeltaTime);
	TWeakObjectPtr<USkeletalMesh> Asset;
	TMap<int32,FSoftContactLodPtr> Cache;
	FString MaterialKey;
    TSharedPtr<class FSoftContactMeshSolver> Solver;
    FSoftContactLodPtr ActiveData;
    TArray<FVector4f> PreSolvedDeltas;
	TMap<TWeakObjectPtr<USoftContactColliderComponent>,FSoftContactColliderDesc> Previous;
	mutable FCriticalSection Lock;
	FSoftContactSolverSettings FrameSettings;
	TArray<FSoftContactColliderDesc> Frame;
};

