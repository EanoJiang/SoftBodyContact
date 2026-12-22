#include "SoftContactDemoStage.h"
#include "SoftContactStageUIState.h"
#include "SoftContactConstraintSolver.h"
#include "SoftContactBodyComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshRenderData.h"

void ASoftContactDemoStage::EnsureHandProbes()
{
	if (!UIState || !Hero || !Body || !Animator || !Animator->Rig.Valid) return;
	USkeletalMesh* Mesh = Hero->GetSkeletalMeshAsset();
	if (!Mesh) return;
	if (UIState->ProbeMesh.Get() == Mesh && UIState->HandProbes[0].bValid && UIState->HandProbes[1].bValid) return;
	auto Lod = Body->GetCachedLodData(0);
	if (!Lod) return;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		FSoftHandProbeSet::Build(*Lod, Mesh, Animator->Rig, Side, UIState->HandProbes[Side]);
		UE_LOG(LogTemp, Display, TEXT("SoftProbes %s side=%d count=%d valid=%d"),
			*Mesh->GetName(), Side, UIState->HandProbes[Side].Probes.Num(), int(UIState->HandProbes[Side].bValid));
	}
	UIState->ProbeMesh = Mesh;
}

void ASoftContactDemoStage::RefreshRig()
{
	Hero->TickAnimation(0, false);
	Hero->RefreshBoneTransforms();
}

TArray<FVector3f> ASoftContactDemoStage::Skinned() const
{
	TArray<FMatrix44f> Mat;
	TArray<FVector3f> V;
	Hero->GetCurrentRefToLocalMatrices(Mat, 0);
	auto& Lod = Hero->GetSkeletalMeshAsset()->GetResourceForRendering()->LODRenderData[0];
	USkinnedMeshComponent::ComputeSkinnedPositions(Hero, V, Mat, Lod, *Hero->GetSkinWeightBuffer(0));
	return V;
}

FVector ASoftContactDemoStage::Handle(int I) const
{
	if (!Animator) return FVector::ZeroVector;
	auto& A = Animator->Rig.Arm[I % 2];
	return Hero->GetComponentTransform().TransformPosition(I < 2 ? A.Target : A.Pole);
}

FVector ASoftContactDemoStage::GetControlWorldOrigin(ESoftRigControlId Id) const
{
	if (!Hero || !Animator || !Animator->Rig.Valid) return Hero ? Hero->GetComponentLocation() : FVector::ZeroVector;
	const auto& R = Animator->Rig;
	const FTransform CompX = Hero->GetComponentTransform();
	const auto& CS = Hero->GetComponentSpaceTransforms();
	auto BoneW = [&](int B) -> FVector { return CS.IsValidIndex(B) ? CompX.TransformPosition(CS[B].GetLocation()) : CompX.GetLocation(); };

	switch (Id)
	{
	case ESoftRigControlId::Root: return CompX.TransformPosition(R.RootOffset + FVector(0, 0, 0.6));
	case ESoftRigControlId::Pelvis: return BoneW(R.PelvisBone);
	case ESoftRigControlId::SpineLower: return !R.SpineLower.IsEmpty() ? BoneW(R.SpineLower[0]) : BoneW(R.PelvisBone);
	case ESoftRigControlId::SpineUpper: return !R.SpineUpper.IsEmpty() ? BoneW(R.SpineUpper.Last()) : BoneW(R.PelvisBone);
	case ESoftRigControlId::Neck: return !R.NeckBones.IsEmpty() ? BoneW(R.NeckBones[0]) : BoneW(R.HeadBone);
	case ESoftRigControlId::Head: return BoneW(R.HeadBone) + FVector(0, 0, 17.0);
	case ESoftRigControlId::ClavicleL: return BoneW(R.Arm[0].Clav) + FVector(0, 0, 6.5) - CompX.TransformVectorNoScale(R.Right) * 4.0;
	case ESoftRigControlId::ClavicleR: return BoneW(R.Arm[1].Clav) + FVector(0, 0, 6.5) + CompX.TransformVectorNoScale(R.Right) * 4.0;
	case ESoftRigControlId::ShoulderL: return FMath::Lerp(BoneW(R.Arm[0].Upper), BoneW(R.Arm[0].Lower), 0.14);
	case ESoftRigControlId::ShoulderR: return FMath::Lerp(BoneW(R.Arm[1].Upper), BoneW(R.Arm[1].Lower), 0.14);
	case ESoftRigControlId::ElbowL: return R.Arm[0].Enabled ? CompX.TransformPosition(R.Arm[0].Pole) : (BoneW(R.Arm[0].Lower) + CompX.TransformVectorNoScale(-R.Front * 12.0 - R.Right * 6.0));
	case ESoftRigControlId::ElbowR: return R.Arm[1].Enabled ? CompX.TransformPosition(R.Arm[1].Pole) : (BoneW(R.Arm[1].Lower) + CompX.TransformVectorNoScale(-R.Front * 12.0 + R.Right * 6.0));
	case ESoftRigControlId::HandL: return R.Arm[0].Enabled ? CompX.TransformPosition(R.Arm[0].Target) : BoneW(R.Arm[0].Hand);
	case ESoftRigControlId::HandR: return R.Arm[1].Enabled ? CompX.TransformPosition(R.Arm[1].Target) : BoneW(R.Arm[1].Hand);
	case ESoftRigControlId::KneeL: return R.Leg[0].Enabled ? CompX.TransformPosition(R.Leg[0].Pole) : (BoneW(R.Leg[0].Calf) + CompX.TransformVectorNoScale(R.Front * 24.0));
	case ESoftRigControlId::KneeR: return R.Leg[1].Enabled ? CompX.TransformPosition(R.Leg[1].Pole) : (BoneW(R.Leg[1].Calf) + CompX.TransformVectorNoScale(R.Front * 24.0));
	case ESoftRigControlId::FootL: return R.Leg[0].Enabled ? CompX.TransformPosition(R.Leg[0].Target) : BoneW(R.Leg[0].Foot);
	case ESoftRigControlId::FootR: return R.Leg[1].Enabled ? CompX.TransformPosition(R.Leg[1].Target) : BoneW(R.Leg[1].Foot);
	default:
	{
		int32 FSide = 0, FFinger = 0, FJoint = 0;
		if (SoftContact::DecodeFingerControl(Id, FSide, FFinger, FJoint))
		{
			const auto& A = R.Arm[FSide];
			const int B = A.Digit[FFinger][FJoint];
			const FVector JPos = BoneW(B);
			FVector NextPos;
			if (FJoint < 2 && CS.IsValidIndex(A.Digit[FFinger][FJoint + 1]))
			{
				NextPos = BoneW(A.Digit[FFinger][FJoint + 1]);
			}
			else if (FJoint > 0 && CS.IsValidIndex(A.Digit[FFinger][FJoint - 1]))
			{
				NextPos = JPos + (JPos - BoneW(A.Digit[FFinger][FJoint - 1]));
			}
			else
			{
				NextPos = JPos + CompX.TransformVectorNoScale(R.Front) * 2.0;
			}
			return FMath::Lerp(JPos, NextPos, 0.12);
		}
		return CompX.GetLocation();
	}
	}
}

