#pragma once
#include "CoreMinimal.h"
#include "SoftContactTypes.h"
#include "SoftContactBodyComponent.h"
#include "SoftContactColliderComponent.h"
#include "SoftContactShapeQuery.h"
#include "SoftContactHandProbes.h"
#include "SoftContactRigKinematics.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"

// Undeformed-baseline anti-penetration constraint engine:
// 1. External rigid colliders (Sphere / RoundedBox / Capsule): swept path check + multi-contact normal projection + tangential surface sliding + rotation bisection.
// 2. Self-contact Constrained IK & FK backoff: auto-extracted 64 hand/forearm surface probes + relative Jacobian projection + tangential sliding + FK/wrist-yield bisection.
namespace SoftConstraintSolver
{
	inline FSoftLimitResult ProjectExternalTransform(
		USoftContactBodyComponent* Body,
		const USoftContactColliderComponent* Source,
		const FTransform& MeshWorld,
		const FTransform& LastWorld,
		const FTransform& CandidateWorld,
		const FSoftLimitSettings& Limits,
		bool bPreferRotationBackoff = false)
	{
		FSoftLimitResult Out;
		Out.AcceptedWorld = CandidateWorld;
		if (!Body || !Source || !Limits.bLimitExternal)
		{
			Out.Reason = ESoftLimitReason::Free;
			return Out;
		}
		if (!Body->PrepareBaselineForCurrentPose(0))
		{
			Out.Reason = ESoftLimitReason::Unsupported;
			Out.StatusDetail = TEXT("基线未就绪");
			return Out;
		}

		auto EvalWorld = [&](const FTransform& W, TArray<FSoftSurfaceHit>& Hits, FSoftSurfaceHit& Deep, FSoftSurfaceHit& Bind) -> bool
		{
			FSoftContactColliderDesc DescCS;
			if (!USoftContactBodyComponent::BuildDescCS(Source, W, MeshWorld, DescCS)) return false;
			Body->QueryExternalOnBaseline(DescCS, Limits, Hits, Deep, Bind);
			return true;
		};

		// Swept continuous path check (prevents tunneling through thin forearms or torso on sudden 200mm drags!)
		const FVector P0 = LastWorld.GetLocation();
		const FVector P1 = CandidateWorld.GetLocation();
		const FQuat Q0 = LastWorld.GetRotation();
		const FQuat Q1 = CandidateWorld.GetRotation();
		const FVector Scale = CandidateWorld.GetScale3D();

		FSoftContactColliderDesc DescRef;
		SoftShapeQuery::FShapeMM ShapeRef;
		double BoundRadMM = 40.0;
		if (USoftContactBodyComponent::BuildDescCS(Source, CandidateWorld, MeshWorld, DescRef) &&
			SoftShapeQuery::FShapeMM::FromDescCS(DescRef, ShapeRef))
		{
			BoundRadMM = ShapeRef.BoundingRadius;
		}
		const double TransMM = FVector::Dist(P0, P1) * 10.0;
		const double RotAngle = double(Q0.AngularDistance(Q1));
		const double SweepMM = TransMM + BoundRadMM * RotAngle;
		const int32 SubSteps = FMath::Clamp(FMath::CeilToInt(SweepMM / 3.0), 1, 64);

		constexpr double MarginMM = 0.12;
		FTransform CurAccepted = LastWorld;
		bool bHitLimit = false;
		bool bRotBackedOff = false;
		TArray<FSoftSurfaceHit> Hits;
		FSoftSurfaceHit Deep, Bind;

		for (int32 Step = 1; Step <= SubSteps; ++Step)
		{
			const double Alpha = double(Step) / double(SubSteps);
			// Incremental proposal relative to last accepted (enables smooth tangential sliding across curved bodies!)
			const FVector StepDeltaP = (P1 - P0) / double(SubSteps);
			const FQuat StepQ = FQuat::Slerp(Q0, Q1, Alpha).GetNormalized();
			FTransform Proposed(StepQ, CurAccepted.GetLocation() + StepDeltaP, Scale);

			Hits.Reset();
			Deep = FSoftSurfaceHit{};
			Bind = FSoftSurfaceHit{};
			if (!EvalWorld(Proposed, Hits, Deep, Bind))
			{
				Out.Reason = ESoftLimitReason::Invalid;
				Out.AcceptedWorld = CurAccepted;
				return Out;
			}

			// Fast path: safe!
			if (Hits.IsEmpty() || Bind.ExcessMM <= 0.0)
			{
				CurAccepted = Proposed;
				Out.Deepest = Deep;
				Out.Binding = Bind;
				Out.bHasContact = !Hits.IsEmpty() && Deep.SignedDepthMM > 0.0;
				continue;
			}

			bHitLimit = true;

			// Pure rotation or corner dig-in: bisect rotation Slerp first so center stays locked!
			if (bPreferRotationBackoff && TransMM < 0.5 && RotAngle > 1e-4)
			{
				double Lo = 0.0, Hi = 1.0;
				const FQuat BaseQ = CurAccepted.GetRotation();
				FTransform BestT = CurAccepted;
				FSoftSurfaceHit BestDeep = Deep, BestBind = Bind;
				for (int32 BIter = 0; BIter < 8; ++BIter)
				{
					const double Mid = 0.5 * (Lo + Hi);
					FTransform TryT(FQuat::Slerp(BaseQ, StepQ, Mid).GetNormalized(), CurAccepted.GetLocation(), Scale);
					TArray<FSoftSurfaceHit> BHits;
					FSoftSurfaceHit BD, BB;
					EvalWorld(TryT, BHits, BD, BB);
					if (BHits.IsEmpty() || BB.ExcessMM <= 0.02)
					{
						Lo = Mid;
						BestT = TryT;
						BestDeep = BD;
						BestBind = BB;
					}
					else
					{
						Hi = Mid;
					}
				}
				CurAccepted = BestT;
				Out.Deepest = BestDeep;
				Out.Binding = BestBind;
				Out.bHasContact = BestDeep.SignedDepthMM > 0.0;
				bRotBackedOff = true;
				break;
			}

			// Multi-contact normal projection (2..4 iterations): removes ONLY inward violation, preserving tangential glide!
			FTransform Trial = Proposed;
			bool bConverged = false;
			for (int32 Iter = 0; Iter < 4; ++Iter)
			{
				++Out.Iterations;
				Hits.Reset();
				Deep = FSoftSurfaceHit{};
				Bind = FSoftSurfaceHit{};
				EvalWorld(Trial, Hits, Deep, Bind);
				if (Hits.IsEmpty() || Bind.ExcessMM <= 0.05)
				{
					bConverged = true;
					break;
				}
				// Sort violating hits by worst excess, keep up to 6 distinct normal directions
				Hits.Sort([](const FSoftSurfaceHit& A, const FSoftSurfaceHit& B) { return A.ExcessMM > B.ExcessMM; });
				TArray<FSoftSurfaceHit, TInlineAllocator<6>> ActiveConstraints;
				for (const auto& H : Hits)
				{
					if (H.ExcessMM <= 0.0) break;
					bool bDup = false;
					for (const auto& Exist : ActiveConstraints)
					{
						if ((Exist.SeparationDir | H.SeparationDir) > 0.94) { bDup = true; break; }
					}
					if (!bDup)
					{
						ActiveConstraints.Add(H);
						if (ActiveConstraints.Num() >= 6) break;
					}
				}
				FVector3d CorrMM = FVector3d::ZeroVector;
				for (const auto& C : ActiveConstraints)
				{
					const double Need = C.ExcessMM + MarginMM - (C.SeparationDir | CorrMM);
					if (Need > 0.0)
					{
						CorrMM += C.SeparationDir * Need;
					}
				}
				// Clamp single-pass jump so opposing walls never oscillate
				const double CorrLen = CorrMM.Size();
				if (CorrLen < 1e-4 || CorrLen > 40.0) break;
				const FVector CorrCS = SoftShapeQuery::ToUEDeltaCm(CorrMM);
				const FVector CorrWorld = MeshWorld.TransformVectorNoScale(CorrCS);
				Trial.AddToTranslation(CorrWorld);
			}

			// Re-verify final Trial (reject if still violating or jumped backwards through thin limb)
			Hits.Reset();
			Deep = FSoftSurfaceHit{};
			Bind = FSoftSurfaceHit{};
			EvalWorld(Trial, Hits, Deep, Bind);
			if (bConverged || Hits.IsEmpty() || Bind.ExcessMM <= 0.10)
			{
				CurAccepted = Trial;
				Out.Deepest = Deep;
				Out.Binding = Bind;
				Out.bHasContact = !Hits.IsEmpty() && Deep.SignedDepthMM > 0.0;
			}
			else
			{
				// Keep last proven safe prefix!
				break;
			}
		}

		Out.AcceptedWorld = CurAccepted;
		Out.Reason = bHitLimit ? ESoftLimitReason::Limited : ESoftLimitReason::Free;
		if (bHitLimit)
		{
			if (bRotBackedOff)
			{
				Out.StatusDetail = FString::Printf(TEXT("[已限位] 旋转已回退防穿模 (上限 %.1f mm)"), Out.Binding.AllowMM);
			}
			else
			{
				Out.StatusDetail = FString::Printf(TEXT("[已限位] 贴面滑移中 (扇区%d 上限 %.1f mm)"),
					FMath::Max(0, Out.Binding.Sector), Out.Binding.AllowMM);
			}
		}
		return Out;
	}

