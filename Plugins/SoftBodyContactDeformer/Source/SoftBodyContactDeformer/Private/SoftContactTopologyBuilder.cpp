#include "SoftContactTopologyBuilder.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkinWeightVertexBuffer.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Async/ParallelFor.h"
#include "Misc/FileHelper.h"
#include "Serialization/MemoryReader.h"

namespace
{
using namespace SoftContact;
using FRing = TArray<uint32, TInlineAllocator<8>>;

FIntVector Cell(const FVector3f& P)
{
	return FIntVector(FMath::FloorToInt(P.X), FMath::FloorToInt(P.Y), FMath::FloorToInt(P.Z));
}

FVector4f Material(float H, float T, float D)
{
	H = FMath::Clamp(H, 0.f, 1.f);
	T = FMath::Clamp(T, 0.f, 1.f);
	D = FMath::Clamp(D, 0.f, 5.f);
	return FVector4f(H, T, D, D > 0 ? FMath::Square(1-H) / (.7f + .6f*T) : 0.f);
}

uint8 BoneSector(FString Name)
{
    Name=Name.ToLower();
    int Side=Name.EndsWith("_r")||Name.Contains("_r_")||Name.Contains("right")||Name.EndsWith(".r")?6:0;
    auto Has=[&](std::initializer_list<const TCHAR*> Keys){
        for(auto Key:Keys) if(Name.Contains(Key)) return true;
        return false;
    };
    if(Has({TEXT("neck"),TEXT("head"),TEXT("face"),TEXT("jaw"),TEXT("eye"),TEXT("lip_"),TEXT("hair_"),TEXT("tongue"),TEXT("mouth"),TEXT("brow"),TEXT("cheek"),TEXT("nose")}))return 0;
    if(Has({TEXT("pectoral"),TEXT("clavicle_pec"),TEXT("latissimus"),TEXT("clavicle_scap")}))return 1;
    if(Has({TEXT("metacarpal"),TEXT("hand"),TEXT("thumb"),TEXT("finger"),TEXT("index"),TEXT("pinky"),TEXT("ring"),TEXT("middle"),TEXT("palm")}))return 4+Side;
    if(Has({TEXT("lowerarm"),TEXT("forearm"),TEXT("elbow"),TEXT("pronation"),TEXT("radius")}))return 3+Side;
    if(Has({TEXT("upperarm"),TEXT("upper_arm"),TEXT("clavicle"),TEXT("shoulder"),TEXT("biceps"),TEXT("arm_margin"),TEXT("arm_glide")}))return 2+Side;
    if(Has({TEXT("thigh"),TEXT("upleg"),TEXT("quad_"),TEXT("adductor"),TEXT("trochanter")}))return 5+Side;
    if(Has({TEXT("calf"),TEXT("shin"),TEXT("knee"),TEXT("soleus"),TEXT("achilles")}))return 6+Side;
    if(Has({TEXT("foot"),TEXT("toe"),TEXT("ball"),TEXT("ankle")}))return 7+Side;
    if(Has({TEXT("spine"),TEXT("pelvis"),TEXT("chest"),TEXT("abdomen"),TEXT("torso"),TEXT("rib_"),TEXT("breast"),TEXT("belly"),TEXT("axilla")}))return 1;
    return 255;
}

void PairTriangles(FSoftContactLodData& D)
{
    auto P=[&](int I){return D.RestPositions[D.SolverToRepRenderVertex[I]];};
    struct FPair {int A,B,U,V,X,Y; float Score;};
    TArray<FPair> Candidates;
    TMap<uint64,int> Edges;
    auto Tri=MoveTemp(D.Faces);
    for(int T=0;T<Tri.Num();T+=4)for(int K=0;K<3;++K){
        int U=Tri[T+K],V=Tri[T+(K+1)%3],X=Tri[T+(K+2)%3];
        uint64 Key=(uint64(V)<<32)|uint32(U);
        if(const int* Reverse=Edges.Find(Key)){
            int B=*Reverse&~3,Y=Tri[B+((*Reverse%4+2)%3)];
            FVector3f E=P(V)-P(U),F=P(Y)-P(X);
            auto N=(E^(P(X)-P(U))).GetSafeNormal();
            auto M=((P(Y)-P(U))^E).GetSafeNormal();
            float Dot=N|M;
            if(Dot<.85f || E.SizeSquared()<.36f*F.SizeSquared() || F.SizeSquared()<.36f*E.SizeSquared())continue;
            if((((P(U)-P(X))^F)|N)<=0 || ((F^(P(V)-P(X)))|N)<=0)continue;
            float MaxEdge=FMath::Max(FMath::Max((P(X)-P(U)).SizeSquared(),(P(X)-P(V)).SizeSquared()),
                                     FMath::Max((P(Y)-P(U)).SizeSquared(),(P(Y)-P(V)).SizeSquared()));
            Candidates.Add({T,B,U,V,X,Y,E.SizeSquared()/MaxEdge+Dot});
        }else Edges.Add((uint64(U)<<32)|uint32(V),T+K);
    }
    Candidates.Sort([](const FPair& A,const FPair& B){return A.Score>B.Score;});
    TBitArray<> Used(false,Tri.Num());
    for(auto C:Candidates)if(!Used[C.A]&&!Used[C.B]){
        D.Faces.Append({C.U,C.Y,C.V,C.X});
        Used[C.A]=true;Used[C.B]=true;
    }
    int Q=D.Faces.Num()/4;
    for(int I=0;I<Tri.Num();I+=4)if(!Used[I])D.Faces.Append(Tri.GetData()+I,4);
    UE_LOG(LogTemp,Display,TEXT("SoftContact triangles=%d quads=%d paired=%.3f%%"),Tri.Num()/4,Q,800.*Q/FMath::Max(1,Tri.Num()));
}

struct FCage
{
	TArray<int32> Faces,Regions;
	TArray<FVector3f> Positions;
	TArray<FVector4f> Materials;
	TMap<FIntVector, TArray<int32>> Cells;

