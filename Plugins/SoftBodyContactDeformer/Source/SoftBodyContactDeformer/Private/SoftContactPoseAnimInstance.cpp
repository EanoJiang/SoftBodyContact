#include "SoftContactPoseAnimInstance.h"
#include "SoftContactRigKinematics.h"
#include "Animation/AnimInstanceProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

void FSoftPose::ResetControls()
{
	RootOffset = FVector::ZeroVector;
	PelvisOffset = FVector::ZeroVector;
	RootRot = FRotator::ZeroRotator;
	PelvisRot = FRotator::ZeroRotator;
	SpineLowerRot = FRotator::ZeroRotator;
	SpineUpperRot = FRotator::ZeroRotator;
	NeckRot = FRotator::ZeroRotator;
	HeadRot = FRotator::ZeroRotator;
	Pitch = Yaw = HeadPitch = HeadYaw = 0.f;
	for (int S = 0; S < 2; ++S)
	{
		auto& A = Arm[S];
		A.Enabled = false;
		A.Absolute = false;
		A.Rotation = FQuat::Identity;
		A.Target = A.BindTarget;
		A.Pole = A.BindPole;
		A.ClavRot = FRotator::ZeroRotator;
		A.ShoulderRot = FRotator::ZeroRotator;
		for (int F = 0; F < 5; ++F) for (int J = 0; J < 3; ++J) A.DigitRot[F][J] = FRotator::ZeroRotator;
		FMemory::Memzero(A.FK, sizeof(A.FK));

		auto& L = Leg[S];
		L.Enabled = false;
		L.Target = L.BindTarget;
		L.Pole = L.BindPole;
		L.FootRot = FRotator::ZeroRotator;
	}
}

void USoftContactPoseAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	RebuildBoneCache();
}