	struct FSoftProbeSkinScratch
	{
		SoftRigKinematics::FComponentSpaceAdapter Adapter;
		TArray<FMatrix44f> RefToLocal;
		TArray<FVector3d> ProbeMM;
		TArray<FVector3d> P0;
		TArray<FVector3d> P1;
		TArray<FSoftSurfaceHit> Hits;
	};

	inline FSoftProbeSkinScratch& GetProbeScratch()
	{
		static thread_local FSoftProbeSkinScratch Scratch;
		return Scratch;
	}

	// Ultra-fast candidate skinning of ONLY the <= 64 hand/forearm surface probes using ONLY ProbeSet.UsedBones (~25 bones)!
	inline void SkinProbesForPose(
		USkeletalMesh* Mesh,
		const FSoftContactLodData& Lod,
		const FSoftPose& Pose,
		const FSoftHandProbeSet& ProbeSet,
		TArray<FVector3d>& OutProbePosMM)
	{
		OutProbePosMM.SetNumUninitialized(ProbeSet.Probes.Num(), EAllowShrinking::No);
		if (!Mesh || ProbeSet.Probes.IsEmpty()) return;

		auto& Scratch = GetProbeScratch();
		const auto& Ref = Mesh->GetRefSkeleton();
		Scratch.Adapter.Reset(Ref);
		SoftRigKinematics::EvaluateFullBody(Pose, Scratch.Adapter, ProbeSet.Side);

		const TArray<FMatrix44f>& RefBasesInv = Mesh->GetRefBasesInvMatrix();
		const int32 NumBones = FMath::Min(Ref.GetRawBoneNum(), RefBasesInv.Num());
		if (Scratch.RefToLocal.Num() < NumBones)
		{
			Scratch.RefToLocal.SetNumUninitialized(NumBones, EAllowShrinking::No);
		}
		// Compute ONLY the ~25 bones actually influencing the 64 hand/forearm probes!
		for (int32 B : ProbeSet.UsedBones)
		{
			if (B >= 0 && B < NumBones)
			{
				Scratch.RefToLocal[B] = RefBasesInv[B] * FMatrix44f(Scratch.Adapter.GetCS(B).ToMatrixWithScale());
			}
		}

		for (int32 PIdx = 0; PIdx < ProbeSet.Probes.Num(); ++PIdx)
		{
			const FSoftSurfaceProbe& Pr = ProbeSet.Probes[PIdx];
			const int32 V = Pr.RepRenderVertex;
			const FVector3f RestP = Lod.RestPositions[V];
			FVector3f Sum = FVector3f::ZeroVector;
			for (int32 WIdx = Lod.WeightOffsets[Pr.SolverId]; WIdx < Lod.WeightOffsets[Pr.SolverId + 1]; ++WIdx)
			{
				const auto& W = Lod.Weights[WIdx];
				if (W.Bone >= 0 && W.Bone < NumBones)
				{
					Sum += FVector3f(Scratch.RefToLocal[W.Bone].TransformPosition(RestP)) * W.Weight;
				}
			}
			OutProbePosMM[PIdx] = SoftShapeQuery::ToSolverMM(FVector(Sum));
		}
	}

