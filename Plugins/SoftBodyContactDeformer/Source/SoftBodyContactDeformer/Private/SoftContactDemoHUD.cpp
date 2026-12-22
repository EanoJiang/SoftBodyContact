#include "SoftContactDemoHUD.h"
#include "EngineUtils.h"
#include "Components/SkeletalMeshComponent.h"
#include "Camera/CameraComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "CanvasItem.h"
#include "Fonts/SlateFontInfo.h"
#include "GameFramework/PlayerController.h"

bool ASoftContactDemoHUD::Pointer(ASoftContactDemoStage& Stage,FVector2D Pixel,bool Pressed,bool Held)
{
    const FVector2D P=Pixel*PixelScale;
    if(!Held)Consumed=false;
    if(Pressed)Consumed=false;
    for(int I=Regions.Num()-1;I>=0&&!Consumed;--I){
        const FRegion& R=Regions[I];
        if(!R.Rect.IsInsideOrOn(P))continue;
        if(!Pressed)return true;
        Captured=R;
        Consumed=true;
        if(R.Key==EKeys::V){
            while(Stage.VisibilityMode()!=R.Choice) Stage.Command(EKeys::V);
        }else if(R.Key.IsValid()){
            if(R.Choice<0||int(Stage.IsSelected(R.Key))!=R.Choice)Stage.Command(R.Key);
        }else if(R.Choice>=100) Stage.RigAction(R.Choice-100);
        else if(R.Choice>=0) Stage.SelectTool(R.Choice);
    }
    if(Consumed&&Captured.Slider!=ESlider::None){
        float T=(P.X-Captured.Rect.Min.X)/Captured.Rect.GetSize().X;
        if(Captured.Slider==ESlider::Angle){
            const float Snap=FMath::RoundToFloat(T*8)/8;
            if(FMath::Abs(T-Snap)<.005f) T=Snap;
        }
        Stage.Slide(Captured.Slider,T);
    }
    return Consumed;
}

