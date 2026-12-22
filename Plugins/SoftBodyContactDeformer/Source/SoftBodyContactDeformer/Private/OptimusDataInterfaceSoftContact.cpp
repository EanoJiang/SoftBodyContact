#include "OptimusDataInterfaceSoftContact.h"
#include "SoftContactBodyComponent.h"
#include "SoftContactTopologyBuilder.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "ComputeFramework/ShaderParamTypeDefinition.h"
#include "OptimusDataDomain.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "ShaderCompilerCore.h"
#include "ShaderParameterMetadataBuilder.h"
#include "SkeletalMeshDeformerHelpers.h"
#include "SkeletalRenderPublic.h"

TArray<FOptimusCDIPinDefinition> UOptimusSoftContactDataInterface::GetPinDefinitions() const
{
	using namespace Optimus::DomainName;
	return {
		{"GlobalParams", "ReadGlobalParams"},
		{"GlobalFlags", "ReadGlobalFlags"},
		{"SolverFlags", "ReadSolverFlags"},
		{"SoftMaterial", "ReadSoftMaterial", Vertex, "ReadNumVertices"},
		{"PreSolvedDelta", "ReadPreSolvedDelta", Vertex, "ReadNumVertices"},
		{"CanonicalVertex", "ReadCanonicalVertex", Vertex, "ReadNumVertices"},
		{"VertexSector", "ReadVertexSector", Vertex, "ReadNumVertices"},
		{"RestPosition", "ReadRestPosition", Vertex, "ReadNumVertices"},
		{"NumColliders", "ReadNumColliders", Vertex, "ReadNumVertices"},
		{"NumGeodesicNeighbors", "ReadNumGeodesicNeighbors", Vertex, "ReadNumVertices"},
		{"NumOneRingNeighbors", "ReadNumOneRingNeighbors", Vertex, "ReadNumVertices"},
		{"ColliderPosRadius", "ReadColliderPosRadius", {{Vertex, "ReadNumVertices"}, {Index0, "ReadNumColliders"}}},
		{"ColliderAxisX", "ReadColliderAxisX", {{Vertex, "ReadNumVertices"}, {Index0, "ReadNumColliders"}}},
		{"ColliderAxisY", "ReadColliderAxisY", {{Vertex, "ReadNumVertices"}, {Index0, "ReadNumColliders"}}},
		{"ColliderAxisZ", "ReadColliderAxisZ", {{Vertex, "ReadNumVertices"}, {Index0, "ReadNumColliders"}}},
		{"ColliderMeta", "ReadColliderMeta", {{Vertex, "ReadNumVertices"}, {Index0, "ReadNumColliders"}}},
		{"ColliderApproach", "ReadColliderApproach", {{Vertex, "ReadNumVertices"}, {Index0, "ReadNumColliders"}}},
		{"GeodesicNeighborId", "ReadGeodesicNeighborId", {{Vertex, "ReadNumVertices"}, {Index0, "ReadNumGeodesicNeighbors"}}},
		{"GeodesicNeighborDist", "ReadGeodesicNeighborDist", {{Vertex, "ReadNumVertices"}, {Index0, "ReadNumGeodesicNeighbors"}}},
		{"OneRingNeighborId", "ReadOneRingNeighborId", {{Vertex, "ReadNumVertices"}, {Index0, "ReadNumOneRingNeighbors"}}},
	};
}

TSubclassOf<UActorComponent> UOptimusSoftContactDataInterface::GetRequiredComponentClass() const
{
	return USkinnedMeshComponent::StaticClass();
}

UClass* UOptimusSoftContactDataInterface::GetBindingType() const
{
	return USkinnedMeshComponent::StaticClass();
}

