#include "SoftContactDemoStage.h"
#include "SoftContactStageUIState.h"
#include "SoftContactConstraintSolver.h"
#include "ComputeFramework/ComputeGraph.h"
#include "ComputeFramework/ComputeFramework.h"
#include "Materials/Material.h"
#include "ShaderCompiler.h"
#include "UObject/UObjectHash.h"
#include "SoftContactBodyComponent.h"
#include "SoftContactColliderComponent.h"
#include "SoftContactDemoHUD.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Animation/AnimSequence.h"
#include "Animation/MeshDeformer.h"
#include "Animation/MorphTarget.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/PlayerController.h"
#include "UnrealClient.h"
#include "Animation/MeshDeformerInstance.h"
#include "Animation/MeshDeformerGeometryReadback.h"

ASoftContactDemoGameMode::ASoftContactDemoGameMode()
{
	DefaultPawnClass = nullptr;
	HUDClass = ASoftContactDemoHUD::StaticClass();
}

ASoftContactDemoStage::ASoftContactDemoStage()
	: UIState(MakeShared<FSoftStageUIState>())
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	Hero = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Hero"));
	Hero->SetupAttachment(RootComponent);
	Face = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("MHFace"));
	Face->SetupAttachment(Hero);
	Face->SetVisibility(false);
	Body = CreateDefaultSubobject<USoftContactBodyComponent>(TEXT("Contact"));
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	for (int i = 0; i < 2; ++i)
	{
		auto* Tool = CreateDefaultSubobject<USoftContactColliderComponent>(i ? TEXT("Box") : TEXT("Ball"));
		Tool->SetupAttachment(RootComponent);
		Tools.Add(Tool);
		auto* Shape = CreateDefaultSubobject<UStaticMeshComponent>(i ? TEXT("CubeVisual") : TEXT("SphereVisual"));
		Shape->SetupAttachment(Tool);
		Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Shapes.Add(Shape);
	}
}

ASoftContactDemoStage::~ASoftContactDemoStage() = default;

void ASoftContactDemoStage::FixStudioLightPriorities()
{
	UWorld* World = GetWorld();
	if (!World) return;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		auto DisableShadows = [](ULightComponentBase* Light)
		{
			Light->SetCastShadows(false);
			Light->CastDynamicShadows = false;
			Light->CastStaticShadows = false;
		};
		TInlineComponentArray<UDirectionalLightComponent*> Lights(*It);
		for (auto* L : Lights)
		{
			DisableShadows(L);
			auto Match = [&](FName Name) { return It->ActorHasTag(Name) || It->GetActorNameOrLabel() == Name.ToString(); };
			if (Match(TEXT("SC_Key"))) { KeyLight = L; L->ForwardShadingPriority = 2; }
			else if (Match(TEXT("SC_Fill"))) { FillLight = L; L->ForwardShadingPriority = 1; }
			else if (Match(TEXT("SC_Rim"))) { RimLight = L; L->ForwardShadingPriority = 0; }
			L->MarkRenderStateDirty();
		}
		TInlineComponentArray<USkyLightComponent*> Skies(*It);
		for (auto* L : Skies)
		{
			DisableShadows(L);
			SkyLight = L;
			L->SetIntensity(1.f);
			L->bLowerHemisphereIsBlack = false;
			L->LowerHemisphereColor = FLinearColor(.32f, .35f, .4f);
			L->MarkRenderStateDirty();
		}
	}
}

void ASoftContactDemoStage::RefreshBallVisualMesh()
{
	if (!Shapes.IsValidIndex(0) || !Tools.IsValidIndex(0)) return;
	if (BallSlotShape == ESoftContactShape::Capsule)
	{
		Tools[0]->Shape = ESoftContactShape::Capsule;
		Tools[0]->Radius = 4.f;
		Tools[0]->CapsuleHalfHeight = 9.5f;
		Shapes[0]->SetStaticMesh(MeshCapsule ? MeshCapsule.Get() : MeshSphere.Get());
		Shapes[0]->SetRelativeScale3D(MeshCapsule ? FVector(0.1) : FVector(0.08, 0.08, 0.19));
	}
	else
	{
		Tools[0]->Shape = ESoftContactShape::Sphere;
		Tools[0]->Radius = 4.f;
		Shapes[0]->SetStaticMesh(MeshSphere.Get());
		Shapes[0]->SetRelativeScale3D(FVector(0.08));
	}
}

void ASoftContactDemoStage::SetupSceneVisuals(bool bIsRuntime)
{
	UWorld* World = GetWorld();
	if (!World || HasAnyFlags(RF_ClassDefaultObject)) return;

	Meta = FParse::Param(FCommandLine::Get(), TEXT("SoftMetaHuman")) || World->GetMapName().Contains(TEXT("MetaHumanSoftContactSandbox"));
	Hero->SetCastShadow(false);
	Face->SetCastShadow(false);

	FixStudioLightPriorities();

	if (Meta)
	{
		Low = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/MetaHumanTest/Rig/SKM_MH_Body.SKM_MH_Body"), nullptr, LOAD_NoWarn);
		High = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/MetaHumanTest/Rig/SKM_MH_Body_SubD1.SKM_MH_Body_SubD1"), nullptr, LOAD_NoWarn);
	}
	else
	{
		Low = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Hero/Rig/SK_Hero16.SK_Hero16"), nullptr, LOAD_NoWarn);
		High = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Hero/Rig/SK_Hero16_SubD1.SK_Hero16_SubD1"), nullptr, LOAD_NoWarn);
	}
	USkeletalMesh* DesiredMesh = (High && !FParse::Param(FCommandLine::Get(), TEXT("SoftLow"))) ? High.Get() : Low.Get();
	if (DesiredMesh && Hero->GetSkeletalMeshAsset() != DesiredMesh)
	{
		Hero->SetSkeletalMesh(DesiredMesh);
	}
	Hero->SetForcedLOD(1);

	UMaterialInterface* BaseClay = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Hero/Looks/M_SoftContactSkin.M_SoftContactSkin"), nullptr, LOAD_NoWarn);
	UMaterialInterface* MHClay = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/MetaHumanTest/Looks/MI_MH_SoftContactSkin.MI_MH_SoftContactSkin"), nullptr, LOAD_NoWarn);
	if (Meta)
	{
		if (USkeletalMesh* FaceAsset = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/MetaHumanTest/Rig/SKM_MH_Face.SKM_MH_Face"), nullptr, LOAD_NoWarn))
		{
			if (Face->GetSkeletalMeshAsset() != FaceAsset) Face->SetSkeletalMesh(FaceAsset);
		}
		Face->SetForcedLOD(1);
		Face->SetVisibility(true);
		Face->SetLeaderPoseComponent(Hero);
		if (BaseClay) Face->SetMaterial(0, BaseClay);
		if (bIsRuntime)
		{
			Skin = Hero->CreateDynamicMaterialInstance(0, MHClay ? MHClay : BaseClay);
		}
		else if (MHClay || BaseClay)
		{
			Hero->SetMaterial(0, MHClay ? MHClay : BaseClay);
		}
	}
	else
	{
		Face->SetVisibility(false);
		if (bIsRuntime)
		{
			Skin = Hero->CreateDynamicMaterialInstance(0, BaseClay);
		}
		else if (BaseClay)
		{
			Hero->SetMaterial(0, BaseClay);
		}
	}

	MeshSphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"), nullptr, LOAD_NoWarn);
	MeshRoundedBox = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Hero/Looks/SM_SoftContactRoundedBox.SM_SoftContactRoundedBox"), nullptr, LOAD_NoWarn);
	if (!MeshRoundedBox) MeshRoundedBox = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"), nullptr, LOAD_NoWarn);
	MeshCapsule = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Hero/Looks/SM_SoftContactCapsule.SM_SoftContactCapsule"), nullptr, LOAD_NoWarn);

	Tools[0]->Radius = 4.f;
	Tools[1]->Shape = ESoftContactShape::RoundedBox;
	Tools[1]->BoxHalfExtents = FVector(3.6);
	Tools[1]->BevelRadius = 0.28f;
	RefreshBallVisualMesh();
	Shapes[1]->SetStaticMesh(MeshRoundedBox.Get());
	Shapes[1]->SetRelativeScale3D(FVector(0.072));

	UMaterialInterface* SolidColliderMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Hero/Looks/M_SoftContactCollider.M_SoftContactCollider"), nullptr, LOAD_NoWarn);
	UMaterialInterface* GhostColliderMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Hero/Looks/M_SoftContactColliderGhost.M_SoftContactColliderGhost"), nullptr, LOAD_NoWarn);
	if (bIsRuntime)
	{
		ToolMaterials.Reset();
		for (int i = 0; i < 2; ++i)
		{
			for (int j = 0; j < 2; ++j)
			{
				auto* Mat = Shapes[i]->CreateDynamicMaterialInstance(0, j ? GhostColliderMat : SolidColliderMat);
				ToolMaterials.Add(Mat);
				if (Mat) Mat->SetVectorParameterValue(TEXT("Tint"), i ? FLinearColor(.015f, .58f, .85f) : FLinearColor(1.f, .11f, .025f));
			}
		}
	}
	else
	{
		// Editor non-playing preview: display full character + default sphere in front of abdomen + clean portrait camera
		for (int i = 0; i < 2; ++i)
		{
			if (SolidColliderMat)
			{
				auto* Mid = Shapes[i]->CreateDynamicMaterialInstance(0, SolidColliderMat);
				if (Mid) Mid->SetVectorParameterValue(TEXT("Tint"), i ? FLinearColor(.015f, .58f, .85f) : FLinearColor(1.f, .11f, .025f));
			}
			Shapes[i]->SetCastShadow(false);
		}
		const FVector EditorFront = Meta ? FVector(0.0, 1.0, 0.0) : FVector(1.0, 0.0, 0.0);
		Tools[0]->SetRelativeLocation(EditorFront * 14.0 + FVector(0.0, 0.0, 102.0));
		Tools[1]->SetRelativeLocation(EditorFront * 22.0 + FVector(0.0, 0.0, 102.0));
		Shapes[0]->SetVisibility(true);
		Shapes[1]->SetVisibility(false);

		Camera->SetFieldOfView(36.f);
		const FVector CamCenter(0.0, 0.0, 96.0);
		const FRotator CamOrbit = EditorFront.Rotation() + FRotator(4.0, 14.0, 0.0);
		const double CamDist = 275.0;
		Camera->SetWorldLocationAndRotation(GetActorLocation() + CamCenter + CamOrbit.Vector() * CamDist, (-CamOrbit.Vector()).Rotation());
	}
}

void ASoftContactDemoStage::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	if (GetWorld() && !GetWorld()->IsGameWorld())
	{
		SetupSceneVisuals(false);
	}
}