void ASoftContactDemoHUD::DrawHUD()
{
    Super::DrawHUD();
    Regions.Reset();
    if((FParse::Param(FCommandLine::Get(),TEXT("SoftContactQA"))&&!FParse::Param(FCommandLine::Get(),TEXT("SoftShowUI")))||
        FParse::Param(FCommandLine::Get(),TEXT("SoftNoUI")))return;
    TActorIterator<ASoftContactDemoStage> It(GetWorld());
    if(!It||!Canvas||!PlayerOwner)return;
    auto& S=**It;
    float U=FMath::Min(Canvas->SizeX/1280.f,Canvas->SizeY/720.f);
    if(U<=0)return;
    float W=Canvas->SizeX/U,H=Canvas->SizeY/U;
    int32 VX,VY;
    PlayerOwner->GetViewportSize(VX,VY);
    PixelScale=FVector2D(W/FMath::Max(1,VX),H/FMath::Max(1,VY));
    float MX=-1,MY=-1;
    PlayerOwner->GetMousePosition(MX,MY);
    FVector2D Mouse=FVector2D(MX,MY)*PixelScale;
    const FLinearColor Dark(.006f,.019f,.032f,.96f),Base(.021f,.052f,.076f),Line(.07f,.16f,.18f),
        Mint(.22f,.88f,.7f),Amber(1,.57f,.18f),White(.84f,.94f,1),Muted(.42f,.61f,.7f),On(.013f,.17f,.16f);
    auto Box=[&](float X,float Y,float Width,float Height,FLinearColor Color){
        if(Width>0)DrawRect(Color,X*U,Y*U,Width*U,Height*U);
    };
    auto Region=[&](float X,float Y,float Width,float Height,FKey Key={},int Choice=-1,ESlider Slider=ESlider::None){
        FBox2D Rect({X,Y},{X+Width,Y+Height});
        Regions.Add(FRegion{Rect,Key,Slider,Choice});
        return Rect.IsInsideOrOn(Mouse);
    };
    auto Label=[&](float X,float Y,const FString& Str,FLinearColor Color,float Size=15,bool Bold=false){
        FSlateFontInfo Info(UEngine::GetMediumFont(),FMath::Max(6,FMath::RoundToInt(Size*U*.75f)),Bold?TEXT("Bold"):TEXT("Regular"));
        FCanvasTextItem Item(FVector2D(FMath::RoundToFloat(X*U),FMath::RoundToFloat(Y*U)),FText::FromString(Str),Info,Color);
        Item.bCentreX=Item.bCentreY=true;
        Item.DisableShadow();
        Canvas->DrawItem(Item);
    };
    auto Button=[&](float X,float Y,float Width,const TCHAR* Name,FKey K,int Choice=-1,bool Enabled=true){
        bool Pick=K==EKeys::V?S.VisibilityMode()==Choice:!K.IsValid()?!S.RigFocus&&S.ToolMode()&&S.SelectedTool()==Choice:
            Choice<0?S.IsSelected(K):int(S.IsSelected(K))==Choice;
        bool Hot=Enabled&&Region(X,Y,Width,30,K,Choice);
        Box(X,Y,Width,30,Pick?On:Hot?Line:Base);
        if(Pick||Hot)Box(X,Y+28,Width,2,Mint);
        Label(X+Width/2,Y+15,Name,Pick?Mint:Enabled?White:Muted,14,Pick);
    };
    const TCHAR* Names[]={TEXT("B 摆姿模式"),TEXT("显隐控制器"),TEXT("食指戳肚皮"),TEXT("双指戳手臂"),TEXT("掌心压大腿"),TEXT("复原站姿"),
        TEXT("左手 IK"),TEXT("右手 IK"),TEXT("左肘极向"),TEXT("右肘极向"),TEXT("食指"),TEXT("双指"),TEXT("贴掌"),TEXT("握拳"),TEXT("张开")};
    if(S.Animator&&S.Handles){
        for(int I=0;I<4;++I){
            FLinearColor C=I%2?FLinearColor(1,.38f,.08f):FLinearColor(.03f,.89f,1);
            if(I>=2)C=FMath::Lerp(C,White,.45f);
            auto Guide=[&](FVector A,FVector D){
                FVector2D From,To;
                if(!PlayerOwner->ProjectWorldLocationToScreen(A,From)||!PlayerOwner->ProjectWorldLocationToScreen(D,To))return;
                FVector2D V=To-From;
                int N=FMath::Clamp(int(V.Size()/(8*U)),1,300);
                auto Tint=C;Tint.A=.48f;
                for(int J=0;J<N;++J){
                    auto Start=From+V*(double(J)/N),End=Start+V*(.52/N);
                    DrawLine(Start.X,Start.Y,End.X,End.Y,Tint,U);
                }
            };
            auto& A=S.Animator->Rig.Arm[I%2];
            FVector Elbow=S.Hero->GetBoneTransform(A.Lower).GetLocation();
            if(I<2){
                Guide(S.Hero->GetBoneTransform(A.Upper).GetLocation(),Elbow);
                Guide(Elbow,S.Hero->GetBoneTransform(A.Hand).GetLocation());
            }else Guide(Elbow,S.Handle(I));
            FVector2D Point,Edge;
            if(!PlayerOwner->ProjectWorldLocationToScreen(S.Handle(I),Point)||
                !PlayerOwner->ProjectWorldLocationToScreen(S.Handle(I)+S.Camera->GetRightVector()*(I<2?1.8:1.2),Edge))continue;
            bool Selected=S.RigFocus&&I==S.Ctrl;
            double Radius=FMath::Clamp((Edge-Point).Size(),8.*U,30.*U);
            auto Ring=[&](double R,float Thickness,float Alpha){
                auto Tint=C;Tint.A=Alpha;
                FVector2D Last=Point+FVector2D(R,0);
                for(int J=1;J<=48;++J){
                    FVector2D Next=Point+FVector2D(R,0).GetRotated(J*7.5);
                    DrawLine(Last.X,Last.Y,Next.X,Next.Y,Tint,Thickness);
                    Last=Next;
                }
            };
            Ring(Radius+2*U,3*U,.18f);
            Ring(Radius,2*U,Selected?1:.76);
            if(Selected){
                Ring(Radius+5*U,U,1);
                DrawLine(Point.X-6*U,Point.Y,Point.X+6*U,Point.Y,C,2*U);
                DrawLine(Point.X,Point.Y-6*U,Point.X,Point.Y+6*U,C,2*U);
                float X=Point.X/U,Y=(Point.Y-Radius)/U-20;
                Box(X-40,Y-11,80,22,Dark);Label(X,Y,Names[6+I],C,13,true);
            }
        }
    }
    if(!S.ShowPanel()){Button(W-146,10,134,TEXT("展开面板 (L)"),EKeys::L);return;}
    float R=W-248,B=H-54;
    Box(0,0,W,52,Dark);Region(0,0,W,52);
    Box(0,B,W,54,Dark);Region(0,B,W,54);
    Box(R,60,236,598,Dark);Region(R,60,236,598);
    Box(R,60,236,2,Line);
    Box(12,11,110,30,On);
    Label(67,26,S.IsMetaHuman()?TEXT("MetaHuman"):TEXT("Hero16"),Mint,15,true);
    Label(293,26,S.Readout(),White,15);
    float Mid=W/2-165;
    Button(Mid,11,79,TEXT("4  腰腹"),EKeys::Four);
    Button(Mid+84,11,79,TEXT("5  上臂"),EKeys::Five);
    Button(Mid+168,11,79,TEXT("6  大腿"),EKeys::Six);
    Button(Mid+252,11,79,TEXT("7  全身"),EKeys::Seven);
    Button(W-345,11,107,TEXT("R  复位镜头"),EKeys::R);
    Button(W-232,11,107,TEXT("X  重置物体"),EKeys::X);
    Button(W-119,11,107,TEXT("L  收起面板"),EKeys::L);
    float X=R+12;
    auto Heading=[&](float Y,const TCHAR* Title){
        Box(X,Y-6,3,12,Mint);Label(X+68,Y,Title,Mint,15,true);Box(X+131,Y,81,1,Line);
    };
    auto Pair=[&](float Y,const TCHAR* Key,FKey K,const TCHAR* A,const TCHAR* D){
        Label(X+9,Y+15,Key,Muted);
        Button(X+24,Y,92,A,K,0);Button(X+120,Y,92,D,K,1);
    };
    Heading(79,TEXT("视觉切换"));
    Button(X,96,212,TEXT("G   纯四边面网格线"),EKeys::G);
    Button(X,130,212,TEXT("H   平滑热图"),EKeys::H);
    Button(X,164,212,TEXT("U   隐藏施压臂"),EKeys::U);
    Label(X+9,213,TEXT("V"),Muted);
    Button(X+24,198,60,TEXT("实体"),EKeys::V,0);
    Button(X+88,198,60,TEXT("半透"),EKeys::V,1);
    Button(X+152,198,60,TEXT("隐藏"),EKeys::V,2);
    if(S.IsMetaHuman())Pair(232,TEXT("K"),EKeys::K,TEXT("灰白素体"),TEXT("模板材质"));
    else{
        Button(X,232,68,TEXT("I 眨眼"),EKeys::I);
        Button(X+72,232,68,TEXT("O 张嘴"),EKeys::O);
        Button(X+144,232,68,TEXT("M 微笑"),EKeys::M);
    }
    Heading(281,TEXT("模式与密度"));
    Button(X,298,212,TEXT("C   软组织挤压"),EKeys::C);
    Pair(332,TEXT("T"),EKeys::T,TEXT("网格级"),TEXT("纯 GPU"));
    Pair(366,TEXT("J"),EKeys::J,TEXT("SubD1 高模"),TEXT("原模"));
    Heading(415,TEXT("外部碰撞体"));
    Button(X,432,40,TEXT("0 无"),EKeys::Zero);
    Button(X+44,432,53,TEXT("1 球体"),EKeys::One);
    Button(X+101,432,53,TEXT("2 方块"),EKeys::Two);
    Button(X+158,432,54,TEXT("3 双物"),EKeys::Three);
    Button(X,466,104,TEXT("操控球体"),{},0,(S.ToolMode()&1)!=0);
    Button(X+108,466,104,TEXT("操控方块"),{},1,(S.ToolMode()&2)!=0);
    auto Track=[&](float L,float Y,float Width,ESlider Id){
        float T=S.Fraction(Id);
        bool Hot=Region(L,Y-11,Width,22,{},-1,Id);
        Box(L,Y-2,Width,4,Line);Box(L,Y-2,T*Width,4,Mint);
        Box(L+T*Width-3,Y-7,6,14,Hot?Amber:White);
    };
    auto Slider=[&](float Y,ESlider Id,const TCHAR* Name,const FString& Value){
        Label(X+44,Y,Name,White,14);Label(X+172,Y,Value,Amber,15,true);
        Track(X+4,Y+19,204,Id);
    };
    Box(12,60,226,598,Dark);Region(12,60,226,598);
    Box(12,60,226,2,Line);
    Label(125,80,TEXT("摆姿控制  (ControlRig)"),Mint,16,true);
    for(int I=0;I<15;++I){
        float L=I<10?22+105*(I%2):22+42*(I-10);
        float Y=I<10?96+33*(I/2)+(I>=6?9:0):280;
        float Width=I<10?101:38;
        bool Pick=S.Animator&&(I==0||(I==1&&S.Handles)||(S.RigFocus&&I==S.Ctrl+6)||I==S.Gesture[S.Ctrl%2]);
        bool Hot=Region(L,Y,Width,29,{},100+I);
        Box(L,Y,Width,29,Pick?On:Hot?Line:Base);
        if(Pick)Box(L,Y+27,Width,2,Mint);
        Label(L+Width*.5,Y+14,Names[I],Pick?Mint:White,14,Pick);
    }
    const TCHAR* Fields[]={TEXT("手腕俯仰"),TEXT("手腕偏摆"),TEXT("手腕翻转"),TEXT("食指弯曲"),TEXT("中指弯曲"),TEXT("无名指"),TEXT("小指弯曲"),TEXT("大拇指"),TEXT("躯干前倾"),TEXT("躯干转身")};
    for(int I=0;I<10;++I){
        float Y=326+33*I;
        auto Id=ESlider(int(ESlider::RigFirst)+I);
        float V=S.Animator?S.RigValue(I):0;
        Label(63,Y,Fields[I],White,14);
        Label(200,Y,I>=3&&I<8?FString::Printf(TEXT("%.0f%%"),100*V):FString::Printf(TEXT("%.0f°"),V),Amber,14);
        Track(26,Y+15,198,Id);
    }
    Slider(515,ESlider::Depth,TEXT("压入深度"),FString::Printf(TEXT("%+.2f cm"),10*S.Fraction(ESlider::Depth)-5));
    Slider(562,ESlider::Angle,TEXT("方块旋转"),FString::Printf(TEXT("%.0f°"),360*S.Fraction(ESlider::Angle)-180));
    Slider(609,ESlider::Speed,TEXT("操作灵敏度"),FString::Printf(TEXT("%.2fx"),.5+2.5*S.Fraction(ESlider::Speed)));
    Button(12,B+12,128,S.IsSelected(EKeys::SpaceBar)?TEXT("Space  暂停"):TEXT("Space  播放"),EKeys::SpaceBar);
    Button(146,B+12,96,TEXT("P  满压帧"),EKeys::P);
    Track(262,B+27,W-832,ESlider::Timeline);
    Label(W-510,B+27,FString::Printf(TEXT("%d / %d 帧"),FMath::RoundToInt(S.Fraction(ESlider::Timeline)*S.LastFrame()),S.LastFrame()+1),Amber,14);
    Label(W-230,B+27,TEXT("左键空白旋转 · 右键/点物体拖移 · 滚轮缩放 · Shift+滚轮调深"),Muted,14);
}
