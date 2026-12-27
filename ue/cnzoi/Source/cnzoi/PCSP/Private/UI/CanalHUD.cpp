#include "UI/PCSPDemoHUDWidgetBase.h"
#include "CanalLayout.h"
#include "PCSPDemoPlayerController.h"
#include "Inference/PCSPPolicySubsystem.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "CanalPainter.h"
#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "GameFramework/Pawn.h"
#include "Sim/PCSPEvaluationSubsystem.h"
#include "Engine/GameInstance.h"

namespace CanalHUD
{
struct FStreetPainter : FPainter
{
    void Mast(int32 Residents, const FString& Policy) const
    {
        const bool Long = Policy.Len() > 12;
        const float W = Long ? 651.f : 535.f;
        const Color Clear(.04f,.025f,.07f,0);
        const Color Glass(.021f,.014f,.04f,.86f);
        TArray<FSlateGradientStop> Stops;
        Stops.Emplace(FVector2f(0,0), Glass);
        Stops.Emplace(FVector2f((W-135)*Unit,0), Glass);
        Stops.Emplace(FVector2f(W*Unit,0), Clear);
        FSlateDrawElement::MakeGradient(Elements, Base+2, Rect({56,19},{W,53}), MoveTemp(Stops), Orient_Vertical);
        for (int I=0; I<2; ++I)
        {
            const float Y = I ? 72 : 19;
            for (int J=5; J>=1; --J)
            {
                Line({{77,Y},{215,Y},{W+28,Y}}, Color(.44f,.18f,1.f,.036f), J*3, 1);
            }
            Line({{77,Y},{W-15,Y}},Color(.68f,.4f,.99f,.52f),1);
        }
        // A narrow lilac highlight blooms under the leading edge of the ribbon.
        for (int I=1; I<=8; ++I)
        {
            const TArray<V> Path = {V(78,72)*Unit, V(145,72)*Unit, V(282+I*10,72)*Unit};
            const TArray<Color> Tints = {Clear, Color(.42f,.19f,1.f,.45f/I), Clear};
            FSlateDrawElement::MakeLines(Elements,Base+3,Geometry.ToPaintGeometry(),Path,Tints,
                ESlateDrawEffect::None,Color::White,true,2.6f*I*Unit);
        }
        Panel({23,15},{66,62},31,Ink,Lilac,1.15f,3);
        Star({56,46},14,45,Color(.82f,.56f,1.f));
        Star({56,46},20,0,Color(1,.77f,1));
        Arc({56,46},5, Lilac);
        // Residents and open book.
        for (int I=-1; I<=1; ++I)
        {
            const V P(144+I*7, I ? 42 : 38);
            Arc(P, I ? 1.8f : 2.6f, Ivory);
            Arc(P+V(0,9), I ? 3 : 4, Ivory, 1.15f, 180, 180);
            Line({P+V(-3,9), P+V(-3,11), P+V(3,11), P+V(3,9)}, Ivory,1);
        }
        FNumberFormattingOptions Format;
        Format.UseGrouping = true;
        Label({232,44}, FText::AsNumber(Residents, &Format).ToString()+TEXT(" residents"));
        Label({325,44}, TEXT("/"));
        for (int D : {-1,1})
        {
            Line({{364,51},{364,39},{364.+D*4,37},{364.+D*7,37},{364.+D*7,48},{364,51}});
            Line({{364.+D*10,40},{364.+D*10,50},{364,53}}, Ivory,1);
        }
        Label({Long ? 498. : 439.,44}, Policy, Long ? 13 : 14.6f);
    }

    void Control(const FCanalLayout& L, int32 I, const FString& Caption, bool Active, bool Hover, bool Street) const
    {
        const V Pos=L.ButtonOrigin(I), Size=L.ButtonSize(I);
        const V C=Pos+V(34,24.5);
        if (Active || Hover) { Glow(Pos,Size,Hover ? 1.25f : .77f); }
        Panel(Pos,Size,24.5,Hover ? Hovered :
            Active ? Selected : Ink, Active || Hover ? Lilac : Rim,1.1f);
        if (I==0)
        {
            Arc(C,6, Ivory);
            for (int K=0; K<8; ++K)
            {
                const V Axis=V(1,0).GetRotated(45*K);
                Line({C+Axis*9,C+Axis*12},Ivory,1.5f);
            }
        }
        else if (I==1)
        {
            Line({C+V(-7,4),C+V(-10,2),C+V(-10,-2),C+V(-8,-4),C+V(-6,-4),
                C+V(-4,-8),C+V(0,-9),C+V(4,-8),C+V(6,-5),C+V(9,-4),C+V(11,0),
                C+V(10,3),C+V(7,4),C+V(-7,4)},Ivory,1.5f);
            for (int K=-1; K<=1; ++K)
            {
                Line({C+V(K*5,6),C+V(K*5-1,K==0 ? 11 : 9)},Ivory,1.2f);
            }
        }
        else
        {
            const float D=Street ? 1.f : -1.f;
            Line({C+V(-4*D,-8),C+V(-10*D,-1),C+V(-4*D,5)},Ivory,1.7f);
            Line({C+V(-10*D,-1),C+V(7*D,-1),C+V(10*D,1),C+V(11*D,6)},Ivory,1.7f);
        }
        if (I<2)
        {
            const V P=Pos+V(Size.X-32,24);
            Line({P+V(-6,-2), P+V(0,3), P+V(6,-2)}, Ivory,1.8f);
        }
        Label(Pos+V(Size.X*.5+(I==2 ? 20 : 1),24.5), Caption);
    }

