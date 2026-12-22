#include "SoftContactPoseAnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

void USoftContactPoseAnimInstance::NativeInitializeAnimation()
{
    Super::NativeInitializeAnimation();
    RebuildBoneCache();
}
void USoftContactPoseAnimInstance::RebuildBoneCache()
{
    Rig=FSoftPose{};
    auto* Mesh=GetSkelMeshComponent()->GetSkeletalMeshAsset();
    if(!Mesh)return;
    const auto& Ref=Mesh->GetRefSkeleton();
    auto CS=Ref.GetRefBonePose();
    for(int I=1;I<CS.Num();++I)CS[I]*=CS[Ref.GetParentIndex(I)];
    auto Find=[&](FString N){return Ref.FindBoneIndex(FName(*N));};
    auto P=[&](int I){return CS.IsValidIndex(I)?CS[I].GetLocation():FVector::ZeroVector;};
    Rig.Right=(P(Find(TEXT("thigh_r")))-P(Find(TEXT("thigh_l")))).GetSafeNormal2D();
    Rig.Front=Rig.Right^FVector::UpVector;
    if((Rig.Front|(P(Find(TEXT("ball_r")))-P(Find(TEXT("foot_r")))))<0)Rig.Front*=-1;
    for(int I=1;I<=6;++I)if(int B=Find(FString::Printf(TEXT("spine_%02d"),I));B>=0)Rig.Spine.Add(B);
    for(auto N:{TEXT("neck_01"),TEXT("head")})if(int B=Find(N);B>=0)Rig.Head.Add(B);
    for(int S=0;S<2;++S){
        auto& A=Rig.Arm[S];
        FString Side=S?TEXT("_r"):TEXT("_l");
        A.Clav=Find(TEXT("clavicle")+Side);
        A.Upper=Find(TEXT("upperarm")+Side);
        A.Lower=Find(TEXT("lowerarm")+Side);
        A.Hand=Find(TEXT("hand")+Side);
        if(A.Hand<0||A.Lower<0||A.Upper<0)return;
        A.Target=P(A.Hand);
        A.BindUpper=CS[A.Upper];
        A.BindLower=CS[A.Lower];
        const bool Separate=Find(TEXT("upperarm_swing")+Side)>=0;
        A.Pole=P(A.Lower)-Rig.Front*16+Rig.Right*(S?12:-12)-FVector::UpVector*8;
        for(int I=0;I<CS.Num();++I){
            FString N=Ref.GetBoneName(I).ToString().ToLower();
            if(!N.EndsWith(Side))continue;
            // Hero uses a second deformation hierarchy outside the IK chain.
            if(Separate&&!N.Contains(TEXT("twist"))&&I!=A.Upper&&I!=A.Lower){
                bool Helper=false;
                for(auto Prefix:{TEXT("upperarm_"),TEXT("lowerarm_"),TEXT("arm_"),TEXT("biceps_"),TEXT("delt_"),
                    TEXT("shoulder_partial"),TEXT("radius_"),TEXT("pronation_"),TEXT("flexor_"),TEXT("elbow_")})
                    Helper|=N.StartsWith(Prefix);
                if(Helper){
                    FVector Segment=P(A.Hand)-P(A.Lower);
                    double Along=((P(I)-P(A.Lower))|Segment)/Segment.SizeSquared();
                    A.Helpers.Add({I,Ref.GetParentIndex(I),CS[I],Along});
                    continue;
                }
            }
            if(N.Contains(TEXT("upperarm_twist"))||N.Contains(TEXT("upperarm_roll")))A.Twist[0].Add(I);
            if(N.Contains(TEXT("lowerarm_twist"))||N.Contains(TEXT("lowerarm_roll"))||N.Contains(TEXT("radius_"))||N.Contains(TEXT("pronation_")))A.Twist[1].Add(I);
        }
        for(int B=A.Hand;B>=0&&B!=A.Clav;B=Ref.GetParentIndex(B)){
            UE_LOG(LogTemp,Display,TEXT("SoftRig chain %s %s"),*Ref.GetBoneName(B).ToString(),*P(B).ToString());
        }
        const TCHAR* Names[]={TEXT("thumb"),TEXT("index"),TEXT("middle"),TEXT("ring"),TEXT("pinky")};
        for(int F=0;F<5;++F)for(int J=0;J<3;++J){
            A.Digit[F][J]=Find(FString::Printf(TEXT("%s_0%d%s"),Names[F],J+1,*Side));
            if(A.Digit[F][J]<0){UE_LOG(LogTemp,Warning,TEXT("SoftRig missing %s %d"),Names[F],J);return;}
        }
        auto Base=[&](int F){return P(A.Digit[F][0]);};
        FVector H=P(A.Hand);
        A.Palm=((Base(1)-H)^(Base(4)-H)).GetSafeNormal();
        // Thumb lies on the radial edge. Resolve handedness even for palms facing down.
        FVector Radial=Base(0)-H;
        FVector Expected=((Base(2)-H)^Radial)*(S?1:-1)*((Rig.Front|(Rig.Right^FVector::UpVector))>0?1:-1);
        if((Expected|A.Palm)<0)A.Palm*=-1;
        UE_LOG(LogTemp,Display,TEXT("SoftRig %s%s hand=%s index=%s thumb=%s palm=%s front=%s twists=%d/%d"),*Mesh->GetName(),*Side,*H.ToString(),*Base(1).ToString(),*Base(0).ToString(),*A.Palm.ToString(),*Rig.Front.ToString(),A.Twist[0].Num(),A.Twist[1].Num());
        for(int F=0;F<5;++F){
            auto& D=A.Digit[F];
            FVector In=F?A.Palm:((Base(2)-Base(0)).GetSafeNormal()+A.Palm*1.3).GetSafeNormal();
            FVector Tip=P(D[2])+(P(D[2])-P(D[1]))*.8;
            for(int J=0;J<3;++J){
                FVector Dir=(J==2?P(D[2])-P(D[1]):P(D[J+1])-P(D[J])).GetSafeNormal();
                FVector Axis=(Dir^In).GetSafeNormal(),V=Tip-P(D[J]);
                if((V.RotateAngleAxis(60,Axis)|In)<0)Axis*=-1;
                A.Axis[F][J]=CS[D[J]].GetRotation().UnrotateVector(Axis);
                if(!J){
                    double Shift=(V.RotateAngleAxis(70,Axis)-V)|In;
                    UE_LOG(LogTemp,Display,TEXT("SoftRig %s%s curl70 inward=%.3f cm %s"),Names[F],*Side,Shift,Shift>0?TEXT("PASS"):TEXT("FAIL"));
                    ensureMsgf(F!=1||Shift>0,TEXT("Index curl calibration failed"));
                }
            }
        }
    }
    Rig.Valid=true;
}

