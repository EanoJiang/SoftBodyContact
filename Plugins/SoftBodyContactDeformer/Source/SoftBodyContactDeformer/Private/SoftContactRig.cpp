#include "SoftContactDemoStage.h"
#include "SoftContactBodyComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshRenderData.h"

void ASoftContactDemoStage::RefreshRig()
{
    Hero->TickAnimation(0,false);
    Hero->RefreshBoneTransforms();
}
TArray<FVector3f> ASoftContactDemoStage::Skinned() const
{
    TArray<FMatrix44f> Mat;
    TArray<FVector3f> V;
    Hero->GetCurrentRefToLocalMatrices(Mat,0);
    auto& Lod=Hero->GetSkeletalMeshAsset()->GetResourceForRendering()->LODRenderData[0];
    USkinnedMeshComponent::ComputeSkinnedPositions(Hero,V,Mat,Lod,*Hero->GetSkinWeightBuffer(0));
    return V;
}
FVector ASoftContactDemoStage::Handle(int I) const
{
    auto& A=Animator->Rig.Arm[I%2];
    return Hero->GetComponentTransform().TransformPosition(I<2?A.Target:A.Pole);
}
void ASoftContactDemoStage::DragRig(double X,double Y,int Width,double DepthCm)
{
    auto& A=Animator->Rig.Arm[Ctrl%2];
    A.Enabled=true;
    auto D=Camera->GetForwardVector();
    double Scale=2*((Handle(Ctrl)-Camera->GetComponentLocation())|D)*FMath::Tan(FMath::DegreesToRadians(Camera->FieldOfView*.5))/FMath::Max(1,Width);
    FVector V=(Camera->GetRightVector()*X-Camera->GetUpVector()*Y)*Scale+D*DepthCm;
    (Ctrl<2?A.Target:A.Pole)+=Hero->GetComponentTransform().InverseTransformVector(V*DragSensitivity);
}
FVector2D ASoftContactDemoStage::Limits(int I)
{
    if(I<2)return {-90,90};
    if(I==2)return {-120,120};
    if(I<8)return {0,1};
    return {I==8?-25.:-35.,35.};
}
float& ASoftContactDemoStage::RigValue(int I) const
{
    auto& R=Animator->Rig;
    return I<8?R.Arm[Ctrl%2].FK[I]:I==8?R.Pitch:R.Yaw;
}
void ASoftContactDemoStage::RigAction(int Id)
{
    if(Id==0&&Animator){
        Animator=nullptr;
        Hero->SetAnimationMode(EAnimationMode::AnimationSingleNode);
        Hero->SetAnimation(nullptr);
        RigFocus=false;
        return;
    }
    if(!Animator){
        AnimationSet=Playing=false;
        Hero->SetAnimInstanceClass(USoftContactPoseAnimInstance::StaticClass());
        Animator=Cast<USoftContactPoseAnimInstance>(Hero->GetAnimInstance());
        if(!Animator||!Animator->Rig.Valid){
            UE_LOG(LogTemp,Error,TEXT("SoftRig invalid binding"));
            if(Animator)RigAction(0);
            return;
        }
        Handles=true;
        Ctrl=0;
        Gesture[0]=Gesture[1]=-1;
    }
    RigFocus=true;
    if(Id==1)Handles=!Handles;
    if(Id>=2&&Id<=5)RigPreset(Id);
    if(Id>=6&&Id<=9)Ctrl=Id-6;
    if(Id>=10&&Id<=14){
        static constexpr double C[][5]={{0,.88,.92,.95,.65},{0,.02,.90,.94,.68},{.1,.1,.1,.1,.1},{.92,.94,.95,.95,.85},{.18,.22,.24,.28,.2}};
        for(int I=0;I<5;++I)RigValue(I+3)=C[Id-10][I];
        Gesture[Ctrl%2]=Id;
    }
}
void ASoftContactDemoStage::RigPreset(int Id)
{
    Animator->RebuildBoneCache();
    Gesture[0]=Gesture[1]=-1;
    Ctrl=Id==3;
    Mode=0;
    Preset=Id==3?5:Id==4?6:4;
    Body->SolverSettings.HideSectorMask=0;
    UpdateDisplay();
    RefreshRig();
    if(Id==5){Preset=7;Configure(-1);return;}
    auto& R=Animator->Rig;
    auto& A=R.Arm[Ctrl];
    auto P=[&](int B){return Hero->GetComponentSpaceTransforms()[B].GetLocation();};
    auto Bone=[&](const TCHAR* Name){return P(Hero->GetBoneIndex(FName(Name)));};
    FVector Up=FVector::UpVector;
    FVector Origin=FMath::Lerp(Bone(TEXT("spine_01")),Bone(TEXT("spine_02")),.6)+Up*5-R.Right*3;
    FVector Ray=R.Front;
    if(Id==3){
        Origin=FMath::Lerp(P(R.Arm[0].Upper),P(R.Arm[0].Lower),.63);
        Ray=(R.Front+R.Right*.6).GetSafeNormal();
    }
    if(Id==4){
        Origin=FMath::Lerp(Bone(TEXT("thigh_l")),Bone(TEXT("calf_l")),Meta?.18:.29);
        Ray=(R.Front-R.Right*.4).GetSafeNormal();
    }
    auto Data=Body->GetCachedLodData(0);
    auto V=Skinned();
    const auto* Idx=Hero->GetSkeletalMeshAsset()->GetResourceForRendering()->LODRenderData[0].MultiSizeIndexContainer.GetIndexBuffer();
    double Best=-100;
    HitCS=Origin;
    NormalCS=Ray;
    // Intersect the posed skin, retaining the outermost triangle of the requested sector.
    for(int I=0;I<Idx->Num();I+=3){
        int K=Idx->Get(I);
        if(Data->VertexSector[K]!=(Id==2?1:Id==3?2:5))continue;
        FVector X(V[K]),Y(V[Idx->Get(I+1)]),Z(V[Idx->Get(I+2)]);
        FVector N=((Y-X)^(Z-X)).GetSafeNormal();
        if((N|Ray)<0)N*=-1;
        if((N|Ray)<.2)continue;
        double D=((X-Origin)|N)/(N|Ray);
        if(D<Best||D>25)continue;
        FVector Point=Origin+Ray*D;
        if(FVector::DistSquared(Point,FMath::ClosestPointOnTriangleToPoint(Point,X,Y,Z))>.00001)continue;
        Best=D;HitCS=Point;NormalCS=N;
    }
    FVector H=P(A.Hand),Index=P(A.Digit[1][2]);
    FVector Along=(Index-H).GetSafeNormal();
    FVector Aim=(-NormalCS-Up*.19).GetSafeNormal();
    FVector Palm=(-Up+R.Right*(Ctrl?-.45:.45)).GetSafeNormal();
    if(Id==2){
        Aim=(Aim+R.Right*.60).GetSafeNormal();
        Palm=(-Up-R.Right*.55).GetSafeNormal();
    }
    if(Id==4){Aim=-Up;Palm=-NormalCS;Along=(P(A.Digit[2][1])-H).GetSafeNormal();}
    FQuat Q=FRotationMatrix::MakeFromXZ(Aim,Palm).ToQuat()*FRotationMatrix::MakeFromXZ(Along,A.Palm).ToQuat().Inverse();
    A.Rotation=Q*Hero->GetComponentSpaceTransforms()[A.Hand].GetRotation();
    A.Absolute=A.Enabled=true;
    double DepthCm=Id==2?1.5:Id==3?.9:1.1;
    RigAction(8+Id);
    // Find distal skin samples before contact, then correct twice with posed skin.
    TArray<int> Samples;
    for(int F=1;F<=(Id==3?2:1);++F){
        FVector End=Id==4?FMath::Lerp(H,P(A.Digit[2][0]),Meta?.65:1.05):P(A.Digit[F][2]);
        FVector Dir=Id==4?A.Palm:(End-P(A.Digit[F][1])).GetSafeNormal();
        int Pick=-1;
        double Score=-100;
        for(int I=0;I<V.Num();++I){
            if(Data->VertexSector[I]!=4+Ctrl*6)continue;
            FVector Offset=FVector(V[I])-End;
            if(Offset.Size()>4)continue;
            double Value=(Offset|Dir)-FVector::VectorPlaneProject(Offset,Dir).SizeSquared()*.65;
            if(Value>Score){Score=Value;Pick=I;}
        }
        if(Pick>=0)Samples.Add(Pick);
    }
    if(Best<0||Samples.Num()!=(Id==3?2:1)){UE_LOG(LogTemp,Error,TEXT("SoftRig missing contact surface"));RigPass=false;return;}

    TipVertex=Samples[0];
    auto Tip=[&](){FVector T{};for(int I:Samples)T+=FVector(V[I]);return T/Samples.Num();};
    FVector Goal=HitCS-NormalCS*DepthCm;
    A.Target=Goal-Q.RotateVector(Tip()-H);
    A.Pole=(P(A.Upper)+A.Target)*.5+R.Right*(Ctrl?30:-30)-Up*22+R.Front*8;
    if(Id==2)A.Pole=(P(A.Upper)+A.Target)*.5-R.Right*20-Up*6+R.Front*33;
    for(int I=0;I<6;++I){
        RefreshRig();
        V=Skinned();
        if(I<5)A.Target+=Goal-Tip();
    }
    UE_LOG(LogTemp,Display,TEXT("SoftRig preset=%d surface=%s N=%s wrist=%s elbow=%s tip=%s depthMM=%.3f ray=%.2f"),Id,*HitCS.ToString(),*NormalCS.ToString(),*P(A.Hand).ToString(),*P(A.Lower).ToString(),*Tip().ToString(),10*((HitCS-Tip())|NormalCS),Best);
    RigPass&=FMath::Abs(((HitCS-Tip())|NormalCS)-DepthCm)<.1;
    Center=Hero->GetComponentTransform().TransformPosition(HitCS+R.Front*5);
    Orbit=Hero->GetComponentTransform().TransformVectorNoScale(R.Front+R.Right*(Ctrl?-1.4:1.6)+Up*.35).Rotation();
    Distance=Capture.EndsWith(TEXT("PokeUI"))?325:68;
    if(Capture.EndsWith(TEXT("Wire"))){
        Command(EKeys::G);Command(EKeys::U);Orbit=Front.Rotation();Orbit.Yaw+=20;Distance=44;
    }
    if(Capture.EndsWith(TEXT("PokeUI"))){
        Center=Hero->GetComponentTransform().TransformPosition(Origin+Up*19);
        Orbit=(Front+Hero->GetComponentTransform().TransformVectorNoScale(R.Right)*.62+Up*.12).Rotation();
    }
    if(RigTest)Orbit=Hero->GetComponentTransform().TransformVectorNoScale(NormalCS).Rotation();
    FollowCamera();
}
void ASoftContactDemoStage::RigCheck()
{
    if(++Frames<5||Frames%5)return;
    auto V=Skinned();
    if(!V.IsValidIndex(TipVertex)){FPlatformMisc::RequestExit(false);return;}
    FSoftContactSolverSettings Settings;
    TArray<FSoftContactColliderDesc> Objects;
    TArray<FVector4f> D;
    Body->CopyFrameSnapshot(Settings,Objects,D);
    auto Data=Body->GetCachedLodData(0);
    FVector Pit{};
    double Max=0;
    for(int I=0;I<D.Num();++I)if(Data->VertexSector[I]==1&&D[I].W>Max){Max=D[I].W;Pit=FVector(V[I]);}
    const auto* Idx=Hero->GetSkeletalMeshAsset()->GetResourceForRendering()->LODRenderData[0].MultiSizeIndexContainer.GetIndexBuffer();
    int Flips=0,Invalid=0;
    double In=0,Rim=0;
    TArray<FVector3f> N;
    N.Init(FVector3f::ZeroVector,V.Num());
    auto Delta=[&](int I){return D.IsValidIndex(I)?FVector3f(D[I]):FVector3f::ZeroVector;};
    for(int I=0;I<Idx->Num();I+=3){
        int A=Idx->Get(I),B=Idx->Get(I+1),C=Idx->Get(I+2);
        auto X=V[B]-V[A],Y=V[C]-V[A];
        auto Z=Y^X;
        N[A]+=Z;N[B]+=Z;N[C]+=Z;
        Flips+=(((Y+Delta(C)-Delta(A))^(X+Delta(B)-Delta(A)))|Z)<0;
    }
    for(int I=0;I<V.Num();++I){
        auto Move=Delta(I);
        Invalid+=Move.ContainsNaN()||V[I].ContainsNaN();
        double DepthMM=(Move|N[I].GetSafeNormal())*10;
        In=FMath::Max(In,-DepthMM);Rim=FMath::Max(Rim,DepthMM);
    }
    UE_LOG(LogTemp,Display,TEXT("SoftRig CPU PeakInwardMM=%.4f PeakRimOutwardMM=%.4f FlippedTriCount=%d Invalid=%d"),In,Rim,Flips,Invalid);
    FVector T(V[TipVertex]);
    UE_LOG(LogTemp,Display,TEXT("SoftRig test frame=%d tip=%s planeDepthMM=%.3f pit=%s abdominalMM=%.3f MaxDeltaMM=%.3f SelfContactPairs=%d"),Frames,*T.ToString(),10*((HitCS-T)|NormalCS),*Pit.ToString(),Max*10,Body->LastPeakDeltaMM,Body->LastSelfContactPairs);
    RigPass&=!Invalid&&!Flips&&Body->LastSelfContactPairs>0&&Max>0;
    if(Frames==5){
        RigPass&=FMath::Abs(((HitCS-T)|NormalCS)-1.5)<.1;
        DragRig(80,0,1440,0);
    }else if(Frames==10){
        RigPass&=((T-LastTip)|Camera->GetRightVector())>1&&FVector::Distance(Pit,LastPit)>1;
        Push(1,0);
    }else{
        RigPass&=((LastTip-T)|NormalCS)>1&&Max*10>LastPitMM;
        UE_LOG(LogTemp,Display,TEXT("SoftRig drag80 wheel1 %s"),RigPass?TEXT("PASS"):TEXT("FAIL"));
        for(int Id:{3,4,5}){
            RigAction(Id);
            if(Id==5)RigPass&=!Animator->Rig.Arm[0].Enabled&&!Animator->Rig.Arm[1].Enabled;
        }
        RigAction(0);
        UE_LOG(LogTemp,Display,TEXT("SoftRig presets and reset %s"),RigPass?TEXT("PASS"):TEXT("FAIL"));
        FPlatformMisc::RequestExitWithStatus(false,RigPass?0:1);
        return;
    }
    LastTip=T;
    LastPit=Pit;
    LastPitMM=Max*10;
    RefreshRig();
}
