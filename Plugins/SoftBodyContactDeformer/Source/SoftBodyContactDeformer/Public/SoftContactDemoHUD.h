#pragma once
#include "GameFramework/HUD.h"
#include "SoftContactDemoStage.h"
#include "SoftContactDemoHUD.generated.h"
UCLASS()
class SOFTBODYCONTACTDEFORMER_API ASoftContactDemoHUD : public AHUD
{
    GENERATED_BODY()
public:
    void DrawHUD() override;
    bool Pointer(ASoftContactDemoStage& Stage,FVector2D Pixel,bool Pressed,bool Held);
private:
    using ESlider=ASoftContactDemoStage::ESlider;
    struct FRegion
    {
        FBox2D Rect;
        FKey Key;
        ESlider Slider=ESlider::None;
        int32 Choice=-1;
    };
    TArray<FRegion> Regions;
    FRegion Captured;
    bool Consumed=false;
    FVector2D PixelScale=FVector2D(1,1);
};
