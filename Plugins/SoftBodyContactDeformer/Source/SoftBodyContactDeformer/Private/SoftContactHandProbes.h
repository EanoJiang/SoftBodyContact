#pragma once
#include "CoreMinimal.h"
#include "SoftContactTypes.h"
#include "SoftContactPoseAnimInstance.h"
#include "Engine/SkeletalMesh.h"

struct FSoftSurfaceProbe
{
	int32 SolverId = INDEX_NONE;
	int32 RepRenderVertex = INDEX_NONE;
	int32 Sector = INDEX_NONE;
	int32 Digit = -1; // 0..4 finger, -1 palm/dorsum, -2 forearm/elbow
	FVector3d RestMM = FVector3d::ZeroVector;
};

struct FSoftHandProbeSet
{
	int32 Side = 0; // 0 = Left, 1 = Right
	TArray<FSoftSurfaceProbe> Probes; // Up to 64 surface extreme probes (40 fingers + 12 palm/web + 12 forearm/elbow)
	TArray<int32> UsedBones; // Minimal unique bone subset referenced by these probes (typically 20..40 bones instead of 643!)
	bool bValid = false;

	static bool Build(const FSoftContactLodData& Lod, USkeletalMesh* Mesh, const FSoftPose& Rig, int32 InSide, FSoftHandProbeSet& Out)
	{
		Out = FSoftHandProbeSet{};
		Out.Side = InSide;
		if (!Mesh || !Rig.Valid || Lod.SolverToRepRenderVertex.IsEmpty()) return false;

		const auto& Ref = Mesh->GetRefSkeleton();
		TArray<FTransform> RefCS = Ref.GetRefBonePose();
		for (int32 I = 1; I < RefCS.Num(); ++I)
		{
			const int32 P = Ref.GetParentIndex(I);
			if (RefCS.IsValidIndex(P)) RefCS[I] *= RefCS[P];
		}
		auto BonePos = [&](int32 B) -> FVector { return RefCS.IsValidIndex(B) ? RefCS[B].GetLocation() : FVector::ZeroVector; };

		const auto& Arm = Rig.Arm[InSide];
		if (Arm.Hand < 0 || Arm.Lower < 0 || Arm.Upper < 0) return false;

		const int32 HandSector = InSide ? 10 : 4;
		const int32 ForearmSector = InSide ? 9 : 3;

		const FVector HandP = BonePos(Arm.Hand);
		const FVector ElbowP = BonePos(Arm.Lower);
		const FVector MidBase = BonePos(Arm.Digit[2][0]);
		const FVector IdxBase = BonePos(Arm.Digit[1][0]);
		const FVector PnkBase = BonePos(Arm.Digit[4][0]);
		const FVector ThbBase = BonePos(Arm.Digit[0][0]);

		const FVector HandLong = (MidBase - HandP).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		const FVector PalmN = Arm.Palm.GetSafeNormal(UE_SMALL_NUMBER, FVector::DownVector);
		const FVector HandLat = FVector::CrossProduct(PalmN, HandLong).GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
		const double HandScale = FMath::Max(4.0, FVector::Dist(HandP, MidBase));

		TSet<int32> UsedSolverIds;
		auto TryPickBest = [&](int32 RequiredSector, const FVector& Anchor, const FVector& Dir, double MaxRadius, double RadialPenalty, int32 DigitTag)
		{
			const FVector UnitDir = Dir.GetSafeNormal();
			if (UnitDir.IsNearlyZero()) return;
			int32 BestId = INDEX_NONE;
			double BestScore = -1e18;
			const int32 NumSolver = Lod.SolverToRepRenderVertex.Num();
			for (int32 I = 0; I < NumSolver; ++I)
			{
				const int32 V = Lod.SolverToRepRenderVertex[I];
				if (V < 0 || !Lod.VertexSector.IsValidIndex(V)) continue;
				if (int32(Lod.VertexSector[V]) != RequiredSector) continue;
				if (UsedSolverIds.Contains(I)) continue;
				const FVector P(Lod.RestPositions[V]);
				const FVector Rel = P - Anchor;
				const double Dist = Rel.Size();
				if (Dist > MaxRadius) continue;
				const double Along = Rel | UnitDir;
				const double RadialSq = FVector::VectorPlaneProject(Rel, UnitDir).SizeSquared();
				const double Score = Along - RadialPenalty * RadialSq;
				if (Score > BestScore)
				{
					BestScore = Score;
					BestId = I;
				}
			}
			if (BestId != INDEX_NONE)
			{
				UsedSolverIds.Add(BestId);
				const int32 V = Lod.SolverToRepRenderVertex[BestId];
				FSoftSurfaceProbe Probe;
				Probe.SolverId = BestId;
				Probe.RepRenderVertex = V;
				Probe.Sector = RequiredSector;
				Probe.Digit = DigitTag;
				Probe.RestMM = FVector3d(Lod.BindMM[3 * BestId], Lod.BindMM[3 * BestId + 1], Lod.BindMM[3 * BestId + 2]);
				Out.Probes.Add(Probe);
			}
		};

		// 1. 5 Fingers x 8 extreme surface probes = 40 probes
		for (int32 F = 0; F < 5; ++F)
		{
			const FVector J0 = BonePos(Arm.Digit[F][0]);
			const FVector J1 = BonePos(Arm.Digit[F][1]);
			const FVector J2 = BonePos(Arm.Digit[F][2]);
			const FVector SegDistal = (J2 - J1).GetSafeNormal(UE_SMALL_NUMBER, HandLong);
			const FVector SegMid = (J1 - J0).GetSafeNormal(UE_SMALL_NUMBER, HandLong);
			const double SegLen = FMath::Max(1.2, FVector::Dist(J1, J2));
			const FVector TipEst = J2 + SegDistal * (SegLen * 0.85);
			const FVector FingerIn = (F == 0) ? ((MidBase - ThbBase).GetSafeNormal() + PalmN * 1.2).GetSafeNormal() : PalmN;
			const FVector FingerSide = FVector::CrossProduct(SegDistal, FingerIn).GetSafeNormal(UE_SMALL_NUMBER, HandLat);
			const double LocalRad = FMath::Max(2.6, SegLen * 2.2);

			// Tip farthest, distal pad, distal back, distal radial/ulnar sides, middle pad/back, proximal back
			TryPickBest(HandSector, TipEst, SegDistal, LocalRad, 0.55, F);
			TryPickBest(HandSector, FMath::Lerp(J2, TipEst, 0.5), FingerIn, LocalRad, 0.45, F);
			TryPickBest(HandSector, FMath::Lerp(J2, TipEst, 0.5), -FingerIn, LocalRad, 0.45, F);
			TryPickBest(HandSector, FMath::Lerp(J2, TipEst, 0.4), FingerSide, LocalRad, 0.50, F);
			TryPickBest(HandSector, FMath::Lerp(J2, TipEst, 0.4), -FingerSide, LocalRad, 0.50, F);
			TryPickBest(HandSector, FMath::Lerp(J1, J2, 0.5), FingerIn, LocalRad, 0.45, F);
			TryPickBest(HandSector, FMath::Lerp(J1, J2, 0.5), -FingerIn, LocalRad, 0.45, F);
			TryPickBest(HandSector, FMath::Lerp(J0, J1, 0.5), -FingerIn, LocalRad * 1.15, 0.35, F);
		}

		// 2. 12 Palm / Web / Dorsum probes
		const FVector PalmCenter = FMath::Lerp(HandP, MidBase, 0.52);
		const FVector WebCenter = FMath::Lerp(ThbBase, IdxBase, 0.52);
		const double PalmRad = HandScale * 0.65;
		TryPickBest(HandSector, PalmCenter, PalmN, PalmRad, 0.25, -1);
		TryPickBest(HandSector, FMath::Lerp(HandP, IdxBase, 0.55), PalmN + HandLat * 0.4, PalmRad, 0.30, -1);
		TryPickBest(HandSector, FMath::Lerp(HandP, PnkBase, 0.55), PalmN - HandLat * 0.4, PalmRad, 0.30, -1);
		TryPickBest(HandSector, FMath::Lerp(HandP, PalmCenter, 0.35), PalmN - HandLong * 0.35, PalmRad, 0.30, -1);
		TryPickBest(HandSector, HandP + HandLat * (HandScale * 0.28), PalmN - HandLong * 0.3, PalmRad, 0.30, -1);
		TryPickBest(HandSector, WebCenter, HandLong + PalmN * 0.5, PalmRad * 0.85, 0.35, -1);
		TryPickBest(HandSector, WebCenter, HandLong - PalmN * 0.5, PalmRad * 0.85, 0.35, -1);
		TryPickBest(HandSector, IdxBase, PalmN, PalmRad * 0.75, 0.35, -1);
		TryPickBest(HandSector, PnkBase, PalmN, PalmRad * 0.75, 0.35, -1);
		TryPickBest(HandSector, PalmCenter, -PalmN, PalmRad, 0.25, -1);
		TryPickBest(HandSector, FMath::Lerp(HandP, IdxBase, 0.65), -PalmN + HandLat * 0.5, PalmRad, 0.30, -1);
		TryPickBest(HandSector, FMath::Lerp(HandP, PnkBase, 0.65), -PalmN - HandLat * 0.5, PalmRad, 0.30, -1);

		// 3. 12 Forearm & Elbow ring probes (3 axial rings x 4 cardinal directions)
		const FVector ArmAxis = (HandP - ElbowP).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		FVector RingU, RingV;
		ArmAxis.FindBestAxisVectors(RingU, RingV);
		const double ForearmRad = 8.5;
		for (double Frac : {0.10, 0.48, 0.84})
		{
			const FVector RingCenter = FMath::Lerp(ElbowP, HandP, Frac);
			TryPickBest(ForearmSector, RingCenter, RingU, ForearmRad, 0.25, -2);
			TryPickBest(ForearmSector, RingCenter, -RingU, ForearmRad, 0.25, -2);
			TryPickBest(ForearmSector, RingCenter, RingV, ForearmRad, 0.25, -2);
			TryPickBest(ForearmSector, RingCenter, -RingV, ForearmRad, 0.25, -2);
		}

		// Collect minimal unique bone set needed to skin ONLY these <=64 probes (20x faster than skinning 643 bones!)
		TSet<int32> BoneSet;
		for (const auto& Pr : Out.Probes)
		{
			for (int32 WIdx = Lod.WeightOffsets[Pr.SolverId]; WIdx < Lod.WeightOffsets[Pr.SolverId + 1]; ++WIdx)
			{
				BoneSet.Add(Lod.Weights[WIdx].Bone);
			}
		}
		Out.UsedBones = BoneSet.Array();
		Out.UsedBones.Sort();

		Out.bValid = Out.Probes.Num() >= 16;
		return Out.bValid;
	}
};