struct FSoftRigProxy final : FAnimInstanceProxy
{
    using FAnimInstanceProxy::FAnimInstanceProxy;
    FSoftPose R;
    void PreUpdate(UAnimInstance* Instance,float Dt) override
    {
        FAnimInstanceProxy::PreUpdate(Instance,Dt);
        R=CastChecked<USoftContactPoseAnimInstance>(Instance)->Rig;
    }
    bool Evaluate(FPoseContext& Output) override
    {
        Output.ResetToRefPose();
        if(!R.Valid)return true;
        auto& Pose=Output.Pose;
        auto Id=[&](int B){return Pose.GetBoneContainer().MakeCompactPoseIndex(FMeshPoseBoneIndex(B));};
        // Recompose only the affected ancestor path after each local rotation.
        auto CS=[&](int B){
            FTransform T=FTransform::Identity;
            for(auto I=Id(B);I.IsValid();I=Pose.GetParentBoneIndex(I))T*=Pose[I];
            return T;
        };
        auto Set=[&](int B,FQuat Q){
            if(B<0||!Id(B).IsValid())return;
            auto& T=Pose[Id(B)];
            T.SetRotation((T.GetRotation()*CS(B).GetRotation().Inverse()*Q).GetNormalized());
        };
        auto Bend=[&](const TArray<int>& Bones,float Pitch,float Yaw){
            for(int B:Bones)Set(B,FQuat(FVector::UpVector,FMath::DegreesToRadians(Yaw/Bones.Num()))*
                FQuat(FVector::UpVector^R.Front,FMath::DegreesToRadians(Pitch/Bones.Num()))*CS(B).GetRotation());
        };
        Bend(R.Spine,R.Pitch,R.Yaw);
        Bend(R.Head,R.HeadPitch,R.HeadYaw);
        for(auto& A:R.Arm){
            if(!Id(A.Hand).IsValid())continue;
            auto P=[&](int B){return CS(B).GetLocation();};
            auto Rotate=[&](int B,FVector From,FVector To){Set(B,FQuat::FindBetweenVectors(From,To)*CS(B).GetRotation());};
            if(A.Enabled){
                if(A.Clav>=0){
                    FQuat Follow=FQuat::FindBetweenVectors(P(A.Hand)-P(A.Upper),A.Target-P(A.Upper));
                    Follow.EnforceShortestArcWith(FQuat::Identity);
                    Set(A.Clav,FQuat::Slerp(FQuat::Identity,Follow,FMath::Min(.22,.314159/FMath::Max(.001,Follow.GetAngle())))*CS(A.Clav).GetRotation());
                }
                FVector Root=P(A.Upper),U=P(A.Lower)-Root,L=P(A.Hand)-P(A.Lower);
                FVector Aim=A.Target-Root,D=Aim.GetSafeNormal(UE_SMALL_NUMBER,R.Front);
                double Dist=FMath::Clamp(Aim.Size(),FMath::Abs(U.Size()-L.Size())+.5,(U.Size()+L.Size())*.998);
                double Along=(U.SizeSquared()-L.SizeSquared()+Dist*Dist)/(2*Dist);
                FVector Plane=FVector::VectorPlaneProject(A.Pole-Root,D).GetSafeNormal();
                if(Plane.IsNearlyZero()){FVector Other;D.FindBestAxisVectors(Plane,Other);}
                FVector Offset=D*Along+Plane*FMath::Sqrt(FMath::Max(0.,U.SizeSquared()-Along*Along));
                Rotate(A.Upper,U,Offset);
                Rotate(A.Lower,P(A.Hand)-P(A.Lower),D*Dist-Offset);
            }
            FQuat Wrist=A.Absolute?A.Rotation:CS(A.Hand).GetRotation();
            Set(A.Hand,Wrist*FRotator(A.FK[0],A.FK[1],A.FK[2]).Quaternion());
            double ForearmTwist=0;
            for(int K=0;K<2;++K){
                int B=K?A.Lower:A.Upper,End=K?A.Hand:A.Lower;
                FVector Axis=(P(End)-P(B)).GetSafeNormal();
                auto E=Id(End);
                FQuat Delta=Pose[E].GetRotation()*Pose.GetBoneContainer().GetRefPoseTransform(E).GetRotation().Inverse();
                FQuat Swing,Twist;
                Delta.ToSwingTwist(CS(B).GetRotation().UnrotateVector(Axis),Swing,Twist);
                double Angle=FMath::UnwindRadians(Twist.GetAngle())*((Twist.GetRotationAxis()|CS(B).GetRotation().UnrotateVector(Axis))<0?-1:1);
                if(K)ForearmTwist=Angle;
                // Hero inserts twist links in the chain. MetaHuman uses side branches.
                // Use pre-twist component rotations and preserve the solved child frame.
                FQuat Solved=CS(End).GetRotation();
                TArray<FQuat,TInlineAllocator<16>> Before;
                for(int T:A.Twist[K])Before.Add(CS(T).GetRotation());
                for(int I=0;I<A.Twist[K].Num();++I){
                    int T=A.Twist[K][I];
                    if(!Id(T).IsValid())continue;
                    double Fraction=FMath::Clamp(((P(T)-P(B))|Axis)/FVector::Dist(P(B),P(End)),0.,1.);
                    Set(T,FQuat(Axis,Angle*Fraction)*Before[I]);
                }
                Set(End,Solved);
            }
            if(!A.Helpers.IsEmpty()){
                // Interpolate the two segment frames at their shared elbow pivot.
                const FTransform Upper=CS(A.Upper),Lower=CS(A.Lower);
                FQuat U=Upper.GetRotation()*A.BindUpper.GetRotation().Inverse();
                FQuat L=Lower.GetRotation()*A.BindLower.GetRotation().Inverse();
                FVector Axis=(P(A.Hand)-P(A.Lower)).GetSafeNormal();
                for(const auto& H:A.Helpers){
                    auto I=Id(H.Bone);
                    if(!I.IsValid())continue;
                    double BendWeight=FMath::SmoothStep(-.23,.23,H.Along);
                    FQuat Q=FQuat(Axis,ForearmTwist*FMath::Clamp(H.Along,0.,1.))*FQuat::Slerp(U,L,BendWeight);
                    FVector Location=Lower.GetLocation()+Q.RotateVector(H.Bind.GetLocation()-A.BindLower.GetLocation());
                    FTransform Target(Q*H.Bind.GetRotation(),Location,H.Bind.GetScale3D());
                    Pose[I]=Target.GetRelativeTransform(CS(H.Parent));
                }
            }
            for(int F=0;F<5;++F)for(int J=0;J<3;++J){
                auto I=Id(A.Digit[F][J]);
                if(!I.IsValid())continue;
                double Weight=F?(J==0?.38:J==1?.42:.30):(J==0?.25:.35);
                Pose[I].SetRotation(Pose[I].GetRotation()*FQuat(A.Axis[F][J],FMath::DegreesToRadians((F?207.:120.)*Weight*A.FK[F?F+2:7])));
            }
        }
        return true;
    }
};
FAnimInstanceProxy* USoftContactPoseAnimInstance::CreateAnimInstanceProxy(){return new FSoftRigProxy(this);}
void USoftContactPoseAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* Proxy){delete static_cast<FSoftRigProxy*>(Proxy);}