void UOptimusSoftContactDataInterface::GetSupportedInputs(TArray<FShaderFunctionDefinition>& Out) const
{
	using E = EShaderFundamentalType;
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadNumVertices")).AddReturnType(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadGlobalParams")).AddReturnType(E::Float, 4);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadGlobalFlags")).AddReturnType(E::Float, 4);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadSolverFlags")).AddReturnType(E::Float, 4);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadSoftMaterial")).AddReturnType(E::Float, 4).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadPreSolvedDelta")).AddReturnType(E::Float, 4).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadCanonicalVertex")).AddReturnType(E::Uint).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadVertexSector")).AddReturnType(E::Uint).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadRestPosition")).AddReturnType(E::Float, 3).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadNumColliders")).AddReturnType(E::Uint).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadNumGeodesicNeighbors")).AddReturnType(E::Uint).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadNumOneRingNeighbors")).AddReturnType(E::Uint).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadColliderPosRadius")).AddReturnType(E::Float, 4).AddParam(E::Uint).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadColliderAxisX")).AddReturnType(E::Float, 4).AddParam(E::Uint).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadColliderAxisY")).AddReturnType(E::Float, 4).AddParam(E::Uint).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadColliderAxisZ")).AddReturnType(E::Float, 4).AddParam(E::Uint).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadColliderMeta")).AddReturnType(E::Float, 4).AddParam(E::Uint).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadColliderApproach")).AddReturnType(E::Float, 4).AddParam(E::Uint).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadGeodesicNeighborId")).AddReturnType(E::Uint).AddParam(E::Uint).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadGeodesicNeighborDist")).AddReturnType(E::Float).AddParam(E::Uint).AddParam(E::Uint);
	Out.AddDefaulted_GetRef().SetName(TEXT("ReadOneRingNeighborId")).AddReturnType(E::Uint).AddParam(E::Uint).AddParam(E::Uint);
}

BEGIN_SHADER_PARAMETER_STRUCT(FSoftContactParameters, )
	SHADER_PARAMETER(uint32, NumVertices)
	SHADER_PARAMETER(uint32, BaseVertex)
	SHADER_PARAMETER(uint32, NumColliders)
	SHADER_PARAMETER(FVector4f, GlobalParams)
	SHADER_PARAMETER(FVector4f, GlobalFlags)
	SHADER_PARAMETER(FVector4f, SolverFlags)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, SoftMaterials)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, PreSolvedDeltas)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, CanonicalVertex)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, VertexSector)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float3>, RestPositions)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, GeodesicNeighborCounts)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, GeodesicNeighborIds)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float>, GeodesicNeighborDists)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, OneRingNeighborCounts)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, OneRingNeighborIds)
	SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, Colliders)
END_SHADER_PARAMETER_STRUCT()

void UOptimusSoftContactDataInterface::GetShaderParameters(const TCHAR* UID,FShaderParametersMetadataBuilder& Builder,FShaderParametersMetadataAllocations&) const
{
	Builder.AddNestedStruct<FSoftContactParameters>(UID);
}

const TCHAR* UOptimusSoftContactDataInterface::GetShaderVirtualPath() const
{
	return TEXT("/Plugin/SoftBodyContactDeformer/Private/DataInterfaceSoftContact.ush");
}

void UOptimusSoftContactDataInterface::GetShaderHash(FString& Key) const
{
	GetShaderFileHash(GetShaderVirtualPath(),SP_PCD3D_SM5).AppendString(Key);
}

void UOptimusSoftContactDataInterface::GetHLSL(FString& HLSL,const FString& Name) const
{
	FString Source;
	LoadShaderSourceFile(GetShaderVirtualPath(),SP_PCD3D_SM5,&Source,nullptr);
	HLSL += Source.Replace(TEXT("{DataInterfaceName}"),*Name);
}

UComputeDataProvider* UOptimusSoftContactDataInterface::CreateDataProvider() const
{
	return NewObject<UOptimusSoftContactDataProvider>();
}

void UOptimusSoftContactDataProvider::Initialize(const UComputeDataInterface*,UObject* Binding,uint64,uint64)
{
	Component = Cast<USkinnedMeshComponent>(Binding);
	Lods.Reset();
}

// Immutable CPU data is shared by successive proxies. Only the render thread touches pooled buffers.
struct FSoftContactGpuLod
{
	FSoftContactLodPtr Data;
	TRefCountPtr<FRDGPooledBuffer> Static[9];
	bool bFallback = false;
};

