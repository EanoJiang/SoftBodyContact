#include "SoftContactBodyComponent.h"
#include "SoftContactMeshSolver.h"
#include "Animation/MorphTarget.h"
#include "Async/ParallelFor.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "SoftContactBodyComponent.h"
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
	ExcludedMaterialSlotKeywords = {TEXT("Hair"),TEXT("Eye"),TEXT("Teeth"),TEXT("Lash"),TEXT("Brow"),TEXT("Tongue"),TEXT("Tie"),TEXT("Lid")};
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
		Path = FPaths::ProjectContentDir()/HeroProfileRelativePath;
	const FString Key = FString::Printf(TEXT("%d|%.9g|%.9g|%.9g|"),int(bUseVertexColorMaterial),
		SolverSettings.DefaultHardness,SolverSettings.DefaultToughness,SolverSettings.DefaultMaxDepthCm)
		+ FString::Printf(TEXT("%.9g|%.9g|"),SolverSettings.DepthScale,SolverSettings.MinSoftTissueDepthCm) + Path + TEXT("|") + FString::Join(ExcludedMaterialSlotKeywords,TEXT("|"));
	if (Asset.Get()!=Mesh || MaterialKey!=Key)
	{
		Cache.Reset();
		Asset = Mesh;
		MaterialKey = Key;
	}
	auto& Data = Cache.FindOrAdd(LodIndex);
	if (!Data)
	{
		FString Report;
		Data = USoftContactTopologyBuilder::Build(Mesh,LodIndex,SolverSettings,bUseVertexColorMaterial,ExcludedMaterialSlotKeywords,Path,&Report);
		UE_LOG(LogTemp,Display,TEXT("SoftContact topology %s %s"),*Mesh->GetName(),*Report);
	}
	return Data;
}

void USoftContactBodyComponent::CopyFrameSnapshot(FSoftContactSolverSettings& Settings,TArray<FSoftContactColliderDesc>& Out,TArray<FVector4f>& Delta) const
{
	FScopeLock Guard(&Lock);
	Settings = FrameSettings;
	Out = Frame; Delta=PreSolvedDeltas;
}