FQuat ASoftContactDemoStage::GetControlWorldRotation(ESoftRigControlId Id) const
{
	if (!Hero || !Animator || !Animator->Rig.Valid) return FQuat::Identity;
	const auto& R = Animator->Rig;
	const FTransform CompX = Hero->GetComponentTransform();
	const auto& CS = Hero->GetComponentSpaceTransforms();
	auto BoneQ = [&](int B) -> FQuat { return CS.IsValidIndex(B) ? (CompX.GetRotation() * CS[B].GetRotation()).GetNormalized() : CompX.GetRotation(); };
	const FQuat BodyQ = FRotationMatrix::MakeFromXZ(CompX.TransformVectorNoScale(R.Front).GetSafeNormal(), FVector::UpVector).ToQuat();

	switch (Id)
	{
	case ESoftRigControlId::Root: return BodyQ;
	case ESoftRigControlId::Pelvis: return BoneQ(R.PelvisBone);
	case ESoftRigControlId::SpineLower: return !R.SpineLower.IsEmpty() ? BoneQ(R.SpineLower[0]) : BodyQ;
	case ESoftRigControlId::SpineUpper: return !R.SpineUpper.IsEmpty() ? BoneQ(R.SpineUpper.Last()) : BodyQ;
	case ESoftRigControlId::Neck: return !R.NeckBones.IsEmpty() ? BoneQ(R.NeckBones[0]) : BodyQ;
	case ESoftRigControlId::Head: return BoneQ(R.HeadBone);
	case ESoftRigControlId::ClavicleL: return BoneQ(R.Arm[0].Clav);
	case ESoftRigControlId::ClavicleR: return BoneQ(R.Arm[1].Clav);
	case ESoftRigControlId::ShoulderL: return BoneQ(R.Arm[0].Upper);
	case ESoftRigControlId::ShoulderR: return BoneQ(R.Arm[1].Upper);
	case ESoftRigControlId::ElbowL: return BoneQ(R.Arm[0].Lower);
	case ESoftRigControlId::ElbowR: return BoneQ(R.Arm[1].Lower);
	case ESoftRigControlId::HandL: return BoneQ(R.Arm[0].Hand);
	case ESoftRigControlId::HandR: return BoneQ(R.Arm[1].Hand);
	case ESoftRigControlId::KneeL:
	case ESoftRigControlId::KneeR: return BodyQ;
	case ESoftRigControlId::FootL: return BoneQ(R.Leg[0].Foot);
	case ESoftRigControlId::FootR: return BoneQ(R.Leg[1].Foot);
	default:
	{
		int32 FSide = 0, FFinger = 0, FJoint = 0;
		if (SoftContact::DecodeFingerControl(Id, FSide, FFinger, FJoint))
		{
			const int B = R.Arm[FSide].Digit[FFinger][FJoint];
			if (CS.IsValidIndex(B))
			{
				// Build aligned local frame: X = curl axis, Y = splay, Z = twist
				const FVector CurlLocal = R.Arm[FSide].Axis[FFinger][FJoint].GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
				FVector SplayLocal, TwistLocal;
				CurlLocal.FindBestAxisVectors(SplayLocal, TwistLocal);
				const FQuat BoneW = BoneQ(B);
				return FRotationMatrix::MakeFromXY(BoneW.RotateVector(CurlLocal), BoneW.RotateVector(SplayLocal)).ToQuat();
			}
		}
		return BodyQ;
	}
	}
}

void ASoftContactDemoStage::TranslateControlWorld(ESoftRigControlId Id, const FVector& DeltaWorld)
{
	if (!Animator || !Animator->Rig.Valid || !Hero || DeltaWorld.IsNearlyZero()) return;
	const FSoftPose LastPose = Animator->Rig;
	FSoftPose CandPose = LastPose;
	const FVector DeltaCS = Hero->GetComponentTransform().InverseTransformVector(DeltaWorld);
	const auto& CS = Hero->GetComponentSpaceTransforms();

	auto SyncArmBeforeEnable = [&](int Side)
	{
		auto& A = CandPose.Arm[Side];
		if (!A.Enabled)
		{
			if (CS.IsValidIndex(A.Hand)) A.Target = CS[A.Hand].GetLocation();
			if (CS.IsValidIndex(A.Lower)) A.Pole = CS[A.Lower].GetLocation() - CandPose.Front * 12.0 + CandPose.Right * (Side ? 6.0 : -6.0);
			A.Enabled = true;
		}
	};
	auto SyncLegBeforeEnable = [&](int Side)
	{
		auto& L = CandPose.Leg[Side];
		if (!L.Enabled)
		{
			if (CS.IsValidIndex(L.Foot)) L.Target = CS[L.Foot].GetLocation();
			if (CS.IsValidIndex(L.Calf)) L.Pole = CS[L.Calf].GetLocation() + CandPose.Front * 24.0;
			L.Enabled = true;
		}
	};

	int32 HandSide = -1;
	bool bHandIK = false;
	switch (Id)
	{
	case ESoftRigControlId::Root:
		CandPose.RootOffset += DeltaCS;
		for (int S = 0; S < 2; ++S)
		{
			if (CandPose.Arm[S].Enabled) { CandPose.Arm[S].Target += DeltaCS; CandPose.Arm[S].Pole += DeltaCS; }
			if (CandPose.Leg[S].Enabled) { CandPose.Leg[S].Target += DeltaCS; CandPose.Leg[S].Pole += DeltaCS; }
		}
		break;
	case ESoftRigControlId::Pelvis:
		CandPose.PelvisOffset += DeltaCS;
		break;
	case ESoftRigControlId::HandL:
		SyncArmBeforeEnable(0);
		CandPose.Arm[0].Target += DeltaCS;
		HandSide = 0;
		bHandIK = true;
		break;
	case ESoftRigControlId::HandR:
		SyncArmBeforeEnable(1);
		CandPose.Arm[1].Target += DeltaCS;
		HandSide = 1;
		bHandIK = true;
		break;
	case ESoftRigControlId::ElbowL:
		SyncArmBeforeEnable(0);
		CandPose.Arm[0].Pole += DeltaCS;
		HandSide = 0;
		break;
	case ESoftRigControlId::ElbowR:
		SyncArmBeforeEnable(1);
		CandPose.Arm[1].Pole += DeltaCS;
		HandSide = 1;
		break;
	case ESoftRigControlId::FootL:
		SyncLegBeforeEnable(0);
		CandPose.Leg[0].Target += DeltaCS;
		break;
	case ESoftRigControlId::FootR:
		SyncLegBeforeEnable(1);
		CandPose.Leg[1].Target += DeltaCS;
		break;
	case ESoftRigControlId::KneeL:
		SyncLegBeforeEnable(0);
		CandPose.Leg[0].Pole += DeltaCS;
		break;
	case ESoftRigControlId::KneeR:
		SyncLegBeforeEnable(1);
		CandPose.Leg[1].Pole += DeltaCS;
		break;
	default:
		return;
	}

	if (HandSide >= 0 && LimitSettings.bLimitSelf && !RigTest && Body && Body->SolverSettings.bEnableContact &&
		Body->SolverSettings.SolverMode == ESoftContactSolverMode::MeshToMesh)
	{
		EnsureHandProbes();
		auto Lod = Body->GetCachedLodData(0);
		if (Lod && UIState && UIState->HandProbes[HandSide].bValid)
		{
			const double T0 = FPlatformTime::Seconds();
			FSoftPose AcceptedPose = CandPose;
			LastLimitResult = SoftConstraintSolver::ConstrainSelfPose(Body, Hero->GetSkeletalMeshAsset(), *Lod,
				UIState->HandProbes[HandSide], LastPose, CandPose, HandSide, bHandIK, LimitSettings, AcceptedPose);
			UIState->LastConstraintMs = (FPlatformTime::Seconds() - T0) * 1000.0;
			Animator->Rig = AcceptedPose;
			bShowLimitGhost = (LastLimitResult.Reason == ESoftLimitReason::Limited) && bHandIK;
			if (bShowLimitGhost)
			{
				LimitGhostWorld = Hero->GetComponentTransform().TransformPosition(CandPose.Arm[HandSide].Target);
			}
			return;
		}
	}

	Animator->Rig = CandPose;
	bShowLimitGhost = false;
}

