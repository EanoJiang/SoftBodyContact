#pragma once
#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "SoftContactPoseAnimInstance.generated.h"

struct FSoftArmPose
{
    int Clav=-1,Upper=-1,Lower=-1,Hand=-1;
    int Digit[5][3]={};
    FVector Axis[5][3]={},Palm{},Target{},Pole{};
    TArray<int> Twist[2];
    struct FHelper { int Bone,Parent; FTransform Bind; double Along; };
    TArray<FHelper> Helpers;
    FTransform BindUpper,BindLower;
    bool Enabled=false,Absolute=false;
    FQuat Rotation=FQuat::Identity;
    float FK[8]={}; // pitch, yaw, roll, index ... pinky, thumb
};
struct FSoftPose
{
    FSoftArmPose Arm[2];
    TArray<int> Spine,Head;
    FVector Front{},Right{};
    float Pitch=0,Yaw=0,HeadPitch=0,HeadYaw=0;
    bool Valid=false;
};
UCLASS(Transient)
class SOFTBODYCONTACTDEFORMER_API USoftContactPoseAnimInstance : public UAnimInstance
{
    GENERATED_BODY()
public:
    FSoftPose Rig;
    void NativeInitializeAnimation() override;
    void RebuildBoneCache();
    FAnimInstanceProxy* CreateAnimInstanceProxy() override;
    void DestroyAnimInstanceProxy(FAnimInstanceProxy* Proxy) override;
};