	bool Load(const FString& Path, bool High)
	{
		TArray<uint8> Bytes;
		if (Path.IsEmpty() || !FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 28 ||
			FMemory::Memcmp(Bytes.GetData(), "HPROF016", 8)) return false;

		FMemoryReader Reader(Bytes);
		Reader.Seek(8);
		for (int32 Expected : {15095,15068,60326,60272,376531})
		{
			int32 Value;
			Reader << Value;
			if (Value != Expected) return false;
		}
		const int32 N = High ? 60326 : 15095;
		if (High) Reader.Seek(28 + 15095*52 + 15068*16);
		const int32 Skip = ((High ? 60272 : 15068)*4 + N)*sizeof(int32);
		if (Bytes.Num() < Reader.Tell() + N*48 + Skip) return false;
		for (int32 I=0; I<N; ++I)
		{
			double X,Y,Z;
			Reader << X << Y << Z;
			Positions.Emplace(-Y*.1, -X*.1, Z*.1);
			Cells.FindOrAdd(Cell(Positions.Last()*4)).Add(I);
		}
		Faces.SetNum((High?60272:15068)*4);
        Regions.SetNum(N);
        Reader.Serialize(Faces.GetData(),Faces.Num()*4);
        Reader.Serialize(Regions.GetData(),N*4);
		for (int32 I=0; I<N; ++I)
		{
			double H,T,D;
			Reader << H << T << D;
			Materials.Add(Material(H,T,D*.1));
		}
		return true;
	}

