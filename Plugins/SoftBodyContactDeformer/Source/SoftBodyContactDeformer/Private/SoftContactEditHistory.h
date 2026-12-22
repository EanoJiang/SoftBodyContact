#pragma once
#include "CoreMinimal.h"
#include "SoftContactTypes.h"
#include "SoftContactPoseAnimInstance.h"

struct FSoftWorkbenchSnapshot
{
	bool bPoseMode = false;
	bool bRigFocus = false;
	ESoftRigControlId SelectedCtrl = ESoftRigControlId::HandL;
	int32 ToolMode = 1;
	int32 ActiveTool = 0;
	ESoftContactShape BallSlotShape = ESoftContactShape::Sphere;
	FTransform ToolWorld[2] = {FTransform::Identity, FTransform::Identity};
	int32 Gesture[2] = {-1, -1};
	FSoftLimitSettings Limits;

	// Semantic pose state (independent of bone index caches so topology/mesh swaps remain safe)
	FVector RootOffset = FVector::ZeroVector;
	FVector PelvisOffset = FVector::ZeroVector;
	FRotator RootRot = FRotator::ZeroRotator;
	FRotator PelvisRot = FRotator::ZeroRotator;
	FRotator SpineLowerRot = FRotator::ZeroRotator;
	FRotator SpineUpperRot = FRotator::ZeroRotator;
	FRotator NeckRot = FRotator::ZeroRotator;
	FRotator HeadRot = FRotator::ZeroRotator;
	float Pitch = 0.f, Yaw = 0.f, HeadPitch = 0.f, HeadYaw = 0.f;

	struct FArmSemantic
	{
		bool Enabled = false, Absolute = false;
		FVector Target = FVector::ZeroVector, Pole = FVector::ZeroVector;
		FQuat Rotation = FQuat::Identity;
		FRotator ClavRot = FRotator::ZeroRotator, ShoulderRot = FRotator::ZeroRotator;
		FRotator DigitRot[5][3] = {};
		float FK[8] = {};
	} Arm[2];

	struct FLegSemantic
	{
		bool Enabled = false;
		FVector Target = FVector::ZeroVector, Pole = FVector::ZeroVector;
		FRotator FootRot = FRotator::ZeroRotator;
	} Leg[2];

	void CaptureFromPose(const FSoftPose& R)
	{
		RootOffset = R.RootOffset;
		PelvisOffset = R.PelvisOffset;
		RootRot = R.RootRot;
		PelvisRot = R.PelvisRot;
		SpineLowerRot = R.SpineLowerRot;
		SpineUpperRot = R.SpineUpperRot;
		NeckRot = R.NeckRot;
		HeadRot = R.HeadRot;
		Pitch = R.Pitch;
		Yaw = R.Yaw;
		HeadPitch = R.HeadPitch;
		HeadYaw = R.HeadYaw;
		for (int S = 0; S < 2; ++S)
		{
			Arm[S].Enabled = R.Arm[S].Enabled;
			Arm[S].Absolute = R.Arm[S].Absolute;
			Arm[S].Target = R.Arm[S].Target;
			Arm[S].Pole = R.Arm[S].Pole;
			Arm[S].Rotation = R.Arm[S].Rotation;
			Arm[S].ClavRot = R.Arm[S].ClavRot;
			Arm[S].ShoulderRot = R.Arm[S].ShoulderRot;
			for (int F = 0; F < 5; ++F) for (int J = 0; J < 3; ++J) Arm[S].DigitRot[F][J] = R.Arm[S].DigitRot[F][J];
			FMemory::Memcpy(Arm[S].FK, R.Arm[S].FK, sizeof(Arm[S].FK));

			Leg[S].Enabled = R.Leg[S].Enabled;
			Leg[S].Target = R.Leg[S].Target;
			Leg[S].Pole = R.Leg[S].Pole;
			Leg[S].FootRot = R.Leg[S].FootRot;
		}
	}