void ASoftContactDemoStage::RotateControlWorld(ESoftRigControlId Id, const FVector& WorldAxis, double AngleRad)
{
	if (!Animator || !Animator->Rig.Valid || !Hero || FMath::IsNearlyZero(AngleRad)) return;
	const FSoftPose LastPose = Animator->Rig;
	FSoftPose CandPose = LastPose;
	const FTransform CompX = Hero->GetComponentTransform();
	const FVector AxisCS = CompX.InverseTransformVectorNoScale(WorldAxis).GetSafeNormal();
	if (AxisCS.IsNearlyZero()) return;
	const double Deg = FMath::RadiansToDegrees(AngleRad);

	const FVector Up = FVector::UpVector;
	const FVector Side = (Up ^ CandPose.Front).GetSafeNormal(UE_SMALL_NUMBER, CandPose.Right);
	const FVector Fwd = CandPose.Front.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	const float DPitch = float(Deg * (AxisCS | Side));
	const float DYaw = float(Deg * (AxisCS | Up));
	const float DRoll = float(Deg * (AxisCS | Fwd));

	auto AccumRot = [&](FRotator& Target, float MaxDeg)
	{
		Target.Pitch = FMath::Clamp(Target.Pitch + DPitch, -MaxDeg, MaxDeg);
		Target.Yaw = FMath::Clamp(Target.Yaw + DYaw, -MaxDeg, MaxDeg);
		Target.Roll = FMath::Clamp(Target.Roll + DRoll, -MaxDeg, MaxDeg);
	};

	int32 HandSide = -1;
	switch (Id)
	{
	case ESoftRigControlId::Root: AccumRot(CandPose.RootRot, 180.f); break;
	case ESoftRigControlId::Pelvis: AccumRot(CandPose.PelvisRot, 85.f); break;
	case ESoftRigControlId::SpineLower: AccumRot(CandPose.SpineLowerRot, 65.f); break;
	case ESoftRigControlId::SpineUpper: AccumRot(CandPose.SpineUpperRot, 65.f); break;
	case ESoftRigControlId::Neck: AccumRot(CandPose.NeckRot, 65.f); break;
	case ESoftRigControlId::Head: AccumRot(CandPose.HeadRot, 75.f); break;
	case ESoftRigControlId::ClavicleL: AccumRot(CandPose.Arm[0].ClavRot, 45.f); HandSide = 0; break;
	case ESoftRigControlId::ClavicleR: AccumRot(CandPose.Arm[1].ClavRot, 45.f); HandSide = 1; break;
	case ESoftRigControlId::ShoulderL: AccumRot(CandPose.Arm[0].ShoulderRot, 140.f); HandSide = 0; break;
	case ESoftRigControlId::ShoulderR: AccumRot(CandPose.Arm[1].ShoulderRot, 140.f); HandSide = 1; break;
	case ESoftRigControlId::FootL: AccumRot(CandPose.Leg[0].FootRot, 75.f); break;
	case ESoftRigControlId::FootR: AccumRot(CandPose.Leg[1].FootRot, 75.f); break;
	case ESoftRigControlId::HandL:
	case ESoftRigControlId::HandR:
	{
		HandSide = (Id == ESoftRigControlId::HandR) ? 1 : 0;
		auto& A = CandPose.Arm[HandSide];
		const auto& CS = Hero->GetComponentSpaceTransforms();
		if (CS.IsValidIndex(A.Hand))
		{
			const FQuat CurHandCS = CS[A.Hand].GetRotation();
			const FQuat DeltaCS(AxisCS, AngleRad);
			A.Rotation = (DeltaCS * CurHandCS).GetNormalized();
			A.Absolute = true;
			A.FK[0] = A.FK[1] = A.FK[2] = 0.f;
		}
		break;
	}
	default:
	{
		int32 FSide = 0, FFinger = 0, FJoint = 0;
		if (SoftContact::DecodeFingerControl(Id, FSide, FFinger, FJoint))
		{
			HandSide = FSide;
			const int B = CandPose.Arm[FSide].Digit[FFinger][FJoint];
			const auto& CS = Hero->GetComponentSpaceTransforms();
			if (CS.IsValidIndex(B))
			{
				const FVector LocalAxis = CS[B].GetRotation().UnrotateVector(AxisCS).GetSafeNormal();
				const FVector CurlA = CandPose.Arm[FSide].Axis[FFinger][FJoint].GetSafeNormal(UE_SMALL_NUMBER, FVector::RightVector);
				FVector SplayA, TwistA;
				CurlA.FindBestAxisVectors(SplayA, TwistA);
				FRotator& DR = CandPose.Arm[FSide].DigitRot[FFinger][FJoint];
				DR.Pitch = FMath::Clamp(DR.Pitch + float(Deg * (LocalAxis | CurlA)), -35.f, 105.f);
				DR.Yaw = FMath::Clamp(DR.Yaw + float(Deg * (LocalAxis | SplayA)), -35.f, 35.f);
				DR.Roll = FMath::Clamp(DR.Roll + float(Deg * (LocalAxis | TwistA)), -30.f, 30.f);
				Gesture[FSide] = -1;
				break;
			}
		}
		return;
	}
	}

	if (HandSide >= 0 && LimitSettings.bLimitSelf && !RigTest && Body && Body->SolverSettings.bEnableContact &&
		Body->SolverSettings.SolverMode == ESoftContactSolverMode::MeshToMesh)
	{
		EnsureHandProbes();
		auto Lod = Body->GetCachedLodData(0);
		if (Lod && UIState && UIState->HandProbes[HandSide].bValid)
		{
			const double T0 = FPlatformTime::Seconds();
			FSoftPose AcceptedPose = CandPose;
			LastLimitResult = SoftConstraintSolver::ConstrainSelfPose(Body, Hero->GetSkeletalMeshAsset(), *Lod,
				UIState->HandProbes[HandSide], LastPose, CandPose, HandSide, false, LimitSettings, AcceptedPose);
			UIState->LastConstraintMs = (FPlatformTime::Seconds() - T0) * 1000.0;
			Animator->Rig = AcceptedPose;
			bShowLimitGhost = false;
			return;
		}
	}

	Animator->Rig = CandPose;
}