	int32 Nearest(FVector3f P) const
	{
		float Best = .0625f;
		int32 Id = INDEX_NONE;
		const FIntVector Key = Cell(P*4);
		for (int X=-1; X<=1; ++X)
		for (int Y=-1; Y<=1; ++Y)
		for (int Z=-1; Z<=1; ++Z)
		if (const auto* Bucket = Cells.Find(Key+FIntVector(X,Y,Z)))
		{
			for (int32 I : *Bucket)
			{
				float D = FVector3f::DistSquared(P,Positions[I]);
				if (D <= Best) { Best = D; Id = I; }
			}
		}
		return Id;
	}
};

void Neighborhood(uint32 V, const TArray<FRing>& Graph, FVector3f Normal, FSoftContactLodData& Data, TArray<float>& Best)
{
	const auto& P = Data.RestPositions;
	FVector3f X,Y;
	if (!Normal.Normalize()) Normal = FVector3f::UpVector;
	Normal.FindBestAxisVectors(X,Y);
	Y = Normal ^ X;
	FRing Fan = Graph[V];
	auto Angle = [&](uint32 I) { FVector3f D = P[I]-P[V]; return FMath::Atan2(D|Y,D|X); };
	Fan.Sort([&](uint32 A,uint32 B){ return Angle(A) < Angle(B); });
	int32 Count = FMath::Min(MaxOneRingNeighbors,Fan.Num());
	Data.OneRingNeighborCounts[V] = Count;
	for (int32 K=0; K<Count; ++K)
		Data.OneRingNeighborIds[V*MaxOneRingNeighbors+K] = Fan[K*Fan.Num()/Count];

	struct FVisit { uint32 Id; float Dist; };
	auto Closer = [](FVisit A,FVisit B){ return A.Dist < B.Dist; };
	TArray<FVisit,TInlineAllocator<128>> Queue;
	TArray<FVisit,TInlineAllocator<48>> Direct, Outer;
	TArray<uint32,TInlineAllocator<128>> Touched;
	int32 Expanded = 0;
	Best[V] = 0;
	Touched.Add(V);
	Queue.Add(FVisit{V,0});
	while (!Queue.IsEmpty() && Expanded<96)
	{
		FVisit A;
		Queue.HeapPop(A,Closer,EAllowShrinking::No);
		if (A.Dist > Best[A.Id]) continue;
		++Expanded;
		if (A.Id != V) (Graph[V].Contains(A.Id) ? Direct : Outer).Add(A);
		for (uint32 B : Graph[A.Id])
		{
			if (Best[B] <= A.Dist) continue;
			float D = A.Dist + FVector3f::Distance(P[A.Id],P[B]);
			if (D <= 3.5f && D < Best[B])
			{
				if (Best[B] == MAX_flt) Touched.Add(B);
				Best[B] = D;
				Queue.HeapPush(FVisit{B,D},Closer);
			}
		}
	}
	for (uint32 Id : Touched) Best[Id] = MAX_flt;
	auto Append = [&](const auto& List)
	{
		int32 N = FMath::Min(List.Num(),MaxGeodesicNeighbors-int32(Data.GeodesicNeighborCounts[V]));
		for (int32 K=0; K<N; ++K)
		{
			const FVisit& A = List[((K+1)*List.Num()-1)/N];
			uint32 Offset = V*MaxGeodesicNeighbors + Data.GeodesicNeighborCounts[V]++;
			Data.GeodesicNeighborIds[Offset] = A.Id;
			Data.GeodesicNeighborDists[Offset] = A.Dist;
		}
	};
	Append(Direct);
	Append(Outer);
}
}