	void ApplyToPose(FSoftPose& R) const
	{
		R.RootOffset = RootOffset;
		R.PelvisOffset = PelvisOffset;
		R.RootRot = RootRot;
		R.PelvisRot = PelvisRot;
		R.SpineLowerRot = SpineLowerRot;
		R.SpineUpperRot = SpineUpperRot;
		R.NeckRot = NeckRot;
		R.HeadRot = HeadRot;
		R.Pitch = Pitch;
		R.Yaw = Yaw;
		R.HeadPitch = HeadPitch;
		R.HeadYaw = HeadYaw;
		for (int S = 0; S < 2; ++S)
		{
			R.Arm[S].Enabled = Arm[S].Enabled;
			R.Arm[S].Absolute = Arm[S].Absolute;
			R.Arm[S].Target = Arm[S].Target;
			R.Arm[S].Pole = Arm[S].Pole;
			R.Arm[S].Rotation = Arm[S].Rotation;
			R.Arm[S].ClavRot = Arm[S].ClavRot;
			R.Arm[S].ShoulderRot = Arm[S].ShoulderRot;
			for (int F = 0; F < 5; ++F) for (int J = 0; J < 3; ++J) R.Arm[S].DigitRot[F][J] = Arm[S].DigitRot[F][J];
			FMemory::Memcpy(R.Arm[S].FK, Arm[S].FK, sizeof(Arm[S].FK));

			R.Leg[S].Enabled = Leg[S].Enabled;
			R.Leg[S].Target = Leg[S].Target;
			R.Leg[S].Pole = Leg[S].Pole;
			R.Leg[S].FootRot = Leg[S].FootRot;
		}
	}
};

class FSoftEditHistory
{
public:
	static constexpr int32 MaxEntries = 64;

	void Clear()
	{
		UndoStack.Reset();
		RedoStack.Reset();
		LastMergeTime = -10.0;
		LastMergeTag.Reset();
	}

	void PushUndo(const FSoftWorkbenchSnapshot& Before, const FString& MergeTag = FString(), double NowSeconds = -1.0)
	{
		if (!MergeTag.IsEmpty() && NowSeconds >= 0.0 && MergeTag == LastMergeTag && (NowSeconds - LastMergeTime) <= 0.25 && !UndoStack.IsEmpty())
		{
			LastMergeTime = NowSeconds;
			RedoStack.Reset();
			return;
		}
		if (UndoStack.Num() >= MaxEntries)
		{
			UndoStack.RemoveAt(0);
		}
		UndoStack.Add(Before);
		RedoStack.Reset();
		LastMergeTag = MergeTag;
		LastMergeTime = NowSeconds;
	}

	bool Undo(const FSoftWorkbenchSnapshot& Current, FSoftWorkbenchSnapshot& OutRestored)
	{
		if (UndoStack.IsEmpty()) return false;
		if (RedoStack.Num() >= MaxEntries) RedoStack.RemoveAt(0);
		RedoStack.Add(Current);
		OutRestored = UndoStack.Pop();
		LastMergeTag.Reset();
		return true;
	}

	bool Redo(const FSoftWorkbenchSnapshot& Current, FSoftWorkbenchSnapshot& OutRestored)
	{
		if (RedoStack.IsEmpty()) return false;
		if (UndoStack.Num() >= MaxEntries) UndoStack.RemoveAt(0);
		UndoStack.Add(Current);
		OutRestored = RedoStack.Pop();
		LastMergeTag.Reset();
		return true;
	}

	bool CanUndo() const { return !UndoStack.IsEmpty(); }
	bool CanRedo() const { return !RedoStack.IsEmpty(); }

	void SaveSlot(int32 SlotIndex, const FSoftWorkbenchSnapshot& Snap)
	{
		if (SlotIndex == 0) { SlotA = Snap; bHasSlotA = true; }
		else if (SlotIndex == 1) { SlotB = Snap; bHasSlotB = true; }
	}

	bool HasSlot(int32 SlotIndex) const { return SlotIndex == 0 ? bHasSlotA : SlotIndex == 1 ? bHasSlotB : false; }

	bool LoadSlot(int32 SlotIndex, FSoftWorkbenchSnapshot& OutSnap) const
	{
		if (SlotIndex == 0 && bHasSlotA) { OutSnap = SlotA; return true; }
		if (SlotIndex == 1 && bHasSlotB) { OutSnap = SlotB; return true; }
		return false;
	}

private:
	TArray<FSoftWorkbenchSnapshot> UndoStack;
	TArray<FSoftWorkbenchSnapshot> RedoStack;
	FSoftWorkbenchSnapshot SlotA, SlotB;
	bool bHasSlotA = false, bHasSlotB = false;
	FString LastMergeTag;
	double LastMergeTime = -10.0;
};