void ASoftContactDemoStage::DragRig(double X, double Y, int Width, double DepthCm)
{
	if (!Animator || !Animator->Rig.Valid) return;
	auto& A = Animator->Rig.Arm[Ctrl % 2];
	A.Enabled = true;
	auto D = Camera->GetForwardVector();
	double Scale = 2 * ((Handle(Ctrl) - Camera->GetComponentLocation()) | D) * FMath::Tan(FMath::DegreesToRadians(Camera->FieldOfView * .5)) / FMath::Max(1, Width);
	FVector V = (Camera->GetRightVector() * X - Camera->GetUpVector() * Y) * Scale + D * DepthCm;
	(Ctrl < 2 ? A.Target : A.Pole) += Hero->GetComponentTransform().InverseTransformVector(V * DragSensitivity);
}

FVector2D ASoftContactDemoStage::Limits(int I)
{
	if (I < 2) return {-90, 90};
	if (I == 2) return {-120, 120};
	if (I < 8) return {0, 1};
	return {I == 8 ? -25. : -35., 35.};
}

float& ASoftContactDemoStage::RigValue(int I) const
{
	auto& R = Animator->Rig;
	return I < 8 ? R.Arm[Ctrl % 2].FK[I] : I == 8 ? R.Pitch : R.Yaw;
}

void ASoftContactDemoStage::SelectRigControl(ESoftRigControlId Id)
{
	if (Id == ESoftRigControlId::Count) return;
	if (!Animator) RigAction(-1);
	if (!Animator) return;
	SelectedCtrl = Id;
	bHasSelection = true;
	RigFocus = true;
	LastLimitResult = FSoftLimitResult{};
	bShowLimitGhost = false;
	if (Id == ESoftRigControlId::HandL) Ctrl = 0;
	else if (Id == ESoftRigControlId::HandR) Ctrl = 1;
	else if (Id == ESoftRigControlId::ElbowL) Ctrl = 2;
	else if (Id == ESoftRigControlId::ElbowR) Ctrl = 3;
	else
	{
		int32 FSide = 0, FFinger = 0, FJoint = 0;
		if (SoftContact::DecodeFingerControl(Id, FSide, FFinger, FJoint)) Ctrl = FSide;
	}

	// Auto-switch Gizmo to a valid mode for the selected controller
	if (!SoftViewport3D::ControlSupportsTranslate(Id) && SoftViewport3D::ControlSupportsRotate(Id))
	{
		GizmoMode = ESoftGizmoMode::Rotate;
	}
	else if (SoftViewport3D::ControlSupportsTranslate(Id) && !SoftViewport3D::ControlSupportsRotate(Id))
	{
		GizmoMode = ESoftGizmoMode::Translate;
	}
}

int32 ASoftContactDemoStage::ActiveGesture() const
{
	const int Side = (SelectedCtrl == ESoftRigControlId::HandR || SelectedCtrl == ESoftRigControlId::ElbowR || Ctrl % 2 == 1) ? 1 : 0;
	return Gesture[Side];
}

float ASoftContactDemoStage::GetSelectedCtrlRotAxis(int32 AxisIdx) const
{
	if (!Animator || !Animator->Rig.Valid) return 0.f;
	const auto& R = Animator->Rig;
	auto Pick = [AxisIdx](const FRotator& Rot) -> float { return AxisIdx == 0 ? Rot.Pitch : AxisIdx == 1 ? Rot.Yaw : Rot.Roll; };
	switch (SelectedCtrl)
	{
	case ESoftRigControlId::Root: return Pick(R.RootRot);
	case ESoftRigControlId::Pelvis: return Pick(R.PelvisRot);
	case ESoftRigControlId::SpineLower: return Pick(R.SpineLowerRot);
	case ESoftRigControlId::SpineUpper: return Pick(R.SpineUpperRot);
	case ESoftRigControlId::Neck: return Pick(R.NeckRot);
	case ESoftRigControlId::Head: return Pick(R.HeadRot);
	case ESoftRigControlId::ClavicleL: return Pick(R.Arm[0].ClavRot);
	case ESoftRigControlId::ClavicleR: return Pick(R.Arm[1].ClavRot);
	case ESoftRigControlId::ShoulderL: return Pick(R.Arm[0].ShoulderRot);
	case ESoftRigControlId::ShoulderR: return Pick(R.Arm[1].ShoulderRot);
	case ESoftRigControlId::FootL: return Pick(R.Leg[0].FootRot);
	case ESoftRigControlId::FootR: return Pick(R.Leg[1].FootRot);
	case ESoftRigControlId::HandL:
	case ESoftRigControlId::HandR:
	{
		const int Side = (SelectedCtrl == ESoftRigControlId::HandR) ? 1 : 0;
		return R.Arm[Side].FK[FMath::Clamp(AxisIdx, 0, 2)];
	}
	default:
	{
		int32 FSide = 0, FFinger = 0, FJoint = 0;
		if (SoftContact::DecodeFingerControl(SelectedCtrl, FSide, FFinger, FJoint))
		{
			return Pick(R.Arm[FSide].DigitRot[FFinger][FJoint]);
		}
		return 0.f;
	}
	}
}

