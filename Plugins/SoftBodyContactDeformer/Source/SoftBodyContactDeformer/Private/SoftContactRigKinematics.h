#pragma once
#include "CoreMinimal.h"
#include "SoftContactPoseAnimInstance.h"
#include "ReferenceSkeleton.h"

namespace SoftRigKinematics
{
	// Apply a world/component-space rotation delta around canonical body axes (Right, Front, Up)
	inline FQuat BodyEulerQuat(const FSoftPose& R, const FRotator& Euler, double Scale = 1.0)
	{
		if (Euler.IsNearlyZero(1e-5f) || FMath::IsNearlyZero(Scale)) return FQuat::Identity;
		const FVector Up = FVector::UpVector;
		const FVector Side = (Up ^ R.Front).GetSafeNormal(UE_SMALL_NUMBER, R.Right);
		const FVector Fwd = R.Front.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		const FQuat QYaw(Up, FMath::DegreesToRadians(double(Euler.Yaw) * Scale));
		const FQuat QPitch(Side, FMath::DegreesToRadians(double(Euler.Pitch) * Scale));
		const FQuat QRoll(Fwd, FMath::DegreesToRadians(double(Euler.Roll) * Scale));
		return (QYaw * QPitch * QRoll).GetNormalized();
	}

	// Evaluate ONLY one arm chain (Clavicle -> Upper -> Lower -> Hand -> Twists -> Helpers -> Digits) on an adapter whose torso/spine is already evaluated!
	template <typename TAdapter>
	inline void EvaluateSingleArm(const FSoftPose& R, int Side, TAdapter& A)
	{
		if (!R.Valid || Side < 0 || Side > 1) return;
		const auto& Arm = R.Arm[Side];
		if (!A.IsValidBone(Arm.Hand) || !A.IsValidBone(Arm.Lower) || !A.IsValidBone(Arm.Upper)) return;

		auto P = [&](int B) -> FVector { return A.GetCS(B).GetLocation(); };
		auto RotateTowards = [&](int B, const FVector& From, const FVector& To)
		{
			if (From.IsNearlyZero() || To.IsNearlyZero()) return;
			A.SetCSRot(B, (FQuat::FindBetweenVectors(From, To) * A.GetCS(B).GetRotation()).GetNormalized());
		};

		if (Arm.Clav >= 0 && A.IsValidBone(Arm.Clav) && !Arm.ClavRot.IsNearlyZero(1e-5f))
		{
			A.SetCSRot(Arm.Clav, (BodyEulerQuat(R, Arm.ClavRot) * A.GetCS(Arm.Clav).GetRotation()).GetNormalized());
		}

		if (Arm.Enabled)
		{
			if (Arm.Clav >= 0 && A.IsValidBone(Arm.Clav))
			{
				FQuat Follow = FQuat::FindBetweenVectors(P(Arm.Hand) - P(Arm.Upper), Arm.Target - P(Arm.Upper));
				Follow.EnforceShortestArcWith(FQuat::Identity);
				const double Alpha = FMath::Min(0.22, 0.314159 / FMath::Max(0.001, double(Follow.GetAngle())));
				A.SetCSRot(Arm.Clav, (FQuat::Slerp(FQuat::Identity, Follow, Alpha) * A.GetCS(Arm.Clav).GetRotation()).GetNormalized());
			}
			const FVector Root = P(Arm.Upper), U = P(Arm.Lower) - Root, L = P(Arm.Hand) - P(Arm.Lower);
			const FVector Aim = Arm.Target - Root;
			const FVector D = Aim.GetSafeNormal(UE_SMALL_NUMBER, R.Front);
			const double LenU = U.Size(), LenL = L.Size();
			if (LenU > 1e-4 && LenL > 1e-4)
			{
				const double Dist = FMath::Clamp(Aim.Size(), FMath::Abs(LenU - LenL) + 0.5, (LenU + LenL) * 0.998);
				const double Along = (LenU * LenU - LenL * LenL + Dist * Dist) / (2.0 * Dist);
				FVector PoleVec = Arm.Pole - Root;
				if (!Arm.ShoulderRot.IsNearlyZero(1e-5f))
				{
					PoleVec = BodyEulerQuat(R, Arm.ShoulderRot).RotateVector(PoleVec);
				}
				FVector Plane = FVector::VectorPlaneProject(PoleVec, D).GetSafeNormal();
				if (Plane.IsNearlyZero())
				{
					FVector Other;
					D.FindBestAxisVectors(Plane, Other);
				}
				const FVector Offset = D * Along + Plane * FMath::Sqrt(FMath::Max(0.0, LenU * LenU - Along * Along));
				RotateTowards(Arm.Upper, U, Offset);
				RotateTowards(Arm.Lower, P(Arm.Hand) - P(Arm.Lower), D * Dist - Offset);
			}
		}
		else if (!Arm.ShoulderRot.IsNearlyZero(1e-5f))
		{
			A.SetCSRot(Arm.Upper, (BodyEulerQuat(R, Arm.ShoulderRot) * A.GetCS(Arm.Upper).GetRotation()).GetNormalized());
		}

		const FQuat WristBase = Arm.Absolute ? Arm.Rotation : A.GetCS(Arm.Hand).GetRotation();
		A.SetCSRot(Arm.Hand, (WristBase * FRotator(Arm.FK[0], Arm.FK[1], Arm.FK[2]).Quaternion()).GetNormalized());

		double ForearmTwist = 0.0;
		for (int K = 0; K < 2; ++K)
		{
			const int B = K ? Arm.Lower : Arm.Upper;
			const int End = K ? Arm.Hand : Arm.Lower;
			const FVector Axis = (P(End) - P(B)).GetSafeNormal();
			if (Axis.IsNearlyZero()) continue;
			const FQuat Delta = A.GetLocalRot(End) * A.GetRefLocalRot(End).Inverse();
			FQuat Swing, Twist;
			const FVector LocalAxis = A.GetCS(B).GetRotation().UnrotateVector(Axis);
			Delta.ToSwingTwist(LocalAxis, Swing, Twist);
			const double Angle = FMath::UnwindRadians(double(Twist.GetAngle())) * ((Twist.GetRotationAxis() | LocalAxis) < 0 ? -1.0 : 1.0);
			if (K) ForearmTwist = Angle;
			const FQuat Solved = A.GetCS(End).GetRotation();
			TArray<FQuat, TInlineAllocator<16>> Before;
			for (int T : Arm.Twist[K]) Before.Add(A.IsValidBone(T) ? A.GetCS(T).GetRotation() : FQuat::Identity);
			const double SegLen = FMath::Max(1e-4, FVector::Dist(P(B), P(End)));
			for (int I = 0; I < Arm.Twist[K].Num(); ++I)
			{
				const int T = Arm.Twist[K][I];
				if (!A.IsValidBone(T)) continue;
				const double Fraction = FMath::Clamp(((P(T) - P(B)) | Axis) / SegLen, 0.0, 1.0);
				A.SetCSRot(T, (FQuat(Axis, Angle * Fraction) * Before[I]).GetNormalized());
			}
			A.SetCSRot(End, Solved);
		}

		if (!Arm.Helpers.IsEmpty())
		{
			const FTransform Upper = A.GetCS(Arm.Upper), Lower = A.GetCS(Arm.Lower);
			const FQuat QU = Upper.GetRotation() * Arm.BindUpper.GetRotation().Inverse();
			const FQuat QL = Lower.GetRotation() * Arm.BindLower.GetRotation().Inverse();
			const FVector Axis = (P(Arm.Hand) - P(Arm.Lower)).GetSafeNormal();
			for (const auto& H : Arm.Helpers)
			{
				if (!A.IsValidBone(H.Bone)) continue;
				const double BendWeight = FMath::SmoothStep(-0.23, 0.23, H.Along);
				const FQuat Q = (FQuat(Axis, ForearmTwist * FMath::Clamp(H.Along, 0.0, 1.0)) * FQuat::Slerp(QU, QL, BendWeight)).GetNormalized();
				const FVector Location = Lower.GetLocation() + Q.RotateVector(H.Bind.GetLocation() - Arm.BindLower.GetLocation());
				A.SetCSTransform(H.Bone, FTransform((Q * H.Bind.GetRotation()).GetNormalized(), Location, H.Bind.GetScale3D()));
			}
		}

		for (int F = 0; F < 5; ++F)
		{
			for (int J = 0; J < 3; ++J)
			{
				const int DB = Arm.Digit[F][J];
				if (!A.IsValidBone(DB)) continue;
				const double Weight = F ? (J == 0 ? 0.38 : J == 1 ? 0.42 : 0.30) : (J == 0 ? 0.25 : 0.35);
				const double Deg = (F ? 207.0 : 120.0) * Weight * double(Arm.FK[F ? F + 2 : 7]);
				if (!FMath::IsNearlyZero(Deg))
				{
					A.AddLocalRot(DB, FQuat(Arm.Axis[F][J], FMath::DegreesToRadians(Deg)));
				}
				const FRotator& DR = Arm.DigitRot[F][J];
				if (!DR.IsNearlyZero(1e-4f))
				{
					const FVector CurlAxis = Arm.Axis[F][J].GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
					FVector SplayAxis, TwistAxis;
					CurlAxis.FindBestAxisVectors(SplayAxis, TwistAxis);
					const FQuat QLocal = (FQuat(CurlAxis, FMath::DegreesToRadians(double(DR.Pitch)))
						* FQuat(SplayAxis, FMath::DegreesToRadians(double(DR.Yaw)))
						* FQuat(TwistAxis, FMath::DegreesToRadians(double(DR.Roll)))).GetNormalized();
					A.AddLocalRot(DB, QLocal);
				}
			}
		}
	}

