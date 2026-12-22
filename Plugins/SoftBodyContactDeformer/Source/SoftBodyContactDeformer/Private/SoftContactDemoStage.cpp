#include "SoftContactDemoStage.h"
#include "ComputeFramework/ComputeGraph.h"
#include "ComputeFramework/ComputeFramework.h"
#include "Materials/Material.h"
#include "ShaderCompiler.h"
#include "UObject/UObjectHash.h"
#include "SoftContactBodyComponent.h"
#include "SoftContactColliderComponent.h"
#include "SoftContactDemoHUD.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Animation/AnimSequence.h"
#include "Animation/MeshDeformer.h"
#include "Animation/MorphTarget.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/PlayerController.h"
#include "UnrealClient.h"
#include "Animation/MeshDeformerInstance.h"
#include "Animation/MeshDeformerGeometryReadback.h"

ASoftContactDemoGameMode::ASoftContactDemoGameMode()
{
    DefaultPawnClass=nullptr;
    HUDClass=ASoftContactDemoHUD::StaticClass();
}

ASoftContactDemoStage::ASoftContactDemoStage()
{
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.TickGroup=TG_PostPhysics;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    Hero=CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Hero"));
    Hero->SetupAttachment(RootComponent);
    Body=CreateDefaultSubobject<USoftContactBodyComponent>(TEXT("Contact"));
    Camera=CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
    Camera->SetupAttachment(RootComponent);
    for(int i=0;i<2;++i)
    {
        auto* Tool=CreateDefaultSubobject<USoftContactColliderComponent>(i?TEXT("Box"):TEXT("Ball"));
        Tool->SetupAttachment(RootComponent);
        Tools.Add(Tool);
        auto* Shape=CreateDefaultSubobject<UStaticMeshComponent>(i?TEXT("CubeVisual"):TEXT("SphereVisual"));
        Shape->SetupAttachment(Tool);
        Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Shapes.Add(Shape);
    }
}

