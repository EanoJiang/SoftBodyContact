#pragma once
#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "SoftContactTypes.h"
#include "SoftContactPoseAnimInstance.generated.h"

struct FSoftHelperBone
{
	int Bone = INDEX_NONE;
	int Parent = INDEX_NONE;
	FTransform Bind = FTransform::Identity;
	double Along = 0.0;
};

struct FSoftArmPose
{
	int Clav = INDEX_NONE, Upper = INDEX_NONE, Lower = INDEX_NONE, Hand = INDEX_NONE;
	int Digit[5][3] = {};
	FVector Axis[5][3] = {}, Palm = FVector::ZeroVector, Target = FVector::ZeroVector, Pole = FVector::ZeroVector;
	FVector BindTarget = FVector::ZeroVector, BindPole = FVector::ZeroVector;
	TArray<int> Twist[2];
	TArray<FSoftHelperBone> Helpers;
	FTransform BindUpper = FTransform::Identity, BindLower = FTransform::Identity;
	bool Enabled = false, Absolute = false;
	FQuat Rotation = FQuat::Identity;
	FRotator ClavRot = FRotator::ZeroRotator;
	FRotator ShoulderRot = FRotator::ZeroRotator;
	FRotator DigitRot[5][3] = {};
	float FK[8] = {}; // pitch, yaw, roll, index, middle, ring, pinky, thumb
};

struct FSoftLegPose
{
	int Thigh = INDEX_NONE, Calf = INDEX_NONE, Foot = INDEX_NONE, Ball = INDEX_NONE;
	FVector Target = FVector::ZeroVector, Pole = FVector::ZeroVector;
	FVector BindTarget = FVector::ZeroVector, BindPole = FVector::ZeroVector;
	TArray<int> Twist[2];
	TArray<FSoftHelperBone> Helpers;
	FTransform BindThigh = FTransform::Identity, BindCalf = FTransform::Identity;
	bool Enabled = false;
	FRotator FootRot = FRotator::ZeroRotator;
};

struct FSoftPose
{
	int RootBone = INDEX_NONE, PelvisBone = INDEX_NONE, HeadBone = INDEX_NONE;
	FSoftArmPose Arm[2];
	FSoftLegPose Leg[2];
	TArray<int> Spine, SpineLower, SpineUpper, NeckBones, Head;
	FVector Front = FVector::ForwardVector, Right = FVector::RightVector;
	FVector RootOffset = FVector::ZeroVector, PelvisOffset = FVector::ZeroVector;
	FRotator RootRot = FRotator::ZeroRotator, PelvisRot = FRotator::ZeroRotator;
	FRotator SpineLowerRot = FRotator::ZeroRotator, SpineUpperRot = FRotator::ZeroRotator;
	FRotator NeckRot = FRotator::ZeroRotator, HeadRot = FRotator::ZeroRotator;
	// Legacy torso/head scalars retained for existing presets & sliders
	float Pitch = 0.f, Yaw = 0.f, HeadPitch = 0.f, HeadYaw = 0.f;
	bool Valid = false;

	void ResetControls();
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
