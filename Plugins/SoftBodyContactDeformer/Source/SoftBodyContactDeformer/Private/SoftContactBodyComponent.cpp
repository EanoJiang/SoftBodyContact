#include "SoftContactBodyComponent.h"
#include "SoftContactMeshSolver.h"
#include "Hash/CityHash.h"
#include "Animation/MorphTarget.h"
#include "Async/ParallelFor.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "SoftContactColliderComponent.h"
#include "SoftContactTopologyBuilder.h"
#include "SoftContactWorldSubsystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

USoftContactBodyComponent::USoftContactBodyComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	ExcludedMaterialSlotKeywords = {TEXT("Hair"), TEXT("Eye"), TEXT("Teeth"), TEXT("Lash"), TEXT("Brow"), TEXT("Tongue"), TEXT("Tie"), TEXT("Lid")};
}

USkeletalMeshComponent* USoftContactBodyComponent::TargetMesh() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<USkeletalMeshComponent>() : nullptr;
}

FSoftContactLodPtr USoftContactBodyComponent::GetCachedLodData(int32 LodIndex)
{
	auto* Component = TargetMesh();
	auto* Mesh = Component ? Component->GetSkeletalMeshAsset() : nullptr;
	if (!Mesh) return {};
	FString Path;
	if (!SolverSettings.bUseGenericAutoSectors && bAutoLoadHeroProfile && Mesh->GetName().StartsWith(TEXT("SK_Hero16")) && !HeroProfileRelativePath.IsEmpty())
		Path = FPaths::ProjectContentDir() / HeroProfileRelativePath;
	const FString Key = FString::Printf(TEXT("%d|%.9g|%.9g|%.9g|"), int(bUseVertexColorMaterial),
		SolverSettings.DefaultHardness, SolverSettings.DefaultToughness, SolverSettings.DefaultMaxDepthCm)
		+ FString::Printf(TEXT("%.9g|%.9g|"), SolverSettings.DepthScale, SolverSettings.MinSoftTissueDepthCm) + Path + TEXT("|") + FString::Join(ExcludedMaterialSlotKeywords, TEXT("|"));
	if (Asset.Get() != Mesh || MaterialKey != Key)
	{
		Cache.Reset();
		Asset = Mesh;
		MaterialKey = Key;
	}
	auto& Data = Cache.FindOrAdd(LodIndex);
	if (!Data)
	{
		FString Report;
		Data = USoftContactTopologyBuilder::Build(Mesh, LodIndex, SolverSettings, bUseVertexColorMaterial, ExcludedMaterialSlotKeywords, Path, &Report);
		UE_LOG(LogTemp, Display, TEXT("SoftContact topology %s %s"), *Mesh->GetName(), *Report);
	}
	return Data;
}

bool USoftContactBodyComponent::BuildDescCS(const USoftContactColliderComponent* Source, const FTransform& CandidateWorld,
	const FTransform& MeshWorld, FSoftContactColliderDesc& OutDesc)
{
	if (!Source || !CandidateWorld.IsValid() || !MeshWorld.IsValid()) return false;
	const FTransform Local = CandidateWorld.GetRelativeTransform(MeshWorld);
	const FVector Scale = Local.GetScale3D().GetAbs();
	OutDesc.Center = Local.GetTranslation();
	OutDesc.AxisX = Local.GetUnitAxis(EAxis::X).GetSafeNormal();
	OutDesc.AxisY = Local.GetUnitAxis(EAxis::Y).GetSafeNormal();
	OutDesc.AxisZ = Local.GetUnitAxis(EAxis::Z).GetSafeNormal();
	if (OutDesc.AxisX.IsNearlyZero() || OutDesc.AxisY.IsNearlyZero() || OutDesc.AxisZ.IsNearlyZero()) return false;
	OutDesc.Shape = Source->Shape;
	OutDesc.Radius = FMath::Max(0.f, Source->Radius) * float(OutDesc.Shape == ESoftContactShape::Capsule ? FMath::Max(Scale.X, Scale.Y) : Scale.GetMax());
	OutDesc.HalfExtents = FVector(OutDesc.Radius);
	if (OutDesc.Shape == ESoftContactShape::RoundedBox) OutDesc.HalfExtents = Source->BoxHalfExtents.GetAbs() * Scale;
	if (OutDesc.Shape == ESoftContactShape::Capsule) OutDesc.HalfExtents.Z = FMath::Max(double(OutDesc.Radius), Source->CapsuleHalfHeight * Scale.Z);
	OutDesc.BevelRadius = FMath::Clamp(float(Source->BevelRadius * Scale.GetMin()), 0.f, float(OutDesc.HalfExtents.GetMin()));
	OutDesc.SoftBandCm = FMath::Max(0.f, Source->SoftBandCm);
	OutDesc.Strength = FMath::Max(0.f, Source->Strength);
	return !OutDesc.Center.ContainsNaN() && FMath::IsFinite(OutDesc.Radius);
}