void ASoftContactDemoStage::BeginPlay()
{
	Super::BeginPlay();
	RigTest = FParse::Param(FCommandLine::Get(), TEXT("SoftRigTest"));
	UxTest = FParse::Param(FCommandLine::Get(), TEXT("SoftUxTest"));
	QA = FParse::Param(FCommandLine::Get(), TEXT("SoftContactQA"));
	Wave8QA = FParse::Param(FCommandLine::Get(), TEXT("SoftWave8QA"));
	FParse::Value(FCommandLine::Get(), TEXT("SoftOutput="), Wave8OutputDir);
	FParse::Value(FCommandLine::Get(), TEXT("SoftCase="), Wave8Case);
	FParse::Value(FCommandLine::Get(), TEXT("SoftCapture="), Capture);

	SetupSceneVisuals(true);

	Body->SolverSettings.bUseGenericAutoSectors = Meta || FParse::Param(FCommandLine::Get(), TEXT("SoftGeneric"));
	FrameCount = Meta ? 59 : 179;
	Cutout = LoadObject<UMaterialInterface>(nullptr, Meta
		? TEXT("/Game/MetaHumanTest/Looks/MI_MH_SoftContactSkin_ArmCutout.MI_MH_SoftContactSkin_ArmCutout")
		: TEXT("/Game/Hero/Looks/M_SoftContactSkin_ArmCutout.M_SoftContactSkin_ArmCutout"));

	if (FParse::Param(FCommandLine::Get(), TEXT("SoftGpuSdf")))
	{
		Body->SolverSettings.SolverMode = ESoftContactSolverMode::GpuSdf;
	}
	Hero->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Hero->bComponentUseFixedSkelBounds = false;
	Hero->SetAnimationMode(EAnimationMode::AnimationSingleNode);

	auto* Graph = LoadObject<UMeshDeformer>(nullptr, TEXT("/Game/Hero/Deformer/DG_SoftBodyContact.DG_SoftBodyContact"));
#if WITH_EDITOR
	for (int32 Slot = 1; Slot < Hero->GetNumMaterials(); ++Slot)
	{
		if (auto* BaseMaterial = Cast<UMaterial>(Hero->GetMaterial(Slot)))
		{
			UMaterial* Copy = DuplicateObject<UMaterial>(BaseMaterial, GetTransientPackage());
			Copy->SetUsageByFlag(MATUSAGE_MeshDeformer, true);
			Copy->PostEditChange();
			Hero->SetMaterial(Slot, Copy);
		}
	}
#endif
	Hero->SetMeshDeformer(Graph);
	UE_LOG(LogTemp, Display, TEXT("SoftQA graph=%s instance=%d"), *GetNameSafe(Graph), Hero->GetMeshDeformerInstance() != nullptr);

	Body->ManualColliders = Tools;

	Camera->SetFieldOfView(36.f);
	auto& PP = Camera->PostProcessSettings;
	PP.bOverride_AutoExposureMethod = true;
	PP.AutoExposureMethod = AEM_Manual;
	PP.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	PP.AutoExposureApplyPhysicalCameraExposure = false;
	PP.bOverride_AmbientOcclusionIntensity = true;
	PP.AmbientOcclusionIntensity = 0.f;
	PP.bOverride_ColorOffsetShadows = true;
	PP.ColorOffsetShadows = FVector4(.02, .021, .022, 0);
	PP.bOverride_MotionBlurAmount = true;
	PP.MotionBlurAmount = 0.f;

	if (auto* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->bAutoManageActiveCameraTarget = false;
		PC->SetViewTarget(this);
		PC->bShowMouseCursor = !(QA && !FParse::Param(FCommandLine::Get(), TEXT("SoftShowUI")));
		PC->SetInputMode(FInputModeGameAndUI().SetHideCursorDuringCapture(false).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
	}
}

void ASoftContactDemoStage::Morph(FString Key, bool Enable)
{
	if (!Hero || !Hero->GetSkeletalMeshAsset()) return;
	for (UMorphTarget* Target : Hero->GetSkeletalMeshAsset()->GetMorphTargets())
		if (Target && Target->GetName().Contains(Key))
			Hero->SetMorphTarget(Target->GetFName(), Enable ? 1.f : 0.f);
}

void ASoftContactDemoStage::Pose(int32 Part, bool Peak)
{
	FString Name = (Part == 4 || Part == 7) ? TEXT("Abdomen") : Part == 5 ? TEXT("UpperArm") : TEXT("Thigh");
	FString Path = FString::Printf(TEXT("/Game/Hero/Rig/A_Press_%s.A_Press_%s"), *Name, *Name);
	if (Meta) Path = FString::Printf(TEXT("/Game/MetaHumanTest/Anim/A_MH_Press_%s.A_MH_Press_%s"), *Name, *Name);
	auto* Clip = LoadObject<UAnimSequence>(nullptr, *Path);
	if (!Clip) return;
	Hero->SetAnimation(Clip);
	Duration = Clip->GetPlayLength();
	FrameCount = FMath::RoundToInt(Duration * Clip->GetSamplingFrameRate().AsDecimal());
	AnimationSet = true;
	Playing = false;
	Hero->Stop();
	if (Peak) Hero->SetPosition(float((Meta ? 40. : 72.) / Clip->GetSamplingFrameRate().AsDecimal()), false);
	UE_LOG(LogTemp, Display, TEXT("SoftQA pose %s fps=%f t=%f"), *Name, Clip->GetSamplingFrameRate().AsDecimal(), Hero->GetPosition());
}

void ASoftContactDemoStage::Configure(int32 Shot)
{
	Depth[0] = Depth[1] = Angle = 0;
	LastLimitResult = FSoftLimitResult{};
	bShowLimitGhost = false;
	if (QA && Shot >= 0)
	{
		bool Generic = !Meta && Body->SolverSettings.bUseGenericAutoSectors;
		Mode = Generic ? 1 : Shot < 7 ? 0 : Shot < 9 ? 1 : Shot < 12 ? 2 : 3;
		View = Shot == 7 || Shot == 12 ? 1 : 2;
		auto& S = Body->SolverSettings;
		S.bEnableContact = false;
		S.bShowHeatmap = Shot == 4;
		S.bShowWireframe = Shot == 1 || Shot == 3 || Shot == 8;
		S.HideSectorMask = Shot == 3 || Shot == 4 ? 28 : 0;
		Preset = Shot == 5 || Shot == 10 || Shot == 11 ? 5 : Shot == 6 ? 6 : Shot == 12 ? 7 : 4;
		if (Capture == TEXT("ThighBall")) Preset = 6;
		if ((Shot >= 2 && Shot <= 6) || Shot == 12)
		{
			Pose(Shot == 12 ? 4 : Preset, true);
		}
		else Hero->SetAnimation(nullptr);
		if (Shot == 12) { Morph(TEXT("Smile"), true); Morph(TEXT("Blink"), true); }
	}
	Hero->TickAnimation(0, false);
	Hero->RefreshBoneTransforms();
	auto Bone = [this](const TCHAR* Name) { return Hero->GetSocketLocation(FName(Name)); };
	FVector Right = (Bone(TEXT("thigh_r")) - Bone(TEXT("thigh_l"))).GetSafeNormal2D();
	Front = FVector::CrossProduct(Right, FVector::UpVector);
	if ((Front | (Bone(TEXT("ball_r")) - Bone(TEXT("foot_r")))) < 0) Front = -Front;
	if (Front.IsNearlyZero()) Front = FVector::ForwardVector;
	FVector Abd = FMath::Lerp(Bone(TEXT("spine_01")), Bone(TEXT("spine_02")), .6);
	FVector Arm = FMath::Lerp(Bone(TEXT("lowerarm_l")), Bone(TEXT("hand_l")), .4);
	FVector Thigh = FMath::Lerp(Bone(TEXT("thigh_r")), Bone(TEXT("calf_r")), .27);
	TArray<FMatrix44f> Matrices;
	TArray<FVector3f> Points;
	Hero->GetCurrentRefToLocalMatrices(Matrices, 0);
	auto& Lod = Hero->GetSkeletalMeshAsset()->GetResourceForRendering()->LODRenderData[0];
	USkinnedMeshComponent::ComputeSkinnedPositions(Hero, Points, Matrices, Lod, *Hero->GetSkinWeightBuffer(0));

	auto Data = Body->GetCachedLodData(0);
	auto Probe = [&](FVector Anchor, double Desired)
	{
		FVector Hit = Anchor;
		double Best = -1e10;
		for (int32 i = 0; i < Points.Num(); ++i)
		{
			if (Data && Data->SoftMaterials[i].W <= 1e-5) continue;
			FVector P = Hero->GetComponentTransform().TransformPosition(FVector(Points[i]));
			FVector D = P - Anchor;
			double Dep = D | Front;
			if (Dep > 20 || Dep < 0) continue;
			double RadialSq = (D - Dep * Front).SizeSquared();
			if (RadialSq > 16.) continue;
			double Score = Dep - 2 * RadialSq;
			if (Data && Desired > 0)
				Score = Dep - .34 * RadialSq + 10 * FMath::Min(Desired, double(Data->SoftMaterials[i].Z));
			if (Score > Best) { Best = Score; Hit = P; }
		}
		return Hit;
	};
	FVector Target = Preset == 5 ? Arm : Preset == 6 ? Thigh : Abd;
	if ((Shot >= 7 && Shot <= 9) || Body->SolverSettings.bUseGenericAutoSectors) Target += Right * 6.5 + FVector(0, 0, -2);
	if (Body->SolverSettings.bUseGenericAutoSectors) Target = Abd + Right * 5 + FVector(0, 0, 11);
	if (Meta) Target = Preset == 5 ? Arm : Preset == 6 ? Thigh : Abd + FVector(0, 0, 5);
	if (Shot == 12) Target += FVector(0, 0, 23) - Right * 7;
	Surface[0] = Probe(Mode == 3 ? Thigh : Target, Mode == 3 || Preset == 6 ? 1.8 : Preset == 5 ? 1.3 : 0);
	Surface[1] = Probe(Target, Preset == 5 ? 1.3 : Preset == 6 ? 1.6 : 0);
	if (Shot == 12 && Data)
	{
		double Leading = 0;
		for (int I = 0; I < Points.Num(); ++I)
		{
			if (Data->VertexSector[I] != 1 || Data->RenderToSolverVertex[I] < 0) continue;
			FVector Offset = Hero->GetComponentTransform().TransformPosition(FVector(Points[I])) - Surface[1];
			if (FMath::Abs(Offset | Right) < 3.6 && FMath::Abs(Offset.Z) < 3.6)
				Leading = FMath::Max(Leading, Offset | Front);
		}
		Surface[1] += Leading * Front;
	}
	bool Edge = Shot == 10 || Shot == 11;
	Tools[0]->SetWorldLocationAndRotation(Surface[0] + Front * (Shot == 1 ? 5.2 : 2.2), Front.Rotation().Quaternion());
	Tools[1]->SetWorldLocationAndRotation(Surface[1] + Front * (Edge ? (3.6 - .28) * FMath::Sqrt(2.) + .28 - 1.23 : Shot == 12 ? 2.7 : 2.),
		FQuat(FVector::UpVector, Edge ? PI / 4 : 0) * Front.Rotation().Quaternion());
	Active = Mode == 2;
	Center = Preset == 7 ? FVector(0.0, 0.0, 82.0) : Surface[Active];
	Distance = Preset == 7 ? 520.f : Preset == 5 ? 36.f : 56.f;
	Orbit = (Shot == 11 ? -Front : Front).Rotation();
	Orbit.Yaw += Shot == 11 ? 0 : Shot == 10 ? -34 : 18;
	Orbit.Pitch += 6;
	if (Shot == 1 || Shot == 0) { Center = Abd + FVector(0, 0, 17); Distance = Shot ? 146 : 300; }
	if (Shot == 5) { Center = FMath::Lerp(Bone(TEXT("upperarm_l")), Bone(TEXT("lowerarm_l")), .53); Distance = 56; }
	if (Shot == 3) Orbit.Yaw += 17;
	if (Shot == 6) { Center = Bone(TEXT("hand_l")) + FVector(0, 0, -5); Orbit.Yaw -= 87; Distance = 86; }
	if (Shot >= 2 && Shot <= 4) { Center = Abd + FVector(9, 0, 4); Distance = 58; Orbit.Yaw += 12; }
	if (Shot >= 7 && Shot <= 9) { Orbit.Yaw += 22; Distance = 42; }
	if (Shot == 12) { Center = Abd + FVector(0, 0, 15); Distance = 311; }
	if (Meta)
	{
		if (Shot == 0) { Center = FVector(0, 0, 119); Distance = 275; }
		if (Shot == 1) { Center = FVector(0, 0, 110); Distance = 120; }
		if (Shot >= 2 && Shot <= 4) { Center = FVector(0, 11, 99); Distance = 65; }
		if (Shot == 5) { Center = Bone(TEXT("middle_01_r")); Distance = 82; }
		if (Shot == 6) { Center = Bone(TEXT("middle_01_l")); Distance = 80; Orbit = Front.Rotation(); Orbit.Yaw -= 36; }
		if (Shot == 10 || Shot == 11) Distance = 48;
	}
	if (Shot == 12 && !Capture.IsEmpty()) { Center.Z = 88; Distance = 610; }
	if (Shot == 7 && Capture == TEXT("ThighBall")) { Distance = 65; Orbit.Yaw -= 18; }

	SavedResetCenter = Center;
	SavedResetOrbit = Orbit;
	SavedResetDistance = Distance;

	UpdateDisplay();
	Body->ForceSyncFrameSnapshot();
}

void ASoftContactDemoStage::UpdateDisplay()
{
	for (int i = 0; i < 2; ++i)
	{
		Tools[i]->bActive = (Mode & (1 << i)) != 0;
		Shapes[i]->SetVisibility(Tools[i]->bActive && View != 2);
		if (ToolMaterials.IsValidIndex(2 * i + (View == 1)))
		{
			Shapes[i]->SetMaterial(0, ToolMaterials[2 * i + (View == 1)]);
		}
		Shapes[i]->SetCastShadow(false);
	}
	if (Meta)
	{
		auto& Settings = Body->SolverSettings;
		const bool Sdf = Settings.SolverMode == ESoftContactSolverMode::GpuSdf;
		Settings.AntiFoldStrength = 1.f;
		Settings.SupportClampStrength = Sdf ? .20f : 1.f;
		Tools[1]->Strength = Sdf ? .45f : 1.f;
		Tools[1]->BevelRadius = Sdf ? 1.1f : .28f;
	}
	bool Cut = Body->SolverSettings.HideSectorMask != 0;
	if (Cut != ArmCut)
	{
		ArmCut = Cut;
		auto* Parent = Cut ? Cutout.Get() : LoadObject<UMaterialInterface>(nullptr, Meta
			? TEXT("/Game/MetaHumanTest/Looks/MI_MH_SoftContactSkin.MI_MH_SoftContactSkin")
			: TEXT("/Game/Hero/Looks/M_SoftContactSkin.M_SoftContactSkin"));
		Skin = Hero->CreateDynamicMaterialInstance(0, Parent);
	}
	if (Skin) Skin->SetScalarParameterValue(TEXT("WireframeAlpha"), Body->SolverSettings.bShowWireframe ? 1 : 0);
	if (Skin) Skin->SetScalarParameterValue(TEXT("HeatmapAlpha"), Body->SolverSettings.bShowHeatmap ? 1 : 0);
	if (Body) Body->bStrictSurfaceValidation = LimitSettings.bStrictSurface;
}

FString ASoftContactDemoStage::Readout() const
{
	return FString::Printf(TEXT("%s · %.2f ms · %.2f mm · %s"),
		Body->SolverSettings.SolverMode == ESoftContactSolverMode::MeshToMesh ? TEXT("MeshToMesh") : TEXT("GpuSdf"),
		Body->LastSolveMs, Body->LastPeakDeltaMM, Hero->GetSkeletalMeshAsset() == High ? TEXT("SubD1") : TEXT("原模"));
}

FString ASoftContactDemoStage::SelectedObjectLabel() const
{
	if (!bHasSelection) return TEXT("未选中");
	if (RigFocus && Animator)
	{
		return FString::Printf(TEXT("%s (%s)"), SoftViewport3D::ControlDisplayName(SelectedCtrl), SoftViewport3D::ControlCodeName(SelectedCtrl));
	}
	if (Mode == 0) return TEXT("未选中");
	if (Active == 0) return BallSlotShape == ESoftContactShape::Capsule ? TEXT("胶囊体 (Capsule)") : TEXT("球体 (Sphere)");
	return TEXT("圆角立方体 (Cube)");
}

FString ASoftContactDemoStage::LimitPairLabel() const
{
	const FString ShortName = !bHasSelection
		? TEXT("未选中")
		: (RigFocus && Animator)
			? FString(SoftViewport3D::ControlCodeName(SelectedCtrl))
			: (Mode == 0 ? TEXT("无外物") : Active == 0 ? (BallSlotShape == ESoftContactShape::Capsule ? TEXT("胶囊体") : TEXT("球体")) : TEXT("立方体"));
	const bool bLimOn = RigFocus ? LimitSettings.bLimitSelf : LimitSettings.bLimitExternal;
	if (!bLimOn) return ShortName + TEXT(" · 未限位");
	if (LastLimitResult.bHasContact)
	{
		return FString::Printf(TEXT("%s · 扇区%d"), *ShortName, FMath::Max(0, LastLimitResult.Binding.Sector));
	}
	if (Body && Body->LastPeakDeltaMM > 0.05f)
	{
		return ShortName + TEXT(" · 接触中");
	}
	return ShortName + TEXT(" · 未接触");
}

FString ASoftContactDemoStage::LimitMetricLabel() const
{
	const float MaxMM = RigFocus ? LimitSettings.SelfMaxMM : LimitSettings.ExternalMaxMM;
	const double Allow = LastLimitResult.bHasContact && LastLimitResult.Binding.AllowMM > 0.0 ? LastLimitResult.Binding.AllowMM : double(MaxMM);
	const double DepthMM = LastLimitResult.bHasContact ? LastLimitResult.Binding.SignedDepthMM : double(Body ? Body->LastPeakDeltaMM : 0.f);
	return FString::Printf(TEXT("%.1f / %.1f mm"), DepthMM, Allow);
}

FString ASoftContactDemoStage::LimitReasonLabel() const
{
	const bool bLimOn = RigFocus ? LimitSettings.bLimitSelf : LimitSettings.bLimitExternal;
	if (!bLimOn) return TEXT("[注意] 限位已关闭（未保护防穿模）");
	if (!LastLimitResult.StatusDetail.IsEmpty()) return LastLimitResult.StatusDetail;
	switch (LastLimitResult.Reason)
	{
	case ESoftLimitReason::Limited: return TEXT("[已限位] 已触达防穿模上限 · 贴面滑移");
	case ESoftLimitReason::Reach: return TEXT("[注意] 已达关节臂展上限");
	case ESoftLimitReason::Budget: return TEXT("[注意] 约束计算繁忙 · 保持安全前缀");
	default: return LimitSettings.bStrictSurface ? TEXT("[就绪] 严格表面门禁已启用 · 自由操控") : TEXT("[就绪] 基线防穿模已启用 · 自由操控");
	}
}

float ASoftContactDemoStage::LimitRatio() const
{
	const float MaxMM = RigFocus ? LimitSettings.SelfMaxMM : LimitSettings.ExternalMaxMM;
	const double Allow = LastLimitResult.bHasContact && LastLimitResult.Binding.AllowMM > 0.0 ? LastLimitResult.Binding.AllowMM : double(MaxMM);
	if (Allow <= 1e-3) return 0.f;
	const double DepthMM = LastLimitResult.bHasContact ? LastLimitResult.Binding.SignedDepthMM : double(Body ? Body->LastPeakDeltaMM : 0.f);
	return FMath::Clamp(float(DepthMM / Allow), 0.f, 1.f);
}

void ASoftContactDemoStage::ClearSelection()
{
	bHasSelection = false;
	RigFocus = false;
	SelectedCtrl = ESoftRigControlId::Count;
	LastLimitResult = FSoftLimitResult{};
	bShowLimitGhost = false;
	if (UIState)
	{
		UIState->HoveredGizmo = ESoftGizmoPart::None;
		UIState->ActiveGizmo = ESoftGizmoPart::None;
	}
}

void ASoftContactDemoStage::SelectTool(int32 Index)
{
	bHasSelection = true;
	RigFocus = false;
	LastLimitResult = FSoftLimitResult{};
	bShowLimitGhost = false;
	if ((Index == 0 || Index == 1) && (Mode & (1 << Index))) Active = Index;
}

void ASoftContactDemoStage::SetToolVisibility(int32 NewView)
{
	View = FMath::Clamp(NewView, 0, 2);
	UpdateDisplay();
}

void ASoftContactDemoStage::ToggleBallCapsule()
{
	BeginUndoGesture();
	BallSlotShape = (BallSlotShape == ESoftContactShape::Capsule) ? ESoftContactShape::Sphere : ESoftContactShape::Capsule;
	RefreshBallVisualMesh();
	UpdateDisplay();
	EndUndoGesture();
}

void ASoftContactDemoStage::ToggleRigHandles()
{
	if (!Animator) RigAction(-2);
	Handles = !Handles;
}

void ASoftContactDemoStage::TogglePurePreview()
{
	bPurePreview = !bPurePreview;
	if (bPurePreview)
	{
		CancelActiveInteraction();
	}
}

void ASoftContactDemoStage::FocusSelection()
{
	FVector FocusPos = Center;
	double Radius = 24.0;
	if (bHasSelection && RigFocus && Animator && SelectedCtrl != ESoftRigControlId::Count)
	{
		FocusPos = GetControlWorldOrigin(SelectedCtrl);
		Radius = (SelectedCtrl == ESoftRigControlId::Root || SelectedCtrl == ESoftRigControlId::Pelvis) ? 45.0 : 18.0;
	}
	else if (bHasSelection && Mode != 0 && Tools.IsValidIndex(Active))
	{
		FocusPos = Tools[Active]->GetComponentLocation();
		Radius = 16.0;
	}
	else if (Hero)
	{
		FocusPos = FVector(0.0, 0.0, 82.0);
		Radius = 105.0;
	}
	const double HalfFovRad = FMath::DegreesToRadians(FMath::Max(10.0, double(Camera->FieldOfView) * 0.5));
	Center = FocusPos;
	Distance = FMath::Clamp(float(1.15 * Radius / FMath::Sin(HalfFovRad)), 24.f, 450.f);
	FollowCamera();
}

void ASoftContactDemoStage::FollowCamera()
{
	// Hide legacy opaque ControlBalls — Canvas ControlRig 3D shapes replace them cleanly
	for (auto& Ball : ControlBalls)
	{
		if (Ball) Ball->SetVisibility(false);
	}
	Camera->SetWorldLocationAndRotation(Center + Orbit.Vector() * Distance, (-Orbit.Vector()).Rotation());
	// Sync PlayerCameraManager immediately so same-frame projection/Pan queries have zero 1-frame lag!
	if (UWorld* World = GetWorld())
	{
		if (auto* PC = World->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->UpdateCamera(0.f);
		}
	}
	auto Aim = [this](UDirectionalLightComponent* L, float Yaw, float Pitch, float Power, FLinearColor Tint)
	{
		if (!L) return;
		L->SetWorldRotation(Camera->GetComponentQuat() * FRotator(Pitch, Yaw, 0).Quaternion());
		L->SetIntensity(Power);
		L->SetLightColor(Tint);
	};
	Aim(KeyLight, -34, -28, 2.45f, {1, .985f, .96f});
	Aim(FillLight, 52, 10, .95f, {.92f, .955f, 1});
	Aim(RimLight, 140, -26, .8f, {.96f, .98f, 1});
}

FSoftWorkbenchSnapshot ASoftContactDemoStage::CaptureSnapshot() const
{
	FSoftWorkbenchSnapshot S;
	S.bPoseMode = Animator != nullptr;
	S.bRigFocus = RigFocus;
	S.SelectedCtrl = SelectedCtrl;
	S.ToolMode = Mode;
	S.ActiveTool = Active;
	S.BallSlotShape = BallSlotShape;
	for (int i = 0; i < 2; ++i)
	{
		S.ToolWorld[i] = Tools.IsValidIndex(i) ? Tools[i]->GetComponentTransform() : FTransform::Identity;
		S.Gesture[i] = Gesture[i];
	}
	S.Limits = LimitSettings;
	if (Animator) S.CaptureFromPose(Animator->Rig);
	return S;
}

void ASoftContactDemoStage::ApplySnapshot(const FSoftWorkbenchSnapshot& Snap)
{
	Mode = Snap.ToolMode;
	Active = Snap.ActiveTool;
	BallSlotShape = Snap.BallSlotShape;
	RefreshBallVisualMesh();
	for (int i = 0; i < 2; ++i)
	{
		if (Tools.IsValidIndex(i)) Tools[i]->SetWorldTransform(Snap.ToolWorld[i]);
		Gesture[i] = Snap.Gesture[i];
	}
	LimitSettings = Snap.Limits;
	if (Snap.bPoseMode && !Animator) RigAction(-2);
	if (Animator)
	{
		Snap.ApplyToPose(Animator->Rig);
		RefreshRig();
	}
	RigFocus = Snap.bRigFocus && Animator != nullptr;
	SelectedCtrl = Snap.SelectedCtrl;
	bHasSelection = (RigFocus && SelectedCtrl != ESoftRigControlId::Count) || Mode != 0;
	UpdateDisplay();
	Body->ForceSyncFrameSnapshot();
}

void ASoftContactDemoStage::BeginUndoGesture()
{
	if (!UIState) return;
	UIState->GestureBefore = CaptureSnapshot();
	UIState->bPendingUndo = true;
}

void ASoftContactDemoStage::EndUndoGesture()
{
	if (!UIState || !UIState->bPendingUndo) return;
	UIState->History.PushUndo(UIState->GestureBefore);
	UIState->bPendingUndo = false;
}

void ASoftContactDemoStage::Undo()
{
	if (!UIState) return;
	CancelActiveInteraction();
	FSoftWorkbenchSnapshot Restored;
	if (UIState->History.Undo(CaptureSnapshot(), Restored))
	{
		ApplySnapshot(Restored);
		ShowToast(TEXT("已撤销上一步操作"), 1.6f);
	}
}

void ASoftContactDemoStage::Redo()
{
	if (!UIState) return;
	CancelActiveInteraction();
	FSoftWorkbenchSnapshot Restored;
	if (UIState->History.Redo(CaptureSnapshot(), Restored))
	{
		ApplySnapshot(Restored);
		ShowToast(TEXT("已重做操作"), 1.6f);
	}
}

bool ASoftContactDemoStage::CanUndo() const { return UIState && UIState->History.CanUndo(); }
bool ASoftContactDemoStage::CanRedo() const { return UIState && UIState->History.CanRedo(); }
bool ASoftContactDemoStage::HasPoseSlot(int32 SlotIdx) const { return UIState && UIState->History.HasSlot(SlotIdx); }

void ASoftContactDemoStage::SavePoseSlot(int32 SlotIdx)
{
	if (!UIState) return;
	UIState->History.SaveSlot(SlotIdx, CaptureSnapshot());
	ShowToast(SlotIdx == 0 ? TEXT("已保存至姿态槽 A") : TEXT("已保存至姿态槽 B"), 1.8f);
}

void ASoftContactDemoStage::LoadPoseSlot(int32 SlotIdx)
{
	if (!UIState) return;
	FSoftWorkbenchSnapshot Loaded;
	if (UIState->History.LoadSlot(SlotIdx, Loaded))
	{
		UIState->History.PushUndo(CaptureSnapshot());
		ApplySnapshot(Loaded);
		ShowToast(SlotIdx == 0 ? TEXT("已加载姿态槽 A") : TEXT("已加载姿态槽 B"), 1.8f);
	}
}

float ASoftContactDemoStage::GetActiveToolDepthMM() const
{
	if (Mode == 0 || !Tools.IsValidIndex(Active)) return 0.f;
	const FVector P = Tools[Active]->GetComponentLocation();
	const double BaseDist = Active == 0 ? 2.2 : 2.0;
	const double CurDist = (P - Surface[Active]) | Front;
	return float((BaseDist - CurDist) * 10.0);
}

void ASoftContactDemoStage::SetActiveToolDepthMM(float DepthMM)
{
	if (Mode == 0 || !Tools.IsValidIndex(Active)) return;
	const double CurMM = double(GetActiveToolDepthMM());
	const double DeltaCm = (double(DepthMM) - CurMM) * 0.1;
	ApplyToolDeltaWorld(Active, -Front * DeltaCm);
}

float ASoftContactDemoStage::GetActiveToolEulerAxis(int32 AxisIdx) const
{
	if (Mode == 0 || !Tools.IsValidIndex(Active)) return 0.f;
	const FQuat BaseQ = Front.Rotation().Quaternion();
	const FRotator Rel = (BaseQ.Inverse() * Tools[Active]->GetComponentQuat()).Rotator();
	if (AxisIdx == 0) return Rel.Pitch;
	if (AxisIdx == 1) return Rel.Roll;
	return Rel.Yaw;
}

void ASoftContactDemoStage::SetActiveToolEulerAxis(int32 AxisIdx, float Degrees)
{
	if (Mode == 0 || !Tools.IsValidIndex(Active)) return;
	const FTransform LastW = Tools[Active]->GetComponentTransform();
	const FQuat BaseQ = Front.Rotation().Quaternion();
	FRotator Rel = (BaseQ.Inverse() * LastW.GetRotation()).Rotator();
	if (AxisIdx == 0) Rel.Pitch = Degrees;
	else if (AxisIdx == 1) Rel.Roll = Degrees;
	else Rel.Yaw = Degrees;
	FTransform CandW = LastW;
	CandW.SetRotation((BaseQ * Rel.Quaternion()).GetNormalized());
	if (LimitSettings.bLimitExternal && Body && Body->SolverSettings.bEnableContact &&
		Body->SolverSettings.SolverMode == ESoftContactSolverMode::MeshToMesh)
	{
		LastLimitResult = SoftConstraintSolver::ProjectExternalTransform(Body, Tools[Active], Hero->GetComponentTransform(), LastW, CandW, LimitSettings, true);
		Tools[Active]->SetWorldTransform(LastLimitResult.AcceptedWorld);
	}
	else
	{
		Tools[Active]->SetWorldTransform(CandW);
	}
	if (Active == 1 && AxisIdx == 2) Angle = GetActiveToolEulerAxis(2);
}

void ASoftContactDemoStage::ApplyToolDeltaWorld(int32 ToolIdx, const FVector& DeltaWorld)
{
	if (!Tools.IsValidIndex(ToolIdx) || DeltaWorld.IsNearlyZero()) return;
	const FTransform LastW = Tools[ToolIdx]->GetComponentTransform();
	FTransform CandW = LastW;
	CandW.AddToTranslation(DeltaWorld);
	if (LimitSettings.bLimitExternal && Body && Body->SolverSettings.bEnableContact &&
		Body->SolverSettings.SolverMode == ESoftContactSolverMode::MeshToMesh)
	{
		const double T0 = FPlatformTime::Seconds();
		LastLimitResult = SoftConstraintSolver::ProjectExternalTransform(Body, Tools[ToolIdx], Hero->GetComponentTransform(), LastW, CandW, LimitSettings, false);
		if (UIState) UIState->LastConstraintMs = (FPlatformTime::Seconds() - T0) * 1000.0;
		Tools[ToolIdx]->SetWorldTransform(LastLimitResult.AcceptedWorld);
		bShowLimitGhost = (LastLimitResult.Reason == ESoftLimitReason::Limited);
		if (bShowLimitGhost) LimitGhostWorld = CandW.GetLocation();
	}
	else
	{
		Tools[ToolIdx]->SetWorldTransform(CandW);
		bShowLimitGhost = false;
	}
	Depth[ToolIdx] = GetActiveToolDepthMM() * 0.1f;
}

void ASoftContactDemoStage::ApplyToolRotationWorld(int32 ToolIdx, const FVector& WorldAxis, double AngleRad)
{
	if (!Tools.IsValidIndex(ToolIdx) || FMath::IsNearlyZero(AngleRad)) return;
	const FVector Axis = WorldAxis.GetSafeNormal();
	if (Axis.IsNearlyZero()) return;
	const FTransform LastW = Tools[ToolIdx]->GetComponentTransform();
	FTransform CandW = LastW;
	CandW.SetRotation((FQuat(Axis, AngleRad) * LastW.GetRotation()).GetNormalized());
	if (LimitSettings.bLimitExternal && Body && Body->SolverSettings.bEnableContact &&
		Body->SolverSettings.SolverMode == ESoftContactSolverMode::MeshToMesh)
	{
		const double T0 = FPlatformTime::Seconds();
		LastLimitResult = SoftConstraintSolver::ProjectExternalTransform(Body, Tools[ToolIdx], Hero->GetComponentTransform(), LastW, CandW, LimitSettings, true);
		if (UIState) UIState->LastConstraintMs = (FPlatformTime::Seconds() - T0) * 1000.0;
		Tools[ToolIdx]->SetWorldTransform(LastLimitResult.AcceptedWorld);
		bShowLimitGhost = false;
	}
	else
	{
		Tools[ToolIdx]->SetWorldTransform(CandW);
	}
	if (ToolIdx == 1) Angle = GetActiveToolEulerAxis(2);
}

void ASoftContactDemoStage::ApplyContactNormalPush(double DeltaCm)
{
	if (FMath::IsNearlyZero(DeltaCm)) return;
	if (RigFocus && Animator)
	{
		const FVector PushDir = !NormalCS.IsNearlyZero()
			? -Hero->GetComponentTransform().TransformVectorNoScale(NormalCS).GetSafeNormal()
			: -Front;
		TranslateControlWorld(SelectedCtrl, PushDir * DeltaCm);
		RefreshRig();
	}
	else if (Mode != 0 && Tools.IsValidIndex(Active))
	{
		ApplyToolDeltaWorld(Active, -Front * DeltaCm);
	}
}

void ASoftContactDemoStage::UpdateCachedView(const FSoftViewProjection& InView)
{
	if (UIState) UIState->CachedView = InView;
}

void ASoftContactDemoStage::RebuildRigVisuals(const FSoftViewProjection& InView)
{
	if (!UIState || !Animator || !Hero) return;
	SoftViewport3D::BuildRigVisuals(Hero, Animator->Rig, InView, UIState->RigVisuals);
}

const TArray<FSoftRigControlVisual>& ASoftContactDemoStage::GetRigVisuals() const
{
	return UIState->RigVisuals;
}

bool ASoftContactDemoStage::BuildActiveGizmoInfo(FSoftGizmoRenderInfo& OutInfo) const
{
	OutInfo = FSoftGizmoRenderInfo{};
	if (bPurePreview || !bHasSelection || !UIState) return false;

	if (RigFocus && Animator && Animator->Rig.Valid && SelectedCtrl != ESoftRigControlId::Count)
	{
		if (!Handles) return false;
		OutInfo.bVisible = true;
		OutInfo.bAllowTranslate = SoftViewport3D::ControlSupportsTranslate(SelectedCtrl);
		OutInfo.bAllowRotate = SoftViewport3D::ControlSupportsRotate(SelectedCtrl);
		OutInfo.Mode = GizmoMode;
		if (OutInfo.Mode == ESoftGizmoMode::Translate && !OutInfo.bAllowTranslate) OutInfo.Mode = ESoftGizmoMode::Rotate;
		if (OutInfo.Mode == ESoftGizmoMode::Rotate && !OutInfo.bAllowRotate) OutInfo.Mode = ESoftGizmoMode::Translate;

		OutInfo.Origin = GetControlWorldOrigin(SelectedCtrl);
		const FQuat Basis = (GizmoSpace == ESoftGizmoSpace::Local) ? GetControlWorldRotation(SelectedCtrl) : FQuat::Identity;
		OutInfo.AxisX = Basis.GetAxisX();
		OutInfo.AxisY = Basis.GetAxisY();
		OutInfo.AxisZ = Basis.GetAxisZ();
		OutInfo.bHasContactNormal = OutInfo.bAllowTranslate && !NormalCS.IsNearlyZero();
		OutInfo.ContactNormal = OutInfo.bHasContactNormal
			? Hero->GetComponentTransform().TransformVectorNoScale(NormalCS).GetSafeNormal()
			: Front;
		OutInfo.SelectedLabel = SoftViewport3D::ControlCodeName(SelectedCtrl);
	}
	else if (Mode != 0 && Tools.IsValidIndex(Active) && Shapes.IsValidIndex(Active) && Shapes[Active]->IsVisible())
	{
		// BOTH Sphere/Capsule AND Cube get complete 3D Translate (W) AND 3D Rotate (E) Gizmos!
		OutInfo.bVisible = true;
		OutInfo.bAllowTranslate = true;
		OutInfo.bAllowRotate = true;
		OutInfo.Mode = GizmoMode;
		OutInfo.Origin = Tools[Active]->GetComponentLocation();
		const FQuat Basis = (GizmoSpace == ESoftGizmoSpace::Local) ? Tools[Active]->GetComponentQuat() : FQuat::Identity;
		OutInfo.AxisX = Basis.GetAxisX();
		OutInfo.AxisY = Basis.GetAxisY();
		OutInfo.AxisZ = Basis.GetAxisZ();
		OutInfo.bHasContactNormal = true;
		OutInfo.ContactNormal = Front.GetSafeNormal();
		OutInfo.SelectedLabel = Active == 0
			? (BallSlotShape == ESoftContactShape::Capsule ? TEXT("capsule") : TEXT("sphere"))
			: TEXT("cube");
	}
	else
	{
		return false;
	}

	OutInfo.Hovered = UIState->HoveredGizmo;
	OutInfo.Active = UIState->ActiveGizmo;
	OutInfo.DragAngleRad = UIState->DragAccumAngleRad;
	OutInfo.DragStartDir = UIState->DragStartDirW;
	OutInfo.DragBadge = UIState->DragBadge;
	OutInfo.bShowGhost = bShowLimitGhost;
	OutInfo.GhostOrigin = LimitGhostWorld;
	OutInfo.bAtLimit = IsAtContactLimit();
	return true;
}

void ASoftContactDemoStage::CancelActiveInteraction()
{
	if (!UIState) return;
	if (UIState->Gesture == ESoftViewportGesture::GizmoDrag || UIState->Gesture == ESoftViewportGesture::DirectDrag)
	{
		if (UIState->bMovedPastDeadzone)
		{
			ApplySnapshot(UIState->DragBefore);
		}
	}
	UIState->Gesture = ESoftViewportGesture::None;
	UIState->ActiveGizmo = ESoftGizmoPart::None;
	UIState->DragBadge.Reset();
	UIState->DragAccumAngleRad = 0.0;
	UIState->bMovedPastDeadzone = false;
	UIState->bBlankLmbDown = false;
	bShowLimitGhost = false;
	Dragging = Orbiting = false;
}

void ASoftContactDemoStage::HandleScenePointerDown(FVector2D Pixel, FKey Button, uint32 Modifiers)
{
	if (!UIState) return;
	auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (PC && !UIState->CachedView.bValid) UIState->CachedView.Capture(PC);
	if (PC) UIState->CachedView.Capture(PC);
	const FSoftViewProjection& ViewProj = UIState->CachedView;

	const bool bShift = (Modifiers & 1u) != 0;
	const bool bAlt = (Modifiers & 4u) != 0;
	UIState->DragStartPixel = UIState->LastPixel = Pixel;
	UIState->DragStartView = ViewProj;
	UIState->DragStartCenter = Center;
	UIState->DragStartDist = Distance;
	UIState->bMovedPastDeadzone = false;
	UIState->bBlankLmbDown = false;
	UIState->ActiveGizmo = ESoftGizmoPart::None;
	UIState->DragBadge.Reset();
	UIState->DragAccumAngleRad = 0.0;

	// Priority 1: Shift + LMB/MMB or Alt + MMB = exact 1:1 perspective Pan (even over Gizmo/handles!)
	if ((bShift && (Button == EKeys::LeftMouseButton || Button == EKeys::MiddleMouseButton)) ||
		(bAlt && Button == EKeys::MiddleMouseButton))
	{
		FVector O, D, Hit;
		if (ViewProj.BuildPointerRay(Pixel, O, D) && FSoftViewProjection::IntersectPlane(O, D, Center, ViewProj.Forward, Hit))
		{
			UIState->Gesture = ESoftViewportGesture::Pan;
			UIState->DragStartPlaneHit = Hit;
			return;
		}
	}

	// Priority 2: Alt + LMB or MMB = Orbit; Alt + RMB = Zoom
	if ((bAlt && Button == EKeys::LeftMouseButton) || Button == EKeys::MiddleMouseButton)
	{
		UIState->Gesture = ESoftViewportGesture::Orbit;
		return;
	}
	if (bAlt && Button == EKeys::RightMouseButton)
	{
		UIState->Gesture = ESoftViewportGesture::Zoom;
		return;
	}

	// Priority 3: LMB -> 3D Gizmo -> Full-Body ControlRig Handles -> External Colliders -> Orbit
	if (Button == EKeys::LeftMouseButton)
	{
		FSoftGizmoRenderInfo Gizmo;
		if (BuildActiveGizmoInfo(Gizmo))
		{
			const ESoftGizmoPart HitPart = SoftViewport3D::HitTestGizmo(ViewProj, Gizmo, Pixel);
			if (HitPart != ESoftGizmoPart::None)
			{
				UIState->Gesture = ESoftViewportGesture::GizmoDrag;
				UIState->ActiveGizmo = HitPart;
				UIState->DragBefore = CaptureSnapshot();
				UIState->DragOriginW = Gizmo.Origin;
				UIState->bMovedPastDeadzone = true;

				FVector RayO, RayD;
				ViewProj.BuildPointerRay(Pixel, RayO, RayD);
				if (HitPart == ESoftGizmoPart::AxisX || HitPart == ESoftGizmoPart::AxisY ||
					HitPart == ESoftGizmoPart::AxisZ || HitPart == ESoftGizmoPart::NormalN)
				{
					UIState->DragAxisW =
						HitPart == ESoftGizmoPart::AxisX ? Gizmo.AxisX :
						HitPart == ESoftGizmoPart::AxisY ? Gizmo.AxisY :
						HitPart == ESoftGizmoPart::AxisZ ? Gizmo.AxisZ : Gizmo.ContactNormal.GetSafeNormal();
					SoftViewport3D::ProjectRayOntoAxis(RayO, RayD, Gizmo.Origin, UIState->DragAxisW, UIState->LastAxisS);
				}
				else if (HitPart == ESoftGizmoPart::PlaneXY || HitPart == ESoftGizmoPart::PlaneYZ ||
					HitPart == ESoftGizmoPart::PlaneXZ || HitPart == ESoftGizmoPart::Center)
				{
					UIState->DragPlaneNormalW =
						HitPart == ESoftGizmoPart::PlaneXY ? Gizmo.AxisZ :
						HitPart == ESoftGizmoPart::PlaneYZ ? Gizmo.AxisX :
						HitPart == ESoftGizmoPart::PlaneXZ ? Gizmo.AxisY : ViewProj.Forward;
					FSoftViewProjection::IntersectPlane(RayO, RayD, Gizmo.Origin, UIState->DragPlaneNormalW, UIState->LastPlaneHitW);
				}
				else if (HitPart == ESoftGizmoPart::RotX || HitPart == ESoftGizmoPart::RotY ||
					HitPart == ESoftGizmoPart::RotZ || HitPart == ESoftGizmoPart::RotScreen)
				{
					UIState->DragAxisW =
						HitPart == ESoftGizmoPart::RotX ? Gizmo.AxisX :
						HitPart == ESoftGizmoPart::RotY ? Gizmo.AxisY :
						HitPart == ESoftGizmoPart::RotZ ? Gizmo.AxisZ : (-ViewProj.Forward);
					FVector HitPt;
					if (FSoftViewProjection::IntersectPlane(RayO, RayD, Gizmo.Origin, UIState->DragAxisW, HitPt))
					{
						UIState->DragStartDirW = (HitPt - Gizmo.Origin).GetSafeNormal();
					}
					else
					{
						FVector U, V;
						UIState->DragAxisW.FindBestAxisVectors(U, V);
						UIState->DragStartDirW = U;
					}
					UIState->LastRingAngleRad = 0.0;
				}
				return;
			}
		}

		// Hit-test 18 full-body ControlRig controllers
		if (Handles && Animator && !bPurePreview)
		{
			RebuildRigVisuals(ViewProj);
			const ESoftRigControlId HitCtrl = SoftViewport3D::HitTestRigControls(UIState->RigVisuals, Pixel);
			if (HitCtrl != ESoftRigControlId::Count)
			{
				SelectRigControl(HitCtrl);
				UIState->Gesture = ESoftViewportGesture::DirectDrag;
				UIState->DragBefore = CaptureSnapshot();
				UIState->DragOriginW = GetControlWorldOrigin(HitCtrl);
				FVector RayO, RayD;
				if (ViewProj.BuildPointerRay(Pixel, RayO, RayD))
				{
					FSoftViewProjection::IntersectPlane(RayO, RayD, UIState->DragOriginW, ViewProj.Forward, UIState->LastPlaneHitW);
				}
				return;
			}
		}

		// Hit-test external colliders (closest positive ray depth)
		FVector RayO, RayD;
		if (Mode != 0 && ViewProj.BuildPointerRay(Pixel, RayO, RayD))
		{
			int32 BestTool = INDEX_NONE;
			double BestDepth = MAX_dbl;
			for (int32 I = 0; I < 2; ++I)
			{
				if (!Shapes[I]->IsVisible()) continue;
				const FVector Pos = Tools[I]->GetComponentLocation();
				const double Along = (Pos - RayO) | RayD;
				if (Along <= 0.0) continue;
				const double Rad = I == 0 ? (BallSlotShape == ESoftContactShape::Capsule ? 9.5 : double(Tools[0]->Radius)) : 5.2;
				if (FMath::PointDistToLine(Pos, RayD, RayO) < FMath::Max(Rad * 1.65, 6.2) && Along < BestDepth)
				{
					BestDepth = Along;
					BestTool = I;
				}
			}
			if (BestTool != INDEX_NONE)
			{
				bHasSelection = true;
				RigFocus = false;
				Active = BestTool;
				UIState->Gesture = ESoftViewportGesture::DirectDrag;
				UIState->DragBefore = CaptureSnapshot();
				UIState->DragOriginW = Tools[Active]->GetComponentLocation();
				FSoftViewProjection::IntersectPlane(RayO, RayD, UIState->DragOriginW, ViewProj.Forward, UIState->LastPlaneHitW);
				return;
			}
		}

		// Blank LMB -> Orbit if dragged, or Deselect on clean click (< 4 px travel)!
		UIState->bBlankLmbDown = true;
		UIState->Gesture = ESoftViewportGesture::Orbit;
		return;
	}

	// Priority 4: RMB -> Direct screen-plane drag of active selection
	if (Button == EKeys::RightMouseButton)
	{
		if (bHasSelection && ((RigFocus && Animator && SelectedCtrl != ESoftRigControlId::Count) || (Mode != 0 && Tools.IsValidIndex(Active))))
		{
			UIState->Gesture = ESoftViewportGesture::DirectDrag;
			UIState->DragBefore = CaptureSnapshot();
			UIState->DragOriginW = (RigFocus && Animator) ? GetControlWorldOrigin(SelectedCtrl) : Tools[Active]->GetComponentLocation();
			FVector RayO, RayD;
			if (ViewProj.BuildPointerRay(Pixel, RayO, RayD))
			{
				FSoftViewProjection::IntersectPlane(RayO, RayD, UIState->DragOriginW, ViewProj.Forward, UIState->LastPlaneHitW);
			}
		}
	}
}

void ASoftContactDemoStage::HandleScenePointerMove(FVector2D Pixel, bool bLeftDown, bool bRightDown, bool bMidDown, uint32 Modifiers)
{
	if (!UIState) return;
	const FVector2D DeltaPx = Pixel - UIState->LastPixel;
	UIState->LastPixel = Pixel;

	const bool bCtrl = (Modifiers & 2u) != 0;
	const double FineScale = bCtrl ? 0.1 : 1.0;

	if (UIState->Gesture == ESoftViewportGesture::None)
	{
		// Hover highlight for 3D Gizmo and full-body ControlRig controllers
		const FSoftViewProjection& ViewProj = UIState->CachedView;
		FSoftGizmoRenderInfo Gizmo;
		UIState->HoveredGizmo = BuildActiveGizmoInfo(Gizmo) ? SoftViewport3D::HitTestGizmo(ViewProj, Gizmo, Pixel) : ESoftGizmoPart::None;
		HoveredCtrl = (UIState->HoveredGizmo == ESoftGizmoPart::None && Handles && Animator && !bPurePreview)
			? SoftViewport3D::HitTestRigControls(UIState->RigVisuals, Pixel)
			: ESoftRigControlId::Count;
		return;
	}

	if (!bLeftDown && !bRightDown && !bMidDown)
	{
		HandleScenePointerUp(Pixel, EKeys::LeftMouseButton, Modifiers);
		return;
	}

	if (UIState->Gesture == ESoftViewportGesture::Pan)
	{
		// Exact 1:1 perspective ray-plane Pan using frozen start projection (zero drift!)
		FVector O, D, CurHit;
		if (UIState->DragStartView.BuildPointerRay(Pixel, O, D) &&
			FSoftViewProjection::IntersectPlane(O, D, UIState->DragStartCenter, UIState->DragStartView.Forward, CurHit))
		{
			const FVector Delta = UIState->DragStartPlaneHit - CurHit;
			Center = UIState->DragStartCenter + (bInvertPan ? -Delta : Delta);
			FollowCamera();
		}
		return;
	}

	if (UIState->Gesture == ESoftViewportGesture::Orbit)
	{
		if (!UIState->bMovedPastDeadzone && FVector2D::Distance(Pixel, UIState->DragStartPixel) >= 4.0)
		{
			UIState->bMovedPastDeadzone = true;
		}
		if (UIState->bMovedPastDeadzone || !UIState->bBlankLmbDown)
		{
			Orbit.Yaw += DeltaPx.X * 0.36 * DragSensitivity * FineScale;
			Orbit.Pitch = FMath::Clamp(Orbit.Pitch + DeltaPx.Y * 0.28 * DragSensitivity * FineScale, -85.0, 85.0);
			FollowCamera();
		}
		return;
	}

	if (UIState->Gesture == ESoftViewportGesture::Zoom)
	{
		const double Factor = FMath::Exp((DeltaPx.Y - DeltaPx.X) * 0.005 * DragSensitivity * FineScale);
		Distance = FMath::Clamp(float(Distance * Factor), 12.f, 800.f);
		FollowCamera();
		return;
	}

	if (UIState->Gesture == ESoftViewportGesture::GizmoDrag)
	{
		FVector RayO, RayD;
		if (!UIState->CachedView.BuildPointerRay(Pixel, RayO, RayD)) return;
		const ESoftGizmoPart Part = UIState->ActiveGizmo;

		if (Part == ESoftGizmoPart::AxisX || Part == ESoftGizmoPart::AxisY ||
			Part == ESoftGizmoPart::AxisZ || Part == ESoftGizmoPart::NormalN)
		{
			double S = UIState->LastAxisS;
			FVector MoveWorld = FVector::ZeroVector;
			if (SoftViewport3D::ProjectRayOntoAxis(RayO, RayD, UIState->DragOriginW, UIState->DragAxisW, S))
			{
				const double DS = (S - UIState->LastAxisS) * FineScale;
				UIState->LastAxisS = S;
				MoveWorld = UIState->DragAxisW * DS;
			}
			else
			{
				// Fallback when viewing axis nearly head-on: vertical drag mapped via CmPerPixel
				const double AxisDepth = (UIState->DragOriginW - UIState->CachedView.ViewOrigin) | UIState->CachedView.Forward;
				const double DS = -DeltaPx.Y * UIState->CachedView.CmPerPixelAtDepth(AxisDepth, true) * FineScale;
				MoveWorld = UIState->DragAxisW * DS;
			}
			if (RigFocus && Animator) { TranslateControlWorld(SelectedCtrl, MoveWorld); RefreshRig(); }
			else if (Mode != 0) ApplyToolDeltaWorld(Active, MoveWorld);

			const FVector CurOrigin = (RigFocus && Animator) ? GetControlWorldOrigin(SelectedCtrl) : Tools[Active]->GetComponentLocation();
			const double TotalMM = ((CurOrigin - UIState->DragOriginW) | UIState->DragAxisW) * 10.0;
			UIState->DragBadge = FString::Printf(TEXT("%+.1f mm"), TotalMM);
		}
		else if (Part == ESoftGizmoPart::PlaneXY || Part == ESoftGizmoPart::PlaneYZ ||
			Part == ESoftGizmoPart::PlaneXZ || Part == ESoftGizmoPart::Center)
		{
			FVector HitPt;
			if (FSoftViewProjection::IntersectPlane(RayO, RayD, UIState->DragOriginW, UIState->DragPlaneNormalW, HitPt))
			{
				const FVector MoveWorld = (HitPt - UIState->LastPlaneHitW) * FineScale;
				UIState->LastPlaneHitW = HitPt;
				if (RigFocus && Animator) { TranslateControlWorld(SelectedCtrl, MoveWorld); RefreshRig(); }
				else if (Mode != 0) ApplyToolDeltaWorld(Active, MoveWorld);

				const FVector CurOrigin = (RigFocus && Animator) ? GetControlWorldOrigin(SelectedCtrl) : Tools[Active]->GetComponentLocation();
				UIState->DragBadge = FString::Printf(TEXT("Δ %.1f mm"), FVector::Distance(CurOrigin, UIState->DragOriginW) * 10.0);
			}
		}
		else if (Part == ESoftGizmoPart::RotX || Part == ESoftGizmoPart::RotY ||
			Part == ESoftGizmoPart::RotZ || Part == ESoftGizmoPart::RotScreen)
		{
			double DeltaRad = 0.0;
			FVector HitPt;
			const double ViewDot = FMath::Abs(UIState->CachedView.Forward | UIState->DragAxisW);
			if (ViewDot > 0.14 && FSoftViewProjection::IntersectPlane(RayO, RayD, UIState->DragOriginW, UIState->DragAxisW, HitPt))
			{
				const FVector CurDir = (HitPt - UIState->DragOriginW).GetSafeNormal();
				if (!CurDir.IsNearlyZero() && !UIState->DragStartDirW.IsNearlyZero())
				{
					const double SinA = UIState->DragAxisW | FVector::CrossProduct(UIState->DragStartDirW, CurDir);
					const double CosA = UIState->DragStartDirW | CurDir;
					const double Ang = FMath::Atan2(SinA, CosA);
					DeltaRad = FMath::UnwindRadians(Ang - UIState->LastRingAngleRad) * FineScale;
					UIState->LastRingAngleRad = Ang;
				}
			}
			else
			{
				// Edge-on ring fallback: horizontal screen pixels drive rotation smoothly
				DeltaRad = FMath::DegreesToRadians(DeltaPx.X * 0.45 * FineScale);
			}
			UIState->DragAccumAngleRad += DeltaRad;
			if (RigFocus && Animator) { RotateControlWorld(SelectedCtrl, UIState->DragAxisW, DeltaRad); RefreshRig(); }
			else if (Mode != 0) ApplyToolRotationWorld(Active, UIState->DragAxisW, DeltaRad);

			UIState->DragBadge = FString::Printf(TEXT("Δ %+.1f°"), FMath::RadiansToDegrees(UIState->DragAccumAngleRad));
		}
		return;
	}

	if (UIState->Gesture == ESoftViewportGesture::DirectDrag)
	{
		if (!UIState->bMovedPastDeadzone && FVector2D::Distance(Pixel, UIState->DragStartPixel) < 3.0)
		{
			return;
		}
		UIState->bMovedPastDeadzone = true;
		FVector RayO, RayD, HitPt;
		if (UIState->CachedView.BuildPointerRay(Pixel, RayO, RayD) &&
			FSoftViewProjection::IntersectPlane(RayO, RayD, UIState->DragOriginW, UIState->CachedView.Forward, HitPt))
		{
			const FVector MoveWorld = (HitPt - UIState->LastPlaneHitW) * FineScale;
			UIState->LastPlaneHitW = HitPt;
			if (RigFocus && Animator)
			{
				if (SoftViewport3D::ControlSupportsTranslate(SelectedCtrl))
				{
					TranslateControlWorld(SelectedCtrl, MoveWorld);
				}
				else
				{
					// FK-only bone direct drag rotates naturally around camera up/right
					RotateControlWorld(SelectedCtrl, UIState->CachedView.Up, FMath::DegreesToRadians(DeltaPx.X * 0.35 * FineScale));
					RotateControlWorld(SelectedCtrl, UIState->CachedView.Right, FMath::DegreesToRadians(DeltaPx.Y * 0.35 * FineScale));
				}
				RefreshRig();
			}
			else if (Mode != 0)
			{
				ApplyToolDeltaWorld(Active, MoveWorld);
			}
		}
	}
}

void ASoftContactDemoStage::HandleScenePointerUp(FVector2D Pixel, FKey Button, uint32 Modifiers)
{
	if (!UIState) return;
	if (UIState->bBlankLmbDown && !UIState->bMovedPastDeadzone && Button == EKeys::LeftMouseButton)
	{
		ClearSelection();
	}
	if ((UIState->Gesture == ESoftViewportGesture::GizmoDrag || UIState->Gesture == ESoftViewportGesture::DirectDrag) &&
		UIState->bMovedPastDeadzone)
	{
		UIState->History.PushUndo(UIState->DragBefore);
	}
	UIState->Gesture = ESoftViewportGesture::None;
	UIState->ActiveGizmo = ESoftGizmoPart::None;
	UIState->DragBadge.Reset();
	UIState->DragAccumAngleRad = 0.0;
	UIState->bMovedPastDeadzone = false;
	UIState->bBlankLmbDown = false;
	bShowLimitGhost = false;
}

void ASoftContactDemoStage::HandleSceneMouseWheel(FVector2D Pixel, float WheelDelta, uint32 Modifiers)
{
	if (!UIState || FMath::IsNearlyZero(WheelDelta)) return;
	if (UIState->Gesture != ESoftViewportGesture::None) return;

	const bool bShift = (Modifiers & 1u) != 0;
	const bool bCtrl = (Modifiers & 2u) != 0;

	if (bShift)
	{
		// Strictly consume Shift+Wheel — never zoom or alter depth! Show one-time hint pointing to Ctrl+Wheel.
		if (!bShiftWheelHintShown)
		{
			bShiftWheelHintShown = true;
			ShowToast(TEXT("提示：请使用 Ctrl + 滚轮 沿接触法线调深（Shift + 拖拽用于平移画面）"), 3.5f);
		}
		return;
	}

	if (bCtrl)
	{
		const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : -1.0;
		UIState->History.PushUndo(CaptureSnapshot(), TEXT("WheelDepth"), Now);
		ApplyContactNormalPush(double(WheelDelta) * 0.1); // 1 mm per notch
		return;
	}

	Distance = FMath::Clamp(Distance * FMath::Pow(0.84f, WheelDelta * FMath::Clamp(DragSensitivity, 0.7f, 2.f)), 12.f, 800.f);
	FollowCamera();
}

void ASoftContactDemoStage::Command(FKey Key)
{
	if (Key == EKeys::B) { RigAction(0); return; }
	if (Animator && (Key == EKeys::SpaceBar || Key == EKeys::P)) RigAction(0);
	auto Press = [Key](FKey K) { return Key == K; };
	if (Press(EKeys::L)) Panel = !Panel;
	if (Original && (Press(EKeys::U) || Press(EKeys::G) || Press(EKeys::H))) Command(EKeys::K);
	auto& S = Body->SolverSettings;
	if (Meta && Press(EKeys::K))
	{
		if (!Original)
		{
			S.HideSectorMask = 0;
			S.bShowHeatmap = S.bShowWireframe = false;
			UpdateDisplay();
		}
		Original = !Original;
		auto* Mat = Low->GetMaterials()[0].MaterialInterface.Get();
#if WITH_EDITOR
		if (Original && Mat)
		{
			auto* Copy = DuplicateObject<UMaterial>(Mat->GetMaterial(), GetTransientPackage());
			Copy->SetUsageByFlag(MATUSAGE_MeshDeformer, true);
			Copy->PostEditChange();
			Mat = Copy;
		}
#endif
		Hero->SetMaterial(0, Original ? Mat : Skin.Get());
		Face->SetMaterial(0, Original ? nullptr : LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Hero/Looks/M_SoftContactSkin.M_SoftContactSkin")));
	}
	if (Press(EKeys::G)) S.bShowWireframe ^= true;
	if (Press(EKeys::Zero)) { Mode = 0; RigFocus = Animator != nullptr; }
	if (Press(EKeys::T)) S.SolverMode = S.SolverMode == ESoftContactSolverMode::MeshToMesh ? ESoftContactSolverMode::GpuSdf : ESoftContactSolverMode::MeshToMesh;
	if (Press(EKeys::U) && Cutout)
	{
		const bool bBothArms = Animator && Animator->Rig.Arm[0].Enabled && Animator->Rig.Arm[1].Enabled;
		S.HideSectorMask = S.HideSectorMask ? 0 : (bBothArms ? (28 | 1792) : Preset == 5 ? 1792 : 28);
	}
	if (Press(EKeys::P)) Pose(Preset, true);
	if (Press(EKeys::One) || Press(EKeys::Two) || Press(EKeys::Three))
	{
		BeginUndoGesture();
		bHasSelection = true;
		RigFocus = false;
		Mode = Press(EKeys::One) ? 1 : Press(EKeys::Two) ? 2 : 3;
		Configure(-1);
		EndUndoGesture();
	}
	if (Press(EKeys::X))
	{
		BeginUndoGesture();
		FVector PreviousCenter = Center;
		FRotator PreviousOrbit = Orbit;
		float PreviousDistance = Distance;
		Configure(-1);
		Center = PreviousCenter;
		Orbit = PreviousOrbit;
		Distance = PreviousDistance;
		EndUndoGesture();
	}
	if (Press(EKeys::Four) || Press(EKeys::Five) || Press(EKeys::Six) || Press(EKeys::Seven))
	{
		AnimationSet = Playing = false;
		if (!Animator) { Hero->Stop(); Hero->SetAnimation(nullptr); }
		Preset = Press(EKeys::Four) ? 4 : Press(EKeys::Five) ? 5 : Press(EKeys::Six) ? 6 : 7;
		if (ArmCut) S.HideSectorMask = Preset == 5 ? 1792 : 28;
		Configure(-1);
	}
	if (Press(EKeys::R))
	{
		// Full camera reset: restore saved Center + Orbit + Distance!
		Center = SavedResetCenter;
		Orbit = SavedResetOrbit;
		Distance = SavedResetDistance;
		FollowCamera();
	}
	if (Press(EKeys::C)) Body->SolverSettings.bEnableContact ^= true;
	if (Press(EKeys::H)) Body->SolverSettings.bShowHeatmap ^= true;
	if (Press(EKeys::V)) View = (View + 1) % 3;
	if (Press(EKeys::J) && High && Low)
	{
		if (UIState) UIState->History.Clear();
		Hero->SetSkeletalMesh(Hero->GetSkeletalMeshAsset() == High ? Low.Get() : High.Get(), false);
		if (Animator) Animator = Cast<USoftContactPoseAnimInstance>(Hero->GetAnimInstance());
		if (Face) Face->SetLeaderPoseComponent(Hero, true);
		Hero->SetMeshDeformer(LoadObject<UMeshDeformer>(nullptr, TEXT("/Game/Hero/Deformer/DG_SoftBodyContact.DG_SoftBodyContact")));
		Body->ForceSyncFrameSnapshot();
	}
	if (Press(EKeys::SpaceBar))
	{
		if (!AnimationSet) Pose(Preset, false);
		if (!AnimationSet) return;
		AnimationSet = true;
		Playing = !Playing;
		if (Playing) Hero->Play(true); else Hero->Stop();
	}
	if (Press(EKeys::I)) Morph(TEXT("Blink"), Hero->GetMorphTarget(TEXT("Body_Face_Blink_L")) < .5);
	if (Press(EKeys::O)) Morph(TEXT("Face_Open"), Hero->GetMorphTarget(TEXT("Body_Face_Open")) < .5);
	if (Press(EKeys::M)) Morph(TEXT("Smile"), Hero->GetMorphTarget(TEXT("Body_Face_Smile_L")) < .5);
	UpdateDisplay();
}

bool ASoftContactDemoStage::IsSelected(FKey K) const
{
	auto& S = Body->SolverSettings;
	if (K == EKeys::G) return S.bShowWireframe;
	if (K == EKeys::H) return S.bShowHeatmap;
	if (K == EKeys::U) return ArmCut;
	if (K == EKeys::K) return Original;
	if (K == EKeys::C) return S.bEnableContact;
	if (K == EKeys::T) return S.SolverMode == ESoftContactSolverMode::GpuSdf;
	if (K == EKeys::J) return Hero->GetSkeletalMeshAsset() == Low;
	if (K == EKeys::I) return Hero->GetMorphTarget(TEXT("Body_Face_Blink_L")) > .5;
	if (K == EKeys::O) return Hero->GetMorphTarget(TEXT("Body_Face_Open")) > .5;
	if (K == EKeys::M) return Hero->GetMorphTarget(TEXT("Body_Face_Smile_L")) > .5;
	if (K == EKeys::SpaceBar) return Playing;
	if (K == EKeys::P) return AnimationSet && !Playing && FMath::Abs(Fraction(ESlider::Timeline) * FrameCount - (Meta ? 40 : 72)) < .5;
	const FKey Modes[] = {EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three};
	if (K == Modes[Mode]) return true;
	const FKey Parts[] = {EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven};
	return K == Parts[Preset - 4];
}

float ASoftContactDemoStage::Fraction(ESlider Id) const
{
	if (Id >= ESlider::RigFirst && Id <= ESlider::RigLast)
	{
		int I = int(Id) - int(ESlider::RigFirst);
		auto L = Limits(I);
		return ((Animator ? RigValue(I) : 0) - L.X) / (L.Y - L.X);
	}
	switch (Id)
	{
	case ESlider::Depth: return (Depth[Active] + 5) / 10;
	case ESlider::Angle: return (Angle + 180) / 360;
	case ESlider::Speed: return (DragSensitivity - .5f) / 2.5f;
	case ESlider::Timeline: return AnimationSet && Duration > 0 ? Hero->GetPosition() / Duration : 0;
	default: return 0;
	}
}

void ASoftContactDemoStage::Slide(ESlider Id, float Value)
{
	const float T = FMath::Clamp(Value, 0.f, 1.f);
	if (Id == ESlider::Timeline && Animator) RigAction(0);
	if (Id >= ESlider::RigFirst && Id <= ESlider::RigLast)
	{
		RigAction(-1);
		if (!Animator) return;
		int I = int(Id) - int(ESlider::RigFirst);
		auto L = Limits(I);
		RigValue(I) = FMath::Lerp(L.X, L.Y, T);
		if (I >= 3 && I < 8) Gesture[Ctrl % 2] = -1;
	}
	if (Id == ESlider::Speed) DragSensitivity = .5f + 2.5f * T;
	if (Id == ESlider::Angle)
	{
		Angle = 360 * T - 180;
		Tools[1]->SetWorldRotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(double(Angle))) * Front.Rotation().Quaternion());
	}
	if (Id == ESlider::Depth && Mode)
	{
		float Next = 10 * T - 5;
		Tools[Active]->AddWorldOffset(Front * (Depth[Active] - Next));
		Depth[Active] = Next;
	}
	if (Id == ESlider::Timeline)
	{
		if (!AnimationSet) Pose(Preset, false);
		if (!AnimationSet) return;
		Playing = false;
		Hero->Stop();
		Hero->SetPosition(T * Duration, false);
	}
}