FSoftContactLodPtr USoftContactTopologyBuilder::Build(USkeletalMesh* Mesh, int32 LodIndex,
	const FSoftContactSolverSettings& Settings, bool UseColors, const TArray<FString>& Exclusions,
	const FString& ProfilePath, FString* Report)
{
	using namespace SoftContact;
	const double Start = FPlatformTime::Seconds();
	const auto* Render = Mesh ? Mesh->GetResourceForRendering() : nullptr;
	if (!Render || !Render->LODRenderData.IsValidIndex(LodIndex)) return {};
	const auto& Lod = Render->LODRenderData[LodIndex];
	const auto& Buffers = Lod.StaticVertexBuffers;
	const auto& Positions = Buffers.PositionVertexBuffer;
	const auto& Colors = Buffers.ColorVertexBuffer;
	const auto* Indices = Lod.MultiSizeIndexContainer.GetIndexBuffer();
	const int32 N = Positions.GetNumVertices();
	if (!N || !Positions.GetVertexData() || !Indices || !Indices->GetResourceDataSize() || !Indices->Num() ||
		!Buffers.StaticMeshVertexBuffer.GetTangentData()) return {};

	auto Result = MakeShared<FSoftContactLodData,ESPMode::ThreadSafe>();
	auto& D = *Result;
	D.NumVertices = N;
    if(!Mesh->GetName().StartsWith(TEXT("SK_Hero16"))){
        int Head=Mesh->GetRefSkeleton().FindBoneIndex(TEXT("head"));
        if(Mesh->GetRefBasesInvMatrix().IsValidIndex(Head)){
            // Separate head meshes often end at the shoulder. Estimate crown height from the head joint.
            D.ReferenceHeightCm=Mesh->GetRefBasesInvMatrix()[Head].Inverse().GetOrigin().Z*1.10;
        }
    }
	D.CanonicalVertex.SetNum(N);
	D.RestPositions.SetNum(N);
	D.SoftMaterials.SetNum(N);
	D.OneRingNeighborCounts.SetNumZeroed(N);
	D.OneRingNeighborIds.SetNumZeroed(N*MaxOneRingNeighbors);
	D.GeodesicNeighborCounts.SetNumZeroed(N);
	D.GeodesicNeighborIds.SetNumZeroed(N*MaxGeodesicNeighbors);
	D.GeodesicNeighborDists.SetNumZeroed(N*MaxGeodesicNeighbors);
	TMap<FIntVector,uint32> Weld;
	Weld.Reserve(N);
	TArray<FRing> Graph;
	Graph.SetNum(N);
	for (int32 I=0; I<N; ++I)
	{
		const FVector3f P = Positions.VertexPosition(I);
		uint32 V = D.CanonicalVertex[I] = Weld.FindOrAdd(Cell(P*1000),I);
		D.RestPositions[I] = Positions.VertexPosition(V);
	}
	FCage Cage;
	const bool Hero=Mesh->GetName().StartsWith(TEXT("SK_Hero16"));
    const bool Profile = D.bHero = Hero && !Settings.bUseGenericAutoSectors && Cage.Load(ProfilePath,N>85000);
    D.VertexSector.Init(1,N);
    D.RenderToSolverVertex.Init(-1,N);
    const auto* Weights=Lod.GetSkinWeightVertexBuffer();
    TArray<uint8> BoneSectors,Details,BoneDetails;
    Details.Init(0,N);
    if(!Weights || !Weights->GetDataVertexBuffer()->GetWeightData())return {};
    if(!Profile){
        for(auto& B:Mesh->GetRefSkeleton().GetRefBoneInfo()){
            uint8 Sector=BoneSector(B.Name.ToString());
            if(Sector==255)Sector=BoneSectors.IsValidIndex(B.ParentIndex)?BoneSectors[B.ParentIndex]:1;
            BoneSectors.Add(Sector);
            FString Name=B.Name.ToString().ToLower();
            int Detail=0;
            if(Sector==1&&(Name==TEXT("pelvis")||Name==TEXT("spine_01")||Name==TEXT("spine_02")||Name==TEXT("spine_03")))Detail=3;
            if((Sector==4||Sector==10)&&!Name.Contains(TEXT("metacarpal"))){
                int R=Sector==4?9:20;
                for(auto Digit:{TEXT("thumb"),TEXT("index"),TEXT("middle"),TEXT("ring"),TEXT("pinky")}){
                    if(Name.Contains(Digit))Detail=R;
                    ++R;
                }
            }
            BoneDetails.Add(Detail);
        }
    }else{
        D.Faces=MoveTemp(Cage.Faces);
        D.Regions=MoveTemp(Cage.Regions);
        D.SolverToRepRenderVertex.Init(-1,D.Regions.Num());
    }
	TArray<uint8> Rigid;
	Rigid.Init(1,N);
	const auto* Info = Mesh->GetLODInfo(LodIndex);
	for (int32 S=0; S<Lod.RenderSections.Num(); ++S)
	{
		const auto& Section = Lod.RenderSections[S];
		int32 Slot = Section.MaterialIndex;
		if (Info && Info->LODMaterialMap.IsValidIndex(S) && Info->LODMaterialMap[S] >= 0) Slot = Info->LODMaterialMap[S];
		FString Name = Mesh->GetMaterials().IsValidIndex(Slot) ? Mesh->GetMaterials()[Slot].MaterialSlotName.ToString() : FString();
		bool Excluded = Hero ? Slot != 0 : Exclusions.ContainsByPredicate([&](const FString& K){ return !K.IsEmpty() && Name.Contains(K); });
		for (uint32 J=0; J<Section.NumVertices && Section.BaseVertexIndex+J<uint32(N); ++J)
			{
            int I=Section.BaseVertexIndex+J;
            Rigid[I]=Excluded;
            if(Excluded || Profile)continue;
            uint32 Best=0;
            for(uint32 K=0;K<Weights->GetMaxBoneInfluences();++K){
                uint32 W=Weights->GetBoneWeight(I,K);
                if(W<=Best)continue;
                Best=W;
                int B=Weights->GetBoneIndex(I,K);
                if(Section.BoneMap.IsValidIndex(B)&&BoneSectors.IsValidIndex(Section.BoneMap[B])){
                    D.VertexSector[I]=BoneSectors[Section.BoneMap[B]];
                    Details[I]=BoneDetails[Section.BoneMap[B]];
                }
            }
        }
		for (uint32 T=0; T<Section.NumTriangles; ++T)
		{
			uint32 Base = Section.BaseIndex+T*3;
			if (Base+2 >= uint32(Indices->Num())) return {};
			uint32 V[3];
			for (int K=0; K<3; ++K)
			{
				uint32 Id = Indices->Get(Base+K);
				if (Id>=uint32(N)) return {};
				V[K] = D.CanonicalVertex[Id];
			}
			for (int K=0; K<3; ++K)
			{
				uint32 A=V[K], B=V[(K+1)%3];
				if (A!=B) { Graph[A].AddUnique(B); Graph[B].AddUnique(A); }
			}
		}
	}
	const bool HasColors = UseColors && Colors.GetNumVertices()==uint32(N) && Colors.GetVertexData();
	TArray<uint8> Hits;
	Hits.SetNumZeroed(N);
	ParallelFor(N,[&](int32 I)
	{
		FVector4f M = Material(1,1,0);
		if (!Rigid[I])
		{
			if (Profile)
			{
				int32 Id = Cage.Nearest(D.RestPositions[I]);
				if (Id != INDEX_NONE) { 
					Hits[I]=1;
					const FVector4f Raw = Cage.Materials[Id];
					if (Raw.Z >= .15f && Raw.X < .72f)
						M = Material(FMath::Min(.48f,Raw.X),Raw.Y,FMath::Max(Raw.Z*Settings.DepthScale,Settings.MinSoftTissueDepthCm));
					else if (Raw.Z >= .15f) M = Raw;
				 }
			}
			else if (HasColors)
			{
				const FColor C = Colors.VertexColor(I);
				M = Material(C.R/255.f,C.G/255.f,C.B/51.f);
			}
			else {
                int G=D.VertexSector[I];if(G>=8)G-=6;
                M=G==1?Material(.16f,.55f,2.4f):G==5?Material(.22f,.5f,1.8f):
                    (G==2||G==3||G==6)?Material(.30f,.45f,G==3?1.1f:1.4f):Material(.65f,.35f,.4f);
            }
		}
		D.SoftMaterials[I] = M;
	});
	TMap<uint32,int32> Unique;
    const int RegionMap[]={0,1,6,7,8,14,15,16,17,18,19,25,26,27};
    float ErrorMM=0;
    for(int I=0;I<N;++I)if(!Rigid[I]){
        int Id=Profile?Cage.Nearest(D.RestPositions[I]):Unique.FindOrAdd(D.CanonicalVertex[I],Unique.Num());
        if(Id<0)continue;
        if(Profile){
            int R=D.Regions[Id],J=(R-6)%11;
            D.VertexSector[I]=R<6?(R?1:0):2+((R-6)/11)*6+(J<2?J:J<=7?2:J-5);
            ErrorMM=FMath::Max(ErrorMM,(Cage.Positions[Id]-D.RestPositions[I]).Size()*10.f);
            D.SolverToRepRenderVertex[Id]=I;
        }else if(Id==D.Regions.Num()){
            D.Regions.Add(Details[I]?Details[I]:RegionMap[D.VertexSector[I]]);
            D.SolverToRepRenderVertex.Add(I);
        }
        D.RenderToSolverVertex[I]=Id;
    }
    if(!Profile)for(int T=0;T+2<int32(Indices->Num());T+=3){
        int A=D.RenderToSolverVertex[Indices->Get(T)],B=D.RenderToSolverVertex[Indices->Get(T+1)],C=D.RenderToSolverVertex[Indices->Get(T+2)];
        if(A>=0&&B>=0&&C>=0&&A!=B&&B!=C&&C!=A)D.Faces.Append({A,B,C,C});
    }
    if(!Profile)PairTriangles(D);
    TArray<int32> Sections;
    Sections.Init(-1,N);
    for(int S=0;S<Lod.RenderSections.Num();++S){
        auto& Part=Lod.RenderSections[S];
        for(uint32 V=0;V<Part.NumVertices;++V)Sections[Part.BaseVertexIndex+V]=S;
    }
    int Counts[14]={};
    for(int I=0;I<D.Regions.Num();++I){
        int V=D.SolverToRepRenderVertex[I];
        if(V<0){UE_LOG(LogTemp,Error,TEXT("Missing solver point %d"),I);return {};}
        ++Counts[D.VertexSector[V]];
        auto& Section=Lod.RenderSections[Sections[V]];
        D.WeightOffsets.Add(D.Weights.Num());
        for(uint32 K=0;K<Weights->GetMaxBoneInfluences();++K){
            uint16 W=Weights->GetBoneWeight(V,K);
            if(!W)continue;
            int B=Weights->GetBoneIndex(V,K);
            if(Section.BoneMap.IsValidIndex(B))D.Weights.Add({Section.BoneMap[B],W/65535.f});
        }
        auto P=D.RestPositions[V];auto M=Profile?Cage.Materials[I]:D.SoftMaterials[V];
        D.BindMM.Append({-10.*P.Y,-10.*P.X,10.*P.Z});
        D.MaterialsMM.Append({double(M.X),double(M.Y),10.*M.Z});
    }
    D.WeightOffsets.Add(D.Weights.Num());
    FString Distribution;
    for(int C:Counts)Distribution+=FString::Printf(TEXT(" %d"),C);
    UE_LOG(LogTemp,Display,TEXT("SoftContact Hero=%d RestErrorMM=%f sectors%s"),Profile,ErrorMM,*Distribution);
    if(!ensure(ErrorMM<.05f))return {};
    for(uint8 G:D.VertexSector)D.SectorBuffer.Add(G);
    // Reuse a distance table per batch and reset only visited entries after each search.
	constexpr int32 BatchSize = 1024;
	ParallelFor(FMath::DivideAndRoundUp(N,BatchSize),[&](int32 Batch)
	{
		TArray<float> Best;
		Best.Init(MAX_flt,N);
		const int32 End = FMath::Min(N,(Batch+1)*BatchSize);
		for (int32 I=Batch*BatchSize; I<End; ++I)
			if (!Rigid[I] && D.CanonicalVertex[I]==uint32(I))
				Neighborhood(I,Graph,FVector3f(Buffers.StaticMeshVertexBuffer.VertexTangentZ(I)),D,Best);
	});
	int32 Matched=0, Total=0;
	for (int32 I=0; I<N; ++I)
	{
		const uint32 V = D.CanonicalVertex[I];
		if (V!=uint32(I))
		{
			D.OneRingNeighborCounts[I]=D.OneRingNeighborCounts[V];
			D.GeodesicNeighborCounts[I]=D.GeodesicNeighborCounts[V];
			auto Copy = [&](auto& A,int32 Stride)
			{
				FMemory::Memcpy(&A[I*Stride],&A[V*Stride],Stride*sizeof(A[0]));
			};
			Copy(D.OneRingNeighborIds,MaxOneRingNeighbors);
			Copy(D.GeodesicNeighborIds,MaxGeodesicNeighbors);
			Copy(D.GeodesicNeighborDists,MaxGeodesicNeighbors);
		}
		Matched += Hits[I];
		Total += D.GeodesicNeighborCounts[I];
	}
	if (Report) *Report = FString::Printf(TEXT("vertices=%d welded=%d profile=%d hits=%d meanGeodesic=%.3f ms=%.2f"),
		N,Weld.Num(),int(Profile),Matched,double(Total)/N,(FPlatformTime::Seconds()-Start)*1000);
	return Result;
}

