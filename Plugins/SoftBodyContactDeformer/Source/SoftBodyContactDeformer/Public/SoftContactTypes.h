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
UENUM(BlueprintType)
enum class ESoftGizmoMode : uint8 { Translate = 0, Rotate = 1 };
UENUM(BlueprintType)
enum class ESoftGizmoSpace : uint8 { Local = 0, World = 1 };
UENUM(BlueprintType)
enum class ESoftLimitReason : uint8 { Free = 0, Limited = 1, Reach = 2, Budget = 3, Unsupported = 4, Invalid = 5 };

UENUM(BlueprintType)
enum class ESoftRigControlId : uint8
{
	Root = 0,
	Pelvis,
	SpineLower,
	SpineUpper,
	Neck,
	Head,
	ClavicleL,
	ClavicleR,
	ShoulderL,
	ShoulderR,
	ElbowL,
	ElbowR,
	HandL,
	HandR,
	KneeL,
	KneeR,
	FootL,
	FootR,
	// Left hand 15 finger phalanx controllers (5 fingers x 3 joints)
	Thumb01L, Thumb02L, Thumb03L,
	Index01L, Index02L, Index03L,
	Middle01L, Middle02L, Middle03L,
	Ring01L, Ring02L, Ring03L,
	Pinky01L, Pinky02L, Pinky03L,
	// Right hand 15 finger phalanx controllers (5 fingers x 3 joints)
	Thumb01R, Thumb02R, Thumb03R,
	Index01R, Index02R, Index03R,
	Middle01R, Middle02R, Middle03R,
	Ring01R, Ring02R, Ring03R,
	Pinky01R, Pinky02R, Pinky03R,
	Count UMETA(Hidden)
};

namespace SoftContact
{
	inline bool DecodeFingerControl(ESoftRigControlId Id, int32& OutSide, int32& OutFinger, int32& OutJoint)
	{
		const int32 V = int32(Id);
		const int32 Base = int32(ESoftRigControlId::Thumb01L);
		if (V >= Base && V < int32(ESoftRigControlId::Count))
		{
			const int32 Rel = V - Base;
			OutSide = Rel / 15;
			OutFinger = (Rel % 15) / 3;
			OutJoint = Rel % 3;
			return true;
		}
		return false;
	}
}

USTRUCT(BlueprintType)
struct SOFTBODYCONTACTDEFORMER_API FSoftLimitSettings
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	bool bLimitExternal = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	bool bLimitSelf = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	bool bStrictSurface = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact")
	bool bAllowWristYield = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact", meta=(ClampMin="0", ClampMax="50"))
	float ExternalMaxMM = 18.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact", meta=(ClampMin="0", ClampMax="50"))
	float SelfMaxMM = 18.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact", meta=(ClampMin="0", ClampMax="1"))
	float ExternalSafeRatio = 0.85f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Soft Contact", meta=(ClampMin="0", ClampMax="1"))
	float SelfSafeRatio = 0.75f;
};

struct FSoftSurfaceHit
{
	int32 ProbeId = INDEX_NONE;
	int32 Sector = INDEX_NONE;
	int32 TriId = INDEX_NONE;
	FVector3d Bary = FVector3d::ZeroVector;
	FVector3d PointMM = FVector3d::ZeroVector;
	FVector3d Outward = FVector3d::UpVector;
	FVector3d SeparationDir = FVector3d::UpVector;
	double SignedDepthMM = 0.0;
	double LocalMM = 0.0;
	double AllowMM = 0.0;
	double ExcessMM = 0.0;
};

struct FSoftLimitResult
{
	FTransform AcceptedWorld = FTransform::Identity;
	FSoftSurfaceHit Deepest;
	FSoftSurfaceHit Binding;
	double SafeFraction = 1.0;
	double ResidualMM = 0.0;
	int32 Iterations = 0;
	ESoftLimitReason Reason = ESoftLimitReason::Free;
	bool bVerified = true;
	bool bHasContact = false;
	FString StatusDetail;
};

struct FSoftFrameKey
{
	uint64 FrameId = 0;
	uint64 PoseRevision = 0;
	uint64 TopologyRevision = 0;
	uint64 SettingsRevision = 0;
	uint64 ToolRevision = 0;
	int32 LOD = 0;
};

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
	double ReferenceHeightCm = 0;
	int32 NumVertices = 0;
	TArray<uint32> CanonicalVertex;
	TArray<FVector3f> RestPositions;
	TArray<FVector4f> SoftMaterials;
	TArray<uint32> GeodesicNeighborCounts, GeodesicNeighborIds;
	TArray<float> GeodesicNeighborDists;
	TArray<uint32> OneRingNeighborCounts, OneRingNeighborIds;
};

using FSoftContactLodPtr = TSharedPtr<const FSoftContactLodData, ESPMode::ThreadSafe>;