void ASoftContactDemoStage::BeginPlay()
{
    Super::BeginPlay();
    RigTest=FParse::Param(FCommandLine::Get(),TEXT("SoftRigTest"));
    UxTest=FParse::Param(FCommandLine::Get(),TEXT("SoftUxTest"));
    QA=FParse::Param(FCommandLine::Get(),TEXT("SoftContactQA"));
    Meta=FParse::Param(FCommandLine::Get(),TEXT("SoftMetaHuman"))||GetWorld()->GetMapName().Contains(TEXT("MetaHumanSoftContactSandbox"));
    Body->SolverSettings.bUseGenericAutoSectors=Meta||FParse::Param(FCommandLine::Get(),TEXT("SoftGeneric"));
    FParse::Value(FCommandLine::Get(),TEXT("SoftCapture="),Capture);
    FrameCount=Meta?59:179;
    Hero->SetCastShadow(false);
    for(TActorIterator<AActor> It(GetWorld());It;++It)
    {
        auto Disable=[](ULightComponentBase* Light){
            Light->SetCastShadows(false);
            Light->CastDynamicShadows=false;
            Light->CastStaticShadows=false;
        };
        TInlineComponentArray<UDirectionalLightComponent*> Lights(*It);
        for(auto* L:Lights)
        {
            Disable(L);
            auto Match=[&](FName Name){return It->ActorHasTag(Name)||It->GetActorNameOrLabel()==Name.ToString();};
            if(Match(TEXT("SC_Key"))) KeyLight=L;
            if(Match(TEXT("SC_Fill"))) FillLight=L;
            if(Match(TEXT("SC_Rim"))) RimLight=L;
        }
        TInlineComponentArray<USkyLightComponent*> Skies(*It);
        for(auto* L:Skies)
        {
            Disable(L);
            SkyLight=L;
            L->SetIntensity(1.f);
            L->bLowerHemisphereIsBlack=false;
            L->LowerHemisphereColor=FLinearColor(.32f,.35f,.4f);
            L->MarkRenderStateDirty();
        }
    }
    Cutout=LoadObject<UMaterialInterface>(nullptr,Meta?TEXT("/Game/MetaHumanTest/Looks/MI_MH_SoftContactSkin_ArmCutout.MI_MH_SoftContactSkin_ArmCutout"):TEXT("/Game/Hero/Looks/M_SoftContactSkin_ArmCutout.M_SoftContactSkin_ArmCutout"));
    if(Meta){
        Low=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/MetaHumanTest/Rig/SKM_MH_Body.SKM_MH_Body"));
        High=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/MetaHumanTest/Rig/SKM_MH_Body_SubD1.SKM_MH_Body_SubD1"),nullptr,LOAD_NoWarn);
    }else{
    Low=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/Hero/Rig/SK_Hero16.SK_Hero16"));
    High=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/Hero/Rig/SK_Hero16_SubD1.SK_Hero16_SubD1"),nullptr,LOAD_NoWarn);
    }
    if(FParse::Param(FCommandLine::Get(),TEXT("SoftGpuSdf")))Body->SolverSettings.SolverMode=ESoftContactSolverMode::GpuSdf;
    Hero->SetSkeletalMesh(High&&!FParse::Param(FCommandLine::Get(),TEXT("SoftLow"))?High.Get():Low.Get());
    Hero->VisibilityBasedAnimTickOption=EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    Hero->bComponentUseFixedSkelBounds=false;
    Hero->SetForcedLOD(1);
    Hero->SetAnimationMode(EAnimationMode::AnimationSingleNode);
    Skin=Hero->CreateDynamicMaterialInstance(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Hero/Looks/M_SoftContactSkin.M_SoftContactSkin")));
    if(Meta){
        Face=NewObject<USkeletalMeshComponent>(this,TEXT("MHFace"));
        Face->SetCastShadow(false);
        Face->SetupAttachment(Hero);
        Face->SetSkeletalMesh(LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/MetaHumanTest/Rig/SKM_MH_Face.SKM_MH_Face")));
        Face->SetForcedLOD(1);
        Face->RegisterComponent();
        Face->SetLeaderPoseComponent(Hero);
        Face->SetMaterial(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Hero/Looks/M_SoftContactSkin.M_SoftContactSkin")));
        Skin=Hero->CreateDynamicMaterialInstance(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/MetaHumanTest/Looks/MI_MH_SoftContactSkin.MI_MH_SoftContactSkin")));
    }
    auto* Graph=LoadObject<UMeshDeformer>(nullptr,TEXT("/Game/Hero/Deformer/DG_SoftBodyContact.DG_SoftBodyContact"));
#if WITH_EDITOR
    // Only the transient copies need the extra usage permutation in editor -game.
    for(int32 Slot=1;Slot<Hero->GetNumMaterials();++Slot)
    {
        if(auto* BaseMaterial=Cast<UMaterial>(Hero->GetMaterial(Slot)))
        {
            UMaterial* Copy=DuplicateObject<UMaterial>(BaseMaterial,GetTransientPackage());
            Copy->SetUsageByFlag(MATUSAGE_MeshDeformer,true);
            Copy->PostEditChange();
            Hero->SetMaterial(Slot,Copy);
        }
    }
#endif
    Hero->SetMeshDeformer(Graph);
    UE_LOG(LogTemp,Display,TEXT("SoftQA graph=%s instance=%d"),*GetNameSafe(Graph),Hero->GetMeshDeformerInstance()!=nullptr);
    Tools[0]->Radius=4;
    Tools[1]->Shape=ESoftContactShape::RoundedBox;
    Tools[1]->BoxHalfExtents=FVector(3.6);
    Tools[1]->BevelRadius=.28f;
    Body->ManualColliders=Tools;
    for(int i=0;i<2;++i)
    {
        Shapes[i]->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,i?TEXT("/Engine/BasicShapes/Cube.Cube"):TEXT("/Engine/BasicShapes/Sphere.Sphere")));
        Shapes[i]->SetRelativeScale3D(FVector(i?.072:.08));
        for(int j=0;j<2;++j)
        {
            auto* Mat=Shapes[i]->CreateDynamicMaterialInstance(0,LoadObject<UMaterialInterface>(nullptr,j?
                TEXT("/Game/Hero/Looks/M_SoftContactColliderGhost.M_SoftContactColliderGhost"):
                TEXT("/Game/Hero/Looks/M_SoftContactCollider.M_SoftContactCollider")));
            ToolMaterials.Add(Mat);
            if(Mat)
            Mat->SetVectorParameterValue(TEXT("Tint"),i?FLinearColor(.015f,.58f,.85f):FLinearColor(1,.11f,.025f));
        }
    }
    const TCHAR* HandleNames[]={TEXT("IK_Hand_L"),TEXT("IK_Hand_R"),TEXT("Pole_Elbow_L"),TEXT("Pole_Elbow_R")};
    for(int I=0;I<4;++I){
        auto* Ball=NewObject<UStaticMeshComponent>(this,FName(HandleNames[I]));
        Ball->SetupAttachment(RootComponent);
        Ball->SetStaticMesh(Shapes[0]->GetStaticMesh());
        Ball->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Ball->SetCastShadow(false);
        Ball->SetRelativeScale3D(FVector(I<2?.036:.024));
        Ball->SetVisibility(false);
        Ball->RegisterComponent();
        auto* Mat=Ball->CreateDynamicMaterialInstance(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Hero/Looks/M_SoftContactColliderGhost.M_SoftContactColliderGhost")));
        FLinearColor Tint=I%2?FLinearColor(2,.42f,.055f):FLinearColor(.02f,1.5f,2);
        if(Mat)Mat->SetVectorParameterValue(TEXT("Tint"),I<2?Tint:FMath::Lerp(Tint,FLinearColor::White,.42f));
        ControlBalls.Add(Ball);
    }
    Camera->SetFieldOfView(36);
    auto& PP=Camera->PostProcessSettings;
    PP.bOverride_AutoExposureMethod=true;
    PP.AutoExposureMethod=AEM_Manual;
    PP.bOverride_AutoExposureApplyPhysicalCameraExposure=true;
    PP.AutoExposureApplyPhysicalCameraExposure=false;
    // Contact is already described by the deformed normals. Screen-space
    // occlusion would darken opposing surfaces even with shadow maps disabled.
    PP.bOverride_AmbientOcclusionIntensity=true;
    PP.AmbientOcclusionIntensity=0;
    PP.bOverride_ColorOffsetShadows=true;
    PP.ColorOffsetShadows=FVector4(.02,.021,.022,0);
    PP.bOverride_MotionBlurAmount=true;
    PP.MotionBlurAmount=0;
    auto* PC=GetWorld()->GetFirstPlayerController();
    PC->bAutoManageActiveCameraTarget=false;
    PC->SetViewTarget(this);
    PC->bShowMouseCursor=!QA;
    PC->SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false));
}

void ASoftContactDemoStage::Morph(FString Key,bool Enable)
{
    for(UMorphTarget* Target : Hero->GetSkeletalMeshAsset()->GetMorphTargets())
        if(Target && Target->GetName().Contains(Key))
            Hero->SetMorphTarget(Target->GetFName(),Enable?1.f:0.f);
}

void ASoftContactDemoStage::Pose(int32 Part,bool Peak)
{
    FString Name=(Part==4||Part==7)?TEXT("Abdomen"):Part==5?TEXT("UpperArm"):TEXT("Thigh");
    FString Path=FString::Printf(TEXT("/Game/Hero/Rig/A_Press_%s.A_Press_%s"),*Name,*Name);
    if(Meta)Path=FString::Printf(TEXT("/Game/MetaHumanTest/Anim/A_MH_Press_%s.A_MH_Press_%s"),*Name,*Name);
    auto* Clip=LoadObject<UAnimSequence>(nullptr,*Path);
    if(!Clip)return;
    Hero->SetAnimation(Clip);
    Duration=Clip->GetPlayLength();
    FrameCount=FMath::RoundToInt(Duration*Clip->GetSamplingFrameRate().AsDecimal());
    AnimationSet=true;
    Playing=false;
    Hero->Stop();
    if(Peak)Hero->SetPosition(float((Meta?40.:72.)/Clip->GetSamplingFrameRate().AsDecimal()),false);
    UE_LOG(LogTemp,Display,TEXT("SoftQA pose %s fps=%f t=%f"),*Name,Clip->GetSamplingFrameRate().AsDecimal(),Hero->GetPosition());
}

void ASoftContactDemoStage::Configure(int32 Shot)
{
    Depth[0]=Depth[1]=Angle=0;
    if(QA && Shot>=0)
    {
        bool Generic=!Meta&&Body->SolverSettings.bUseGenericAutoSectors;
        Mode=Generic?1:Shot<7?0:Shot<9?1:Shot<12?2:3;
        View=Shot==7||Shot==12?1:2;
        auto& S=Body->SolverSettings;
        S.bEnableContact=false;
        S.bShowHeatmap=Shot==4;
        S.bShowWireframe=Shot==1||Shot==3||Shot==8;
        S.HideSectorMask=Shot==3||Shot==4?28:0;
        Preset=Shot==5||Shot==10||Shot==11?5:Shot==6?6:Shot==12?7:4;
        if(Capture==TEXT("ThighBall")) Preset=6;
        if((Shot>=2&&Shot<=6)||Shot==12){
            Pose(Shot==12?4:Preset,true);
        }else Hero->SetAnimation(nullptr);
        if(Shot==12){Morph(TEXT("Smile"),true);Morph(TEXT("Blink"),true);}
    }
    Hero->TickAnimation(0,false);
    Hero->RefreshBoneTransforms();
    auto Bone=[this](const TCHAR* Name){return Hero->GetSocketLocation(FName(Name));};
    FVector Right=(Bone(TEXT("thigh_r"))-Bone(TEXT("thigh_l"))).GetSafeNormal2D();
    Front=FVector::CrossProduct(Right,FVector::UpVector);
    if((Front|(Bone(TEXT("ball_r"))-Bone(TEXT("foot_r"))))<0) Front=-Front;
    if(Front.IsNearlyZero()) Front=FVector::ForwardVector;
    FVector Abd=FMath::Lerp(Bone(TEXT("spine_01")),Bone(TEXT("spine_02")),.6);
    FVector Arm=FMath::Lerp(Bone(TEXT("lowerarm_l")),Bone(TEXT("hand_l")),.4);
    FVector Thigh=FMath::Lerp(Bone(TEXT("thigh_r")),Bone(TEXT("calf_r")),.27);
    TArray<FMatrix44f> Matrices;
    TArray<FVector3f> Points;
    Hero->GetCurrentRefToLocalMatrices(Matrices,0);
    auto& Lod=Hero->GetSkeletalMeshAsset()->GetResourceForRendering()->LODRenderData[0];
    USkinnedMeshComponent::ComputeSkinnedPositions(Hero,Points,Matrices,Lod,*Hero->GetSkinWeightBuffer(0));
    if(Meta&&QA&&Shot==0){
        TArray<FMatrix44f> FaceMatrices;
        TArray<FVector3f> FacePoints;
        Face->GetCurrentRefToLocalMatrices(FaceMatrices,0);
        auto& FaceLod=Face->GetSkeletalMeshAsset()->GetResourceForRendering()->LODRenderData[0];
        USkinnedMeshComponent::ComputeSkinnedPositions(Face,FacePoints,FaceMatrices,FaceLod,*Face->GetSkinWeightBuffer(0));
        TMap<FIntVector,int32> Weld;
        TMap<uint64,int32> Edges;
        auto* Indices=FaceLod.MultiSizeIndexContainer.GetIndexBuffer();
        for(int I=0;I<Indices->Num();I+=3)for(int J=0;J<3;++J){
            auto Id=[&](int K){
                int V=Indices->Get(I+K);
                auto P=FaceLod.StaticVertexBuffers.PositionVertexBuffer.VertexPosition(V);
                return Weld.FindOrAdd(FIntVector(FMath::RoundToInt(P.X*1000),FMath::RoundToInt(P.Y*1000),FMath::RoundToInt(P.Z*1000)),V);
            };
            uint32 A=Id(J),B=Id((J+1)%3);
            ++Edges.FindOrAdd((uint64(FMath::Min(A,B))<<32)|FMath::Max(A,B));
        }
        double Gap=0;
        int Samples=0;
        for(auto& Pair:Edges)if(Pair.Value==1){
            auto P=FacePoints[uint32(Pair.Key)];
            if(P.Z>134)continue;
            ++Samples;
            double Best=1e10;
            for(auto Q:Points)Best=FMath::Min(Best,double((P-Q).SizeSquared()));
            Gap=FMath::Max(Gap,FMath::Sqrt(Best));
        }
        UE_LOG(LogTemp,Display,TEXT("MH collar boundary edges=%d max nearest mm %.6f"),Samples,Gap*10);
    }
    auto Data=Body->GetCachedLodData(0);
    if(Shot==12) UE_LOG(LogTemp,Display,TEXT("SoftQA anim time %.3f smile %.2f blink %.2f"),Hero->GetPosition(),Hero->GetMorphTarget(TEXT("Body_Face_Smile_L")),Hero->GetMorphTarget(TEXT("Body_Face_Blink_L")));
    auto Probe=[&](FVector Anchor, double Desired)
    {
        FVector Hit=Anchor;
        double Best=-1e10;
        for(int32 i=0;i<Points.Num();++i)
        {
            if(Data && Data->SoftMaterials[i].W<=1e-5) continue;
            FVector P=Hero->GetComponentTransform().TransformPosition(FVector(Points[i]));
            FVector D=P-Anchor;
            double Depth=D|Front;
            if(Depth>20 || Depth<0) continue;
            double RadialSq=(D-Depth*Front).SizeSquared();
            if(RadialSq>16.) continue;
            double Score=Depth-2*RadialSq;
            // Favor a compliant patch within the local probe disk on thin limbs.
            if(Data && Desired>0)
                Score=Depth-.34*RadialSq+10*FMath::Min(Desired,double(Data->SoftMaterials[i].Z));
            if(Score>Best){Best=Score;Hit=P;}
        }
        if(Data)
        {
            int32 Closest=0;
            double MinDist=1e9;
            for(int32 i=0;i<Points.Num();++i)
            {
                double Dist=(Hero->GetComponentTransform().TransformPosition(FVector(Points[i]))-Hit).SizeSquared();
                if(Dist<MinDist){MinDist=Dist;Closest=i;}
            }
            UE_LOG(LogTemp,Display,TEXT("SoftQA probe shot=%d id=%d mat=%s"),Shot,Closest,*Data->SoftMaterials[Closest].ToString());
        }
        return Hit;
    };
    FVector Target=Preset==5?Arm:Preset==6?Thigh:Abd;
    if((Shot>=7&&Shot<=9)||Body->SolverSettings.bUseGenericAutoSectors)Target+=Right*6.5+FVector(0,0,-2);
    if(Body->SolverSettings.bUseGenericAutoSectors)Target=Abd+Right*5+FVector(0,0,11);
    if(Meta)Target=Preset==5?Arm:Preset==6?Thigh:Abd+FVector(0,0,5);
    if(Shot==12)Target+=FVector(0,0,23)-Right*7;
    Surface[0]=Probe(Mode==3?Thigh:Target,Mode==3||Preset==6?1.8:Preset==5?1.3:0);
    Surface[1]=Probe(Target,Preset==5?1.3:Preset==6?1.6:0);
    // On curved surfaces the centre ray may miss the part that touches the box first.
    if(Shot==12 && Data){
        double Leading=0;
        for(int I=0;I<Points.Num();++I){
            if(Data->VertexSector[I]!=1||Data->RenderToSolverVertex[I]<0)continue;
            FVector Offset=Hero->GetComponentTransform().TransformPosition(FVector(Points[I]))-Surface[1];
            if(FMath::Abs(Offset|Right)<3.6 && FMath::Abs(Offset.Z)<3.6)
                Leading=FMath::Max(Leading,Offset|Front);
        }
        Surface[1]+=Leading*Front;
    }
    bool Edge=Shot==10||Shot==11;
    Tools[0]->SetWorldLocation(Surface[0]+Front*(Shot==1?5.2:2.2));
    Tools[1]->SetWorldLocationAndRotation(Surface[1]+Front*(Edge?(3.6-.28)*FMath::Sqrt(2.)+.28-1.23:Shot==12?2.7:2.),
        FQuat(FVector::UpVector,Edge?PI/4:0)*Front.Rotation().Quaternion());
    Active=Mode==2;
    Center=Preset==7?Hero->Bounds.Origin:Surface[Active];
    Distance=Preset==7?550:Preset==5?30:40;
    Orbit=(Shot==11?-Front:Front).Rotation();
    Orbit.Yaw+=Shot==11?0:Shot==10?-34:18;
    Orbit.Pitch+=6;
    if(Shot==1||Shot==0){Center=Abd+FVector(0,0,17);Distance=Shot?146:300;}
    if(Shot==5){Center=FMath::Lerp(Bone(TEXT("upperarm_l")),Bone(TEXT("lowerarm_l")),.53);Distance=56;}
    if(Shot==3)Orbit.Yaw+=17;
    if(Shot==6){
        Center=Bone(TEXT("hand_l"))+FVector(0,0,-5);
        Orbit.Yaw-=87;Distance=86;
    }
    if(Shot>=2&&Shot<=4){Center=Abd+FVector(9,0,4);Distance=58;Orbit.Yaw+=12;}
    if(Shot>=7&&Shot<=9){Orbit.Yaw+=22;Distance=42;}
    if(Shot==12){Center=Abd+FVector(0,0,15);Distance=311;}
    if(Meta){
        if(Shot==0){Center=FVector(0,0,119);Distance=275;}
        if(Shot==1){Center=FVector(0,0,110);Distance=120;}
        if(Shot>=2&&Shot<=4){Center=FVector(0,11,99);Distance=65;}
        if(Shot==5){Center=Bone(TEXT("middle_01_r"));Distance=82;}
        if(Shot==6){Center=Bone(TEXT("middle_01_l"));Distance=80;Orbit=Front.Rotation();Orbit.Yaw-=36;}
        if(Shot==10||Shot==11)Distance=48;
    }
    if(Shot==12 && !Capture.IsEmpty()) {Center.Z=88; Distance=610;}
    if(Shot==7 && Capture==TEXT("ThighBall")) {Distance=65; Orbit.Yaw-=18;}
    UpdateDisplay();
    Body->ForceSyncFrameSnapshot();
    for(int i=0;i<2;++i)
    {
        FVector P=Tools[i]->GetComponentLocation();
        FName Nearest=Hero->FindClosestBone(P);
        UE_LOG(LogTemp,Display,TEXT("SoftQA %02d tool=%d enabled=%d pos=%s bone=%s at=%s surface=%s front=%s DG_SoftBodyContact active=%d"),
            Shot,i,int(Tools[i]->bActive),*P.ToString(),*Nearest.ToString(),*Hero->GetSocketLocation(Nearest).ToString(),*Surface[i].ToString(),*Front.ToString(),Hero->GetMeshDeformerInstance()!=nullptr);
    }
}

void ASoftContactDemoStage::UpdateDisplay()
{
    for(int i=0;i<2;++i)
    {
        Tools[i]->bActive=(Mode&(1<<i))!=0;
        Shapes[i]->SetVisibility(Tools[i]->bActive&&View!=2);
        Shapes[i]->SetMaterial(0,ToolMaterials[2*i+(View==1)]);
        Shapes[i]->SetCastShadow(false);
    }
    if(Meta){
        // With dense skin the nearest box face can change within a single edge.
        // Use a compliant rounded contact in the graph-only solver to avoid
        // reintroducing a discontinuity after its smoothing pass.
        auto& Settings=Body->SolverSettings;
        const bool Sdf=Settings.SolverMode==ESoftContactSolverMode::GpuSdf;
        Settings.AntiFoldStrength=1.f;
        Settings.SupportClampStrength=Sdf?.20f:1.f;
        Tools[1]->Strength=Sdf?.45f:1.f;
        Tools[1]->BevelRadius=Sdf?1.1f:.28f;
    }
    bool Cut=Body->SolverSettings.HideSectorMask!=0;
    if(Cut!=ArmCut){
        ArmCut=Cut;
        auto* Parent=Cut?Cutout.Get():LoadObject<UMaterialInterface>(nullptr,Meta?
            TEXT("/Game/MetaHumanTest/Looks/MI_MH_SoftContactSkin.MI_MH_SoftContactSkin"):
            TEXT("/Game/Hero/Looks/M_SoftContactSkin.M_SoftContactSkin"));
        Skin=Hero->CreateDynamicMaterialInstance(0,Parent);
    }
    if(Skin) Skin->SetScalarParameterValue(TEXT("WireframeAlpha"),Body->SolverSettings.bShowWireframe?1:0);
    if(Skin) Skin->SetScalarParameterValue(TEXT("HeatmapAlpha"),Body->SolverSettings.bShowHeatmap?1:0);
}

FString ASoftContactDemoStage::Readout() const
{
    return FString::Printf(TEXT("%s   %.2f ms   %.2f mm   %s"),
        Body->SolverSettings.SolverMode==ESoftContactSolverMode::MeshToMesh?TEXT("MeshToMesh"):TEXT("GpuSdf"),
        Body->LastSolveMs,Body->LastPeakDeltaMM,Hero->GetSkeletalMeshAsset()==High?TEXT("SubD1"):TEXT("原模"));
}

void ASoftContactDemoStage::FollowCamera()
{
    for(int I=0;I<ControlBalls.Num();++I){
        bool Show=Animator&&Handles&&!RigTest&&!FParse::Param(FCommandLine::Get(),TEXT("SoftNoUI"));
        ControlBalls[I]->SetVisibility(Show);
        if(Show)ControlBalls[I]->SetWorldLocation(Handle(I));
    }
    Camera->SetWorldLocationAndRotation(Center+Orbit.Vector()*Distance,(-Orbit.Vector()).Rotation());
    auto Aim=[this](UDirectionalLightComponent* L,float Yaw,float Pitch,float Power,FLinearColor Tint){
        if(!L)return;
        L->SetWorldRotation(Camera->GetComponentQuat()*FRotator(Pitch,Yaw,0).Quaternion());
        L->SetIntensity(Power);
        L->SetLightColor(Tint);
    };
    Aim(KeyLight,-34,-28,2.45f,{1,.985f,.96f});
    Aim(FillLight,52,10,.95f,{.92f,.955f,1});
    Aim(RimLight,140,-26,.8f,{.96f,.98f,1});
}

void ASoftContactDemoStage::Command(FKey Key)
{
    if(Key==EKeys::B){RigAction(0);return;}
    if(Animator&&(Key==EKeys::SpaceBar||Key==EKeys::P))RigAction(0);
    auto Press=[Key](FKey K){return Key==K;};
    if(Press(EKeys::L)) Panel=!Panel;
    if(Original && (Press(EKeys::U)||Press(EKeys::G)||Press(EKeys::H))) Command(EKeys::K);
    auto& S=Body->SolverSettings;
    if(Meta&&Press(EKeys::K)){
        if(!Original){
            S.HideSectorMask=0;
            S.bShowHeatmap=S.bShowWireframe=false;
            UpdateDisplay();
        }
        Original=!Original;
        auto* Mat=Low->GetMaterials()[0].MaterialInterface.Get();
#if WITH_EDITOR
        if(Original&&Mat){
            auto* Copy=DuplicateObject<UMaterial>(Mat->GetMaterial(),GetTransientPackage());
            Copy->SetUsageByFlag(MATUSAGE_MeshDeformer,true);
            Copy->PostEditChange();
            Mat=Copy;
        }
#endif
        Hero->SetMaterial(0,Original?Mat:Skin.Get());
        Face->SetMaterial(0,Original?nullptr:LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Hero/Looks/M_SoftContactSkin.M_SoftContactSkin")));
    }
    if(Press(EKeys::G)) S.bShowWireframe^=true;
    if(Press(EKeys::Zero)){ Mode=0;RigFocus=Animator!=nullptr;}
    if(Press(EKeys::T)) S.SolverMode=S.SolverMode==ESoftContactSolverMode::MeshToMesh?ESoftContactSolverMode::GpuSdf:ESoftContactSolverMode::MeshToMesh;
    if(Press(EKeys::U)&&Cutout) S.HideSectorMask=S.HideSectorMask?0:Preset==5?1792:28;
    if(Press(EKeys::P)) Pose(Preset,true);
    if(Press(EKeys::One)||Press(EKeys::Two)||Press(EKeys::Three))
    {
        RigFocus=false;
        Mode=Press(EKeys::One)?1:Press(EKeys::Two)?2:3;
        Configure(-1);
    }
    if(Press(EKeys::X)){
        FVector PreviousCenter=Center;
        FRotator PreviousOrbit=Orbit;
        float PreviousDistance=Distance;
        Configure(-1);
        Center=PreviousCenter;
        Orbit=PreviousOrbit;
        Distance=PreviousDistance;
    }
    if(Press(EKeys::Four)||Press(EKeys::Five)||Press(EKeys::Six)||Press(EKeys::Seven))
    {
        AnimationSet=Playing=false;
        if(!Animator){Hero->Stop();Hero->SetAnimation(nullptr);}
        Preset=Press(EKeys::Four)?4:Press(EKeys::Five)?5:Press(EKeys::Six)?6:7;
        if(ArmCut) S.HideSectorMask=Preset==5?1792:28;
        Configure(-1);
    }
    if(Press(EKeys::R)){Orbit=Front.Rotation();Distance=Preset==7?550:40;}
    if(Press(EKeys::C)) Body->SolverSettings.bEnableContact^=true;
    if(Press(EKeys::H)) Body->SolverSettings.bShowHeatmap^=true;
    if(Press(EKeys::V)) View=(View+1)%3;
    if(Press(EKeys::J) && High && Low)
    {
        Hero->SetSkeletalMesh(Hero->GetSkeletalMeshAsset()==High?Low.Get():High.Get(),false);
        if(Animator)Animator=Cast<USoftContactPoseAnimInstance>(Hero->GetAnimInstance());
        if(Face)Face->SetLeaderPoseComponent(Hero,true);
        Hero->SetMeshDeformer(LoadObject<UMeshDeformer>(nullptr,TEXT("/Game/Hero/Deformer/DG_SoftBodyContact.DG_SoftBodyContact")));
        Body->ForceSyncFrameSnapshot();
    }
    if(Press(EKeys::SpaceBar))
    {
        if(!AnimationSet)Pose(Preset,false);
        if(!AnimationSet)return;
        AnimationSet=true;
        Playing=!Playing;
        if(Playing) Hero->Play(true); else Hero->Stop();
    }
    if(Press(EKeys::I)) Morph(TEXT("Blink"),Hero->GetMorphTarget(TEXT("Body_Face_Blink_L"))<.5);
    if(Press(EKeys::O)) Morph(TEXT("Face_Open"),Hero->GetMorphTarget(TEXT("Body_Face_Open"))<.5);
    if(Press(EKeys::M)) Morph(TEXT("Smile"),Hero->GetMorphTarget(TEXT("Body_Face_Smile_L"))<.5);
    UpdateDisplay();
}

bool ASoftContactDemoStage::IsSelected(FKey K) const
{
    auto& S=Body->SolverSettings;
    if(K==EKeys::G)return S.bShowWireframe;
    if(K==EKeys::H)return S.bShowHeatmap;
    if(K==EKeys::U)return ArmCut;
    if(K==EKeys::K)return Original;
    if(K==EKeys::C)return S.bEnableContact;
    if(K==EKeys::T)return S.SolverMode==ESoftContactSolverMode::GpuSdf;
    if(K==EKeys::J)return Hero->GetSkeletalMeshAsset()==Low;
    if(K==EKeys::I)return Hero->GetMorphTarget(TEXT("Body_Face_Blink_L"))>.5;
    if(K==EKeys::O)return Hero->GetMorphTarget(TEXT("Body_Face_Open"))>.5;
    if(K==EKeys::M)return Hero->GetMorphTarget(TEXT("Body_Face_Smile_L"))>.5;
    if(K==EKeys::SpaceBar)return Playing;
    if(K==EKeys::P)return AnimationSet&&!Playing&&FMath::Abs(Fraction(ESlider::Timeline)*FrameCount-(Meta?40:72))<.5;
    const FKey Modes[]={EKeys::Zero,EKeys::One,EKeys::Two,EKeys::Three};
    if(K==Modes[Mode])return true;
    const FKey Parts[]={EKeys::Four,EKeys::Five,EKeys::Six,EKeys::Seven};
    return K==Parts[Preset-4];
}

float ASoftContactDemoStage::Fraction(ESlider Id) const
{
    if(Id>=ESlider::RigFirst){
        int I=int(Id)-int(ESlider::RigFirst);
        auto L=Limits(I);
        return ((Animator?RigValue(I):0)-L.X)/(L.Y-L.X);
    }
    switch(Id){
    case ESlider::Depth:return (Depth[Active]+5)/10;
    case ESlider::Angle:return (Angle+180)/360;
    case ESlider::Speed:return (DragSensitivity-.5f)/2.5f;
    case ESlider::Timeline:return AnimationSet&&Duration>0?Hero->GetPosition()/Duration:0;
    default:return 0;
    }
}

void ASoftContactDemoStage::Slide(ESlider Id,float Value)
{
    const float T=FMath::Clamp(Value,0.f,1.f);
    if(Id==ESlider::Timeline&&Animator)RigAction(0);
    if(Id>=ESlider::RigFirst){
        RigAction(-1);
        if(!Animator)return;
        int I=int(Id)-int(ESlider::RigFirst);
        auto L=Limits(I);
        RigValue(I)=FMath::Lerp(L.X,L.Y,T);
        if(I>=3&&I<8)Gesture[Ctrl%2]=-1;
    }
    if(Id==ESlider::Speed) DragSensitivity=.5f+2.5f*T;
    if(Id==ESlider::Angle){
        Angle=360*T-180;
        Tools[1]->SetWorldRotation(FQuat(FVector::UpVector,FMath::DegreesToRadians(double(Angle)))*Front.Rotation().Quaternion());
    }
    if(Id==ESlider::Depth&&Mode){
        float Next=10*T-5;
        Tools[Active]->AddWorldOffset(Front*(Depth[Active]-Next));
        Depth[Active]=Next;
    }
    if(Id==ESlider::Timeline){
        if(!AnimationSet) Pose(Preset,false);
        if(!AnimationSet)return;
        Playing=false;
        Hero->Stop();
        Hero->SetPosition(T*Duration,false);
    }
}

void ASoftContactDemoStage::Push(float Wheel,float Keys)
{
    if(RigFocus){DragRig(0,0,1,Wheel+Keys*20);return;}
    Slide(ESlider::Depth,Fraction(ESlider::Depth)+(Wheel*1.2f+Keys*24.f)*DragSensitivity/10);
}

void ASoftContactDemoStage::MoveTool(double DX,double DY,double Dist,int32 ViewH)
{
    const double HalfTan=FMath::Tan(FMath::DegreesToRadians(Camera->FieldOfView*.5));
    const double CmPerPixel=2*FMath::Max(10.,Dist)*HalfTan/FMath::Max(1,ViewH);
    Tools[Active]->AddWorldOffset((DX*Camera->GetRightVector()-DY*Camera->GetUpVector())*CmPerPixel*DragSensitivity);
}

void ASoftContactDemoStage::Control(float Dt)
{
    auto* PC=GetWorld()->GetFirstPlayerController();
    auto Press=[PC](FKey K){return PC->WasInputKeyJustPressed(K);};
    auto Down=[PC](FKey K){return PC->IsInputKeyDown(K);};
    static const FKey Keys[]={EKeys::B,EKeys::G,EKeys::H,EKeys::U,EKeys::V,EKeys::K,EKeys::C,EKeys::T,EKeys::J,
        EKeys::Zero,EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six,EKeys::Seven,
        EKeys::R,EKeys::X,EKeys::L,EKeys::P,EKeys::SpaceBar,EKeys::I,EKeys::O,EKeys::M};
    for(FKey K:Keys)if(Press(K))Command(K);
    if(Down(EKeys::W)!=Down(EKeys::S)) Push(0,(Down(EKeys::W)-Down(EKeys::S))*Dt);
    int Spin=Down(EKeys::E)-Down(EKeys::Q);
    if(Spin&&RigFocus)RigValue(2)=FMath::Clamp(RigValue(2)+Spin*Dt*90,-120.f,120.f);
    else if(Spin)Slide(ESlider::Angle,(180+FRotator::NormalizeAxis(Angle+Spin*Dt*135*DragSensitivity))/360);
    float X,Y;
    if(!PC->GetMousePosition(X,Y)){MouseValid=Dragging=Orbiting=false;return;}
    FVector2D P(X,Y),Delta=P-LastMouse;
    LastMouse=P;
    bool Left=Press(EKeys::LeftMouseButton),Right=Press(EKeys::RightMouseButton);
    bool Held=Down(EKeys::LeftMouseButton)||Down(EKeys::RightMouseButton);
    auto* HUD=Cast<ASoftContactDemoHUD>(PC->GetHUD());
    bool UI=HUD&&HUD->Pointer(*this,P,Left,Down(EKeys::LeftMouseButton));
    if(!Held||Left||Right)Dragging=Orbiting=false;
    if((Left||Right)&&!UI){
        Dragging=Right&&(Mode||RigFocus);
        bool Picked=false;
        if(Animator&&Handles&&Left){
            double Best=26;
            for(int I=0;I<4;++I){
                FVector2D Point;
                if(PC->ProjectWorldLocationToScreen(Handle(I),Point)&&(P-Point).Size()<Best){
                    Best=(P-Point).Size();Ctrl=I;Picked=Dragging=RigFocus=true;
                }
            }
        }
        FVector O,D;
        if(!Picked&&Left&&PC->DeprojectMousePositionToWorld(O,D)){
            for(int I:{Active,1-Active}){
                FVector Pos=Tools[I]->GetComponentLocation();
                float Radius=I?3.6f:Tools[I]->Radius;
                if(Shapes[I]->IsVisible()&&((Pos-O)|D)>0&&FMath::PointDistToLine(Pos,D,O)<FMath::Max(Radius*1.8f,6.5f)){
                    RigFocus=false;
                    Active=I;
                    Dragging=true;
                    break;
                }
            }
        }
        Orbiting=Left&&!Dragging;
    }
    if(MouseValid&&!Left&&!Right&&Held){
        if(Dragging&&RigFocus){
            int W,H;PC->GetViewportSize(W,H);
            DragRig(Delta.X,Delta.Y,W,0);
        }else if(Dragging&&Mode){
            int32 W,H;
            PC->GetViewportSize(W,H);
            MoveTool(Delta.X,Delta.Y,FVector::Distance(Camera->GetComponentLocation(),Tools[Active]->GetComponentLocation()),H);
        }else if(Orbiting){
            Orbit.Yaw+=Delta.X*.36*DragSensitivity;
            Orbit.Pitch=FMath::Clamp(Orbit.Pitch+Delta.Y*.28*DragSensitivity,-85.,85.);
        }
    }
    MouseValid=true;
    if(UI)return;
    float Wheel=PC->GetInputAnalogKeyState(EKeys::MouseWheelAxis);
    if(FMath::IsNearlyZero(Wheel))Wheel=Press(EKeys::MouseScrollUp)-Press(EKeys::MouseScrollDown);
    if(FMath::IsNearlyZero(Wheel))return;
    if(Down(EKeys::LeftShift)||Down(EKeys::RightShift)) Push(Wheel,0);
    else Distance=FMath::Clamp(Distance*FMath::Pow(.84f,Wheel*FMath::Clamp(DragSensitivity,.7f,2.f)),12.f,800.f);
}

void ASoftContactDemoStage::TestControls()
{
    const FVector Start=Tools[0]->GetComponentLocation();
    MoveTool(120,-60,45,810);
    const FVector Delta=Tools[0]->GetComponentLocation()-Start;
    double X=Delta|Camera->GetRightVector(),Y=Delta|Camera->GetUpVector();
    bool Ok=X>=5&&Y>=2.5&&KeyLight&&FillLight&&RimLight&&SkyLight;
    UE_LOG(LogTemp,Display,TEXT("SoftUX Meta=%d 1440x810 45cm 1.5x dx120 dy-60 right=%.5f up=%.5f cm lights=%d"),Meta,X,Y,int(Ok));
    Push(1,0);
    Ok&=FMath::IsNearlyEqual(Depth[0],1.8f,.001f);
    UE_LOG(LogTemp,Display,TEXT("SoftUX Shift+wheel depth=%.3f cm"),Depth[0]);
    Slide(ESlider::Depth,.8f);
    Ok&=FMath::IsNearlyEqual(Depth[0],3.f);
    UE_LOG(LogTemp,Display,TEXT("SoftUX slider depth=%.3f cm"),Depth[0]);
    Command(EKeys::Two);
    Slide(ESlider::Angle,.625f);
    Ok&=Angle==45&&FMath::IsNearlyEqual(FRotator::NormalizeAxis(Tools[1]->GetComponentRotation().Yaw-Front.Rotation().Yaw),45.,.001);
    Slide(ESlider::Speed,.6f);
    Ok&=DragSensitivity==2.f;
    Slide(ESlider::Speed,.4f);
    Slide(ESlider::Timeline,.5f);
    Ok&=AnimationSet&&FMath::IsNearlyEqual(Fraction(ESlider::Timeline),.5f);
    UE_LOG(LogTemp,Display,TEXT("SoftUX box=%.2f deg timeline=%.3f sensitivity=%.2f"),Angle,Fraction(ESlider::Timeline),DragSensitivity);
    for(FKey K:{EKeys::U,EKeys::G,EKeys::H,EKeys::T,EKeys::J}){
        bool Before=IsSelected(K);
        Command(K);
        bool Changed=Before!=IsSelected(K);
        if(K==EKeys::U) Changed&=Cutout&&Skin&&Skin->Parent==Cutout&&Hero->GetMaterial(0)==Skin;
        UE_LOG(LogTemp,Display,TEXT("SoftUX %s changed=%d"),*K.ToString(),Changed);
        Command(K);
        Ok&=Changed&&Before==IsSelected(K);
    }
    for(int I=1;I<=3;++I){
        Command(EKeys::V);
        Ok&=View==I%3&&Shapes[1]->IsVisible()==(View!=2);
    }
    // Drive the same hit regions used by the viewport, including capture
    // outside the panel and release over the scene.
    auto* PC=GetWorld()->GetFirstPlayerController();
    auto* HUD=Cast<ASoftContactDemoHUD>(PC->GetHUD());
    int32 Width,Height;
    PC->GetViewportSize(Width,Height);
    bool Hit=HUD!=nullptr;
    if(HUD){
        const float Unit=FMath::Min(Width/1280.f,Height/720.f);
        const FVector2D Blank(Width*.5,Height*.5);
        const bool Wire=IsSelected(EKeys::G);
        Hit&=HUD->Pointer(*this,{Width-130*Unit,111*Unit},true,true);
        Hit&=IsSelected(EKeys::G)!=Wire;
        Hit&=HUD->Pointer(*this,Blank,false,true);
        Hit&=!HUD->Pointer(*this,Blank,false,false);
        if(IsSelected(EKeys::G)!=Wire)Command(EKeys::G);
        Hit&=HUD->Pointer(*this,{Width-130*Unit,628*Unit},true,true);
        Hit&=FMath::IsNearlyEqual(DragSensitivity,1.75f,.01f);
        Hit&=HUD->Pointer(*this,Blank,false,true);
        Hit&=DragSensitivity==.5f;
        HUD->Pointer(*this,Blank,false,false);
        Slide(ESlider::Speed,.4f);
    }
    Ok&=Hit;
    UE_LOG(LogTemp,Display,TEXT("SoftUX HUD button slider capture release %dx%d pass=%d"),Width,Height,Hit);
    UE_LOG(LogTemp,Display,TEXT("SoftUX wheel depth angle timeline U G H T J V %s"),Ok?TEXT("PASS"):TEXT("FAIL"));
    FPlatformMisc::RequestExitWithStatus(false,Ok?0:1);
}

void ASoftContactDemoStage::Tick(float Dt)
{
    Super::Tick(Dt);
#if WITH_EDITOR
    ComputeFramework::TickCompilation(Dt);
#endif
    if(QA && Scene<0)
    {
        if(++Frames>7200){UE_LOG(LogTemp,Error,TEXT("SoftQA shader timeout"));FPlatformMisc::RequestExit(false);return;}
        bool Pending=false;
        ForEachObjectWithOuter(LoadObject<UMeshDeformer>(nullptr,TEXT("/Game/Hero/Deformer/DG_SoftBodyContact.DG_SoftBodyContact")),[&Pending](UObject* Obj)
        {
            if(auto* G=Cast<UComputeGraph>(Obj)) Pending|=G->HasKernelResourcesPendingShaderCompilation();
        },EGetObjectsFlags::None);
        if(Pending || (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())) return;
        Frames=0;
        UE_LOG(LogTemp,Display,TEXT("SoftQA shader queues complete"));
    }
    if(Scene<0){
        Scene=!Meta&&Body->SolverSettings.bUseGenericAutoSectors?2:0;
        if(!Capture.IsEmpty()) Scene=Capture==TEXT("UI_Full")?12:Capture==TEXT("ThighBall")?7:
            Capture==TEXT("HandPress")?2:Capture==TEXT("HandWire")?3:9;
        if(RigShot())Scene=Capture.EndsWith(TEXT("Fixed"))?2:0;
        Configure(QA?Scene:-1);
        if(RigTest||(RigShot()&&Scene==0)){
            RigAction(Capture.EndsWith(TEXT("ArmPoke"))?3:2);
            Handles=!QA||FParse::Param(FCommandLine::Get(),TEXT("SoftShowUI"));
        }
        if(!QA&&Capture==TEXT("HandWire")){
            Command(EKeys::Zero);Command(EKeys::P);Configure(-1);Command(EKeys::G);Command(EKeys::U);
            Center=Surface[0]+FVector(0,1,4);
            Orbit.Yaw+=30;
            Distance=54;
        }
    }
    if(RigTest){RigCheck();return;}
    if(QA||UxTest)FollowCamera();
    if(UxTest){
        if(++Frames==4) TestControls();
        return;
    }
    if(QA&&GShaderCompilingManager&&GShaderCompilingManager->IsCompiling())return;
    if(!QA){
        Control(Dt);
        if(Animator)RefreshRig();
        if(Capture==TEXT("HandWire")&&!GShaderCompilingManager->IsCompiling()){
            if(++Frames==30) FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Screenshots/SoftContactW6_Hero_HandWire.png")),false,false);
            if(Frames>30&&!FScreenshotRequest::IsScreenshotRequested())FPlatformMisc::RequestExit(false);
        }
        FollowCamera();
    }
#if WITH_EDITOR
    else if(Waiting)
    {
        if(++WaitFrames>600){UE_LOG(LogTemp,Error,TEXT("GPU readback timeout"));FPlatformMisc::RequestExit(false);}
        return;
    }
    else if(Frames==5 || Frames==11)
    {
        ReadGPU(Frames==5);
        ++Frames;
    }
#endif
    else if(Frames==12)
    {
        FString File=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/FString::Printf(TEXT("Screenshots/SoftContactW4_%02d.png"),Scene));
        if(Meta)File=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/FString::Printf(TEXT("Screenshots/SoftContactMH_%02d.png"),Scene));
        else if(Body->SolverSettings.bUseGenericAutoSectors) File=FPaths::ProjectSavedDir()/TEXT("Screenshots/SoftContactGeneric.png");
        if(FParse::Param(FCommandLine::Get(),TEXT("SoftLow"))||FParse::Param(FCommandLine::Get(),TEXT("SoftGpuSdf")))
            File=Meta?FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/FString::Printf(TEXT("Screenshots/SoftContactMHCheck_%02d.png"),Scene)):FPaths::ProjectSavedDir()/TEXT("Screenshots/SoftContactCheck.png");
        if(!Capture.IsEmpty())File=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/FString::Printf(TEXT("Screenshots/SoftContactW6_%s_%s.png"),Meta?TEXT("MH"):TEXT("Hero"),*Capture));
        IFileManager::Get().MakeDirectory(*FPaths::GetPath(File),true);
        if(RigShot())File=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/FString::Printf(TEXT("Screenshots/SoftContactW7_%s_%s.png"),Meta?TEXT("MH"):TEXT("Hero"),*Capture.Mid(3)));
        FScreenshotRequest::RequestScreenshot(File,false,false);
        ++Frames;
    }
    else if(Frames>12)
    {
        if(FScreenshotRequest::IsScreenshotRequested()) return;
        if(!Capture.IsEmpty()||(!Meta&&Body->SolverSettings.bUseGenericAutoSectors)||++Scene>=13){FPlatformMisc::RequestExit(false);return;}
        Frames=0;
        Configure(Scene);
    }
    else ++Frames;
}