void ASoftContactDemoStage::SetSelectedCtrlRotAxis(int32 AxisIdx, float Degrees)
{
	if (!Animator) RigAction(-1);
	if (!Animator || !Animator->Rig.Valid) return;
	const FSoftPose LastPose = Animator->Rig;
	FSoftPose CandPose = LastPose;
	auto Write = [AxisIdx, Degrees](FRotator& Rot, float MaxDeg)
	{
		const float V = FMath::Clamp(Degrees, -MaxDeg, MaxDeg);
		if (AxisIdx == 0) Rot.Pitch = V;
		else if (AxisIdx == 1) Rot.Yaw = V;
		else Rot.Roll = V;
	};
	int32 HandSide = -1;
	switch (SelectedCtrl)
	{
	case ESoftRigControlId::Root: Write(CandPose.RootRot, 180.f); break;
	case ESoftRigControlId::Pelvis: Write(CandPose.PelvisRot, 85.f); break;
	case ESoftRigControlId::SpineLower: Write(CandPose.SpineLowerRot, 65.f); break;
	case ESoftRigControlId::SpineUpper: Write(CandPose.SpineUpperRot, 65.f); break;
	case ESoftRigControlId::Neck: Write(CandPose.NeckRot, 65.f); break;
	case ESoftRigControlId::Head: Write(CandPose.HeadRot, 75.f); break;
	case ESoftRigControlId::ClavicleL: Write(CandPose.Arm[0].ClavRot, 45.f); HandSide = 0; break;
	case ESoftRigControlId::ClavicleR: Write(CandPose.Arm[1].ClavRot, 45.f); HandSide = 1; break;
	case ESoftRigControlId::ShoulderL: Write(CandPose.Arm[0].ShoulderRot, 140.f); HandSide = 0; break;
	case ESoftRigControlId::ShoulderR: Write(CandPose.Arm[1].ShoulderRot, 140.f); HandSide = 1; break;
	case ESoftRigControlId::FootL: Write(CandPose.Leg[0].FootRot, 75.f); break;
	case ESoftRigControlId::FootR: Write(CandPose.Leg[1].FootRot, 75.f); break;
	case ESoftRigControlId::HandL:
	case ESoftRigControlId::HandR:
	{
		HandSide = (SelectedCtrl == ESoftRigControlId::HandR) ? 1 : 0;
		CandPose.Arm[HandSide].FK[FMath::Clamp(AxisIdx, 0, 2)] = FMath::Clamp(Degrees, -120.f, 120.f);
		break;
	}
	default:
	{
		int32 FSide = 0, FFinger = 0, FJoint = 0;
		if (SoftContact::DecodeFingerControl(SelectedCtrl, FSide, FFinger, FJoint))
		{
			HandSide = FSide;
			Write(CandPose.Arm[FSide].DigitRot[FFinger][FJoint], AxisIdx == 0 ? 105.f : 35.f);
			Gesture[FSide] = -1;
		}
		break;
	}
	}
	if (HandSide >= 0 && LimitSettings.bLimitSelf && !RigTest && Body && Body->SolverSettings.bEnableContact &&
		Body->SolverSettings.SolverMode == ESoftContactSolverMode::MeshToMesh)
	{
		EnsureHandProbes();
		auto Lod = Body->GetCachedLodData(0);
		if (Lod && UIState && UIState->HandProbes[HandSide].bValid)
		{
			FSoftPose Accepted = CandPose;
			LastLimitResult = SoftConstraintSolver::ConstrainSelfPose(Body, Hero->GetSkeletalMeshAsset(), *Lod,
				UIState->HandProbes[HandSide], LastPose, CandPose, HandSide, false, LimitSettings, Accepted);
			Animator->Rig = Accepted;
			RefreshRig();
			return;
		}
	}
	Animator->Rig = CandPose;
	RefreshRig();
}

float ASoftContactDemoStage::GetFingerCurlPct(int32 FingerIdx) const
{
	if (!Animator || !Animator->Rig.Valid || FingerIdx < 0 || FingerIdx > 4) return 0.f;
	const int Side = (SelectedCtrl == ESoftRigControlId::HandR || SelectedCtrl == ESoftRigControlId::ElbowR || Ctrl % 2 == 1) ? 1 : 0;
	return Animator->Rig.Arm[Side].FK[3 + FingerIdx] * 100.f;
}

void ASoftContactDemoStage::SetFingerCurlPct(int32 FingerIdx, float Pct)
{
	if (!Animator) RigAction(-1);
	if (!Animator || !Animator->Rig.Valid || FingerIdx < 0 || FingerIdx > 4) return;
	const int Side = (SelectedCtrl == ESoftRigControlId::HandR || SelectedCtrl == ESoftRigControlId::ElbowR || Ctrl % 2 == 1) ? 1 : 0;
	const FSoftPose LastPose = Animator->Rig;
	FSoftPose CandPose = LastPose;
	CandPose.Arm[Side].FK[3 + FingerIdx] = FMath::Clamp(Pct * 0.01f, 0.f, 1.f);
	if (LimitSettings.bLimitSelf && !RigTest && Body && Body->SolverSettings.bEnableContact &&
		Body->SolverSettings.SolverMode == ESoftContactSolverMode::MeshToMesh)
	{
		EnsureHandProbes();
		auto Lod = Body->GetCachedLodData(0);
		if (Lod && UIState && UIState->HandProbes[Side].bValid)
		{
			FSoftPose Accepted = CandPose;
			LastLimitResult = SoftConstraintSolver::ConstrainSelfPose(Body, Hero->GetSkeletalMeshAsset(), *Lod,
				UIState->HandProbes[Side], LastPose, CandPose, Side, false, LimitSettings, Accepted);
			Animator->Rig = Accepted;
			Gesture[Side] = -1;
			RefreshRig();
			return;
		}
	}
	Animator->Rig = CandPose;
	Gesture[Side] = -1;
	RefreshRig();
}

void ASoftContactDemoStage::RigAction(int Id)
{
	if (Id == 0 && Animator)
	{
		Animator = nullptr;
		Hero->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		Hero->SetAnimation(nullptr);
		RigFocus = false;
		return;
	}
	if (!Animator)
	{
		AnimationSet = Playing = false;
		Hero->SetAnimInstanceClass(USoftContactPoseAnimInstance::StaticClass());
		Animator = Cast<USoftContactPoseAnimInstance>(Hero->GetAnimInstance());
		if (!Animator || !Animator->Rig.Valid)
		{
			UE_LOG(LogTemp, Error, TEXT("SoftRig invalid binding"));
			if (Animator) RigAction(0);
			return;
		}
		Handles = true;
		Ctrl = 0;
		SelectedCtrl = ESoftRigControlId::HandL;
		Gesture[0] = Gesture[1] = -1;
	}
	if (Id != -2) // -2 = silent init without stealing focus from external collider
	{
		RigFocus = true;
	}
	if (Id == 1) Handles = !Handles;
	if ((Id >= 2 && Id <= 5) || Id == 15) RigPreset(Id);
	if (Id >= 6 && Id <= 9)
	{
		Ctrl = Id - 6;
		SelectedCtrl = Ctrl == 0 ? ESoftRigControlId::HandL : Ctrl == 1 ? ESoftRigControlId::HandR : Ctrl == 2 ? ESoftRigControlId::ElbowL : ESoftRigControlId::ElbowR;
	}
	if (Id >= 10 && Id <= 14)
	{
		BeginUndoGesture();
		static constexpr double C[][5] = {{0, .88, .92, .95, .65}, {0, .02, .90, .94, .68}, {.1, .1, .1, .1, .1}, {.92, .94, .95, .95, .85}, {.18, .22, .24, .28, .2}};
		const int Side = (SelectedCtrl == ESoftRigControlId::HandR || SelectedCtrl == ESoftRigControlId::ElbowR || Ctrl % 2 == 1) ? 1 : 0;
		for (int F = 0; F < 5; ++F) for (int J = 0; J < 3; ++J) Animator->Rig.Arm[Side].DigitRot[F][J] = FRotator::ZeroRotator;
		for (int I = 0; I < 5; ++I) Animator->Rig.Arm[Side].FK[3 + I] = float(C[Id - 10][I]);
		Gesture[Side] = Id;
		EndUndoGesture();
	}
}