FString USoftContactTopologyBuilder::InspectTopology(USkeletalMesh* Mesh,int32 LodIndex,FString ProfileRelativePath)
{
	FString Report = TEXT("Unavailable LOD or CPU buffers");
	Build(Mesh,LodIndex,{},false,{},FPaths::ProjectContentDir()/ProfileRelativePath,&Report);
	return Report;
}



bool USoftContactTopologyBuilder::ExportWireData(USkeletalMesh* Mesh,FString Path)
{
    if(!Mesh||!Mesh->GetResourceForRendering())return false;
    const auto& L=Mesh->GetResourceForRendering()->LODRenderData[0];
    auto& B=L.StaticVertexBuffers;
    auto* Indices=L.MultiSizeIndexContainer.GetIndexBuffer();
    bool Hero=Mesh->GetName()==TEXT("SK_Hero16_SubD1");
    FCage Cage;
    if(Hero&&!Cage.Load(FPaths::ProjectContentDir()/TEXT("Hero/Data/profile.bin"),true))return false;
    TUniquePtr<FArchive> Out(IFileManager::Get().CreateFileWriter(*Path));
    if(!Out||!Indices)return false;
    int32 N=B.PositionVertexBuffer.GetNumVertices(),UVs=FMath::Min(4,int(B.StaticMeshVertexBuffer.GetNumTexCoords()));
    *Out<<N<<UVs;
    TMap<FIntVector,int32> Unique;
    for(int I=0;I<N;++I){
        FVector3f P=B.PositionVertexBuffer.VertexPosition(I);
        int Id=Hero?Cage.Nearest(P):Unique.FindOrAdd(Cell(P*1000),Unique.Num());
        *Out<<Id<<P.X<<P.Y<<P.Z;
        for(int K=0;K<UVs;++K){
            auto UV=B.StaticMeshVertexBuffer.GetVertexUV(I,K);
            *Out<<UV.X<<UV.Y;
        }
    }
    for(auto& Section:L.RenderSections)if(!Hero||Section.MaterialIndex==0)
        for(uint32 J=0;J<3*Section.NumTriangles;++J){
            uint32 Id=Indices->Get(Section.BaseIndex+J);
            *Out<<Id;
        }
    if(!Hero && Mesh->GetName().StartsWith(TEXT("SKM_MH_Body"))){
        auto D=Build(Mesh,0,{},false,{},TEXT(""));
        if(!D)return false;
        TUniquePtr<FArchive> Aux(IFileManager::Get().CreateFileWriter(*(Path+TEXT(".aux"))));
        if(!Aux)return false;
        auto Write=[&](const auto& Array){
            int Count=Array.Num();
            *Aux<<Count;
            Aux->Serialize((void*)Array.GetData(),Count*sizeof(Array[0]));
        };
        Write(D->Faces); Write(D->WeightOffsets); Write(D->Weights);
        FString Bones;
        auto& Ref=Mesh->GetRefSkeleton();
        for(int I=0;I<Ref.GetRawBoneNum();++I){
            auto T=Ref.GetRefBonePose()[I];
            auto V=T.GetTranslation();auto Q=T.GetRotation();
            Bones+=FString::Printf(TEXT("%s %d %.9f %.9f %.9f %.9f %.9f %.9f %.9f\n"),*Ref.GetBoneName(I).ToString(),Ref.GetParentIndex(I),V.X,V.Y,V.Z,Q.X,Q.Y,Q.Z,Q.W);
        }
        FFileHelper::SaveStringToFile(Bones,*(Path+TEXT(".bones")));
        UE_LOG(LogTemp,Display,TEXT("MH bones=%d\n%s"),Ref.GetRawBoneNum(),*Bones);
    }
    return Out->Close();
}