void USoftContactPoseAnimInstance::RebuildBoneCache()
{
	Rig = FSoftPose{};
	auto* Comp = GetSkelMeshComponent();
	auto* Mesh = Comp ? Comp->GetSkeletalMeshAsset() : nullptr;
	if (!Mesh) return;
	const auto& Ref = Mesh->GetRefSkeleton();
	auto CS = Ref.GetRefBonePose();
	for (int I = 1; I < CS.Num(); ++I) CS[I] *= CS[Ref.GetParentIndex(I)];
	auto Find = [&](const FString& N) { return Ref.FindBoneIndex(FName(*N)); };
	auto P = [&](int I) { return CS.IsValidIndex(I) ? CS[I].GetLocation() : FVector::ZeroVector; };

	Rig.RootBone = Find(TEXT("root"));
	Rig.PelvisBone = Find(TEXT("pelvis"));
	Rig.Right = (P(Find(TEXT("thigh_r"))) - P(Find(TEXT("thigh_l")))).GetSafeNormal2D();
	if (Rig.Right.IsNearlyZero()) Rig.Right = FVector::RightVector;
	Rig.Front = Rig.Right ^ FVector::UpVector;
	if ((Rig.Front | (P(Find(TEXT("ball_r"))) - P(Find(TEXT("foot_r"))))) < 0) Rig.Front *= -1;
	if (Rig.Front.IsNearlyZero()) Rig.Front = FVector::ForwardVector;

	for (int I = 1; I <= 6; ++I)
	{
		if (int B = Find(FString::Printf(TEXT("spine_%02d"), I)); B >= 0) Rig.Spine.Add(B);
	}
	const int Split = FMath::Max(1, Rig.Spine.Num() / 2);
	for (int I = 0; I < Rig.Spine.Num(); ++I)
	{
		(I < Split ? Rig.SpineLower : Rig.SpineUpper).Add(Rig.Spine[I]);
	}
	for (int I = 1; I <= 3; ++I)
	{
		if (int B = Find(FString::Printf(TEXT("neck_%02d"), I)); B >= 0) Rig.NeckBones.Add(B);
	}
	Rig.HeadBone = Find(TEXT("head"));
	if (!Rig.NeckBones.IsEmpty()) Rig.Head.Add(Rig.NeckBones[0]);
	if (Rig.HeadBone >= 0) Rig.Head.Add(Rig.HeadBone);

	// Helper: check if bone I is a descendant of Ancestor
	auto IsDescendant = [&](int B, int Ancestor) -> bool
	{
		if (Ancestor < 0) return false;
		for (int Cur = Ref.GetParentIndex(B); Cur >= 0; Cur = Ref.GetParentIndex(Cur))
		{
			if (Cur == Ancestor) return true;
		}
		return false;
	};

	// Build Arms
	for (int S = 0; S < 2; ++S)
	{
		auto& A = Rig.Arm[S];
		FString Side = S ? TEXT("_r") : TEXT("_l");
		A.Clav = Find(TEXT("clavicle") + Side);
		A.Upper = Find(TEXT("upperarm") + Side);
		A.Lower = Find(TEXT("lowerarm") + Side);
		A.Hand = Find(TEXT("hand") + Side);
		if (A.Hand < 0 || A.Lower < 0 || A.Upper < 0) return;
		A.Target = A.BindTarget = P(A.Hand);
		A.BindUpper = CS[A.Upper];
		A.BindLower = CS[A.Lower];
		const bool Separate = Find(TEXT("upperarm_swing") + Side) >= 0;
		A.Pole = A.BindPole = P(A.Lower) - Rig.Front * 16 + Rig.Right * (S ? 12 : -12) - FVector::UpVector * 8;
		for (int I = 0; I < CS.Num(); ++I)
		{
			FString N = Ref.GetBoneName(I).ToString().ToLower();
			if (!N.EndsWith(Side)) continue;
			if (Separate && !N.Contains(TEXT("twist")) && I != A.Upper && I != A.Lower)
			{
				bool Helper = false;
				for (auto Prefix : {TEXT("upperarm_"), TEXT("lowerarm_"), TEXT("arm_"), TEXT("biceps_"), TEXT("delt_"),
					TEXT("shoulder_partial"), TEXT("radius_"), TEXT("pronation_"), TEXT("flexor_"), TEXT("elbow_")})
					Helper |= N.StartsWith(Prefix);
				if (Helper)
				{
					FVector Segment = P(A.Hand) - P(A.Lower);
					double Along = ((P(I) - P(A.Lower)) | Segment) / FMath::Max(1e-6, Segment.SizeSquared());
					A.Helpers.Add({I, Ref.GetParentIndex(I), CS[I], Along});
					continue;
				}
			}
			if (N.Contains(TEXT("upperarm_twist")) || N.Contains(TEXT("upperarm_roll"))) A.Twist[0].Add(I);
			if (N.Contains(TEXT("lowerarm_twist")) || N.Contains(TEXT("lowerarm_roll")) || N.Contains(TEXT("radius_")) || N.Contains(TEXT("pronation_"))) A.Twist[1].Add(I);
		}
		const TCHAR* Names[] = {TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky")};
		for (int F = 0; F < 5; ++F)
		{
			for (int J = 0; J < 3; ++J)
			{
				A.Digit[F][J] = Find(FString::Printf(TEXT("%s_0%d%s"), Names[F], J + 1, *Side));
				if (A.Digit[F][J] < 0)
				{
					UE_LOG(LogTemp, Warning, TEXT("SoftRig missing %s %d"), Names[F], J);
					return;
				}
			}
		}
		auto Base = [&](int F) { return P(A.Digit[F][0]); };
		FVector H = P(A.Hand);
		A.Palm = ((Base(1) - H) ^ (Base(4) - H)).GetSafeNormal();
		FVector Radial = Base(0) - H;
		FVector Expected = ((Base(2) - H) ^ Radial) * (S ? 1 : -1) * ((Rig.Front | (Rig.Right ^ FVector::UpVector)) > 0 ? 1 : -1);
		if ((Expected | A.Palm) < 0) A.Palm *= -1;
		for (int F = 0; F < 5; ++F)
		{
			auto& D = A.Digit[F];
			FVector In = F ? A.Palm : ((Base(2) - Base(0)).GetSafeNormal() + A.Palm * 1.3).GetSafeNormal();
			FVector Tip = P(D[2]) + (P(D[2]) - P(D[1])) * 0.8;
			for (int J = 0; J < 3; ++J)
			{
				FVector Dir = (J == 2 ? P(D[2]) - P(D[1]) : P(D[J + 1]) - P(D[J])).GetSafeNormal();
				FVector Axis = (Dir ^ In).GetSafeNormal(), V = Tip - P(D[J]);
				if ((V.RotateAngleAxis(60, Axis) | In) < 0) Axis *= -1;
				A.Axis[F][J] = CS[D[J]].GetRotation().UnrotateVector(Axis);
			}
		}
	}

	// Build Legs (both Hero16 & MetaHuman)
	for (int S = 0; S < 2; ++S)
	{
		auto& L = Rig.Leg[S];
		FString Side = S ? TEXT("_r") : TEXT("_l");
		L.Thigh = Find(TEXT("thigh") + Side);
		L.Calf = Find(TEXT("calf") + Side);
		L.Foot = Find(TEXT("foot") + Side);
		L.Ball = Find(TEXT("ball") + Side);
		if (L.Thigh < 0 || L.Calf < 0 || L.Foot < 0) continue;
		L.Target = L.BindTarget = P(L.Foot);
		L.Pole = L.BindPole = P(L.Calf) + Rig.Front * 28.0;
		L.BindThigh = CS[L.Thigh];
		L.BindCalf = CS[L.Calf];
		const bool HasHeroLegHelpers = Find(TEXT("knee_partial") + Side) >= 0;
		for (int I = 0; I < CS.Num(); ++I)
		{
			FString N = Ref.GetBoneName(I).ToString().ToLower();
			if (!N.EndsWith(Side)) continue;
			if (I == L.Thigh || I == L.Calf || I == L.Foot || I == L.Ball) continue;
			if (N.Contains(TEXT("thigh_twist"))) { L.Twist[0].Add(I); continue; }
			if (N.Contains(TEXT("calf_twist"))) { L.Twist[1].Add(I); continue; }
			// Hero16 stores extra knee/calf/thigh deformation bones that may sit outside the thigh->calf hierarchy
			if (HasHeroLegHelpers && !IsDescendant(I, L.Thigh))
			{
				bool Helper = false;
				for (auto Prefix : {TEXT("calf_"), TEXT("knee_"), TEXT("thigh_rear"), TEXT("thigh_front"), TEXT("thigh_lift"), TEXT("thigh_reach"), TEXT("thigh_under"), TEXT("fold_thigh")})
					Helper |= N.StartsWith(Prefix);
				if (Helper)
				{
					FVector Segment = P(L.Foot) - P(L.Calf);
					double Along = ((P(I) - P(L.Calf)) | Segment) / FMath::Max(1e-6, Segment.SizeSquared());
					L.Helpers.Add({I, Ref.GetParentIndex(I), CS[I], Along});
				}
			}
		}
	}

	Rig.Valid = true;
}

struct FSoftRigProxy final : FAnimInstanceProxy
{
	using FAnimInstanceProxy::FAnimInstanceProxy;
	FSoftPose R;

	void PreUpdate(UAnimInstance* Instance, float Dt) override
	{
		FAnimInstanceProxy::PreUpdate(Instance, Dt);
		R = CastChecked<USoftContactPoseAnimInstance>(Instance)->Rig;
	}

	bool Evaluate(FPoseContext& Output) override
	{
		Output.ResetToRefPose();
		if (!R.Valid) return true;

		struct FCompactPoseAdapter
		{
			FCompactPose& Pose;

			FCompactPoseBoneIndex Id(int B) const
			{
				return B >= 0 ? Pose.GetBoneContainer().MakeCompactPoseIndex(FMeshPoseBoneIndex(B)) : FCompactPoseBoneIndex(INDEX_NONE);
			}
			bool IsValidBone(int B) const { return Id(B).IsValid(); }
			FTransform GetCS(int B) const
			{
				FTransform T = FTransform::Identity;
				for (auto I = Id(B); I.IsValid(); I = Pose.GetParentBoneIndex(I)) T *= Pose[I];
				return T;
			}
			void SetCSRot(int B, const FQuat& Q)
			{
				const auto I = Id(B);
				if (!I.IsValid()) return;
				auto& T = Pose[I];
				T.SetRotation((T.GetRotation() * GetCS(B).GetRotation().Inverse() * Q).GetNormalized());
			}
			void SetCSTransform(int B, const FTransform& Target)
			{
				const auto I = Id(B);
				if (!I.IsValid()) return;
				const auto Parent = Pose.GetParentBoneIndex(I);
				if (Parent.IsValid())
				{
					FTransform ParentCS = FTransform::Identity;
					for (auto J = Parent; J.IsValid(); J = Pose.GetParentBoneIndex(J)) ParentCS *= Pose[J];
					Pose[I] = Target.GetRelativeTransform(ParentCS);
				}
				else
				{
					Pose[I] = Target;
				}
			}
			void AddLocalRot(int B, const FQuat& Delta)
			{
				const auto I = Id(B);
				if (!I.IsValid()) return;
				Pose[I].SetRotation((Pose[I].GetRotation() * Delta).GetNormalized());
			}
			FQuat GetLocalRot(int B) const
			{
				const auto I = Id(B);
				return I.IsValid() ? Pose[I].GetRotation() : FQuat::Identity;
			}
			FQuat GetRefLocalRot(int B) const
			{
				const auto I = Id(B);
				return I.IsValid() ? Pose.GetBoneContainer().GetRefPoseTransform(I).GetRotation() : FQuat::Identity;
			}
		};

		FCompactPoseAdapter Adapter{Output.Pose};
		SoftRigKinematics::EvaluateFullBody(R, Adapter);
		return true;
	}
};

FAnimInstanceProxy* USoftContactPoseAnimInstance::CreateAnimInstanceProxy() { return new FSoftRigProxy(this); }
void USoftContactPoseAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* Proxy) { delete static_cast<FSoftRigProxy*>(Proxy); }