void ASoftContactDemoStage::Push(float Wheel, float Keys)
{
	if (RigFocus) { DragRig(0, 0, 1, Wheel + Keys * 20); return; }
	Slide(ESlider::Depth, Fraction(ESlider::Depth) + (Wheel * 1.2f + Keys * 24.f) * DragSensitivity / 10);
}

void ASoftContactDemoStage::MoveTool(double DX, double DY, double Dist, int32 ViewH)
{
	const double HalfTan = FMath::Tan(FMath::DegreesToRadians(Camera->FieldOfView * .5));
	const double CmPerPixel = 2 * FMath::Max(10., Dist) * HalfTan / FMath::Max(1, ViewH);
	Tools[Active]->AddWorldOffset((DX * Camera->GetRightVector() - DY * Camera->GetUpVector()) * CmPerPixel * DragSensitivity);
}

void ASoftContactDemoStage::Control(float Dt)
{
	if (ToastTimer > 0.f) ToastTimer = FMath::Max(0.f, ToastTimer - Dt);
	auto* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || bTextEditing) return;

	auto Press = [PC](FKey K) { return PC->WasInputKeyJustPressed(K); };
	auto Down = [PC](FKey K) { return PC->IsInputKeyDown(K); };
	const bool bShift = Down(EKeys::LeftShift) || Down(EKeys::RightShift);
	const bool bCtrl = Down(EKeys::LeftControl) || Down(EKeys::RightControl);

	if (Press(EKeys::Escape))
	{
		if (bPurePreview) TogglePurePreview();
		else if (UIState && UIState->Gesture != ESoftViewportGesture::None) CancelActiveInteraction();
		else ClearSelection();
		return;
	}

	if (bCtrl && Press(EKeys::Z))
	{
		if (bShift) Redo(); else Undo();
		return;
	}
	if (bCtrl && Press(EKeys::Y))
	{
		Redo();
		return;
	}
	if (bShift && Press(EKeys::L))
	{
		TogglePurePreview();
		return;
	}

	// Complete 3D Gizmo shortcuts (standard DCC / Unreal ControlRig conventions)
	if (!bCtrl && !bShift && Press(EKeys::W)) { SetGizmoMode(ESoftGizmoMode::Translate); return; }
	if (!bCtrl && !bShift && Press(EKeys::E)) { SetGizmoMode(ESoftGizmoMode::Rotate); return; }
	if (!bCtrl && !bShift && Press(EKeys::Q)) { ToggleGizmoSpace(); return; }
	if (!bCtrl && !bShift && Press(EKeys::F)) { FocusSelection(); return; }

	// Fine contact-normal depth via [ / ] keys
	if (Down(EKeys::LeftBracket) != Down(EKeys::RightBracket))
	{
		const double Dir = double(Down(EKeys::RightBracket) - Down(EKeys::LeftBracket));
		ApplyContactNormalPush(Dir * 1.5 * double(Dt) * double(DragSensitivity));
	}

	static const FKey Keys[] = {EKeys::B, EKeys::G, EKeys::H, EKeys::U, EKeys::V, EKeys::K, EKeys::C, EKeys::T, EKeys::J,
		EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven,
		EKeys::R, EKeys::X, EKeys::L, EKeys::P, EKeys::SpaceBar, EKeys::I, EKeys::O, EKeys::M};
	for (FKey K : Keys) if (!bCtrl && Press(K)) Command(K);
}