void USoftContactBodyComponent::TickComponent(float DeltaTime,ELevelTick TickType,FActorComponentTickFunction* Tick)
{
	Super::TickComponent(DeltaTime,TickType,Tick);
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
		if (!IsValid(C) || !C->IsRegistered() || !C->bActive || C->GetWorld()!=GetWorld()) continue;
		auto& D = Next.AddDefaulted_GetRef();
		const FTransform Local = C->GetComponentTransform().GetRelativeTransform(Mesh->GetComponentTransform());
		const FVector Scale = Local.GetScale3D().GetAbs();
		D.Center = Local.GetTranslation();
		D.AxisX = Local.GetUnitAxis(EAxis::X);
		D.AxisY = Local.GetUnitAxis(EAxis::Y);
		D.AxisZ = Local.GetUnitAxis(EAxis::Z);
		D.Shape = C->Shape;
		D.Radius = FMath::Max(0.f,C->Radius)*float(D.Shape==ESoftContactShape::Capsule ? FMath::Max(Scale.X,Scale.Y) : Scale.GetMax());
		D.HalfExtents = FVector(D.Radius);
		if (D.Shape==ESoftContactShape::RoundedBox) D.HalfExtents = C->BoxHalfExtents.GetAbs()*Scale;
		if (D.Shape==ESoftContactShape::Capsule) D.HalfExtents.Z = FMath::Max(double(D.Radius),C->CapsuleHalfHeight*Scale.Z);
		D.BevelRadius = FMath::Clamp(float(C->BevelRadius*Scale.GetMin()),0.f,float(D.HalfExtents.GetMin()));
		D.SoftBandCm = FMath::Max(0.f,C->SoftBandCm);
		D.Strength = FMath::Max(0.f,C->Strength);
		const FName Pelvis(TEXT("pelvis"));
		const FVector Target = Mesh->GetBoneIndex(Pelvis)!=INDEX_NONE ? Mesh->GetSocketTransform(Pelvis,RTS_Component).GetLocation()
			: Mesh->GetComponentTransform().InverseTransformPosition(Mesh->Bounds.Origin);
		D.ApproachDir = (Target-D.Center).GetSafeNormal(UE_SMALL_NUMBER,FVector::DownVector);
		D.ApproachConfidence = .25f;
		if (const auto* Old = Previous.Find(C))
		{
			const FVector Motion = D.Center-Old->Center;
			D.ApproachDir = Old->ApproachDir;
			D.ApproachConfidence = Old->ApproachConfidence;
			if (Motion.SizeSquared()>.0001 && (Motion|Old->ApproachDir)>0)
			{
				D.ApproachDir = FMath::Lerp(Old->ApproachDir,Motion.GetSafeNormal(),FMath::Min(1.f,12*DeltaTime)).GetSafeNormal();
				D.ApproachConfidence = FMath::Min(1.f,Old->ApproachConfidence+4*DeltaTime);
			}
		}
		History.Add(C,D);
		if (Next.Num()==SoftContact::MaxColliders) break;
	}
	Previous = MoveTemp(History);
	FScopeLock Guard(&Lock);
	PreSolvedDeltas.Reset();
    LastSolveMs=LastPeakDeltaMM=0;
    LastSelfContactPairs=LastExternalHits=0;
    if(Mesh && SolverSettings.bEnableContact && SolverSettings.SolverMode==ESoftContactSolverMode::MeshToMesh){
        int L=FMath::Max(0,Mesh->GetPredictedLODLevel());
        auto Data=GetCachedLodData(L);
        if(Data && !Data->Faces.IsEmpty()){
            if(Data!=ActiveData){
                ActiveData=Data;
                Solver=MakeShared<FSoftContactMeshSolver>();
                if(Data->bHero)Solver->InitHeroProfile(*Data);else Solver->InitGenericMesh(*Data);
            }
            TArray<FMatrix44f> Matrices;
            Mesh->GetCurrentRefToLocalMatrices(Matrices,L);
            TArray<FVector3f> Skin;
            Skin.SetNumUninitialized(Data->NumVertices);
            TArray<FVector3f> Morph;
            for(UMorphTarget* Target:Mesh->GetSkeletalMeshAsset()->GetMorphTargets()){
                if(!Target)continue;
                float Weight=Mesh->GetMorphTarget(Target->GetFName());
                if(FMath::IsNearlyZero(Weight))continue;
                if(Morph.IsEmpty())Morph.SetNumZeroed(Data->NumVertices);
                for(const auto& Delta:Target->GetMorphTargetDeltas(L))
                    if(Morph.IsValidIndex(Delta.SourceIdx))Morph[Delta.SourceIdx]+=Weight*Delta.PositionDelta;
            }
            const int32 Count=Data->SolverToRepRenderVertex.Num();
            double SkinStart=FPlatformTime::Seconds();
            ParallelFor(FMath::DivideAndRoundUp(Count,512),[&](int Batch){
                for(int I=Batch*512;I<FMath::Min(Count,(Batch+1)*512);++I){
                    int V=Data->SolverToRepRenderVertex[I];
                    FVector3f P=Data->RestPositions[V];
                    if(!Morph.IsEmpty())P+=Morph[V];
                    FVector3f Sum=FVector3f::ZeroVector;
                    for(int J=Data->WeightOffsets[I];J<Data->WeightOffsets[I+1];++J){
                        auto W=Data->Weights[J];
                        if(Matrices.IsValidIndex(W.Bone))Sum+=FVector3f(Matrices[W.Bone].TransformPosition(P))*W.Weight;
                    }
                    Skin[V]=Sum;
                }
            });
            LastSkinMs=(FPlatformTime::Seconds()-SkinStart)*1000.;
            double Start=FPlatformTime::Seconds();
            if(Skin.Num()==Data->NumVertices)
                LastSelfContactPairs=Solver->Solve(*Data,Skin,Next,SolverSettings,PreSolvedDeltas,LastExternalHits,LastPeakDeltaMM);
            LastSolveMs=(FPlatformTime::Seconds()-Start)*1000.;
        }
    }
    FrameSettings = SolverSettings;
	Frame = MoveTemp(Next);
}

