#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SoftContactPoseAnimInstance.h"
#include "SoftContactDemoStage.generated.h"

UCLASS()
class SOFTBODYCONTACTDEFORMER_API ASoftContactDemoGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    ASoftContactDemoGameMode();
};

UCLASS()
class SOFTBODYCONTACTDEFORMER_API ASoftContactDemoStage : public AActor
{
    GENERATED_BODY()
public:
    ASoftContactDemoStage();
    void BeginPlay() override;
    void Tick(float Dt) override;
    FString Readout() const;
    bool IsMetaHuman() const {return Meta;}
    enum class ESlider { None, Depth, Angle, Speed, Timeline, RigFirst, RigLast=14 };
    bool IsSelected(FKey Key) const;
    void Command(FKey Key);
    void Slide(ESlider Id, float Fraction);
    float Fraction(ESlider Id) const;
    bool ShowPanel() const { return Panel; }
    int32 VisibilityMode() const {return View;}
    int32 ToolMode() const { return Mode; }
    int32 SelectedTool() const { return Active; }
    void SelectTool(int32 Index) { RigFocus=false; if((Index==0||Index==1)&&(Mode&(1<<Index))) Active=Index; }
    int32 LastFrame() const { return FrameCount; }
private:
    friend class ASoftContactDemoHUD;
    UPROPERTY() TObjectPtr<USoftContactPoseAnimInstance> Animator;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> ControlBalls;
    bool RigFocus=false,Handles=true,RigTest=false;
    int Ctrl=0,Gesture[2]={-1,-1};
    FVector HitCS{},NormalCS{};
    int TipVertex=-1;
    bool RigPass=true;
    FVector LastTip{},LastPit{};
    double LastPitMM=0;
    void RigAction(int Id);
    void RigPreset(int Id);
    void RefreshRig();
    void RigCheck();
    void DragRig(double X,double Y,int Width,double DepthCm);
    FVector Handle(int I) const;
    TArray<FVector3f> Skinned() const;
    float& RigValue(int I) const;
    static FVector2D Limits(int I);
    bool RigShot() const { return Capture.StartsWith(TEXT("W7_")); }
    UPROPERTY() TObjectPtr<class UDirectionalLightComponent> KeyLight;
    UPROPERTY() TObjectPtr<class UDirectionalLightComponent> FillLight;
    UPROPERTY() TObjectPtr<class UDirectionalLightComponent> RimLight;
    UPROPERTY() TObjectPtr<class USkyLightComponent> SkyLight;
    void FollowCamera();
    void MoveTool(double DX,double DY,double Dist,int32 ViewH);
    void Push(float Wheel,float Keys);
    void TestControls();
    bool UxTest=false, Panel=true, Orbiting=false, MouseValid=false;
    FVector2D LastMouse;
    float Depth[2]={}, Angle=0, DragSensitivity=1.5f, Duration=0;
    int32 FrameCount=179;
    FString Capture;

    UPROPERTY() TObjectPtr<USkeletalMeshComponent> Hero;
    UPROPERTY() TObjectPtr<class USoftContactBodyComponent> Body;
    UPROPERTY() TObjectPtr<class UCameraComponent> Camera;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Skin;
    UPROPERTY() TObjectPtr<UMaterialInterface> Cutout;
    UPROPERTY() TArray<TObjectPtr<class USoftContactColliderComponent>> Tools;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Shapes;
    FVector Center,Front,Surface[2];
    FRotator Orbit;
    float Distance=60;
    void Pose(int32 Part,bool Peak);
    UPROPERTY() TObjectPtr<USkeletalMeshComponent> Face;
    bool Meta=false,Original=false;
    bool ArmCut=false,QA=false,Dragging=false,AnimationSet=false,Playing=false;
    int32 Scene=-1,Frames=0,Mode=1,Active=0,Preset=4;
    int32 View=0;
    UPROPERTY() TObjectPtr<USkeletalMesh> High;
    UPROPERTY() TObjectPtr<USkeletalMesh> Low;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> ToolMaterials;
#if WITH_EDITOR
    bool Waiting=false;
    int32 WaitFrames=0;
    TArray<FVector3f> Baseline,Normals;
    void ReadGPU(bool Reference);
    void Measure(const TArray<FVector3f>& Positions);
#endif
    void Configure(int32 Shot);
    void UpdateDisplay();
    void Control(float Dt);
    void Morph(FString Key,bool Enable);
};