	// Evaluate all 64 surface probes for a candidate pose against the undeformed 14-sector BVH baseline.
	inline bool EvaluateProbeContacts(
		USoftContactBodyComponent* Body,
		USkeletalMesh* Mesh,
		const FSoftContactLodData& Lod,
		const FSoftPose& CandidatePose,
		const FSoftHandProbeSet& ProbeSet,
		const FSoftLimitSettings& Limits,
		TArray<FSoftSurfaceHit>& OutHits,
		FSoftSurfaceHit& OutDeepest,
		FSoftSurfaceHit& OutBinding)
	{
		OutHits.Reset();
		OutDeepest = FSoftSurfaceHit{};
		OutBinding = FSoftSurfaceHit{};
		auto& Scratch = GetProbeScratch();
		SkinProbesForPose(Mesh, Lod, CandidatePose, ProbeSet, Scratch.ProbeMM);
		double BestDepth = -1e18;
		double BestExcess = -1e18;
		for (int32 I = 0; I < ProbeSet.Probes.Num(); ++I)
		{
			const auto& Pr = ProbeSet.Probes[I];
			FSoftSurfaceHit Hit;
			if (Body->QueryProbeOnBaseline(Pr.SolverId, Scratch.ProbeMM[I], Pr.Sector, Pr.RestMM, Limits, Hit))
			{
				if (Hit.SignedDepthMM > 0.0 || Hit.ExcessMM > -0.5)
				{
					OutHits.Add(Hit);
				}
				if (Hit.SignedDepthMM > BestDepth) { BestDepth = Hit.SignedDepthMM; OutDeepest = Hit; }
				if (Hit.ExcessMM > BestExcess) { BestExcess = Hit.ExcessMM; OutBinding = Hit; }
			}
		}
		return !OutHits.IsEmpty();
	}

