#include "SoftContactDemoStage.h"
#include "SoftContactStageUIState.h"
#include "SoftContactConstraintSolver.h"
#include "SoftContactBodyComponent.h"
#include "SoftContactColliderComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "UnrealClient.h"
#include "Animation/MeshDeformerInstance.h"
#include "Animation/MeshDeformerGeometryReadback.h"

namespace
{
	double Percentile(TArray<double>& Samples, double P)
	{
		if (Samples.IsEmpty()) return 0.0;
		Samples.Sort();
		const int32 Idx = FMath::Clamp(FMath::FloorToInt(P * double(Samples.Num() - 1)), 0, Samples.Num() - 1);
		return Samples[Idx];
	}
}

void ASoftContactDemoStage::RequestWave8GpuCheck()
{
#if WITH_EDITOR
	bWave8GpuPending = true;
	Wave8GpuPositions.Reset();
	auto Req = MakeUnique<FMeshDeformerGeometryReadbackRequest>();
	Req->VertexDataArraysCallback_AnyThread = [Weak = TWeakObjectPtr<ASoftContactDemoStage>(this)](const FMeshDeformerGeometryReadbackVertexDataArrays& Arrays)
	{
		AsyncTask(ENamedThreads::GameThread, [Weak, P = Arrays.Positions]() mutable
		{
			if (auto* Stage = Weak.Get())
			{
				Stage->Wave8GpuPositions = MoveTemp(P);
				Stage->bWave8GpuPending = false;
			}
		});
	};
	auto* Inst = Hero ? Hero->GetMeshDeformerInstance() : nullptr;
	if (!Inst || !Inst->RequestReadbackDeformerGeometry(MoveTemp(Req)))
	{
		bWave8GpuPending = false;
		UE_LOG(LogTemp, Error, TEXT("SoftWave8P2 GPU readback rejected"));
	}
#endif
}