	// Evaluate ONLY the torso/spine/neck/head trunk (no arms, no legs) so fast arm-only iterations can clone it!
	template <typename TAdapter>
	inline void EvaluateTrunkOnly(const FSoftPose& R, TAdapter& A)
	{
		if (!R.Valid) return;
		const int MotionRoot = (R.RootBone >= 0 && A.IsValidBone(R.RootBone)) ? R.RootBone : R.PelvisBone;
		if (MotionRoot >= 0 && A.IsValidBone(MotionRoot))
		{
			if (!R.RootOffset.IsNearlyZero() || !R.RootRot.IsNearlyZero())
			{
				FTransform T = A.GetCS(MotionRoot);
				T.SetRotation((BodyEulerQuat(R, R.RootRot) * T.GetRotation()).GetNormalized());
				T.SetTranslation(T.GetTranslation() + R.RootOffset);
				A.SetCSTransform(MotionRoot, T);
			}
		}
		if (R.PelvisBone >= 0 && A.IsValidBone(R.PelvisBone))
		{
			if (!R.PelvisOffset.IsNearlyZero() || !R.PelvisRot.IsNearlyZero())
			{
				FTransform T = A.GetCS(R.PelvisBone);
				T.SetRotation((BodyEulerQuat(R, R.PelvisRot) * T.GetRotation()).GetNormalized());
				T.SetTranslation(T.GetTranslation() + R.PelvisOffset);
				A.SetCSTransform(R.PelvisBone, T);
			}
		}
		auto ApplyChainEuler = [&](const TArray<int>& Bones, const FRotator& Euler)
		{
			if (Bones.IsEmpty() || Euler.IsNearlyZero(1e-5f)) return;
			const FQuat Step = BodyEulerQuat(R, Euler, 1.0 / double(Bones.Num()));
			for (int B : Bones) if (A.IsValidBone(B)) A.SetCSRot(B, (Step * A.GetCS(B).GetRotation()).GetNormalized());
		};
		if (!FMath::IsNearlyZero(R.Pitch) || !FMath::IsNearlyZero(R.Yaw)) ApplyChainEuler(R.Spine, FRotator(R.Pitch, R.Yaw, 0.f));
		ApplyChainEuler(R.SpineLower, R.SpineLowerRot);
		ApplyChainEuler(R.SpineUpper, R.SpineUpperRot);
	}