#if WITH_EDITOR
void ASoftContactDemoStage::ReadGPU(bool Reference)
{
    Waiting=true;
    WaitFrames=0;
    auto Request=MakeUnique<FMeshDeformerGeometryReadbackRequest>();
    Request->VertexDataArraysCallback_AnyThread=[Weak=TWeakObjectPtr<ASoftContactDemoStage>(this),Reference](const FMeshDeformerGeometryReadbackVertexDataArrays& Arrays)
    {
        AsyncTask(ENamedThreads::GameThread,[Weak,Reference,P=Arrays.Positions,N=Arrays.Normals]() mutable
        {
            auto* Stage=Weak.Get();
            if(!Stage) return;
            Stage->Waiting=false;
            if(Reference)
            {
                Stage->Baseline=MoveTemp(P);
                Stage->Normals=MoveTemp(N);
                Stage->Body->SolverSettings.bEnableContact=true;
                Stage->Body->ForceSyncFrameSnapshot();
                UE_LOG(LogTemp,Display,TEXT("SoftQA first enabled snapshot %02d CpuSolveMs=%.3f"),Stage->Scene,Stage->Body->LastSolveMs);
            }
            else Stage->Measure(P);
        });
    };
    auto* Instance=Hero->GetMeshDeformerInstance();
    if(!Instance || !Instance->RequestReadbackDeformerGeometry(MoveTemp(Request)))
    {
        UE_LOG(LogTemp,Error,TEXT("GPU readback rejected"));
        FPlatformMisc::RequestExit(false);
    }
}