void ASoftContactDemoStage::TickWave8Phase2QA()
{
	if (!UIState || !Hero || !Body) return;
	if (bWave8GpuPending) return;
	if (FScreenshotRequest::IsScreenshotRequested()) return;

	const FString OutBase = Wave8OutputDir.IsEmpty()
		? FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/Wave8P2"))
		: Wave8OutputDir;
	IFileManager::Get().MakeDirectory(*OutBase, true);
	const FString Tag = Meta ? TEXT("MH") : TEXT("Hero");

	// Quick visual verification case for Two-Hand Under-Chest Palm Cupping ("双手托胸")
	if (Wave8Case == TEXT("ChestCup"))
	{
		if (Wave8ShotIdx == 0)
		{
			Body->SolverSettings.bEnableContact = true;
			Body->SolverSettings.SolverMode = ESoftContactSolverMode::MeshToMesh;
			RigAction(15);
			Handles = false;
			bHasSelection = false;
			RefreshRig();
			Body->ForceSyncFrameSnapshot();
			UE_LOG(LogTemp, Display, TEXT("SoftChestCup %s BothHands PeakMM=%.3f SelfPairs=%d SolveMs=%.3f"),
				*Tag, Body->LastPeakDeltaMM, Body->LastSelfContactPairs, Body->LastSolveMs);
			Wave8ShotIdx = 1;
			Wave8Wait = 4;
			return;
		}
		if (Wave8ShotIdx == 1)
		{
			const FString File0 = OutBase / FString::Printf(TEXT("ChestCup_%s_00_BothHands.png"), *Tag);
			FScreenshotRequest::RequestScreenshot(File0, true, false, false, FIntRect(), true);
			Wave8ShotIdx = 2;
			Wave8Wait = 6;
			return;
		}
		if (Wave8ShotIdx == 2)
		{
			// Hide both arms (U) to reveal unobstructed full-palm soft-tissue compression on chest!
			Command(EKeys::U);
			Body->ForceSyncFrameSnapshot();
			Wave8ShotIdx = 3;
			Wave8Wait = 4;
			return;
		}
		if (Wave8ShotIdx == 3)
		{
			const FString File1 = OutBase / FString::Printf(TEXT("ChestCup_%s_01_HideArmsImprint.png"), *Tag);
			FScreenshotRequest::RequestScreenshot(File1, true, false, false, FIntRect(), true);
			Wave8ShotIdx = 4;
			Wave8Wait = 6;
			return;
		}
		if (Wave8ShotIdx == 4)
		{
			// Quad Wireframe (G) over the palm imprint
			Command(EKeys::G);
			Body->ForceSyncFrameSnapshot();
			Wave8ShotIdx = 5;
			Wave8Wait = 4;
			return;
		}
		if (Wave8ShotIdx == 5)
		{
			const FString File2 = OutBase / FString::Printf(TEXT("ChestCup_%s_02_QuadWireImprint.png"), *Tag);
			FScreenshotRequest::RequestScreenshot(File2, true, false, false, FIntRect(), true);
			Wave8ShotIdx = 6;
			Wave8Wait = 6;
			return;
		}
		FPlatformMisc::RequestExitWithStatus(false, 0);
		return;
	}

	// Step 0: Run complete Phase 2 & Phase 3 mathematical + anti-penetration + sliding + performance benchmark suite
	if (Wave8ShotIdx == 0)
	{
		bool bAllPass = true;
		LimitSettings.bLimitExternal = true;
		LimitSettings.bLimitSelf = true;
		LimitSettings.bStrictSurface = true;
		LimitSettings.bAllowWristYield = true;
		LimitSettings.ExternalMaxMM = 18.f;
		LimitSettings.ExternalSafeRatio = 0.85f;
		LimitSettings.SelfMaxMM = 18.f;
		LimitSettings.SelfSafeRatio = 0.75f;
		Body->bStrictSurfaceValidation = true;
		Body->SolverSettings.bEnableContact = true;
		Body->SolverSettings.SolverMode = ESoftContactSolverMode::MeshToMesh;

		// --- TEST A: External Sphere 200 mm sudden slam into belly ---
		Mode = 1; Active = 0; RigFocus = false; View = 0; Handles = true; Panel = true; bPurePreview = false;
		SetGizmoMode(ESoftGizmoMode::Translate);
		Configure(-1);
		Tools[0]->SetWorldLocation(Surface[0] + Front * 8.0); // safely outside (+80 mm)
		Body->PrepareBaselineForCurrentPose(0);
		ApplyToolDeltaWorld(0, -Front * 20.0); // 200 mm sudden slam straight through torso!
		const bool bExtSlamLimited = (LastLimitResult.Reason == ESoftLimitReason::Limited) &&
			(LastLimitResult.Binding.SignedDepthMM <= double(LimitSettings.ExternalMaxMM) + 0.25) &&
			(LastLimitResult.Binding.SignedDepthMM >= 5.0) &&
			(LastLimitResult.Binding.ExcessMM <= 0.20);
		Body->ForceSyncFrameSnapshot();
		const double ExtStrictResidual = Body->LastResidualMM;
		bAllPass &= bExtSlamLimited && (ExtStrictResidual <= 0.35);
		UE_LOG(LogTemp, Display, TEXT("SoftWave8P2_TestA %s SphereSlam200mm Limited=%d DepthMM=%.3f AllowMM=%.3f ExcessMM=%.3f StrictResMM=%.4f PASS=%d"),
			*Tag, int(LastLimitResult.Reason == ESoftLimitReason::Limited),
			LastLimitResult.Binding.SignedDepthMM, LastLimitResult.Binding.AllowMM,
			LastLimitResult.Binding.ExcessMM, ExtStrictResidual, int(bExtSlamLimited));

		// Wait 3 frames so the GPU Deformer Graph renders the freshly synced PreSolvedDeltas BEFORE readback & screenshot!
		Center = Surface[0] + FVector(0, 0, 2);
		Orbit = Front.Rotation(); Orbit.Yaw += 28.0; Orbit.Pitch += 6.0;
		Distance = 88.f;
		FollowCamera();
		Wave8ShotIdx = 10;
		Wave8Wait = 3;
		return;
	}

	// Step 0.5: Now that GPU Deformer has rendered the synced snapshot, take Shot 00 and queue GPU readback!
	if (Wave8ShotIdx == 10)
	{
		const FString File0 = OutBase / FString::Printf(TEXT("W8P2_%s_00_SphereSlamLimited.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File0, true, false, false, FIntRect(), true);
		RequestWave8GpuCheck();
		Wave8ShotIdx = 1;
		Wave8Wait = 6;
		return;
	}

	// Step 1: Verify GPU-vs-CPU alignment from Shot 00 + Test B (20mm Circular Tangential Slide + 1-Frame Unlock) + Test C (Cube Forearm Thin Guard + Rotation Bisection)
	if (Wave8ShotIdx == 1)
	{
		// Compare GPU readback positions against CPU Skinned + PreSolvedDeltas
		double CpuGpuP99 = 0.0, CpuGpuMax = 0.0;
		int32 GpuInvalid = 0, GpuFlips = 0;
		{
			auto SkinnedPos = Skinned();
			FSoftContactSolverSettings S;
			TArray<FSoftContactColliderDesc> Objs;
			TArray<FVector4f> Deltas;
			Body->CopyFrameSnapshot(S, Objs, Deltas);
			const auto& Lod = Hero->GetSkeletalMeshAsset()->GetResourceForRendering()->LODRenderData[0];
			const auto* Idx = Lod.MultiSizeIndexContainer.GetIndexBuffer();
			auto LodData = Body->GetCachedLodData(0);
			if (Wave8GpuPositions.Num() == SkinnedPos.Num() && Deltas.Num() == SkinnedPos.Num())
			{
				TArray<double> Errs;
				Errs.Reserve(SkinnedPos.Num());
				int32 WorstI = -1;
				for (int32 I = 0; I < SkinnedPos.Num(); ++I)
				{
					if (Wave8GpuPositions[I].ContainsNaN()) { ++GpuInvalid; continue; }
					const uint32 C = (LodData && LodData->CanonicalVertex.IsValidIndex(I)) ? LodData->CanonicalVertex[I] : uint32(I);
					const FVector3f CpuPos = SkinnedPos[C] + FVector3f(Deltas[C].X, Deltas[C].Y, Deltas[C].Z);
					const double E = double(FVector3f::Dist(Wave8GpuPositions[I], CpuPos)) * 10.0;
					Errs.Add(E);
					if (E > CpuGpuMax) { CpuGpuMax = E; WorstI = I; }
				}
				CpuGpuP99 = Percentile(Errs, 0.99);
				if (WorstI >= 0 && CpuGpuMax > 0.25 && LodData)
				{
					const uint32 C = LodData->CanonicalVertex[WorstI];
					UE_LOG(LogTemp, Warning, TEXT("SoftWave8P2_GpuOutlier %s idx=%d canon=%u r2s=%d/%d sec=%d deltaMM=%.3f errMM=%.4f"),
						*Tag, WorstI, C, LodData->RenderToSolverVertex[WorstI], LodData->RenderToSolverVertex[C],
						int(LodData->VertexSector[WorstI]), double(Deltas[C].W) * 10.0, CpuGpuMax);
				}
				for (int32 I = 0; I + 2 < Idx->Num(); I += 3)
				{
					uint32 A = Idx->Get(I), B = Idx->Get(I + 1), C = Idx->Get(I + 2);
					const FVector3f N0 = (SkinnedPos[B] - SkinnedPos[A]) ^ (SkinnedPos[C] - SkinnedPos[A]);
					const FVector3f N1 = (Wave8GpuPositions[B] - Wave8GpuPositions[A]) ^ (Wave8GpuPositions[C] - Wave8GpuPositions[A]);
					if ((N0 | N1) < 0.f) ++GpuFlips;
				}
			}
		}
		const bool bGpuAlignOk = (GpuInvalid == 0) && (GpuFlips == 0) && (CpuGpuP99 <= 0.10) && (CpuGpuMax <= 0.25);
		UE_LOG(LogTemp, Display, TEXT("SoftWave8P2_GpuAlign %s invalid=%d flips=%d p99MM=%.5f maxMM=%.5f PASS=%d"),
			*Tag, GpuInvalid, GpuFlips, CpuGpuP99, CpuGpuMax, int(bGpuAlignOk));

		// --- TEST B: External Sphere 20 mm circular tangential glide on belly + 1-frame outward unlock ---
		const FVector RightW = FVector::CrossProduct(FVector::UpVector, Front).GetSafeNormal();
		const FVector UpW = FVector::UpVector;
		const FVector CircleCenter = Tools[0]->GetComponentLocation();
		constexpr double RadCm = 2.0; // 20 mm radius
		double MaxGlideExcess = 0.0;
		double TotalTangentialWanted = 0.0, TotalTangentialDone = 0.0;
		FVector PrevDesired = CircleCenter + RightW * RadCm;
		ApplyToolDeltaWorld(0, PrevDesired - CircleCenter); // move to circle start
		TArray<double> ExtBenchMs;
		ExtBenchMs.Reserve(300);
		for (int32 K = 1; K <= 36; ++K)
		{
			const double Ang = 2.0 * PI * double(K) / 36.0;
			const FVector NextDesired = CircleCenter + (RightW * FMath::Cos(Ang) + UpW * FMath::Sin(Ang)) * RadCm;
			const FVector TangDelta = NextDesired - PrevDesired;
			PrevDesired = NextDesired;
			const FVector BeforeP = Tools[0]->GetComponentLocation();
			const double T0 = FPlatformTime::Seconds();
			ApplyToolDeltaWorld(0, TangDelta - Front * 0.6); // push 6 mm inward while gliding sideways!
			ExtBenchMs.Add((FPlatformTime::Seconds() - T0) * 1000.0);
			const FVector AfterP = Tools[0]->GetComponentLocation();
			const FVector MovedTang = FVector::VectorPlaneProject(AfterP - BeforeP, Front);
			TotalTangentialWanted += TangDelta.Size();
			TotalTangentialDone += MovedTang | TangDelta.GetSafeNormal();
			MaxGlideExcess = FMath::Max(MaxGlideExcess, LastLimitResult.Binding.ExcessMM);
		}
		const double GlideCompletion = TotalTangentialDone / FMath::Max(1e-6, TotalTangentialWanted);
		// Pull outward 25 mm in 1 step -> must unlock immediately!
		const FVector BeforePull = Tools[0]->GetComponentLocation();
		ApplyToolDeltaWorld(0, Front * 2.5);
		const double PulledOutMM = ((Tools[0]->GetComponentLocation() - BeforePull) | Front) * 10.0;
		const bool bUnlockOk = (PulledOutMM >= 24.5) && (LastLimitResult.Reason == ESoftLimitReason::Free);
		UE_LOG(LogTemp, Display, TEXT("SoftWave8P2_TestB %s SphereGlide20mm completion=%.3f maxExcessMM=%.3f unlock1Frame=%d (%.1fmm) PASS=%d"),
			*Tag, GlideCompletion, MaxGlideExcess, int(bUnlockOk), PulledOutMM,
			int(GlideCompletion >= 0.90 && MaxGlideExcess <= 0.25 && bUnlockOk));

		// Capture Shot 01: Sphere resting smoothly on belly mid-glide
		ApplyToolDeltaWorld(0, -Front * 3.0);
		Body->ForceSyncFrameSnapshot();
		const FString File1 = OutBase / FString::Printf(TEXT("W8P2_%s_01_SphereSlideGlide.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File1, true, false, false, FIntRect(), true);
		Wave8ShotIdx = 2;
		Wave8Wait = 6;
		return;
	}

	// Step 2: Test C — External RoundedBox on thin forearm (thin-limb thickness guard + 45 deg corner rotation bisection)
	if (Wave8ShotIdx == 2)
	{
		Mode = 2; Active = 1; RigFocus = false; View = 0; Preset = 5;
		SetGizmoMode(ESoftGizmoMode::Rotate);
		Configure(-1);
		Tools[1]->SetWorldLocation(Surface[1] + Front * 7.5);
		Body->PrepareBaselineForCurrentPose(0);
		ApplyToolDeltaWorld(1, -Front * 10.0); // 100 mm slam into thin forearm!
		const double ForearmAllow = LastLimitResult.Binding.AllowMM;
		const double ForearmDepth = LastLimitResult.Binding.SignedDepthMM;
		// Now attempt 45 deg sharp-corner rotation dig-in!
		const FQuat BeforeRot = Tools[1]->GetComponentQuat();
		ApplyToolRotationWorld(1, FVector::UpVector, FMath::DegreesToRadians(45.0));
		const double RotExcess = LastLimitResult.Binding.ExcessMM;
		const bool bForearmSafe = (ForearmDepth <= ForearmAllow + 0.25) && (ForearmAllow <= 15.0) && (RotExcess <= 0.25);
		Body->ForceSyncFrameSnapshot();
		UE_LOG(LogTemp, Display, TEXT("SoftWave8P2_TestC %s CubeForearmGuard depthMM=%.3f allowMM=%.3f rotExcessMM=%.3f strictResMM=%.4f PASS=%d"),
			*Tag, ForearmDepth, ForearmAllow, RotExcess, Body->LastResidualMM, int(bForearmSafe));

		Center = Surface[1];
		Orbit = Front.Rotation(); Orbit.Yaw -= 28.0; Orbit.Pitch += 8.0;
		Distance = 52.f;
		FollowCamera();
		const FString File2 = OutBase / FString::Printf(TEXT("W8P2_%s_02_CubeForearmGuard.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File2, true, false, false, FIntRect(), true);
		Wave8ShotIdx = 3;
		Wave8Wait = 6;
		return;
	}

	// Step 3: Test D — Self-Contact Hand IK 200 mm sudden slam + 20 mm tangential belly slide + 180° wrist flip + 120-frame static stability + Performance Benchmark!
	if (Wave8ShotIdx == 3)
	{
		Preset = 4;
		RigAction(2); // "食指戳肚皮" preset
		SelectRigControl(ESoftRigControlId::HandL);
		SetGizmoMode(ESoftGizmoMode::Translate);
		Handles = true;
		EnsureHandProbes();
		Body->PrepareBaselineForCurrentPose(0);

		const FVector OutNormalW = Hero->GetComponentTransform().TransformVectorNoScale(NormalCS).GetSafeNormal();
		// Pull hand slightly outside first so we test a clean approach + 200 mm sudden slam!
		TranslateControlWorld(ESoftRigControlId::HandL, OutNormalW * 3.0);
		RefreshRig();
		Body->PrepareBaselineForCurrentPose(0);

		// 200 mm sudden slam straight into abdomen!
		TranslateControlWorld(ESoftRigControlId::HandL, -OutNormalW * 20.0);
		RefreshRig();
		const bool bSelfSlamLimited = (LastLimitResult.Reason == ESoftLimitReason::Limited) &&
			(LastLimitResult.Binding.SignedDepthMM <= double(LimitSettings.SelfMaxMM) + 0.30) &&
			(LastLimitResult.Binding.ExcessMM <= 0.25);
		UE_LOG(LogTemp, Display, TEXT("SoftWave8P2_TestD1 %s HandSlam200mm Limited=%d depthMM=%.3f allowMM=%.3f excessMM=%.3f probes=%d PASS=%d"),
			*Tag, int(LastLimitResult.Reason == ESoftLimitReason::Limited),
			LastLimitResult.Binding.SignedDepthMM, LastLimitResult.Binding.AllowMM, LastLimitResult.Binding.ExcessMM,
			UIState->HandProbes[0].Probes.Num(), int(bSelfSlamLimited));

		Body->ForceSyncFrameSnapshot();
		Center = Hero->GetComponentTransform().TransformPosition(HitCS + Animator->Rig.Front * 4.0);
		Orbit = Hero->GetComponentTransform().TransformVectorNoScale(Animator->Rig.Front + Animator->Rig.Right * 1.45 + FVector::UpVector * 0.28).Rotation();
		Distance = 68.f;
		FollowCamera();
		const FString File3 = OutBase / FString::Printf(TEXT("W8P2_%s_03_HandSlamLimited.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File3, true, false, false, FIntRect(), true);
		Wave8ShotIdx = 4;
		Wave8Wait = 6;
		return;
	}

	// Step 4: Self-Contact 20 mm Tangential Belly Slide (photograph mid-glide BEFORE twist/unlock tests!)
	if (Wave8ShotIdx == 4)
	{
		const FVector BindNormalCS = LastLimitResult.bHasContact
			? SoftShapeQuery::ToUEDeltaCm(LastLimitResult.Binding.Outward * 10.0).GetSafeNormal()
			: NormalCS.GetSafeNormal();
		const FVector OutNormalW = Hero->GetComponentTransform().TransformVectorNoScale(BindNormalCS).GetSafeNormal();
		// Glide vertically upward along the true tangent plane of the abdomen contact (valid on both front & flank!)
		const FVector TangSlide = FVector::VectorPlaneProject(FVector::UpVector, OutNormalW).GetSafeNormal();

		double TangWanted = 0.0, TangDone = 0.0, MaxHandExcess = 0.0;
		for (int32 K = 0; K < 10; ++K)
		{
			const FVector Before = GetControlWorldOrigin(ESoftRigControlId::HandL);
			const FVector StepTang = TangSlide * 0.2; // 2 mm per step -> 20 mm total upward glide along belly
			TranslateControlWorld(ESoftRigControlId::HandL, StepTang - OutNormalW * 0.4);
			RefreshRig();
			const FVector After = GetControlWorldOrigin(ESoftRigControlId::HandL);
			TangWanted += StepTang.Size();
			TangDone += FVector::VectorPlaneProject(After - Before, OutNormalW) | TangSlide;
			MaxHandExcess = FMath::Max(MaxHandExcess, LastLimitResult.Binding.ExcessMM);
		}
		const double HandGlideRatio = TangDone / FMath::Max(1e-6, TangWanted);
		UE_LOG(LogTemp, Display, TEXT("SoftWave8P2_TestD2Glide %s HandGlide=%.3f maxExcess=%.3f PASS=%d"),
			*Tag, HandGlideRatio, MaxHandExcess, int(HandGlideRatio >= 0.90 && MaxHandExcess <= 0.25));

		// Capture Shot 04 cleanly mid-glide BEFORE running 180-deg twist / unlock / benchmark!
		Body->ForceSyncFrameSnapshot();
		const FString File4 = OutBase / FString::Printf(TEXT("W8P2_%s_04_HandSlideGlide.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File4, true, false, false, FIntRect(), true);
		Wave8ShotIdx = 11;
		Wave8Wait = 6;
		return;
	}

	// Step 4.5: 180 deg Wrist Twist + 1-Frame Outward Unlock + 120-Frame Static Stability + 3000-Step Benchmark
	if (Wave8ShotIdx == 11)
	{
		const FVector BindNormalCS = LastLimitResult.bHasContact
			? SoftShapeQuery::ToUEDeltaCm(LastLimitResult.Binding.Outward * 10.0).GetSafeNormal()
			: NormalCS.GetSafeNormal();
		const FVector OutNormalW = Hero->GetComponentTransform().TransformVectorNoScale(BindNormalCS).GetSafeNormal();
		const FVector TangSlide = FVector::VectorPlaneProject(FVector::UpVector, OutNormalW).GetSafeNormal();

		// Test sudden 180 deg wrist twist while touching belly
		RotateControlWorld(ESoftRigControlId::HandL, OutNormalW, FMath::DegreesToRadians(180.0));
		RefreshRig();
		const double TwistExcess = LastLimitResult.Binding.ExcessMM;

		// Test 1-frame outward pull unlock
		const FVector PrePull = GetControlWorldOrigin(ESoftRigControlId::HandL);
		TranslateControlWorld(ESoftRigControlId::HandL, OutNormalW * 2.5);
		RefreshRig();
		const double HandUnlockMM = ((GetControlWorldOrigin(ESoftRigControlId::HandL) - PrePull) | OutNormalW) * 10.0;

		// Test 120-frame static stability (push into limit once, hold 120 evaluations -> drift <= 0.10 mm)
		TranslateControlWorld(ESoftRigControlId::HandL, -OutNormalW * 4.5);
		RefreshRig();
		double MinD = 1e9, MaxD = -1e9;
		for (int32 F = 0; F < 120; ++F)
		{
			TranslateControlWorld(ESoftRigControlId::HandL, FVector::ZeroVector);
			const double D = LastLimitResult.Binding.SignedDepthMM;
			MinD = FMath::Min(MinD, D); MaxD = FMath::Max(MaxD, D);
		}
		const double StaticDriftMM = FMath::Max(0.0, MaxD - MinD);

		// Performance benchmark: 300 warmup + 3000 constrained single-hand queries (exact blueprint spec!)
		auto Lod = Body->GetCachedLodData(0);
		TArray<double> BenchMs;
		BenchMs.Reserve(3000);
		if (Lod && UIState->HandProbes[0].bValid)
		{
			Body->PrepareBaselineForCurrentPose(0);
			const FSoftPose BasePose = Animator->Rig;
			FSoftPose TestCand = BasePose;
			TestCand.Arm[0].Target += Hero->GetComponentTransform().InverseTransformVector(TangSlide * 0.15 - OutNormalW * 0.25);
			for (int32 I = 0; I < 3300; ++I)
			{
				FSoftPose Acc;
				const double T0 = FPlatformTime::Seconds();
				SoftConstraintSolver::ConstrainSelfPose(Body, Hero->GetSkeletalMeshAsset(), *Lod,
					UIState->HandProbes[0], BasePose, TestCand, 0, true, LimitSettings, Acc);
				const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
				if (I >= 300) BenchMs.Add(Ms);
			}
		}
		const double P50 = Percentile(BenchMs, 0.50);
		const double P95 = Percentile(BenchMs, 0.95);
		const double P99 = Percentile(BenchMs, 0.99);
		const double PMax = Percentile(BenchMs, 1.00);
		const bool bD2Ok = (TwistExcess <= 0.25) && (HandUnlockMM >= 24.5) && (StaticDriftMM <= 0.10);
		UE_LOG(LogTemp, Display, TEXT("SoftWave8P2_TestD2 %s twist180Excess=%.3f unlockMM=%.1f staticDriftMM=%.4f PASS=%d"),
			*Tag, TwistExcess, HandUnlockMM, StaticDriftMM, int(bD2Ok));
		UE_LOG(LogTemp, Display, TEXT("SoftWave8P2_Perf %s SingleHandLimiterMs p50=%.3f p95=%.3f p99=%.3f max=%.3f targetP95<%.1f PASS=%d"),
			*Tag, P50, P95, P99, PMax, Meta ? 1.5 : 1.0, int(P95 < (Meta ? 1.5 : 1.0)));

		Wave8ShotIdx = 5;
		Wave8Wait = 6;
		return;
	}

	// Step 5: Full head-to-toe 1920x1080 Full-Body ControlRig showcase on GASP dark-gray floor
	if (Wave8ShotIdx == 5)
	{
		Mode = 0; RigFocus = true; SelectedCtrl = ESoftRigControlId::Pelvis; Handles = true;
		SetGizmoMode(ESoftGizmoMode::Translate);
		LastLimitResult = FSoftLimitResult{};
		bShowLimitGhost = false;
		if (Animator) { Animator->Rig.ResetControls(); RefreshRig(); }
		UpdateDisplay();
		Center = FVector(0.0, 0.0, 82.0);
		Orbit = Front.Rotation();
		Orbit.Yaw += 10.0;
		Orbit.Pitch += 4.0;
		Distance = 520.f;
		FollowCamera();
		Body->ForceSyncFrameSnapshot();
		const FString File5 = OutBase / FString::Printf(TEXT("W8P2_%s_05_FullBodyClean.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File5, true, false, false, FIntRect(), true);
		Wave8ShotIdx = 6;
		Wave8Wait = 6;
		return;
	}

	// Step 6: Close-up of 30 individual 3D finger phalanx ControlRig rings + 3D Rotate Gizmo on index_01_l!
	if (Wave8ShotIdx == 6)
	{
		RigAction(2); // "食指戳肚皮"
		SelectRigControl(ESoftRigControlId::Index01L);
		SetGizmoMode(ESoftGizmoMode::Rotate);
		Handles = true;
		bShowLimitGhost = false;
		RefreshRig();
		Body->ForceSyncFrameSnapshot();
		Center = GetControlWorldOrigin(ESoftRigControlId::Index01L);
		Orbit = Hero->GetComponentTransform().TransformVectorNoScale(Animator->Rig.Front + Animator->Rig.Right * 1.15 + FVector::UpVector * 0.35).Rotation();
		Distance = 42.f;
		FollowCamera();
		const FString File6 = OutBase / FString::Printf(TEXT("W8P2_%s_06_FingerJointGizmo.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File6, true, false, false, FIntRect(), true);
		Wave8ShotIdx = 7;
		Wave8Wait = 5;
		return;
	}

	FPlatformMisc::RequestExitWithStatus(false, 0);
}