	// Shared pure full-body kinematics evaluator:
	//   GetCS(int MeshBone) -> FTransform
	//   SetCSRot(int MeshBone, const FQuat& WorldCSRot)
	//   SetCSTransform(int MeshBone, const FTransform& WorldCSTransform)
	//   AddLocalRot(int MeshBone, const FQuat& LocalDelta)
	//   GetRefLocalRot(int MeshBone) -> FQuat
	//   GetLocalRot(int MeshBone) -> FQuat
	//   IsValidBone(int MeshBone) -> bool
	template <typename TAdapter>
	inline void EvaluateFullBody(const FSoftPose& R, TAdapter& A, int32 OnlyArmSide = -1)
	{
		if (!R.Valid) return;

		auto P = [&](int B) -> FVector { return A.GetCS(B).GetLocation(); };
		auto RotateTowards = [&](int B, const FVector& From, const FVector& To)
		{
			if (From.IsNearlyZero() || To.IsNearlyZero()) return;
			A.SetCSRot(B, (FQuat::FindBetweenVectors(From, To) * A.GetCS(B).GetRotation()).GetNormalized());
		};

		// 1. Root & Pelvis offset/rotation
		const int MotionRoot = (R.RootBone >= 0 && A.IsValidBone(R.RootBone)) ? R.RootBone : R.PelvisBone;
		if (MotionRoot >= 0 && A.IsValidBone(MotionRoot))
		{
			if (!R.RootOffset.IsNearlyZero() || !R.RootRot.IsNearlyZero())
			{
				FTransform T = A.GetCS(MotionRoot);
				const FQuat QR = BodyEulerQuat(R, R.RootRot);
				T.SetRotation((QR * T.GetRotation()).GetNormalized());
				T.SetTranslation(T.GetTranslation() + R.RootOffset);
				A.SetCSTransform(MotionRoot, T);
			}
		}

		if (R.PelvisBone >= 0 && A.IsValidBone(R.PelvisBone))
		{
			if (!R.PelvisOffset.IsNearlyZero() || !R.PelvisRot.IsNearlyZero())
			{
				FTransform T = A.GetCS(R.PelvisBone);
				const FQuat QP = BodyEulerQuat(R, R.PelvisRot);
				T.SetRotation((QP * T.GetRotation()).GetNormalized());
				T.SetTranslation(T.GetTranslation() + R.PelvisOffset);
				A.SetCSTransform(R.PelvisBone, T);
			}
		}

		// 2. Spine (legacy Pitch/Yaw + split SpineLower / SpineUpper 3-axis FK)
		auto ApplyChainEuler = [&](const TArray<int>& Bones, const FRotator& Euler)
		{
			if (Bones.IsEmpty() || Euler.IsNearlyZero(1e-5f)) return;
			const double Scale = 1.0 / double(Bones.Num());
			const FQuat Step = BodyEulerQuat(R, Euler, Scale);
			for (int B : Bones)
			{
				if (A.IsValidBone(B))
				{
					A.SetCSRot(B, (Step * A.GetCS(B).GetRotation()).GetNormalized());
				}
			}
		};

		if (!FMath::IsNearlyZero(R.Pitch) || !FMath::IsNearlyZero(R.Yaw))
		{
			ApplyChainEuler(R.Spine, FRotator(R.Pitch, R.Yaw, 0.f));
		}
		ApplyChainEuler(R.SpineLower, R.SpineLowerRot);
		ApplyChainEuler(R.SpineUpper, R.SpineUpperRot);

		// 3. Neck & Head 3-axis FK (plus legacy HeadPitch/HeadYaw)
		ApplyChainEuler(R.NeckBones, R.NeckRot);
		if (!FMath::IsNearlyZero(R.HeadPitch) || !FMath::IsNearlyZero(R.HeadYaw))
		{
			ApplyChainEuler(R.Head, FRotator(R.HeadPitch, R.HeadYaw, 0.f));
		}
		if (R.HeadBone >= 0 && A.IsValidBone(R.HeadBone) && !R.HeadRot.IsNearlyZero(1e-5f))
		{
			A.SetCSRot(R.HeadBone, (BodyEulerQuat(R, R.HeadRot) * A.GetCS(R.HeadBone).GetRotation()).GetNormalized());
		}

		// 4. Arms (Clavicle FK + Shoulder FK/Swivel + 2-Bone IK + Wrist FK + Twist + Hero Helpers + 5 Fingers)
		for (int Side = 0; Side < 2; ++Side)
		{
			if (OnlyArmSide >= 0 && Side != OnlyArmSide) continue;
			EvaluateSingleArm(R, Side, A);
		}

		// 5. Legs (2-Bone IK + Knee Pole + Foot 3-axis Rotate + Leg Twists + Hero Leg Helpers)
		if (OnlyArmSide >= 0) return;
		for (int Side = 0; Side < 2; ++Side)
		{
			const auto& Leg = R.Leg[Side];
			if (!A.IsValidBone(Leg.Thigh) || !A.IsValidBone(Leg.Calf) || !A.IsValidBone(Leg.Foot)) continue;

			if (Leg.Enabled)
			{
				const FVector Root = P(Leg.Thigh), U = P(Leg.Calf) - Root, L = P(Leg.Foot) - P(Leg.Calf);
				const FVector Aim = Leg.Target - Root;
				const FVector D = Aim.GetSafeNormal(UE_SMALL_NUMBER, -FVector::UpVector);
				const double LenU = U.Size(), LenL = L.Size();
				if (LenU > 1e-4 && LenL > 1e-4)
				{
					const double Dist = FMath::Clamp(Aim.Size(), FMath::Abs(LenU - LenL) + 0.5, (LenU + LenL) * 0.998);
					const double Along = (LenU * LenU - LenL * LenL + Dist * Dist) / (2.0 * Dist);
					FVector Plane = FVector::VectorPlaneProject(Leg.Pole - Root, D).GetSafeNormal();
					if (Plane.IsNearlyZero())
					{
						Plane = FVector::VectorPlaneProject(R.Front, D).GetSafeNormal();
					}
					if (Plane.IsNearlyZero())
					{
						FVector Other;
						D.FindBestAxisVectors(Plane, Other);
					}
					const FVector Offset = D * Along + Plane * FMath::Sqrt(FMath::Max(0.0, LenU * LenU - Along * Along));
					RotateTowards(Leg.Thigh, U, Offset);
					RotateTowards(Leg.Calf, P(Leg.Foot) - P(Leg.Calf), D * Dist - Offset);
				}
			}

			if (!Leg.FootRot.IsNearlyZero(1e-5f))
			{
				A.SetCSRot(Leg.Foot, (BodyEulerQuat(R, Leg.FootRot) * A.GetCS(Leg.Foot).GetRotation()).GetNormalized());
			}

			if (Leg.Enabled || !Leg.FootRot.IsNearlyZero(1e-5f))
			{
				for (int K = 0; K < 2; ++K)
				{
					const int B = K ? Leg.Calf : Leg.Thigh;
					const int End = K ? Leg.Foot : Leg.Calf;
					const FVector Axis = (P(End) - P(B)).GetSafeNormal();
					if (Axis.IsNearlyZero() || Leg.Twist[K].IsEmpty()) continue;
					const FQuat Delta = A.GetLocalRot(End) * A.GetRefLocalRot(End).Inverse();
					FQuat Swing, Twist;
					const FVector LocalAxis = A.GetCS(B).GetRotation().UnrotateVector(Axis);
					Delta.ToSwingTwist(LocalAxis, Swing, Twist);
					const double Angle = FMath::UnwindRadians(double(Twist.GetAngle())) * ((Twist.GetRotationAxis() | LocalAxis) < 0 ? -1.0 : 1.0);
					const FQuat Solved = A.GetCS(End).GetRotation();
					TArray<FQuat, TInlineAllocator<8>> Before;
					for (int T : Leg.Twist[K]) Before.Add(A.IsValidBone(T) ? A.GetCS(T).GetRotation() : FQuat::Identity);
					const double SegLen = FMath::Max(1e-4, FVector::Dist(P(B), P(End)));
					for (int I = 0; I < Leg.Twist[K].Num(); ++I)
					{
						const int T = Leg.Twist[K][I];
						if (!A.IsValidBone(T)) continue;
						const double Fraction = FMath::Clamp(((P(T) - P(B)) | Axis) / SegLen, 0.0, 1.0);
						A.SetCSRot(T, (FQuat(Axis, Angle * Fraction) * Before[I]).GetNormalized());
					}
					A.SetCSRot(End, Solved);
				}

				if (!Leg.Helpers.IsEmpty())
				{
					const FTransform Upper = A.GetCS(Leg.Thigh), Lower = A.GetCS(Leg.Calf);
					const FQuat QU = Upper.GetRotation() * Leg.BindThigh.GetRotation().Inverse();
					const FQuat QL = Lower.GetRotation() * Leg.BindCalf.GetRotation().Inverse();
					for (const auto& H : Leg.Helpers)
					{
						if (!A.IsValidBone(H.Bone)) continue;
						const double BendWeight = FMath::SmoothStep(-0.22, 0.22, H.Along);
						const FQuat Q = FQuat::Slerp(QU, QL, BendWeight).GetNormalized();
						const FVector Location = Lower.GetLocation() + Q.RotateVector(H.Bind.GetLocation() - Leg.BindCalf.GetLocation());
						A.SetCSTransform(H.Bone, FTransform((Q * H.Bind.GetRotation()).GetNormalized(), Location, H.Bind.GetScale3D()));
					}
				}
			}
		}
	}