class FSoftContactProxy final : public FComputeDataProviderRenderProxy
{
public:
	FSceneInterface* Scene = nullptr;
	FPrimitiveComponentId Id;
	TArray<TSharedPtr<FSoftContactGpuLod,ESPMode::ThreadSafe>> Lods;
	TArray<FVector4f> Packed,Deltas;
	FSoftContactParameters Params{};

	FSkeletalMeshObject* Object() const
	{
		return Scene ? FSkeletalMeshDeformerHelpers::GetSkeletalMeshObject(Scene,Id) : nullptr;
	}

	bool IsValid(const FValidationData& Validation) const override
	{
		auto* Obj = Object();
		if (!Obj || Validation.ParameterStructSize!=sizeof(Params)) return false;
		int32 L = Obj->GetLOD();
		return Lods.IsValidIndex(L) && Lods[L] && Obj->GetSkeletalMeshRenderData().LODRenderData.IsValidIndex(L)
			&& Obj->GetSkeletalMeshRenderData().LODRenderData[L].GetNumVertices()==uint32(Lods[L]->Data->NumVertices);
	}

	void AllocateResources(FRDGBuilder& Graph,const FAllocationData&) override
	{
		auto& Lod = *Lods[Object()->GetLOD()];
		auto Bind = [&](auto& Values,int32 Index,const TCHAR* Name)
		{
			auto& Pool = Lod.Static[Index];
			FRDGBufferRef Buffer;
			if (Pool) Buffer = Graph.RegisterExternalBuffer(Pool);
			else
			{
				Buffer = Graph.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(Values[0]),Values.Num()),Name);
				Graph.QueueBufferUpload(Buffer,Values.GetData(),Values.Num()*sizeof(Values[0]),ERDGInitialDataFlags::None);
				Pool = Graph.ConvertToExternalBuffer(Buffer);
			}
			return Graph.CreateSRV(Buffer);
		};
		Params.SoftMaterials = Bind(Lod.Data->SoftMaterials,0,TEXT("SoftContact.SoftMaterials"));
		Params.CanonicalVertex = Bind(Lod.Data->CanonicalVertex,1,TEXT("SoftContact.CanonicalVertex"));
		Params.RestPositions = Bind(Lod.Data->RestPositions,2,TEXT("SoftContact.RestPositions"));
		Params.GeodesicNeighborCounts = Bind(Lod.Data->GeodesicNeighborCounts,3,TEXT("SoftContact.GeodesicNeighborCounts"));
		Params.GeodesicNeighborIds = Bind(Lod.Data->GeodesicNeighborIds,4,TEXT("SoftContact.GeodesicNeighborIds"));
		Params.GeodesicNeighborDists = Bind(Lod.Data->GeodesicNeighborDists,5,TEXT("SoftContact.GeodesicNeighborDists"));
		Params.OneRingNeighborCounts = Bind(Lod.Data->OneRingNeighborCounts,6,TEXT("SoftContact.OneRingNeighborCounts"));
		Params.OneRingNeighborIds = Bind(Lod.Data->OneRingNeighborIds,7,TEXT("SoftContact.OneRingNeighborIds"));
		Params.VertexSector=Bind(Lod.Data->SectorBuffer,8,TEXT("SoftContact.VertexSector"));
        if(Deltas.Num()!=Lod.Data->NumVertices){
            Deltas.Reset();Deltas.AddZeroed();
            Params.SolverFlags.W=0;
        }else Params.SolverFlags.W=1;
        auto* Dynamic=Graph.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(FVector4f),Deltas.Num()),TEXT("SoftContact.PreSolvedDeltas"));
        Graph.QueueBufferUpload(Dynamic,Deltas.GetData(),Deltas.Num()*sizeof(FVector4f),ERDGInitialDataFlags::None);
        Params.PreSolvedDeltas=Graph.CreateSRV(Dynamic);
        Params.NumColliders = Packed.Num()/6;
		if (Packed.IsEmpty()) Packed.AddZeroed();
		auto* Buffer = Graph.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(FVector4f),Packed.Num()),TEXT("SoftContact.Colliders"));
		Graph.QueueBufferUpload(Buffer,Packed.GetData(),Packed.Num()*sizeof(FVector4f),ERDGInitialDataFlags::None);
		Params.Colliders = Graph.CreateSRV(Buffer);
	}

	void GatherDispatchData(const FDispatchData& Dispatch) override
	{
		auto* Obj = Object();
		const auto& Lod = Obj->GetSkeletalMeshRenderData().LODRenderData[Obj->GetLOD()];
		auto Views = MakeStridedParameterView<FSoftContactParameters>(Dispatch);
		for (int32 I=0; I<Views.Num(); ++I)
		{
			auto& P = Views[I];
			P = Params;
			if (Dispatch.bUnifiedDispatch) { P.BaseVertex = 0; P.NumVertices = Lod.GetNumVertices(); }
			else if (Lod.RenderSections.IsValidIndex(I))
			{
				P.BaseVertex = Lod.RenderSections[I].BaseVertexIndex;
				P.NumVertices = Lod.RenderSections[I].NumVertices;
			}
		}
	}
};