uint64 USoftContactBodyComponent::ComputeCurrentPoseHash(USkeletalMeshComponent* Mesh, int32 LodIndex, TArray<FMatrix44f>& OutMatrices) const
{
	OutMatrices.Reset();
	if (!Mesh || !Mesh->GetSkeletalMeshAsset()) return 0;
	Mesh->GetCurrentRefToLocalMatrices(OutMatrices, LodIndex);
	if (OutMatrices.IsEmpty()) return 0;
	uint64 H = CityHash64(reinterpret_cast<const char*>(OutMatrices.GetData()), OutMatrices.Num() * sizeof(FMatrix44f));
	for (UMorphTarget* Target : Mesh->GetSkeletalMeshAsset()->GetMorphTargets())
	{
		if (!Target) continue;
		const float W = Mesh->GetMorphTarget(Target->GetFName());
		if (!FMath::IsNearlyZero(W))
		{
			uint32 Bits = 0;
			FMemory::Memcpy(&Bits, &W, sizeof(uint32));
			H = CityHash128to64(Uint128_64(H, uint64(Bits) ^ uint64(GetTypeHash(Target->GetFName()))));
		}
	}
	return H;
}

bool USoftContactBodyComponent::SkinCurrentPoseToBuffer(USkeletalMeshComponent* Mesh, int32 LodIndex, const FSoftContactLodData& Data,
	const TArray<FMatrix44f>& Matrices, TArray<FVector3f>& OutSkin)
{
	if (!Mesh || !Mesh->GetSkeletalMeshAsset() || Matrices.IsEmpty()) return false;
	OutSkin.SetNumUninitialized(Data.NumVertices);
	TArray<FVector3f> Morph;
	for (UMorphTarget* Target : Mesh->GetSkeletalMeshAsset()->GetMorphTargets())
	{
		if (!Target) continue;
		float Weight = Mesh->GetMorphTarget(Target->GetFName());
		if (FMath::IsNearlyZero(Weight)) continue;
		if (Morph.IsEmpty()) Morph.SetNumZeroed(Data.NumVertices);
		for (const auto& Delta : Target->GetMorphTargetDeltas(LodIndex))
			if (Morph.IsValidIndex(Delta.SourceIdx)) Morph[Delta.SourceIdx] += Weight * Delta.PositionDelta;
	}
	const int32 Count = Data.SolverToRepRenderVertex.Num();
	double SkinStart = FPlatformTime::Seconds();
	ParallelFor(FMath::DivideAndRoundUp(Count, 512), [&](int Batch)
	{
		for (int I = Batch * 512; I < FMath::Min(Count, (Batch + 1) * 512); ++I)
		{
			int V = Data.SolverToRepRenderVertex[I];
			FVector3f P = Data.RestPositions[V];
			if (!Morph.IsEmpty()) P += Morph[V];
			FVector3f Sum = FVector3f::ZeroVector;
			for (int J = Data.WeightOffsets[I]; J < Data.WeightOffsets[I + 1]; ++J)
			{
				auto W = Data.Weights[J];
				if (Matrices.IsValidIndex(W.Bone)) Sum += FVector3f(Matrices[W.Bone].TransformPosition(P)) * W.Weight;
			}
			OutSkin[V] = Sum;
		}
	});
	LastSkinMs = float((FPlatformTime::Seconds() - SkinStart) * 1000.0);
	return true;
}