	// Standalone zero-alloc component-space evaluator for Phase 2/3 candidate constraint checks (O(1) invalidation!)
	struct FComponentSpaceAdapter
	{
		const FReferenceSkeleton* Ref = nullptr;
		TArray<FTransform> Local;
		TArray<FTransform> CachedCS;
		TArray<uint32> ValidGen;
		uint32 CurGen = 1;

		FComponentSpaceAdapter() = default;
		explicit FComponentSpaceAdapter(const FReferenceSkeleton& InRef) { Reset(InRef); }

		void Reset(const FReferenceSkeleton& InRef)
		{
			Ref = &InRef;
			const TArray<FTransform>& BasePose = InRef.GetRefBonePose();
			const int32 N = BasePose.Num();
			Local.SetNumUninitialized(N, EAllowShrinking::No);
			if (N > 0) FMemory::Memcpy(Local.GetData(), BasePose.GetData(), N * sizeof(FTransform));
			if (CachedCS.Num() != N)
			{
				CachedCS.SetNumUninitialized(N, EAllowShrinking::No);
				ValidGen.Init(0, N);
				CurGen = 1;
			}
			else
			{
				InvalidateAll();
			}
		}

		bool IsValidBone(int B) const { return Local.IsValidIndex(B); }

		FTransform GetCS(int B)
		{
			if (!Ref || !Local.IsValidIndex(B)) return FTransform::Identity;
			if (ValidGen[B] == CurGen) return CachedCS[B];
			const int Parent = Ref->GetParentIndex(B);
			CachedCS[B] = Parent >= 0 ? (Local[B] * GetCS(Parent)) : Local[B];
			ValidGen[B] = CurGen;
			return CachedCS[B];
		}