#if WITH_EDITOR
#include "Rendering/SkeletalMeshLODImporterData.h"
#endif
bool USoftContactTopologyBuilder::ImportSubdivision(USkeletalMesh* Mesh,FString Path)
{
#if WITH_EDITOR
    UE_LOG(LogTemp,Display,TEXT("Importing %s"),*GetPathNameSafe(Mesh));
    if(!Mesh||!Mesh->GetPathName().StartsWith(TEXT("/Game/MetaHumanTest/Rig/SKM_MH_Body_SubD1.")))return false;
    TArray<uint8> Bytes;
    if(!FFileHelper::LoadFileToArray(Bytes,*Path)||Bytes.Num()<12)return false;
    FMemoryReader R(Bytes);
    int N,F,W;R<<N<<F<<W;
    if(N<=0||F<=0||W<=0||12+12LL*N+36LL*F+12LL*W!=Bytes.Num())return false;
    FMeshDescription Old,NewMesh;
    if(!Mesh->CloneMeshDescription(0,Old))return false;
    auto Source=FSkeletalMeshImportData::CreateFromMeshDescription(Old);
    UE_LOG(LogTemp,Display,TEXT("Source bones=%d points=%d"),Source.RefBonesBinary.Num(),Source.Points.Num());
    FSkeletalMeshImportData Data;
    Data.Materials=Source.Materials;    const auto& Ref=Mesh->GetRefSkeleton();
    for(int I=0;I<Ref.GetRawBoneNum();++I){
        auto& B=Data.RefBonesBinary.AddDefaulted_GetRef();
        B.Name=Ref.GetBoneName(I).ToString();
        B.ParentIndex=Ref.GetParentIndex(I);
        B.Flags=0;
        B.NumChildren=0;
        B.BonePos.Transform=FTransform3f(Ref.GetRefBonePose()[I]);
        if(B.ParentIndex>=0)++Data.RefBonesBinary[B.ParentIndex].NumChildren;
    }
    Data.NumTexCoords=1;Data.MaxMaterialIndex=0;
    Data.bHasNormals=Data.bHasTangents=Data.bHasVertexColors=false;
    Data.Points.SetNum(N);
    R.Serialize(Data.Points.GetData(),12*N);
    for(int I=0;I<N;++I)Data.PointToRawMap.Add(I);
    for(int I=0;I<W;++I){
        auto& A=Data.Influences.AddDefaulted_GetRef();
        R<<A.VertexIndex<<A.BoneIndex<<A.Weight;
        if(!Data.Points.IsValidIndex(A.VertexIndex)||!Data.RefBonesBinary.IsValidIndex(A.BoneIndex)||!FMath::IsFinite(A.Weight))return false;
    }
    for(int I=0;I<F;++I){
        auto& T=Data.Faces.AddZeroed_GetRef();T.SmoothingGroups=1;
        for(int J=0;J<3;++J){
            T.WedgeIndex[J]=Data.Wedges.Num();
            auto& V=Data.Wedges.AddZeroed_GetRef();
            R<<V.VertexIndex<<V.UVs[0].X<<V.UVs[0].Y;
            if(V.VertexIndex>=uint32(N))return false;
            V.Color=FColor::White;
        }
    }
    auto& Settings=Mesh->GetLODInfo(0)->BuildSettings;
    Settings.bRecomputeNormals=Settings.bRecomputeTangents=true;
    UE_LOG(LogTemp,Display,TEXT("Read Subdivision"));
    if(!Data.GetMeshDescription(Mesh,&Settings,NewMesh))return false;
    Mesh->PreEditChange(nullptr);
    Mesh->CreateMeshDescription(0,MoveTemp(NewMesh));
    bool Ok=Mesh->CommitMeshDescription(0);
    Mesh->PostEditChange();
    return Ok;
#else
    return false;
#endif
}