    void Map(const FCanalLayout& L, const APawn& Player) const
    {
        const V C(124,L.Height-140);
        Glow(C-V(98,98), {196,196},.58f);
        Panel(C-V(98,98),{196,196},98,Color(.018f,.013f,.036f,.76f),Lilac,1.25f);
        Arc(C,85,Color(.55f,.47f,.72f,.6f),1);
        for (int I=1; I<=5; ++I)
        {
            for (float A : {25.f,205.f})
            {
                Arc(C,98,Color(.62f,.23f,1.f,.055f),I*3.f,A+I*2,54-I*4);
            }
        }
        // North is +Y. Project the street axes, canal and three bridge decks
        // onto a moving, north-up neighbourhood map, clipping to the inner ring.
        const FVector P=Player.GetActorLocation();
        auto Road = [&](float X, float Y, float End, bool Horizontal, float Thickness, Color Tint)
        {
            const float DX=(X-P.X)*.013f, DY=(P.Y-Y)*.013f;
            const float Offset=Horizontal ? DY : DX;
            const float R=85.f;
            if (FMath::Abs(Offset)>R+Thickness*.5f) { return; }
            // Narrow strips follow the circular boundary even beside the rim.
            for (float T=Offset-Thickness*.5f+1; T<Offset+Thickness*.5f; T+=2)
            {
                if (FMath::Abs(T)>=R) { continue; }
                const float Reach=FMath::Sqrt(R*R-T*T);
                const float A=FMath::Max(-Reach, Horizontal ? DX : float((P.Y-End)*.013));
                const float B=FMath::Min(Reach, Horizontal ? float((End-P.X)*.013) : DY);
                if (A>=B) { continue; }
                const V Pos=C+(Horizontal ? V(A,T-1) : V(T-1,A));
                Panel(Pos,Horizontal ? V(B-A,2) : V(2,B-A),0,Tint,Color::Transparent,0,3);
            }
        };
        const Color Paving(.30f,.26f,.37f,.21f);
        Road(45900,-17400,39800,false,23,Color(.12f,.15f,.32f,.29f));
        for (float X : {17400.f,29500.f,44100.f,47800.f,58300.f,72700.f})
        {
            Road(X,-17400,39800,false,14,Paving);
        }
        for (float Y : {0.f,11900.f,28600.f})
        {
            Road(16300,Y,73900,true,19,Paving);
        }
        Label(C+V(0,-84), TEXT("N"),12);
        const float Yaw=-Player.GetActorRotation().Yaw;
        const Color Gold(1,.66f,.12f);
        for (int I=1; I<=10; ++I)
        {
            const float F=I*.1f;
            Line({C+V(-8,-8).GetRotated(Yaw)*F, C+V(13,0).GetRotated(Yaw)*F,
                  C+V(-8,8).GetRotated(Yaw)*F, C+V(-3,0).GetRotated(Yaw)*F}, Gold,1.5f);
        }
    }

    void DockItem(const FCanalLayout& L, int32 I, const UButton& Button, bool Active) const
    {
        const V P = L.DockButton(I);
        const bool Enabled = Button.GetIsEnabled();
        const bool Hover = Enabled && (Button.IsHovered() || Button.HasKeyboardFocus());
        const Color Tint = !Enabled ? Color(.50f,.45f,.61f,.68f) : Active ? Highlight : Ivory;
        if (I) { Line({P+V(0,11),P+V(0,35)},Rule,1); }
        if (Active || Hover)
        {
            Panel(P+V(5,1), {172,44}, 22, Hover ? Hovered : Selected, Active ? Lilac : Rim, 1, 3);
        }
        const FString Text = CastChecked<UTextBlock>(Button.GetContent())->GetText().ToString();
        const V C = P+V(75-Text.Len()*4,23);
        switch (I)
        {
        case 0: // Push pin
            Line({C+V(-6,-9),C+V(6,-9),C+V(4,-6),C+V(4,0),C+V(8,4),C+V(-8,4),
                C+V(-4,0),C+V(-4,-6),C+V(-6,-9)},Tint);
            Line({C+V(0,4),C+V(0,11)},Tint);
            break;
        case 1:
            Arc(C,10,Tint);
            Line({C-V(4,4),C+V(4,4)},Tint);
            Line({C+V(4,-4),C+V(-4,4)},Tint);
            break;
        case 2:
            Arc(C,8,Tint);
            Arc(C,3,Tint);
            for (int K=0; K<4; ++K)
            {
                const V D = V(1,0).GetRotated(K*90);
                Line({C+D*7,C+D*12},Tint);
            }
            break;
        case 3:
            for (int K=-1; K<=1; ++K)
            {
                Line({C+V(-5,K*7),C+V(10,K*7)},Tint,1.6f);
                Arc(C+V(-10,K*7),1,Tint);
            }
            break;
        case 4:
            Line({C+V(-11,1),C+V(-6,1),C+V(-3,-9),C+V(2,9),C+V(6,-2),C+V(8,1),C+V(12,1)},Tint,1.8f);
            break;
        }
        Label(P+V(108,23),Text,14,Tint,.5f,122);
    }