FComputeDataProviderRenderProxy* UOptimusSoftContactDataProvider::GetRenderProxy()
{
	auto* Proxy = new FSoftContactProxy;
	auto* C = Component.Get();
	if (!C || !C->IsRegistered()) return Proxy;
	auto* Mesh = Cast<USkeletalMesh>(C->GetSkinnedAsset());
	const auto* Render = C->GetSkeletalMeshRenderData();
	if (!Mesh || !Render) return Proxy;
	Proxy->Scene = C->GetScene();
	Proxy->Id = C->GetPrimitiveSceneId();
	auto* Body = C->GetOwner() ? C->GetOwner()->FindComponentByClass<USoftContactBodyComponent>() : nullptr;
	if (Body && Body->TargetMesh()!=C) Body = nullptr;
	if (Asset.Get()!=Mesh) { Asset = Mesh; Lods.Reset(); }
	Lods.SetNum(Render->LODRenderData.Num());
	for (int32 L=0; L<Lods.Num(); ++L)
	{
		auto& Entry = Lods[L];
		if (!Body && Entry && Entry->bFallback) continue;
		FSoftContactLodPtr Data = Body ? Body->GetCachedLodData(L) :
			USoftContactTopologyBuilder::Build(Mesh,L,{},false,GetDefault<USoftContactBodyComponent>()->ExcludedMaterialSlotKeywords,{});
		if (!Data) { Entry.Reset(); continue; }
		if (!Entry || Entry->Data!=Data)
		{
			Entry = MakeShared<FSoftContactGpuLod,ESPMode::ThreadSafe>();
			Entry->Data = Data;
			Entry->bFallback = !Body;
		}
	}
	Proxy->Lods = Lods;
	FSoftContactSolverSettings S;
	TArray<FSoftContactColliderDesc> Colliders;
	if (Body) Body->CopyFrameSnapshot(S,Colliders,Proxy->Deltas);
	Proxy->Params.GlobalParams = FVector4f(S.RimStrength,S.SpreadStrength,S.AntiFoldStrength,S.SupportClampStrength);
	Proxy->Params.SolverFlags = FVector4f(S.SolverMode==ESoftContactSolverMode::MeshToMesh,S.HideSectorMask,S.bShowWireframe,0);
	Proxy->Params.GlobalFlags = FVector4f(S.bEnableContact,S.bShowHeatmap,S.HeatmapRangeCm,S.RimWidthRatio);
	for (const auto& D : Colliders)
	{
		Proxy->Packed.Emplace(FVector3f(D.Center),D.Radius);
		Proxy->Packed.Emplace(FVector3f(D.AxisX),D.HalfExtents.X);
		Proxy->Packed.Emplace(FVector3f(D.AxisY),D.HalfExtents.Y);
		Proxy->Packed.Emplace(FVector3f(D.AxisZ),D.HalfExtents.Z);
		Proxy->Packed.Emplace(float(D.Shape),D.BevelRadius,D.Strength,D.SoftBandCm);
		Proxy->Packed.Emplace(FVector3f(D.ApproachDir),D.ApproachConfidence);
	}
	return Proxy;
}