void ASoftContactDemoStage::Measure(const TArray<FVector3f>& P)
{
    const auto& Lod=Hero->GetSkeletalMeshAsset()->GetResourceForRendering()->LODRenderData[0];
    const auto* Idx=Lod.MultiSizeIndexContainer.GetIndexBuffer();
    if(P.Num()!=int32(Lod.GetNumVertices()) || Baseline.Num()!=P.Num() || Normals.Num()!=P.Num())
    {
        UE_LOG(LogTemp,Error,TEXT("GPU arrays %d %d %d expected %d"),P.Num(),Baseline.Num(),Normals.Num(),Lod.GetNumVertices());
        FPlatformMisc::RequestExit(false);
        return;
    }
    float Peak=0,In=0,Rim=0,Back=0;
    int32 Flips=0,Invalid=0;
    const FVector3f Axis(Hero->GetComponentTransform().InverseTransformVectorNoScale(Front));
    for(int32 I=0;I<P.Num();++I)
    {
        const FVector3f D=(P[I]-Baseline[I])*10.f;
        if(D.ContainsNaN() || Normals[I].ContainsNaN())
        {
            if(!Invalid) UE_LOG(LogTemp,Warning,TEXT("Invalid GPU %d %s base %s normal %s"),I,*P[I].ToString(),*Baseline[I].ToString(),*Normals[I].ToString());
            ++Invalid;
            continue;
        }
        const FVector3f N=Normals[I].GetSafeNormal();
        Peak=FMath::Max(Peak,D.Size());
        In=FMath::Max(In,-(D|N));
        Rim=FMath::Max(Rim,D|N);
        if((N|Axis)<-.3f) Back=FMath::Max(Back,D.Size());
    }
    for(int32 I=0;I+2<Idx->Num();I+=3)
    {
        uint32 A=Idx->Get(I),B=Idx->Get(I+1),C=Idx->Get(I+2);
        auto TriangleNormal=[&](const TArray<FVector3f>& V){return (V[B]-V[A])^(V[C]-V[A]);};
        Flips+=(TriangleNormal(P)|TriangleNormal(Baseline))<0;
    }
    UE_LOG(LogTemp,Display,TEXT("SoftQA GPU %02d vertices=%d invalid=%d MaxDeltaMM=%.6f PeakInwardMM=%.6f PeakRimOutwardMM=%.6f FlippedTriCount=%d BackSideMaxDeltaMM=%.6f CpuSolveMs=%.3f SelfContactPairs=%d ExternalHits=%d SkinMs=%.3f"),Scene,P.Num(),Invalid,Peak,In,Rim,Flips,Back,Body->LastSolveMs,Body->LastSelfContactPairs,Body->LastExternalHits,Body->LastSkinMs);
}
#endif