    void Tab(const UButton& Button, V Pos, V Size, bool Active) const
    {
        const bool Hover = Button.IsHovered() || Button.HasKeyboardFocus();
        if (Active) { Glow(Pos,Size,.65f); }
        Panel(Pos,Size,Size.Y*.5f,Hover ? Hovered : Active ? Selected : Ink,
            Hover || Active ? Lilac : Rim,1.1f);
        Label(Pos+Size*.5,CastChecked<UTextBlock>(Button.GetContent())->GetText().ToString(),
            14,Active ? Highlight : Ivory,.5f,Size.X-24);
    }

    void Keys(const FCanalLayout& L) const
    {
        const float X=(L.Width-1026)*.5f+7, Y=L.Height-81;
        Ribbon({X,Y},1026,48);
        auto Key=[&](float Left, float W, const TCHAR* Text)
        {
            Panel({X+Left,Y+10},{W,27},8,Color(.02f,.014f,.035f,.62f),Ivory,1.15f,4);
            Label({X+Left+W*.5f,Y+23.5},Text,13.3f);
        };
        auto Word=[&](float Centre, const TCHAR* Text){ Label({X+Centre,Y+24},Text,13.5f); };
        Key(47,27,TEXT("W")); Key(77,26,TEXT("A")); Key(106,26,TEXT("S")); Key(135,26,TEXT("D"));
        Word(192,TEXT("Move"));
        Key(252,49,TEXT("Shift")); Word(324,TEXT("Run"));
        Key(377,62,TEXT("Space")); Word(473,TEXT("Jump"));
        Word(545,TEXT("Mouse /")); Key(583,26,TEXT("Q")); Key(613,26,TEXT("E")); Word(669,TEXT("Orbit"));
        Panel({X+739,Y+12},{14,24},7,Color::Transparent,Ivory,1.25f,4);
        Line({{X+746,Y+12},{X+746,Y+20}},Ivory,1.35f);
        Line({{X+739,Y+20},{X+753,Y+20}},Ivory,1);
        Word(817,TEXT("Wheel Zoom")); Key(903,26,TEXT("V")); Word(966,TEXT("Return"));
    }
};
}

int32 UPCSPDemoHUDWidgetBase::PaintCanal(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer) const
{
    const FCanalLayout L(UWidgetLayoutLibrary::GetViewportSize(this));
    const float DPI=FMath::Max(.1f,UWidgetLayoutLibrary::GetViewportScale(this));
    const CanalHUD::FStreetPainter Art{{Geometry,Elements,Layer,L.Scale/DPI}};
    const bool Street=DemoController->InStreet();
    Art.Mast(RunSnapshot.AgentCount, UPCSPPolicySubsystem::PolicyModeName(UPCSPPolicySubsystem::GetPolicyMode()));

    for (int32 I=0; I<3; ++I)
    {
        const auto* Button=CanalControls[I].Get();
        if (!Button) { continue; }
        const auto* Caption=CastChecked<UTextBlock>(Button->GetContent());
        Art.Control(L,I,Caption->GetText().ToString(),I==1 && DemoController->WeatherPreset>=2,Button->IsHovered() || Button->HasKeyboardFocus(),Street);
    }
    if (Street)
    {
        Art.Map(L,*DemoController->GetPawn());
        Art.Keys(L);
    }
    else
    {
        Art.Ribbon(L.Dock(),L.DockWidth,L.DockHeight);
        const bool Active[] = {HasPinnedComparison(),false,DemoController->IsThirdPersonCameraActive(),
            bShowDetails && !bShowPerformance,bShowPerformance};
        for (int32 I=0; I<5; ++I)
        {
            Art.DockItem(L,I,*DockButtons[I],Active[I]);
        }
        if (bShowPerformance)
        {
            const auto* Eval = GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>();
            if (!Eval) { return Layer+6; }
            for (int32 I=0; I<5; ++I)
            {
                Art.Tab(*EvaluationButtons[I],L.Cell(I,5),L.CellSize(5),I==Eval->Axis);
            }
            const int32 Cells = L.VariantCells(Eval->Axis);
            for (int32 I=0; I<Cells; ++I)
            {
                Art.Tab(*VariantButtons[I],L.Cell(I,Cells),L.CellSize(Cells),Eval->bConfigured && I==Eval->Variant);
            }
        }
    }
    return Layer+6;
}