		void InvalidateAll()
		{
			if (++CurGen == 0)
			{
				FMemory::Memzero(ValidGen.GetData(), ValidGen.Num() * sizeof(uint32));
				CurGen = 1;
			}
		}

		void SetCSRot(int B, const FQuat& Q)
		{
			if (!Ref || !Local.IsValidIndex(B)) return;
			const int Parent = Ref->GetParentIndex(B);
			const FQuat ParentQ = Parent >= 0 ? GetCS(Parent).GetRotation() : FQuat::Identity;
			Local[B].SetRotation((ParentQ.Inverse() * Q).GetNormalized());
			InvalidateAll();
		}

		void SetCSTransform(int B, const FTransform& T)
		{
			if (!Ref || !Local.IsValidIndex(B)) return;
			const int Parent = Ref->GetParentIndex(B);
			Local[B] = Parent >= 0 ? T.GetRelativeTransform(GetCS(Parent)) : T;
			InvalidateAll();
		}

		void AddLocalRot(int B, const FQuat& Delta)
		{
			if (!Local.IsValidIndex(B)) return;
			Local[B].SetRotation((Local[B].GetRotation() * Delta).GetNormalized());
			InvalidateAll();
		}

		FQuat GetLocalRot(int B) const { return Local.IsValidIndex(B) ? Local[B].GetRotation() : FQuat::Identity; }
		FQuat GetRefLocalRot(int B) const { return (Ref && Ref->GetRefBonePose().IsValidIndex(B)) ? Ref->GetRefBonePose()[B].GetRotation() : FQuat::Identity; }

		void BuildAllCS(TArray<FTransform>& OutCS)
		{
			if (!Ref) return;
			const int32 N = Local.Num();
			OutCS.SetNumUninitialized(N, EAllowShrinking::No);
			for (int32 I = 0; I < N; ++I)
			{
				const int P = Ref->GetParentIndex(I);
				OutCS[I] = P >= 0 ? (Local[I] * OutCS[P]) : Local[I];
			}
		}
	};
}