bool USoftContactBodyComponent::PrepareBaselineForCurrentPose(int32 LodIndex, bool bForceReskin)
{
	auto* Mesh = TargetMesh();
	if (!Mesh || !Mesh->GetSkeletalMeshAsset()) return false;
	auto Data = GetCachedLodData(LodIndex);
	if (!Data || Data->Faces.IsEmpty()) return false;
	if (Data != ActiveData || !Solver)
	{
		ActiveData = Data;
		Solver = MakeShared<FSoftContactMeshSolver>();
		if (Data->bHero) Solver->InitHeroProfile(*Data);
		else Solver->InitGenericMesh(*Data);
		bBaselineHasHash = false;
	}
	const uint64 PoseHash = ComputeCurrentPoseHash(Mesh, LodIndex, ScratchMatrices);
	if (ScratchMatrices.IsEmpty()) return false;
	if (!bForceReskin && bBaselineHasHash && BaselineMesh.Get() == Mesh->GetSkeletalMeshAsset() &&
		BaselineLod == LodIndex && BaselinePoseHash == PoseHash)
	{
		return true;
	}
	if (!SkinCurrentPoseToBuffer(Mesh, LodIndex, *Data, ScratchMatrices, ScratchSkin)) return false;
	if (!Solver->PrepareBaseline(*Data, ScratchSkin)) return false;
	BaselineMesh = Mesh->GetSkeletalMeshAsset();
	BaselineLod = LodIndex;
	BaselinePoseHash = PoseHash;
	bBaselineHasHash = true;
	return true;
}

bool USoftContactBodyComponent::QueryExternalOnBaseline(const FSoftContactColliderDesc& CandidateCS, const FSoftLimitSettings& Limits,
	TArray<FSoftSurfaceHit>& OutHits, FSoftSurfaceHit& OutDeepest, FSoftSurfaceHit& OutBinding)
{
	if (!Solver || !ActiveData) return false;
	const double FloorMM = SolverSettings.bUseExternalSoftFloor ? 10.0 * double(SolverSettings.MinSoftTissueDepthCm) : 0.0;
	return Solver->QueryExternal(CandidateCS, double(Limits.ExternalMaxMM), double(Limits.ExternalSafeRatio), FloorMM, OutHits, OutDeepest, OutBinding);
}

bool USoftContactBodyComponent::QueryProbeOnBaseline(int32 ProbeSolverId, const FVector3d& ProbePosMM, int32 ProbeSector, const FVector3d& ProbeRestMM,
	const FSoftLimitSettings& Limits, FSoftSurfaceHit& OutHit)
{
	if (!Solver || !ActiveData) return false;
	return Solver->QueryProbe(ProbeSolverId, ProbePosMM, ProbeSector, ProbeRestMM, double(Limits.SelfMaxMM), double(Limits.SelfSafeRatio), OutHit);
}

void USoftContactBodyComponent::CopyFrameSnapshot(FSoftContactSolverSettings& Settings, TArray<FSoftContactColliderDesc>& Out, TArray<FVector4f>& Delta) const
{
	FScopeLock Guard(&Lock);
	Settings = FrameSettings;
	Out = Frame;
	Delta = PreSolvedDeltas;
}

void USoftContactBodyComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Tick)
{
	Super::TickComponent(DeltaTime, TickType, Tick);
	RefreshSnapshot(DeltaTime);
}

void USoftContactBodyComponent::ForceSyncFrameSnapshot()
{
	RefreshSnapshot(GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.f);
}