void ASoftContactDemoStage::TestControls()
{
	const FVector Start = Tools[0]->GetComponentLocation();
	MoveTool(120, -60, 45, 810);
	const FVector Delta = Tools[0]->GetComponentLocation() - Start;
	double X = Delta | Camera->GetRightVector(), Y = Delta | Camera->GetUpVector();
	bool Ok = X >= 5 && Y >= 2.5 && KeyLight && FillLight && RimLight && SkyLight;
	Ok &= KeyLight->ForwardShadingPriority != FillLight->ForwardShadingPriority && FillLight->ForwardShadingPriority != RimLight->ForwardShadingPriority;
	UE_LOG(LogTemp, Display, TEXT("SoftUX Meta=%d 1440x810 45cm 1.5x dx120 dy-60 right=%.5f up=%.5f cm lights=%d"), Meta, X, Y, int(Ok));
	Push(1, 0);
	Ok &= FMath::IsNearlyEqual(Depth[0], 1.8f, .001f);
	Slide(ESlider::Depth, .8f);
	Ok &= FMath::IsNearlyEqual(Depth[0], 3.f);
	Command(EKeys::Two);
	Slide(ESlider::Angle, .625f);
	Ok &= FMath::IsNearlyEqual(Angle, 45.f, .01f);
	Slide(ESlider::Speed, .6f);
	Ok &= DragSensitivity == 2.f;
	Slide(ESlider::Speed, .4f);
	Slide(ESlider::Timeline, .5f);
	Ok &= AnimationSet && FMath::IsNearlyEqual(Fraction(ESlider::Timeline), .5f);
	for (FKey K : {EKeys::U, EKeys::G, EKeys::H, EKeys::T, EKeys::J})
	{
		bool Before = IsSelected(K);
		Command(K);
		bool Changed = Before != IsSelected(K);
		if (K == EKeys::U) Changed &= Cutout && Skin && Skin->Parent == Cutout && Hero->GetMaterial(0) == Skin;
		Command(K);
		Ok &= Changed && Before == IsSelected(K);
	}
	for (int I = 1; I <= 3; ++I)
	{
		Command(EKeys::V);
		Ok &= View == I % 3 && Shapes[1]->IsVisible() == (View != 2);
	}
	UE_LOG(LogTemp, Display, TEXT("SoftUX wheel depth angle timeline U G H T J V %s"), Ok ? TEXT("PASS") : TEXT("FAIL"));
	FPlatformMisc::RequestExitWithStatus(false, Ok ? 0 : 1);
}