void ASoftContactDemoStage::RigPreset(int Id)
{
	BeginUndoGesture();
	Animator->RebuildBoneCache();
	LastLimitResult = FSoftLimitResult{};
	bShowLimitGhost = false;
	Gesture[0] = Gesture[1] = -1;
	Ctrl = Id == 3;
	SelectedCtrl = Ctrl ? ESoftRigControlId::HandR : ESoftRigControlId::HandL;
	bHasSelection = (Id != 5);
	Mode = 0;
	Preset = Id == 3 ? 5 : Id == 4 ? 6 : 4;
	Body->SolverSettings.HideSectorMask = 0;
	UpdateDisplay();
	RefreshRig();
	if (Id == 5)
	{
		Preset = 7;
		Configure(-1);
		EndUndoGesture();
		return;
	}
	auto& R = Animator->Rig;
	auto P = [&](int B) { return Hero->GetComponentSpaceTransforms()[B].GetLocation(); };
	auto Bone = [&](const TCHAR* Name) { return P(Hero->GetBoneIndex(FName(Name))); };
	FVector Up = FVector::UpVector;

	// Preset 15: Two-Hand Under-Chest Palm Cupping ("双手托胸") — broad-area full-palm upward compression on BOTH sides!
	if (Id == 15)
	{
		auto Data = Body->GetCachedLodData(0);
		auto V = Skinned();
		const auto* Idx = Hero->GetSkeletalMeshAsset()->GetResourceForRendering()->LODRenderData[0].MultiSizeIndexContainer.GetIndexBuffer();
		const FVector Sp2 = Bone(TEXT("spine_02"));
		const FVector ClavL = P(R.Arm[0].Clav), ClavR = P(R.Arm[1].Clav);
		const double ClavZ = 0.5 * (ClavL.Z + ClavR.Z);
		const FVector SpineMid = 0.5 * (ClavL + ClavR);
		const double ChestMinZ = Sp2.Z - 2.0;
		const double ChestMaxZ = ClavZ - 6.0;

		FVector PeakPt[2] = {SpineMid - R.Right * 7.5 + R.Front * 12.0 - Up * 16.0, SpineMid + R.Right * 7.5 + R.Front * 12.0 - Up * 16.0};
		FVector UnderHit[2] = {PeakPt[0] - Up * 3.5, PeakPt[1] - Up * 3.5};
		FVector UnderN[2] = {(-Up * 0.65 + R.Front * 0.76).GetSafeNormal(), (-Up * 0.65 + R.Front * 0.76).GetSafeNormal()};
		TArray<int32> PalmSamples[2];
		FVector PalmDir[2];

		for (int Side = 0; Side < 2; ++Side)
		{
			const double SideSign = Side ? 1.0 : -1.0; // -1 = Left, +1 = Right
			double BestFwd = -1e9;
			for (int32 I = 0; I < V.Num(); ++I)
			{
				if (Data->VertexSector[I] != 1) continue;
				const FVector Pt(V[I]);
				if (Pt.Z < ChestMinZ || Pt.Z > ChestMaxZ) continue;
				const double Lat = (Pt - SpineMid) | (R.Right * SideSign);
				if (Lat < 3.0 || Lat > 13.5) continue;
				const double Fwd = (Pt - SpineMid) | R.Front;
				if (Fwd > BestFwd)
				{
					BestFwd = Fwd;
					PeakPt[Side] = Pt;
				}
			}

			// Locate the under-chest lower slope right beneath PeakPt[Side] (keep clear of sternum midline!)
			const FVector DesiredUnder = PeakPt[Side] - Up * (Meta ? 3.8 : 4.6) - R.Front * (Meta ? 0.6 : 1.0) + R.Right * (SideSign * 1.4);
			const FVector WantN = (-Up * 0.78 + R.Front * 0.58 + R.Right * (SideSign * 0.22)).GetSafeNormal();
			double BestScore = -1e9;
			for (int32 I = 0; I + 2 < Idx->Num(); I += 3)
			{
				const int32 K = Idx->Get(I);
				if (Data->VertexSector[K] != 1) continue;
				const FVector A0(V[K]), B0(V[Idx->Get(I + 1)]), C0(V[Idx->Get(I + 2)]);
				const FVector TriC = (A0 + B0 + C0) / 3.0;
				const double LatFromMid = (TriC - SpineMid) | (R.Right * SideSign);
				if (LatFromMid < 5.2) continue; // Keep palms cleanly under each side, never digging into sternum!
				if (TriC.Z > PeakPt[Side].Z - 1.8 || TriC.Z < PeakPt[Side].Z - 8.5) continue;
				const double Dist = FVector::Dist(TriC, DesiredUnder);
				if (Dist > 6.5) continue;
				FVector N = ((B0 - A0) ^ (C0 - A0)).GetSafeNormal();
				if ((N | WantN) < 0.0) N = -N;
				const double Align = N | WantN;
				if (Align < 0.25) continue;
				const double Score = Align * 4.5 - Dist * 0.90;
				if (Score > BestScore)
				{
					BestScore = Score;
					UnderHit[Side] = TriC;
					UnderN[Side] = N;
				}
			}

			auto& Arm = R.Arm[Side];
			const FVector H = P(Arm.Hand);
			const FVector Along = (P(Arm.Digit[2][1]) - H).GetSafeNormal();
			// Palm faces predominantly UPWARD and gently INWARD cupping from underneath; fingers wrap forward-inward without colliding at center!
			const FVector PalmGoal = (Up * 0.84 - R.Front * 0.48 - R.Right * (SideSign * 0.24)).GetSafeNormal();
			const FVector AimGoal = (R.Front * 0.68 - R.Right * (SideSign * 0.65) + Up * 0.26).GetSafeNormal();
			const FQuat Q = FRotationMatrix::MakeFromXZ(AimGoal, PalmGoal).ToQuat()
				* FRotationMatrix::MakeFromXZ(Along, Arm.Palm).ToQuat().Inverse();
			Arm.Rotation = (Q * Hero->GetComponentSpaceTransforms()[Arm.Hand].GetRotation()).GetNormalized();
			Arm.Absolute = Arm.Enabled = true;
			PalmDir[Side] = PalmGoal;

			// Gentle natural cupped fingers hugging the rounded underside of the chest
			static constexpr float CupCurl[5] = {0.22f, 0.24f, 0.26f, 0.28f, 0.16f};
			for (int F = 0; F < 5; ++F)
			{
				Arm.FK[3 + F] = CupCurl[F];
				for (int J = 0; J < 3; ++J) Arm.DigitRot[F][J] = FRotator::ZeroRotator;
			}
			Gesture[Side] = 12;

			// Sample 3 broad palm-surface vertices (center palm, index knuckle pad, ring knuckle pad)
			const FVector Anchors[3] = {
				FMath::Lerp(H, P(Arm.Digit[2][0]), 0.62),
				FMath::Lerp(H, P(Arm.Digit[1][0]), 0.72),
				FMath::Lerp(H, P(Arm.Digit[3][0]), 0.72)
			};
			for (int AIdx = 0; AIdx < 3; ++AIdx)
			{
				int32 Pick = -1;
				double Score = -1e9;
				for (int32 I = 0; I < V.Num(); ++I)
				{
					if (Data->VertexSector[I] != 4 + Side * 6) continue;
					const FVector Off = FVector(V[I]) - Anchors[AIdx];
					if (Off.Size() > 4.2) continue;
					const double Val = (Off | Arm.Palm) - FVector::VectorPlaneProject(Off, Arm.Palm).SizeSquared() * 0.55;
					if (Val > Score) { Score = Val; Pick = I; }
				}
				if (Pick >= 0) PalmSamples[Side].Add(Pick);
			}

			// Initial placement & natural low-outward elbow pole
			FVector RestPalmCenter = FVector::ZeroVector;
			for (int32 VI : PalmSamples[Side]) RestPalmCenter += FVector(V[VI]);
			if (!PalmSamples[Side].IsEmpty()) RestPalmCenter /= double(PalmSamples[Side].Num());
			else RestPalmCenter = FMath::Lerp(H, P(Arm.Digit[2][0]), 0.65);

			const double DepthCm = Meta ? 1.05 : 1.40; // Clean upward full-palm lift & broad-area compression
			const FVector Goal = UnderHit[Side] + PalmDir[Side] * DepthCm;
			Arm.Target = Goal - Q.RotateVector(RestPalmCenter - H);
			Arm.Pole = P(Arm.Upper) + R.Right * (SideSign * 28.0) - Up * 30.0 + R.Front * 6.0;
		}

		// 6 simultaneous iterations aligning BOTH palms flush into the under-chest contour
		const double LiftDepthCm = Meta ? 1.05 : 1.40;
		for (int Iter = 0; Iter < 6; ++Iter)
		{
			RefreshRig();
			V = Skinned();
			if (Iter < 5)
			{
				for (int Side = 0; Side < 2; ++Side)
				{
					if (PalmSamples[Side].IsEmpty()) continue;
					FVector CurPalm = FVector::ZeroVector;
					for (int32 VI : PalmSamples[Side]) CurPalm += FVector(V[VI]);
					CurPalm /= double(PalmSamples[Side].Num());
					const FVector Goal = UnderHit[Side] + PalmDir[Side] * LiftDepthCm;
					R.Arm[Side].Target += (Goal - CurPalm);
				}
			}
		}

		HitCS = UnderHit[0];
		NormalCS = -PalmDir[0];
		Ctrl = 0;
		SelectedCtrl = ESoftRigControlId::HandL;
		bHasSelection = true;
		RigFocus = true;

		const FVector MidChest = 0.5 * (PeakPt[0] + PeakPt[1]) - Up * 1.2;
		Center = Hero->GetComponentTransform().TransformPosition(MidChest);
		Orbit = Hero->GetComponentTransform().TransformVectorNoScale(R.Front + R.Right * 0.42 + Up * 0.14).Rotation();
		Distance = 64.f;
		SavedResetCenter = Center;
		SavedResetOrbit = Orbit;
		SavedResetDistance = Distance;
		FollowCamera();
		Body->ForceSyncFrameSnapshot();
		EndUndoGesture();
		return;
	}

	auto& A = R.Arm[Ctrl];
	FVector Origin = FMath::Lerp(Bone(TEXT("spine_01")), Bone(TEXT("spine_02")), .6) + Up * 5 - R.Right * 3;
	FVector Ray = R.Front;
	if (Id == 3)
	{
		Origin = FMath::Lerp(P(R.Arm[0].Upper), P(R.Arm[0].Lower), .63);
		Ray = (R.Front + R.Right * .6).GetSafeNormal();
	}
	if (Id == 4)
	{
		Origin = FMath::Lerp(Bone(TEXT("thigh_l")), Bone(TEXT("calf_l")), Meta ? .18 : .29);
		Ray = (R.Front - R.Right * .4).GetSafeNormal();
	}
	auto Data = Body->GetCachedLodData(0);
	auto V = Skinned();
	const auto* Idx = Hero->GetSkeletalMeshAsset()->GetResourceForRendering()->LODRenderData[0].MultiSizeIndexContainer.GetIndexBuffer();
	double Best = -100;
	HitCS = Origin;
	NormalCS = Ray;
	for (int I = 0; I < Idx->Num(); I += 3)
	{
		int K = Idx->Get(I);
		if (Data->VertexSector[K] != (Id == 2 ? 1 : Id == 3 ? 2 : 5)) continue;
		FVector X(V[K]), Y(V[Idx->Get(I + 1)]), Z(V[Idx->Get(I + 2)]);
		FVector N = ((Y - X) ^ (Z - X)).GetSafeNormal();
		if ((N | Ray) < 0) N *= -1;
		if ((N | Ray) < .2) continue;
		double D = ((X - Origin) | N) / (N | Ray);
		if (D < Best || D > 25) continue;
		FVector Point = Origin + Ray * D;
		if (FVector::DistSquared(Point, FMath::ClosestPointOnTriangleToPoint(Point, X, Y, Z)) > .00001) continue;
		Best = D;
		HitCS = Point;
		NormalCS = N;
	}
	FVector H = P(A.Hand), Index = P(A.Digit[1][2]);
	FVector Along = (Index - H).GetSafeNormal();
	FVector Aim = (-NormalCS - Up * .19).GetSafeNormal();
	FVector Palm = (-Up + R.Right * (Ctrl ? -.45 : .45)).GetSafeNormal();
	if (Id == 2)
	{
		Aim = (Aim + R.Right * .60).GetSafeNormal();
		Palm = (-Up - R.Right * .55).GetSafeNormal();
	}
	if (Id == 4) { Aim = -Up; Palm = -NormalCS; Along = (P(A.Digit[2][1]) - H).GetSafeNormal(); }
	FQuat Q = FRotationMatrix::MakeFromXZ(Aim, Palm).ToQuat() * FRotationMatrix::MakeFromXZ(Along, A.Palm).ToQuat().Inverse();
	A.Rotation = Q * Hero->GetComponentSpaceTransforms()[A.Hand].GetRotation();
	A.Absolute = A.Enabled = true;
	double DepthCm = Id == 2 ? 1.5 : Id == 3 ? .9 : 1.1;
	RigAction(8 + Id);

	TArray<int> Samples;
	for (int F = 1; F <= (Id == 3 ? 2 : 1); ++F)
	{
		FVector End = Id == 4 ? FMath::Lerp(H, P(A.Digit[2][0]), Meta ? .65 : 1.05) : P(A.Digit[F][2]);
		FVector Dir = Id == 4 ? A.Palm : (End - P(A.Digit[F][1])).GetSafeNormal();
		int Pick = -1;
		double Score = -100;
		for (int I = 0; I < V.Num(); ++I)
		{
			if (Data->VertexSector[I] != 4 + Ctrl * 6) continue;
			FVector Offset = FVector(V[I]) - End;
			if (Offset.Size() > 4) continue;
			double Value = (Offset | Dir) - FVector::VectorPlaneProject(Offset, Dir).SizeSquared() * .65;
			if (Value > Score) { Score = Value; Pick = I; }
		}
		if (Pick >= 0) Samples.Add(Pick);
	}
	if (Best < 0 || Samples.Num() != (Id == 3 ? 2 : 1))
	{
		UE_LOG(LogTemp, Error, TEXT("SoftRig missing contact surface"));
		RigPass = false;
		EndUndoGesture();
		return;
	}

	TipVertex = Samples[0];
	auto Tip = [&]() { FVector T{}; for (int I : Samples) T += FVector(V[I]); return T / Samples.Num(); };
	FVector Goal = HitCS - NormalCS * DepthCm;
	A.Target = Goal - Q.RotateVector(Tip() - H);
	A.Pole = (P(A.Upper) + A.Target) * .5 + R.Right * (Ctrl ? 30 : -30) - Up * 22 + R.Front * 8;
	if (Id == 2) A.Pole = (P(A.Upper) + A.Target) * .5 - R.Right * 20 - Up * 6 + R.Front * 33;
	for (int I = 0; I < 6; ++I)
	{
		RefreshRig();
		V = Skinned();
		if (I < 5) A.Target += Goal - Tip();
	}
	UE_LOG(LogTemp, Display, TEXT("SoftRig preset=%d surface=%s N=%s wrist=%s elbow=%s tip=%s depthMM=%.3f ray=%.2f"), Id, *HitCS.ToString(), *NormalCS.ToString(), *P(A.Hand).ToString(), *P(A.Lower).ToString(), *Tip().ToString(), 10 * ((HitCS - Tip()) | NormalCS), Best);
	RigPass &= FMath::Abs(((HitCS - Tip()) | NormalCS) - DepthCm) < .1;
	Center = Hero->GetComponentTransform().TransformPosition(HitCS + R.Front * 5);
	Orbit = Hero->GetComponentTransform().TransformVectorNoScale(R.Front + R.Right * (Ctrl ? -1.4 : 1.6) + Up * .35).Rotation();
	Distance = Capture.EndsWith(TEXT("PokeUI")) ? 325 : 68;
	if (Capture.EndsWith(TEXT("Wire")))
	{
		Command(EKeys::G);
		Command(EKeys::U);
		Orbit = Front.Rotation();
		Orbit.Yaw += 20;
		Distance = 44;
	}
	if (Capture.EndsWith(TEXT("PokeUI")))
	{
		Center = Hero->GetComponentTransform().TransformPosition(Origin + Up * 19);
		Orbit = (Front + Hero->GetComponentTransform().TransformVectorNoScale(R.Right) * .62 + Up * .12).Rotation();
	}
	if (RigTest) Orbit = Hero->GetComponentTransform().TransformVectorNoScale(NormalCS).Rotation();
	SavedResetCenter = Center;
	SavedResetOrbit = Orbit;
	SavedResetDistance = Distance;
	FollowCamera();
	EndUndoGesture();
}