void USoftContactBodyComponent::RefreshSnapshot(float DeltaTime)
{
	auto* Mesh = TargetMesh();
	TArray<USoftContactColliderComponent*> Active;
	if (Mesh && SolverSettings.bEnableContact)
	{
		if (!ManualColliders.IsEmpty())
		{
			for (auto C : ManualColliders) Active.AddUnique(C.Get());
		}
		else if (auto* System = GetWorld()->GetSubsystem<USoftContactWorldSubsystem>()) System->GetActiveColliders(Active);
	}
	TArray<FSoftContactColliderDesc> Next;
	decltype(Previous) History;
	for (auto* C : Active)
	{
		if (!IsValid(C) || !C->IsRegistered() || !C->bActive || C->GetWorld() != GetWorld()) continue;
		FSoftContactColliderDesc D;
		if (!BuildDescCS(C, C->GetComponentTransform(), Mesh->GetComponentTransform(), D)) continue;
		const FName Pelvis(TEXT("pelvis"));
		const FVector Target = Mesh->GetBoneIndex(Pelvis) != INDEX_NONE ? Mesh->GetSocketTransform(Pelvis, RTS_Component).GetLocation()
			: Mesh->GetComponentTransform().InverseTransformPosition(Mesh->Bounds.Origin);
		D.ApproachDir = (Target - D.Center).GetSafeNormal(UE_SMALL_NUMBER, FVector::DownVector);
		D.ApproachConfidence = .25f;
		if (const auto* Old = Previous.Find(C))
		{
			const FVector Motion = D.Center - Old->Center;
			D.ApproachDir = Old->ApproachDir;
			D.ApproachConfidence = Old->ApproachConfidence;
			if (Motion.SizeSquared() > .0001 && (Motion | Old->ApproachDir) > 0)
			{
				D.ApproachDir = FMath::Lerp(Old->ApproachDir, Motion.GetSafeNormal(), FMath::Min(1.f, 12 * DeltaTime)).GetSafeNormal();
				D.ApproachConfidence = FMath::Min(1.f, Old->ApproachConfidence + 4 * DeltaTime);
			}
		}
		Next.Add(D);
		History.Add(C, D);
		if (Next.Num() == SoftContact::MaxColliders) break;
	}
	Previous = MoveTemp(History);
	FScopeLock Guard(&Lock);
	PreSolvedDeltas.Reset();
	LastSolveMs = LastPeakDeltaMM = 0;
	LastResidualMM = 0.0;
	LastSelfContactPairs = LastExternalHits = 0;
	if (Mesh && SolverSettings.bEnableContact && SolverSettings.SolverMode == ESoftContactSolverMode::MeshToMesh)
	{
		int L = FMath::Max(0, Mesh->GetPredictedLODLevel());
		auto Data = GetCachedLodData(L);
		if (Data && !Data->Faces.IsEmpty())
		{
			if (Data != ActiveData || !Solver)
			{
				ActiveData = Data;
				Solver = MakeShared<FSoftContactMeshSolver>();
				if (Data->bHero) Solver->InitHeroProfile(*Data);
				else Solver->InitGenericMesh(*Data);
				bBaselineHasHash = false;
			}
			const uint64 PoseHash = ComputeCurrentPoseHash(Mesh, L, ScratchMatrices);
			if (!ScratchMatrices.IsEmpty() && SkinCurrentPoseToBuffer(Mesh, L, *Data, ScratchMatrices, ScratchSkin) && ScratchSkin.Num() == Data->NumVertices)
			{
				double Start = FPlatformTime::Seconds();
				LastSelfContactPairs = Solver->Solve(*Data, ScratchSkin, Next, SolverSettings, PreSolvedDeltas, LastExternalHits, LastPeakDeltaMM,
					bStrictSurfaceValidation, &LastResidualMM);
				LastSolveMs = float((FPlatformTime::Seconds() - Start) * 1000.0);
				BaselineMesh = Mesh->GetSkeletalMeshAsset();
				BaselineLod = L;
				BaselinePoseHash = PoseHash;
				bBaselineHasHash = true;
			}
		}
	}
	FrameSettings = SolverSettings;
	Frame = MoveTemp(Next);
}
