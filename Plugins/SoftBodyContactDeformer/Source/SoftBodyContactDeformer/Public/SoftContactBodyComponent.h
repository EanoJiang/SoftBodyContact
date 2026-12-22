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
	bool bStrictSurfaceValidation = true;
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

	// Pure, side-effect-free collider descriptor builder for candidate constraint validation
	static bool BuildDescCS(const USoftContactColliderComponent* Source, const FTransform& CandidateWorld,
		const FTransform& MeshWorld, FSoftContactColliderDesc& OutDesc);

	// Undeformed skinned baseline & 14-sector BVH query API (zero feedback oscillation)
	bool PrepareBaselineForCurrentPose(int32 LodIndex = 0, bool bForceReskin = false);
	bool QueryExternalOnBaseline(const FSoftContactColliderDesc& CandidateCS, const FSoftLimitSettings& Limits,
		TArray<FSoftSurfaceHit>& OutHits, FSoftSurfaceHit& OutDeepest, FSoftSurfaceHit& OutBinding);
	bool QueryProbeOnBaseline(int32 ProbeSolverId, const FVector3d& ProbePosMM, int32 ProbeSector, const FVector3d& ProbeRestMM,
		const FSoftLimitSettings& Limits, FSoftSurfaceHit& OutHit);

	float LastSkinMs = 0, LastSolveMs = 0, LastPeakDeltaMM = 0;
	double LastResidualMM = 0.0;
	int32 LastSelfContactPairs = 0, LastExternalHits = 0;
	void CopyFrameSnapshot(FSoftContactSolverSettings& Settings, TArray<FSoftContactColliderDesc>& Out, TArray<FVector4f>& Delta) const;
	UFUNCTION(BlueprintCallable, Category="Soft Contact")
	void ForceSyncFrameSnapshot();
	void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick) override;
private:
	void RefreshSnapshot(float DeltaTime);
	uint64 ComputeCurrentPoseHash(USkeletalMeshComponent* Mesh, int32 LodIndex, TArray<FMatrix44f>& OutMatrices) const;
	bool SkinCurrentPoseToBuffer(USkeletalMeshComponent* Mesh, int32 LodIndex, const FSoftContactLodData& Data,
		const TArray<FMatrix44f>& Matrices, TArray<FVector3f>& OutSkin);
	TWeakObjectPtr<USkeletalMesh> Asset;
	TMap<int32, FSoftContactLodPtr> Cache;
	FString MaterialKey;
	TSharedPtr<class FSoftContactMeshSolver> Solver;
	FSoftContactLodPtr ActiveData;
	TWeakObjectPtr<USkeletalMesh> BaselineMesh;
	int32 BaselineLod = INDEX_NONE;
	uint64 BaselinePoseHash = 0;
	bool bBaselineHasHash = false;
	TArray<FMatrix44f> ScratchMatrices;
	TArray<FVector3f> ScratchSkin;
	TArray<FVector4f> PreSolvedDeltas;
	TMap<TWeakObjectPtr<USoftContactColliderComponent>, FSoftContactColliderDesc> Previous;
	mutable FCriticalSection Lock;
	FSoftContactSolverSettings FrameSettings;
	TArray<FSoftContactColliderDesc> Frame;
};