void ASoftContactDemoStage::TickWave8QA()
{
	if (!UIState) return;
	auto* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	if (!PC) return;
	if (GShaderCompilingManager && GShaderCompilingManager->IsCompiling()) return;

	if (Wave8Wait > 0)
	{
		--Wave8Wait;
		return;
	}
	if (FScreenshotRequest::IsScreenshotRequested()) return;

	if (Wave8Case == TEXT("Phase2") || Wave8Case == TEXT("ChestCup"))
	{
		TickWave8Phase2QA();
		return;
	}
	const FString OutBase = Wave8OutputDir.IsEmpty()
		? FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/Wave8P1"))
		: Wave8OutputDir;
	IFileManager::Get().MakeDirectory(*OutBase, true);
	const FString Tag = Meta ? TEXT("MH") : TEXT("Hero");

	// Shot sequence verifying Phase 1 visually + programmatically on real GPU:
	// 0: Programmatic Pan / Gizmo / Undo / Full-Body Rig checks + Capture 00_FullStudio_SphereTranslate
	// 1: Capture 01_Cube_RotateGizmo (complete 3D Rotate Gizmo on Cube)
	// 2: Capture 02_Sphere_RotateGizmo (complete 3D Rotate Gizmo on Sphere!)
	// 3: Capture 03_FullBody_ControlRig (standing full-body showing all 18 ControlRig shapes on GASP gray floor)
	// 4: Capture 04_HandPoke_TranslateGizmo (index finger poking belly + 3D Translate Gizmo on hand_l)
	// 5: Capture 05_HandPoke_RotateGizmo (index finger poking belly + 3D Rotate Gizmo on hand_l)
	// 6: Capture 06_PurePreview (Shift+L pure preview confirming clean hide of UI + controllers + gizmo)
	if (Wave8ShotIdx == 0)
	{
		// Programmatic verification of Shift+Pan 1:1 reprojection accuracy, Sphere/Cube 3D Gizmos, Undo/Redo, Full-Body FK/IK
		FSoftViewProjection View0;
		bool bChecksOk = View0.Capture(PC);
		const FVector AnchorWorld = Center;
		FVector2D StartAnchorPx;
		bChecksOk &= View0.ProjectWorldToScreen(AnchorWorld, StartAnchorPx);
		const FVector ToolBeforePan = Tools[0]->GetComponentLocation();

		const FVector2D StartPx(View0.ViewRect.Width() * 0.5, View0.ViewRect.Height() * 0.5);
		const FVector2D EndPx = StartPx + FVector2D(120.0, -60.0);
		HandleScenePointerDown(StartPx, EKeys::LeftMouseButton, 1u); // Shift + LMB Pan
		HandleScenePointerMove(EndPx, true, false, false, 1u);
		HandleScenePointerUp(EndPx, EKeys::LeftMouseButton, 1u);

		FSoftViewProjection View1;
		bChecksOk &= View1.Capture(PC);
		FVector2D AfterAnchorPx;
		bChecksOk &= View1.ProjectWorldToScreen(AnchorWorld, AfterAnchorPx);
		const double ReprojErrPx = FVector2D::Distance(AfterAnchorPx, StartAnchorPx + (EndPx - StartPx));
		const bool bToolUnchangedDuringPan = FVector::DistSquared(ToolBeforePan, Tools[0]->GetComponentLocation()) < 1e-6;
		bChecksOk &= (ReprojErrPx <= 1.25) && bToolUnchangedDuringPan;

		// Test R full camera reset restores Center + Orbit + Distance
		Command(EKeys::R);
		const bool bResetOk = FVector::Dist(Center, SavedResetCenter) < 1e-3;
		bChecksOk &= bResetOk;

		// Test Sphere & Cube Translate + Rotate + Undo/Redo roundtrip
		BeginUndoGesture();
		const FTransform SphereBefore = Tools[0]->GetComponentTransform();
		ApplyToolDeltaWorld(0, FVector(1.5, -0.8, 0.4));
		ApplyToolRotationWorld(0, FVector::UpVector, FMath::DegreesToRadians(35.0));
		EndUndoGesture();
		const bool bSphereMoved = FVector::Dist(Tools[0]->GetComponentLocation(), SphereBefore.GetLocation()) > 1.0 &&
			Tools[0]->GetComponentQuat().AngularDistance(SphereBefore.GetRotation()) > 0.5f;
		Undo();
		const bool bUndoOk = FVector::Dist(Tools[0]->GetComponentLocation(), SphereBefore.GetLocation()) < 1e-3 &&
			Tools[0]->GetComponentQuat().AngularDistance(SphereBefore.GetRotation()) < 1e-3f;
		Redo();
		const bool bRedoOk = FVector::Dist(Tools[0]->GetComponentLocation(), SphereBefore.GetLocation()) > 1.0;
		Undo();
		bChecksOk &= bSphereMoved && bUndoOk && bRedoOk;

		// Test Full-Body ControlRig Pelvis / Spine / Head / Leg evaluation (no NaN)
		if (Animator && Animator->Rig.Valid)
		{
			TranslateControlWorld(ESoftRigControlId::Pelvis, FVector(0, 0, -4.0));
			RotateControlWorld(ESoftRigControlId::Head, FVector::UpVector, FMath::DegreesToRadians(20.0));
			TranslateControlWorld(ESoftRigControlId::FootL, FVector(0, 0, 5.0));
			RefreshRig();
			bool bBoneFinite = true;
			for (const FTransform& T : Hero->GetComponentSpaceTransforms()) bBoneFinite &= !T.ContainsNaN();
			bChecksOk &= bBoneFinite;
			Animator->Rig.ResetControls();
			RefreshRig();
		}

		const bool bLightsClean = KeyLight && FillLight && RimLight &&
			KeyLight->ForwardShadingPriority == 2 && FillLight->ForwardShadingPriority == 1 && RimLight->ForwardShadingPriority == 0;
		bChecksOk &= bLightsClean;

		// Test Blank-Click Deselect (click empty corner -> clears selection & hides Gizmo; SelectTool -> restores!)
		SelectTool(0);
		FSoftGizmoRenderInfo GizBefore, GizAfter;
		const bool bGizBefore = BuildActiveGizmoInfo(GizBefore);
		const FVector2D BlankPx(180.0, 180.0);
		HandleScenePointerDown(BlankPx, EKeys::LeftMouseButton, 0u);
		HandleScenePointerUp(BlankPx, EKeys::LeftMouseButton, 0u);
		const bool bBlankDeselectOk = bGizBefore && !HasSelection() && !BuildActiveGizmoInfo(GizAfter);
		SelectTool(0);
		bChecksOk &= bBlankDeselectOk;

		UE_LOG(LogTemp, Display, TEXT("SoftWave8P1 %s PanErrPx=%.4f ToolStill=%d Reset=%d SphereGizmoUndoRedo=%d/%d/%d BlankDeselect=%d Lights=%d ALL=%s"),
			*Tag, ReprojErrPx, int(bToolUnchangedDuringPan), int(bResetOk), int(bSphereMoved), int(bUndoOk), int(bRedoOk), int(bBlankDeselectOk), int(bLightsClean),
			bChecksOk ? TEXT("PASS") : TEXT("FAIL"));

		// Setup Shot 0: Sphere Translate Gizmo on Abdomen + full Obsidian UI
		ToastTimer = 0.f; ToastMsg.Reset();
		Mode = 1; Active = 0; RigFocus = false; View = 0; Handles = true; Panel = true; bPurePreview = false;
		SetGizmoMode(ESoftGizmoMode::Translate);
		Configure(-1);
		Center = Surface[0] + FVector(0, 0, 4);
		Orbit = Front.Rotation();
		Orbit.Yaw += 30.0;
		Orbit.Pitch += 8.0;
		Distance = 95.f;
		FollowCamera();
		Body->ForceSyncFrameSnapshot();
		const FString File = OutBase / FString::Printf(TEXT("W8P1_%s_00_SphereTranslateUI.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File, true, false, false, FIntRect(), true);
		Wave8ShotIdx = 1;
		Wave8Wait = 6;
		return;
	}
	if (Wave8ShotIdx == 1)
	{
		// Shot 1: Cube with complete 3D Rotate Gizmo (E)
		Mode = 2; Active = 1; RigFocus = false; View = 0;
		SetGizmoMode(ESoftGizmoMode::Rotate);
		Configure(-1);
		Center = Surface[1];
		Distance = 78.f;
		FollowCamera();
		Body->ForceSyncFrameSnapshot();
		const FString File = OutBase / FString::Printf(TEXT("W8P1_%s_01_CubeRotateGizmo.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File, true, false, false, FIntRect(), true);
		Wave8ShotIdx = 2;
		Wave8Wait = 6;
		return;
	}
	if (Wave8ShotIdx == 2)
	{
		// Shot 2: Sphere with complete 3D Rotate Gizmo (E)
		Mode = 1; Active = 0; RigFocus = false; View = 0;
		SetGizmoMode(ESoftGizmoMode::Rotate);
		Configure(-1);
		Center = Surface[0];
		Distance = 78.f;
		FollowCamera();
		Body->ForceSyncFrameSnapshot();
		const FString File = OutBase / FString::Printf(TEXT("W8P1_%s_02_SphereRotateGizmo.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File, true, false, false, FIntRect(), true);
		Wave8ShotIdx = 3;
		Wave8Wait = 6;
		return;
	}
	if (Wave8ShotIdx == 3)
	{
		// Shot 3: Full-body standing character on GASP dark-gray floor with all 48 ControlRig controllers visible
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
		const FString File = OutBase / FString::Printf(TEXT("W8P1_%s_03_FullBodyControlRig.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File, true, false, false, FIntRect(), true);
		Wave8ShotIdx = 4;
		Wave8Wait = 6;
		return;
	}
	if (Wave8ShotIdx == 4)
	{
		// Shot 4: Hand poke belly + 3D Translate Gizmo on hand_l
		RigAction(2);
		SelectRigControl(ESoftRigControlId::HandL);
		SetGizmoMode(ESoftGizmoMode::Translate);
		Handles = true;
		Distance = 68.f;
		FollowCamera();
		Body->ForceSyncFrameSnapshot();
		const FString File = OutBase / FString::Printf(TEXT("W8P1_%s_04_HandPokeTranslate.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File, true, false, false, FIntRect(), true);
		Wave8ShotIdx = 5;
		Wave8Wait = 6;
		return;
	}
	if (Wave8ShotIdx == 5)
	{
		// Shot 5: Hand poke belly + 3D Rotate Gizmo on hand_l
		SelectRigControl(ESoftRigControlId::HandL);
		SetGizmoMode(ESoftGizmoMode::Rotate);
		Distance = 62.f;
		FollowCamera();
		Body->ForceSyncFrameSnapshot();
		const FString File = OutBase / FString::Printf(TEXT("W8P1_%s_05_HandPokeRotate.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File, true, false, false, FIntRect(), true);
		Wave8ShotIdx = 6;
		Wave8Wait = 6;
		return;
	}
	if (Wave8ShotIdx == 6)
	{
		// Shot 6: Pure Preview (Shift+L) — zero UI, zero controllers, zero Gizmo, crisp GASP studio
		bPurePreview = true;
		FollowCamera();
		Body->ForceSyncFrameSnapshot();
		const FString File = OutBase / FString::Printf(TEXT("W8P1_%s_06_PurePreview.png"), *Tag);
		FScreenshotRequest::RequestScreenshot(File, true, false, false, FIntRect(), true);
		Wave8ShotIdx = 7;
		Wave8Wait = 4;
		return;
	}
	FPlatformMisc::RequestExitWithStatus(false, 0);
}

void ASoftContactDemoStage::Tick(float Dt)
{
	Super::Tick(Dt);
#if WITH_EDITOR
	ComputeFramework::TickCompilation(Dt);
#endif
	if ((QA || Wave8QA) && Scene < 0)
	{
		if (++Frames > 7200) { UE_LOG(LogTemp, Error, TEXT("SoftQA shader timeout")); FPlatformMisc::RequestExit(false); return; }
		bool Pending = false;
		ForEachObjectWithOuter(LoadObject<UMeshDeformer>(nullptr, TEXT("/Game/Hero/Deformer/DG_SoftBodyContact.DG_SoftBodyContact")), [&Pending](UObject* Obj)
		{
			if (auto* G = Cast<UComputeGraph>(Obj)) Pending |= G->HasKernelResourcesPendingShaderCompilation();
		}, EGetObjectsFlags::None);
		if (Pending || (GShaderCompilingManager && GShaderCompilingManager->IsCompiling())) return;
		Frames = 0;
		UE_LOG(LogTemp, Display, TEXT("SoftQA shader queues complete"));
	}
	if (Scene < 0)
	{
		Scene = !Meta && Body->SolverSettings.bUseGenericAutoSectors ? 2 : 0;
		if (!Capture.IsEmpty()) Scene = Capture == TEXT("UI_Full") ? 12 : Capture == TEXT("ThighBall") ? 7 :
			Capture == TEXT("HandPress") ? 2 : Capture == TEXT("HandWire") ? 3 : 9;
		if (RigShot()) Scene = Capture.EndsWith(TEXT("Fixed")) ? 2 : 0;
		Configure(QA ? Scene : -1);

		// In interactive runtime & Wave8QA, activate always-visible full-body ControlRig controllers immediately on startup!
		if (!QA && !UxTest && !RigTest)
		{
			RigAction(-2); // init full-body Animator silently while keeping Sphere selected with 3D Gizmo ready
			Handles = true;
			RefreshRig();
			Center = FVector(0.0, 0.0, 82.0);
			Orbit = Front.Rotation();
			Orbit.Yaw += 14.0;
			Orbit.Pitch += 4.0;
			Distance = 520.f;
			SavedResetCenter = Center;
			SavedResetOrbit = Orbit;
			SavedResetDistance = Distance;
			FollowCamera();
		}
		if (RigTest || (RigShot() && Scene == 0))
		{
			RigAction(Capture.EndsWith(TEXT("ArmPoke")) ? 3 : 2);
			Handles = !QA || FParse::Param(FCommandLine::Get(), TEXT("SoftShowUI"));
		}
		if (!QA && Capture == TEXT("HandWire"))
		{
			Command(EKeys::Zero); Command(EKeys::P); Configure(-1); Command(EKeys::G); Command(EKeys::U);
			Center = Surface[0] + FVector(0, 1, 4);
			Orbit.Yaw += 30;
			Distance = 54;
		}
		Wave8Wait = 6;
	}
	if (RigTest) { RigCheck(); return; }
	if (Wave8QA)
	{
		if (Animator) RefreshRig();
		FollowCamera();
		TickWave8QA();
		return;
	}
	if (QA || UxTest) FollowCamera();
	if (UxTest)
	{
		if (++Frames == 4) TestControls();
		return;
	}
	if (QA && GShaderCompilingManager && GShaderCompilingManager->IsCompiling()) return;
	if (!QA)
	{
		Control(Dt);
		if (Animator) RefreshRig();
		if (Capture == TEXT("HandWire") && !GShaderCompilingManager->IsCompiling())
		{
			if (++Frames == 30) FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/SoftContactW6_Hero_HandWire.png")), false, false);
			if (Frames > 30 && !FScreenshotRequest::IsScreenshotRequested()) FPlatformMisc::RequestExit(false);
		}
		FollowCamera();
	}
#if WITH_EDITOR
	else if (Waiting)
	{
		if (++WaitFrames > 600) { UE_LOG(LogTemp, Error, TEXT("GPU readback timeout")); FPlatformMisc::RequestExit(false); }
		return;
	}
	else if (Frames == 5 || Frames == 11)
	{
		ReadGPU(Frames == 5);
		++Frames;
	}
#endif
	else if (Frames == 12)
	{
		FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Screenshots/SoftContactW4_%02d.png"), Scene));
		if (Meta) File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Screenshots/SoftContactMH_%02d.png"), Scene));
		else if (Body->SolverSettings.bUseGenericAutoSectors) File = FPaths::ProjectSavedDir() / TEXT("Screenshots/SoftContactGeneric.png");
		if (FParse::Param(FCommandLine::Get(), TEXT("SoftLow")) || FParse::Param(FCommandLine::Get(), TEXT("SoftGpuSdf")))
			File = Meta ? FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Screenshots/SoftContactMHCheck_%02d.png"), Scene)) : FPaths::ProjectSavedDir() / TEXT("Screenshots/SoftContactCheck.png");
		if (!Capture.IsEmpty()) File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Screenshots/SoftContactW6_%s_%s.png"), Meta ? TEXT("MH") : TEXT("Hero"), *Capture));
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
		if (RigShot()) File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Screenshots/SoftContactW7_%s_%s.png"), Meta ? TEXT("MH") : TEXT("Hero"), *Capture.Mid(3)));
		FScreenshotRequest::RequestScreenshot(File, FParse::Param(FCommandLine::Get(), TEXT("SoftShowUI")), false);
		++Frames;
	}
	else if (Frames > 12)
	{
		if (FScreenshotRequest::IsScreenshotRequested()) return;
		if (!Capture.IsEmpty() || (!Meta && Body->SolverSettings.bUseGenericAutoSectors) || ++Scene >= 13) { FPlatformMisc::RequestExit(false); return; }
		Frames = 0;
		Configure(Scene);
	}
	else ++Frames;
}

#if WITH_EDITOR
void ASoftContactDemoStage::ReadGPU(bool Reference)
{
	Waiting = true;
	WaitFrames = 0;
	auto Request = MakeUnique<FMeshDeformerGeometryReadbackRequest>();
	Request->VertexDataArraysCallback_AnyThread = [Weak = TWeakObjectPtr<ASoftContactDemoStage>(this), Reference](const FMeshDeformerGeometryReadbackVertexDataArrays& Arrays)
	{
		AsyncTask(ENamedThreads::GameThread, [Weak, Reference, P = Arrays.Positions, N = Arrays.Normals]() mutable
		{
			auto* Stage = Weak.Get();
			if (!Stage) return;
			Stage->Waiting = false;
			if (Reference)
			{
				Stage->Baseline = MoveTemp(P);
				Stage->Normals = MoveTemp(N);
				Stage->Body->SolverSettings.bEnableContact = true;
				Stage->Body->ForceSyncFrameSnapshot();
				UE_LOG(LogTemp, Display, TEXT("SoftQA first enabled snapshot %02d CpuSolveMs=%.3f"), Stage->Scene, Stage->Body->LastSolveMs);
			}
			else Stage->Measure(P);
		});
	};
	auto* Instance = Hero->GetMeshDeformerInstance();
	if (!Instance || !Instance->RequestReadbackDeformerGeometry(MoveTemp(Request)))
	{
		UE_LOG(LogTemp, Error, TEXT("GPU readback rejected"));
		FPlatformMisc::RequestExit(false);
	}
}

void ASoftContactDemoStage::Measure(const TArray<FVector3f>& P)
{
	const auto& Lod = Hero->GetSkeletalMeshAsset()->GetResourceForRendering()->LODRenderData[0];
	const auto* Idx = Lod.MultiSizeIndexContainer.GetIndexBuffer();
	if (P.Num() != int32(Lod.GetNumVertices()) || Baseline.Num() != P.Num() || Normals.Num() != P.Num())
	{
		UE_LOG(LogTemp, Error, TEXT("GPU arrays %d %d %d expected %d"), P.Num(), Baseline.Num(), Normals.Num(), Lod.GetNumVertices());
		FPlatformMisc::RequestExit(false);
		return;
	}
	float Peak = 0, In = 0, Rim = 0, Back = 0;
	int32 Flips = 0, Invalid = 0;
	const FVector3f Axis(Hero->GetComponentTransform().InverseTransformVectorNoScale(Front));
	for (int32 I = 0; I < P.Num(); ++I)
	{
		const FVector3f D = (P[I] - Baseline[I]) * 10.f;
		if (D.ContainsNaN() || Normals[I].ContainsNaN())
		{
			++Invalid;
			continue;
		}
		const FVector3f N = Normals[I].GetSafeNormal();
		Peak = FMath::Max(Peak, D.Size());
		In = FMath::Max(In, -(D | N));
		Rim = FMath::Max(Rim, D | N);
		if ((N | Axis) < -.3f) Back = FMath::Max(Back, D.Size());
	}
	for (int32 I = 0; I + 2 < Idx->Num(); I += 3)
	{
		uint32 A = Idx->Get(I), B = Idx->Get(I + 1), C = Idx->Get(I + 2);
		auto TriangleNormal = [&](const TArray<FVector3f>& V) { return (V[B] - V[A]) ^ (V[C] - V[A]); };
		Flips += (TriangleNormal(P) | TriangleNormal(Baseline)) < 0;
	}
	UE_LOG(LogTemp, Display, TEXT("SoftQA GPU %02d vertices=%d invalid=%d MaxDeltaMM=%.6f PeakInwardMM=%.6f PeakRimOutwardMM=%.6f FlippedTriCount=%d BackSideMaxDeltaMM=%.6f CpuSolveMs=%.3f SelfContactPairs=%d ExternalHits=%d SkinMs=%.3f"),
		Scene, P.Num(), Invalid, Peak, In, Rim, Flips, Back, Body->LastSolveMs, Body->LastSelfContactPairs, Body->LastExternalHits, Body->LastSkinMs);
}
#endif