bool USoftContactTopologyBuilder::FitCollar(USkeletalMesh* FaceMesh,USkeletalMesh* BodyMesh,FString Path)
{
#if WITH_EDITOR
    if(!FaceMesh||!BodyMesh||!FaceMesh->GetPathName().StartsWith(TEXT("/Game/MetaHumanTest/Rig/SKM_MH_Face.")))return false;
    // Fit in leader space, then invert the blended bind-to-leader transform per vertex.
    TArray<uint8> Bytes;
    if(!FFileHelper::LoadFileToArray(Bytes,*Path)||Bytes.Num()%24||Bytes.IsEmpty())return false;
    FMemoryReader R(Bytes);
    TMap<FIntVector,FVector3f> Targets;
    while(!R.AtEnd()){
        FVector3f P,Q;R<<P.X<<P.Y<<P.Z<<Q.X<<Q.Y<<Q.Z;
        Targets.Add(Cell(P*1000),Q);
    }
    auto* Source=LoadObject<USkeletalMesh>(nullptr,TEXT("/MetaHumanCharacter/Face/SKM_Face.SKM_Face"));
    FMeshDescription Desc;
    if(!Source||!Source->CloneMeshDescription(0,Desc))return false;
    auto& L=Source->GetResourceForRendering()->LODRenderData[0];
    auto* Skin=L.GetSkinWeightVertexBuffer();
    auto& Ref=Source->GetRefSkeleton();
    auto& Leader=BodyMesh->GetRefSkeleton();
    TArray<FMatrix44f> Maps;
    for(int I=0;I<Ref.GetRawBoneNum();++I){
        int J=Leader.FindBoneIndex(Ref.GetBoneName(I));
        if(J>=0)Maps.Add(Source->GetRefBasesInvMatrix()[I]*BodyMesh->GetRefBasesInvMatrix()[J].Inverse());
        else {const auto Parent=Ref.GetParentIndex(I)>=0?Maps[Ref.GetParentIndex(I)]:FMatrix44f::Identity;Maps.Add(Parent);}
    }
    TMap<FIntVector,FVector3f> Updates;
    for(auto& Section:L.RenderSections)for(uint32 J=0;J<Section.NumVertices;++J){
        int I=Section.BaseVertexIndex+J;
        auto P=L.StaticVertexBuffers.PositionVertexBuffer.VertexPosition(I);
        auto Key=Cell(P*1000);
        auto* Goal=Targets.Find(Key);
        if(!Goal)continue;
        FMatrix44f M(ForceInit);
        for(uint32 K=0;K<Skin->GetMaxBoneInfluences();++K){
            float W=Skin->GetBoneWeight(I,K)/65535.f;
            if(W>0)M=M+Maps[Section.BoneMap[Skin->GetBoneIndex(I,K)]]*W;
        }
        float Fade=FMath::SmoothStep(142.5f,151.f,P.Z);
        Updates.Add(Key,FMath::Lerp(FVector3f(M.Inverse().TransformPosition(*Goal)),P,Fade));
    }
    auto Positions=Desc.GetVertexPositions();
    int Changed=0;
    for(auto I:Desc.Vertices().GetElementIDs()){
        if(auto* Q=Updates.Find(Cell(Positions[I]*1000))){Positions[I]=*Q;++Changed;}
    }
    UE_LOG(LogTemp,Display,TEXT("Fitted collar %d/%d"),Changed,Targets.Num());
    if(Changed<92)return false;
    FaceMesh->PreEditChange(nullptr);
    FaceMesh->CreateMeshDescription(0,MoveTemp(Desc));
    bool Ok=FaceMesh->CommitMeshDescription(0);
    FaceMesh->PostEditChange();
    return Ok;
#else
    return false;
#endif
}