	// Self-contact Constrained IK (HandL / HandR translation with tangential surface sliding) + FK/Wrist/Finger bisection backoff!
	inline FSoftLimitResult ConstrainSelfPose(
		USoftContactBodyComponent* Body,
		USkeletalMesh* Mesh,
		const FSoftContactLodData& Lod,
		const FSoftHandProbeSet& ProbeSet,
		const FSoftPose& LastPose,
		const FSoftPose& CandidatePose,
		int32 Side,
		bool bIsHandIKTranslation,
		const FSoftLimitSettings& Limits,
		FSoftPose& OutAcceptedPose)
	{
		FSoftLimitResult Out;
		OutAcceptedPose = CandidatePose;
		if (!Body || !Mesh || !ProbeSet.bValid || !Limits.bLimitSelf)
		{
			Out.Reason = ESoftLimitReason::Free;
			return Out;
		}
		if (!Body->PrepareBaselineForCurrentPose(0))
		{
			Out.Reason = ESoftLimitReason::Unsupported;
			return Out;
		}

		auto& Scratch = GetProbeScratch();
		auto& Hits = Scratch.Hits;
		FSoftSurfaceHit Deep, Bind;

		// Estimate maximum probe travel for swept sub-stepping (prevents sudden 200mm hand jump tunneling!)
		if (bIsHandIKTranslation)
		{
			// For pure Hand IK translation, target travel in mm is a tight upper bound on probe travel (saves 2 skin passes!)
			const double TargetTravelMM = FVector::Dist(LastPose.Arm[Side].Target, CandidatePose.Arm[Side].Target) * 10.0;
			const int32 SubSteps = FMath::Clamp(FMath::CeilToInt(TargetTravelMM / 3.5), 1, 48);
			constexpr double MarginMM = 0.08;
			FSoftPose CurAccepted = LastPose;
			bool bHitLimit = false;
			const FVector StepDeltaCS = (CandidatePose.Arm[Side].Target - LastPose.Arm[Side].Target) / double(SubSteps);
			const FVector3d StepDeltaMM = SoftShapeQuery::ToSolverMM(StepDeltaCS);

			for (int32 Step = 1; Step <= SubSteps; ++Step)
			{
				FSoftPose Proposed = CurAccepted;
				Proposed.Arm[Side].Enabled = true;
				Proposed.Arm[Side].Target += StepDeltaCS;

				EvaluateProbeContacts(Body, Mesh, Lod, Proposed, ProbeSet, Limits, Hits, Deep, Bind);
				if (Hits.IsEmpty() || Bind.ExcessMM <= 0.0)
				{
					CurAccepted = Proposed;
					Out.Deepest = Deep;
					Out.Binding = Bind;
					Out.bHasContact = !Hits.IsEmpty() && Deep.SignedDepthMM > 0.0;
					continue;
				}

				bHitLimit = true;
				// Tangent-first decomposition on curved surfaces: strip ONLY the excess inward component into the binding normal
				// so dragging sideways while pushing into a curved belly NEVER gets kicked downhill!
				FSoftPose Trial = Proposed;
				const FVector3d BindN = Bind.Outward.GetSafeNormal();
				const double StepInward = -(StepDeltaMM | BindN);
				if (StepInward > 0.1)
				{
					// Keep only enough inward travel to sit cleanly at the limit, preserving 100% of tangential glide
					const double TrimInward = FMath::Min(StepInward, Bind.ExcessMM + MarginMM);
					Trial.Arm[Side].Target += SoftShapeQuery::ToUEDeltaCm(BindN * TrimInward);
				}

				bool bOk = false;
				// Up to 6 constrained IK normal projection passes (fast ~0.015 ms/pass!)
				for (int32 Iter = 0; Iter < 6; ++Iter)
				{
					++Out.Iterations;
					EvaluateProbeContacts(Body, Mesh, Lod, Trial, ProbeSet, Limits, Hits, Deep, Bind);
					if (Hits.IsEmpty() || Bind.ExcessMM <= 0.05)
					{
						bOk = true;
						break;
					}
					Hits.Sort([](const FSoftSurfaceHit& A, const FSoftSurfaceHit& B) { return A.ExcessMM > B.ExcessMM; });
					TArray<FSoftSurfaceHit, TInlineAllocator<6>> ActiveC;
					for (const auto& H : Hits)
					{
						if (H.ExcessMM <= 0.0) break;
						bool bDup = false;
						for (const auto& E : ActiveC)
						{
							if ((E.Outward | H.Outward) > 0.94) { bDup = true; break; }
						}
						if (!bDup)
						{
							ActiveC.Add(H);
							if (ActiveC.Num() >= 6) break;
						}
					}
					FVector3d CorrMM = FVector3d::ZeroVector;
					for (const auto& C : ActiveC)
					{
						const double R = C.ExcessMM + MarginMM - (C.Outward | CorrMM);
						if (R > 0.0)
						{
							CorrMM += C.Outward * R;
						}
					}
					const double CorrLen = CorrMM.Size();
					if (CorrLen < 1e-4 || CorrLen > 35.0) break;
					Trial.Arm[Side].Target += SoftShapeQuery::ToUEDeltaCm(CorrMM);
				}
				if (!bOk)
				{
					EvaluateProbeContacts(Body, Mesh, Lod, Trial, ProbeSet, Limits, Hits, Deep, Bind);
				}
				if (bOk || Hits.IsEmpty() || Bind.ExcessMM <= 0.14)
				{
					CurAccepted = Trial;
					Out.Deepest = Deep;
					Out.Binding = Bind;
					Out.bHasContact = !Hits.IsEmpty() && Deep.SignedDepthMM > 0.0;
				}
				else
				{
					// Bisect between CurAccepted and Trial so curved contacts never stall abruptly
					double Lo = 0.0, Hi = 1.0;
					FSoftPose BestT = CurAccepted;
					FSoftSurfaceHit BestD = Out.Deepest, BestB = Out.Binding;
					for (int32 BIter = 0; BIter < 5; ++BIter)
					{
						const double Mid = 0.5 * (Lo + Hi);
						FSoftPose MidP = CurAccepted;
						MidP.Arm[Side].Enabled = true;
						MidP.Arm[Side].Target = FMath::Lerp(CurAccepted.Arm[Side].Target, Trial.Arm[Side].Target, Mid);
						EvaluateProbeContacts(Body, Mesh, Lod, MidP, ProbeSet, Limits, Hits, Deep, Bind);
						if (Hits.IsEmpty() || Bind.ExcessMM <= 0.10)
						{
							Lo = Mid;
							BestT = MidP;
							BestD = Deep;
							BestB = Bind;
						}
						else
						{
							Hi = Mid;
						}
					}
					CurAccepted = BestT;
					Out.Deepest = BestD;
					Out.Binding = BestB;
					Out.bHasContact = BestD.SignedDepthMM > 0.0;
					break;
				}
			}
			OutAcceptedPose = CurAccepted;
			Out.Reason = bHitLimit ? ESoftLimitReason::Limited : ESoftLimitReason::Free;
			if (bHitLimit)
			{
				Out.StatusDetail = FString::Printf(TEXT("[已限位] 手部贴面滑移 (扇区%d 上限 %.1f mm)"),
					FMath::Max(0, Out.Binding.Sector), Out.Binding.AllowMM);
			}
			return Out;
		}

		SkinProbesForPose(Mesh, Lod, LastPose, ProbeSet, Scratch.P0);
		SkinProbesForPose(Mesh, Lod, CandidatePose, ProbeSet, Scratch.P1);
		double MaxTravelMM = 0.0;
		for (int32 I = 0; I < Scratch.P0.Num(); ++I)
		{
			MaxTravelMM = FMath::Max(MaxTravelMM, FVector3d::Dist(Scratch.P0[I], Scratch.P1[I]));
		}
		const int32 SubSteps = FMath::Clamp(FMath::CeilToInt(MaxTravelMM / 3.5), 1, 48);

		auto LerpPose = [&](const FSoftPose& A, const FSoftPose& B, double T) -> FSoftPose
		{
			FSoftPose M = A;
			M.RootOffset = FMath::Lerp(A.RootOffset, B.RootOffset, T);
			M.PelvisOffset = FMath::Lerp(A.PelvisOffset, B.PelvisOffset, T);
			M.RootRot = FQuat::Slerp(A.RootRot.Quaternion(), B.RootRot.Quaternion(), T).Rotator();
			M.PelvisRot = FQuat::Slerp(A.PelvisRot.Quaternion(), B.PelvisRot.Quaternion(), T).Rotator();
			M.SpineLowerRot = FQuat::Slerp(A.SpineLowerRot.Quaternion(), B.SpineLowerRot.Quaternion(), T).Rotator();
			M.SpineUpperRot = FQuat::Slerp(A.SpineUpperRot.Quaternion(), B.SpineUpperRot.Quaternion(), T).Rotator();
			M.NeckRot = FQuat::Slerp(A.NeckRot.Quaternion(), B.NeckRot.Quaternion(), T).Rotator();
			M.HeadRot = FQuat::Slerp(A.HeadRot.Quaternion(), B.HeadRot.Quaternion(), T).Rotator();
			M.Pitch = FMath::Lerp(A.Pitch, B.Pitch, float(T));
			M.Yaw = FMath::Lerp(A.Yaw, B.Yaw, float(T));
			for (int S = 0; S < 2; ++S)
			{
				M.Arm[S].Enabled = B.Arm[S].Enabled;
				M.Arm[S].Absolute = B.Arm[S].Absolute;
				M.Arm[S].Target = FMath::Lerp(A.Arm[S].Target, B.Arm[S].Target, T);
				M.Arm[S].Pole = FMath::Lerp(A.Arm[S].Pole, B.Arm[S].Pole, T);
				M.Arm[S].Rotation = FQuat::Slerp(A.Arm[S].Rotation, B.Arm[S].Rotation, T).GetNormalized();
				M.Arm[S].ClavRot = FQuat::Slerp(A.Arm[S].ClavRot.Quaternion(), B.Arm[S].ClavRot.Quaternion(), T).Rotator();
				M.Arm[S].ShoulderRot = FQuat::Slerp(A.Arm[S].ShoulderRot.Quaternion(), B.Arm[S].ShoulderRot.Quaternion(), T).Rotator();
				for (int F = 0; F < 5; ++F) for (int J = 0; J < 3; ++J)
					M.Arm[S].DigitRot[F][J] = FQuat::Slerp(A.Arm[S].DigitRot[F][J].Quaternion(), B.Arm[S].DigitRot[F][J].Quaternion(), T).Rotator();
				for (int K = 0; K < 8; ++K) M.Arm[S].FK[K] = FMath::Lerp(A.Arm[S].FK[K], B.Arm[S].FK[K], float(T));

				M.Leg[S].Enabled = B.Leg[S].Enabled;
				M.Leg[S].Target = FMath::Lerp(A.Leg[S].Target, B.Leg[S].Target, T);
				M.Leg[S].Pole = FMath::Lerp(A.Leg[S].Pole, B.Leg[S].Pole, T);
				M.Leg[S].FootRot = FQuat::Slerp(A.Leg[S].FootRot.Quaternion(), B.Leg[S].FootRot.Quaternion(), T).Rotator();
			}
			return M;
		};

		constexpr double MarginMM = 0.12;
		FSoftPose CurAccepted = LastPose;
		bool bHitLimit = false;
		{
			// FK / Wrist Rotation / Finger Curl / Spine / Pole: swept check + optional 3 mm wrist yield + 8-step bisection!
			double SafeAlpha = 0.0;
			bool bBlocked = false;
			for (int32 Step = 1; Step <= SubSteps; ++Step)
			{
				const double Alpha = double(Step) / double(SubSteps);
				FSoftPose TryPose = LerpPose(LastPose, CandidatePose, Alpha);
				EvaluateProbeContacts(Body, Mesh, Lod, TryPose, ProbeSet, Limits, Hits, Deep, Bind);
				if (Hits.IsEmpty() || Bind.ExcessMM <= 0.05)
				{
					SafeAlpha = Alpha;
					CurAccepted = TryPose;
					Out.Deepest = Deep;
					Out.Binding = Bind;
					Out.bHasContact = !Hits.IsEmpty() && Deep.SignedDepthMM > 0.0;
				}
				else
				{
					bBlocked = true;
					bHitLimit = true;
					// Optional 3 mm wrist yield along outward normal before backing off FK/finger angle!
					if (Limits.bAllowWristYield && CandidatePose.Arm[Side].Enabled && Bind.ExcessMM <= 3.0)
					{
						FSoftPose YieldPose = TryPose;
						YieldPose.Arm[Side].Target += SoftShapeQuery::ToUEDeltaCm(Bind.Outward * (Bind.ExcessMM + MarginMM));
						TArray<FSoftSurfaceHit> YHits;
						FSoftSurfaceHit YD, YB;
						EvaluateProbeContacts(Body, Mesh, Lod, YieldPose, ProbeSet, Limits, YHits, YD, YB);
						if (YHits.IsEmpty() || YB.ExcessMM <= 0.10)
						{
							CurAccepted = YieldPose;
							Out.Deepest = YD;
							Out.Binding = YB;
							Out.bHasContact = !YHits.IsEmpty() && YD.SignedDepthMM > 0.0;
							Out.StatusDetail = TEXT("[已限位] 腕部微让位防穿模");
							bBlocked = false;
							continue;
						}
					}
					// Bisect between last safe SafeAlpha and blocked Alpha (8 steps)
					double Lo = SafeAlpha, Hi = Alpha;
					for (int32 BIter = 0; BIter < 8; ++BIter)
					{
						const double Mid = 0.5 * (Lo + Hi);
						FSoftPose MidPose = LerpPose(LastPose, CandidatePose, Mid);
						TArray<FSoftSurfaceHit> BHits;
						FSoftSurfaceHit BD, BB;
						EvaluateProbeContacts(Body, Mesh, Lod, MidPose, ProbeSet, Limits, BHits, BD, BB);
						if (BHits.IsEmpty() || BB.ExcessMM <= 0.05)
						{
							Lo = Mid;
							CurAccepted = MidPose;
							Out.Deepest = BD;
							Out.Binding = BB;
							Out.bHasContact = !BHits.IsEmpty() && BD.SignedDepthMM > 0.0;
						}
						else
						{
							Hi = Mid;
						}
					}
					break;
				}
			}
			(void)bBlocked;
			OutAcceptedPose = CurAccepted;
		}

		Out.Reason = bHitLimit ? ESoftLimitReason::Limited : ESoftLimitReason::Free;
		if (bHitLimit && Out.StatusDetail.IsEmpty())
		{
			Out.StatusDetail = bIsHandIKTranslation
				? FString::Printf(TEXT("[已限位] 手部贴面滑移 (扇区%d 上限 %.1f mm)"), FMath::Max(0, Out.Binding.Sector), Out.Binding.AllowMM)
				: FString::Printf(TEXT("[已限位] 旋转/手势已回退防穿模 (上限 %.1f mm)"), Out.Binding.AllowMM);
		}
		return Out;
	}
}