void ASoftContactDemoStage::RigCheck()
{
	if (++Frames < 5 || Frames % 5) return;
	auto V = Skinned();
	if (!V.IsValidIndex(TipVertex)) { FPlatformMisc::RequestExit(false); return; }
	FSoftContactSolverSettings Settings;
	TArray<FSoftContactColliderDesc> Objects;
	TArray<FVector4f> D;
	Body->CopyFrameSnapshot(Settings, Objects, D);
	auto Data = Body->GetCachedLodData(0);
	FVector Pit{};
	double Max = 0;
	for (int I = 0; I < D.Num(); ++I) if (Data->VertexSector[I] == 1 && D[I].W > Max) { Max = D[I].W; Pit = FVector(V[I]); }
	const auto* Idx = Hero->GetSkeletalMeshAsset()->GetResourceForRendering()->LODRenderData[0].MultiSizeIndexContainer.GetIndexBuffer();
	int Flips = 0, Invalid = 0;
	double In = 0, Rim = 0;
	TArray<FVector3f> N;
	N.Init(FVector3f::ZeroVector, V.Num());
	auto Delta = [&](int I) { return D.IsValidIndex(I) ? FVector3f(D[I]) : FVector3f::ZeroVector; };
	for (int I = 0; I < Idx->Num(); I += 3)
	{
		int A = Idx->Get(I), B = Idx->Get(I + 1), C = Idx->Get(I + 2);
		auto X = V[B] - V[A], Y = V[C] - V[A];
		auto Z = Y ^ X;
		N[A] += Z; N[B] += Z; N[C] += Z;
		Flips += (((Y + Delta(C) - Delta(A)) ^ (X + Delta(B) - Delta(A))) | Z) < 0;
	}
	for (int I = 0; I < V.Num(); ++I)
	{
		auto Move = Delta(I);
		Invalid += Move.ContainsNaN() || V[I].ContainsNaN();
		double DepthMM = (Move | N[I].GetSafeNormal()) * 10;
		In = FMath::Max(In, -DepthMM);
		Rim = FMath::Max(Rim, DepthMM);
	}
	UE_LOG(LogTemp, Display, TEXT("SoftRig CPU PeakInwardMM=%.4f PeakRimOutwardMM=%.4f FlippedTriCount=%d Invalid=%d"), In, Rim, Flips, Invalid);
	FVector T(V[TipVertex]);
	UE_LOG(LogTemp, Display, TEXT("SoftRig test frame=%d tip=%s planeDepthMM=%.3f pit=%s abdominalMM=%.3f MaxDeltaMM=%.3f SelfContactPairs=%d"), Frames, *T.ToString(), 10 * ((HitCS - T) | NormalCS), *Pit.ToString(), Max * 10, Body->LastPeakDeltaMM, Body->LastSelfContactPairs);
	RigPass &= !Invalid && !Flips && Body->LastSelfContactPairs > 0 && Max > 0;
	if (Frames == 5)
	{
		RigPass &= FMath::Abs(((HitCS - T) | NormalCS) - 1.5) < .1;
		DragRig(80, 0, 1440, 0);
	}
	else if (Frames == 10)
	{
		RigPass &= ((T - LastTip) | Camera->GetRightVector()) > 1 && FVector::Distance(Pit, LastPit) > 1;
		Push(1, 0);
	}
	else
	{
		RigPass &= ((LastTip - T) | NormalCS) > 1 && Max * 10 > LastPitMM;
		UE_LOG(LogTemp, Display, TEXT("SoftRig drag80 wheel1 %s"), RigPass ? TEXT("PASS") : TEXT("FAIL"));
		for (int Id : {3, 4, 5})
		{
			RigAction(Id);
			if (Id == 5) RigPass &= !Animator->Rig.Arm[0].Enabled && !Animator->Rig.Arm[1].Enabled;
		}
		RigAction(0);
		UE_LOG(LogTemp, Display, TEXT("SoftRig presets and reset %s"), RigPass ? TEXT("PASS") : TEXT("FAIL"));
		FPlatformMisc::RequestExitWithStatus(false, RigPass ? 0 : 1);
		return;
	}
	LastTip = T;
	LastPit = Pit;
	LastPitMM = Max * 10;
	RefreshRig();
}
