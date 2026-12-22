#pragma once
#include "CoreMinimal.h"
#include "SoftContactTypes.generated.h"

namespace SoftContact
{
	inline constexpr int32 MaxColliders = 16;
	inline constexpr int32 MaxGeodesicNeighbors = 16;
	inline constexpr int32 MaxOneRingNeighbors = 8;
}

UENUM(BlueprintType)
enum class ESoftContactSolverMode : uint8 { MeshToMesh = 0, GpuSdf = 1 };
UENUM(BlueprintType)
enum class ESoftContactShape : uint8 { Sphere = 0, RoundedBox = 1, Capsule = 2 };

USTRUCT(BlueprintType)
struct SOFTBODYCONTACTDEFORMER_API FSoftContactColliderDesc
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	ESoftContactShape Shape = ESoftContactShape::Sphere;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	FVector Center = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	FVector AxisX = FVector::ForwardVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	FVector AxisY = FVector::RightVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	FVector AxisZ = FVector::UpVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	FVector HalfExtents = FVector(5);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float Radius = 5.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float BevelRadius = .25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float Strength = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float SoftBandCm = 2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	FVector ApproachDir = FVector::DownVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float ApproachConfidence = 0.f;
};

USTRUCT(BlueprintType)
struct SOFTBODYCONTACTDEFORMER_API FSoftContactSolverSettings
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	ESoftContactSolverMode SolverMode = ESoftContactSolverMode::MeshToMesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	bool bShowWireframe = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	bool bUseGenericAutoSectors = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	bool bUseExternalSoftFloor = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	int32 HideSectorMask = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	bool bEnableContact = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	bool bShowHeatmap = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float DepthScale = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact", meta=(ClampMin="0"))
	float MinSoftTissueDepthCm = .95f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float RimStrength = .48f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float SpreadStrength = .92f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float AntiFoldStrength = .85f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float SupportClampStrength = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float HeatmapRangeCm = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float RimWidthRatio = .62f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float DefaultHardness = .22f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float DefaultToughness = .45f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	float DefaultMaxDepthCm = 2.2f;
};

struct FSoftContactLodData
{
	TArray<int32> RenderToSolverVertex, SolverToRepRenderVertex, Regions, Faces;
	TArray<uint8> VertexSector;
	TArray<uint32> SectorBuffer;
	struct FWeight { int32 Bone; float Weight; };
    TArray<FWeight> Weights;
    TArray<int32> WeightOffsets;
    TArray<double> BindMM, MaterialsMM;
	bool bHero = false;
    double ReferenceHeightCm=0;
	int32 NumVertices = 0;
	TArray<uint32> CanonicalVertex;
	TArray<FVector3f> RestPositions;
	TArray<FVector4f> SoftMaterials;
	TArray<uint32> GeodesicNeighborCounts, GeodesicNeighborIds;
	TArray<float> GeodesicNeighborDists;
	TArray<uint32> OneRingNeighborCounts, OneRingNeighborIds;
};

using FSoftContactLodPtr = TSharedPtr<const FSoftContactLodData, ESPMode::ThreadSafe>;

