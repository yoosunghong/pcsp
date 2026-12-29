#include "UI/PCSPDemoHUDWidgetBase.h"
#include "CanalLayout.h"
#include "PCSPDemoPlayerController.h"
#include "Inference/PCSPPolicySubsystem.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "CanalPainter.h"
#include "CanalText.h"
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
        Label({232,44}, TRF("%s residents", "주민 %s명", *FText::AsNumber(Residents, &Format).ToString()));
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
        else if (I==3)
        {
            for (int K=-1; K<=1; ++K) { Line({C+V(-9,K*6),C+V(9,K*6)},Ivory,1.7f); }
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
        Label(Pos+V(Size.X*.5+(I>=2 ? 20 : 1),24.5), Caption);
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
        int32 Wide = 0;
        for (const TCHAR Letter : Text) { Wide += Letter >= 0xAC00; }
        const V C = P+V(75-Text.Len()*4-Wide*3,23);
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
        auto Word=[&](float Centre, const FString& Text){ Label({X+Centre,Y+24},Text,13.5f); };
        Key(47,27,TEXT("W")); Key(77,26,TEXT("A")); Key(106,26,TEXT("S")); Key(135,26,TEXT("D"));
        Word(192,TR("Move","이동"));
        Key(252,49,TEXT("Shift")); Word(324,TR("Run","뛰기"));
        Key(377,62,TEXT("Space")); Word(473,TR("Jump","점프"));
        Word(545,TR("Mouse /","마우스 /")); Key(583,26,TEXT("Q")); Key(613,26,TEXT("E")); Word(669,TR("Orbit","시점"));
        Panel({X+739,Y+12},{14,24},7,Color::Transparent,Ivory,1.25f,4);
        Line({{X+746,Y+12},{X+746,Y+20}},Ivory,1.35f);
        Line({{X+739,Y+20},{X+753,Y+20}},Ivory,1);
        Word(817,TR("Wheel Zoom","휠 거리")); Key(903,26,TEXT("V")); Word(966,TR("Return","나가기"));
    }
};
}

int32 UPCSPDemoHUDWidgetBase::PaintMenu(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer) const
{
    using namespace CanalHUD;
    const FCanalLayout L(UWidgetLayoutLibrary::GetViewportSize(this));
    const float DPI=FMath::Max(.1f,UWidgetLayoutLibrary::GetViewportScale(this));
    const FStreetPainter Art{{Geometry,Elements,Layer,L.Scale/DPI}};
    const V O=L.Menu();
    Art.Panel({-20,-20},{L.Width+40,L.Height+40},0,Color(.008f,.005f,.02f,.45f),Color::Transparent,0,0);
    Art.Panel(O,{L.MenuWidth,L.MenuHeight},24,Surface,Lilac,1.25f,1);
    Art.Star(O+V(44,46),13,45,Highlight);
    Art.Star(O+V(44,46),18,0,Ivory);
    Art.Label(O+V(76,44),TR("PCSP   /   One policy, 300 personas, 1,024 residents","PCSP   /   하나의 정책, 300가지 페르소나, 주민 1,024명"),21,Ivory,0,870);
    Art.Label(O+V(30,84),TR("Every resident asks the same learned policy what to do next. Only their written persona, needs and surroundings differ.",
        "모든 주민이 같은 학습 정책에 다음 행동을 묻습니다. 다른 것은 글로 쓴 페르소나와 욕구, 주변 상황뿐입니다."),14,Muted,0,930);
    Art.Line({O+V(28,110),O+V(L.MenuWidth-28,110)},Rule,1);

    const FString About[] = {
        TR("Fly over the district and click any resident","도시 위를 날아다니며 아무 주민이나 눌러 보기"),
        TR("Stroll through the streets among them","거리로 내려가 주민들 사이를 걷기"),
        TR("Two residents, two decisions at the same moment","같은 순간에 서로 다른 선택을 한 두 사람 나란히 보기"),
        TR("Restart with another policy or engine path and measure","정책이나 실행 구조를 바꿔 다시 시작하고 측정하기")};
    const int32 Current=DemoController->CurrentView();
    for (int32 I=0; I<L.MenuViews; ++I)
    {
        const UButton& Button=*MenuButtons[I];
        const V P=L.MenuButton(I), Size=L.MenuButtonSize(I);
        const bool Hover=Button.IsHovered() || Button.HasKeyboardFocus();
        Art.Panel(P,Size,18,Hover ? Hovered : I==Current ? Selected : Ink,Hover || I==Current ? Lilac : Rim,1.1f);
        Art.Panel(P+V(20,24),{36,36},9,Ink,Ivory,1.15f,4);
        Art.Label(P+V(38,42),FString::FromInt(I+1),15);
        Art.Label(P+V(78,30),CastChecked<UTextBlock>(Button.GetContent())->GetText().ToString(),18,Ivory,0);
        Art.Label(P+V(78,58),About[I],13,Muted,0,420);
    }
    for (int32 I=L.MenuViews; I<L.MenuCount; ++I)
    {
        Art.Tab(*MenuButtons[I],L.MenuButton(I),L.MenuButtonSize(I),I==L.MenuCount-1
            || (I==L.MenuViews+3 && DemoController->IsPaused()));
    }

    struct FRow { FString Key, Text; };
    const FRow Rows[] = {
        {TEXT(""),TR("Observe and compare","관찰과 비교")},
        {TEXT("W A S D"),TR("Fly.  E / Q  up and down","날아서 이동.  E / Q  위아래")},
        {TR("Right drag","우클릭 끌기"),TR("Look around.  Arrow keys also turn","시점 회전.  방향키로도 회전")},
        {TR("Click / Tab","클릭 / Tab"),TR("Select a resident","주민 선택")},
        {TEXT("F"),TR("Follow or leave the selected resident","선택한 주민 따라가기 / 그만두기")},
        {TEXT(""),TR("Walk","걷기")},
        {TEXT("W A S D"),TR("Move.  Shift run, Space jump","이동.  Shift 달리기, Space 점프")},
        {TR("Mouse","마우스"),TR("Look around.  Wheel changes distance","시점 회전.  휠로 거리 조절")},
        {TEXT("Alt"),TR("Hold to use the pointer","누르고 있는 동안 커서 사용")},
        {TEXT(""),TR("Anywhere","공통")},
        {TEXT("P"),TR("Decisions: persona on, needs rules, persona off","판단 방식: 페르소나 켬, 욕구 규칙, 페르소나 끔")},
        {TEXT("K / R"),TR("Pause / restart","일시정지 / 처음부터 다시 시작")},
        {TEXT("T / Y"),TR("Time of day / weather","시간대 / 날씨")},
        {TEXT("H / L"),TR("Hide the interface / language","화면 표시 숨기기 / 언어")},
        {TEXT("Esc"),TR("This menu","이 메뉴")}};
    float Y=139;
    for (const FRow& Row : Rows)
    {
        if (Row.Key.IsEmpty())
        {
            if (Y>140) { Y+=8; }
            Art.Label(O+V(590,Y),Row.Text,14,Highlight,0);
        }
        else
        {
            Art.Panel(O+V(590,Y-10.5),{112,21},7,Ink,Rim,1,3);
            Art.Label(O+V(646,Y),Row.Key,12,Ivory,.5f,104);
            Art.Label(O+V(718,Y),Row.Text,13,Ivory,0,490);
        }
        Y+=25;
    }
    Art.Label(O+V(30,662),TR("Persona texts are in Korean, the language they were written in. Numbers here depend on this PC and are not the published results.",
        "여기서 재는 수치는 이 PC의 값이며 공개한 실험 결과가 아닙니다."),12.5f,Muted,0,1180);
    return Layer+8;
}

int32 UPCSPDemoHUDWidgetBase::PaintCanal(const FGeometry& Geometry, FSlateWindowElementList& Elements, int32 Layer) const
{
    const FCanalLayout L(UWidgetLayoutLibrary::GetViewportSize(this));
    const float DPI=FMath::Max(.1f,UWidgetLayoutLibrary::GetViewportScale(this));
    const CanalHUD::FStreetPainter Art{{Geometry,Elements,Layer,L.Scale/DPI}};
    const bool Street=DemoController->InStreet();
    Art.Mast(RunSnapshot.AgentCount, CanalText::Policy(UPCSPPolicySubsystem::GetPolicyMode()));

    for (int32 I=0; I<4; ++I)
    {
        const auto* Button=CanalControls[I].Get();
        if (!Button) { continue; }
        const auto* Caption=CastChecked<UTextBlock>(Button->GetContent());
        Art.Control(L,I,Caption->GetText().ToString(),I==1 && DemoController->WeatherPreset>=2,Button->IsHovered() || Button->HasKeyboardFocus(),Street);
    }
    if (DemoController->IsPaused())
    {
        using namespace CanalHUD;
        const V P((L.Width-330)*.5f,82);
        Art.Glow(P,{330,42},.8f);
        Art.Panel(P,{330,42},21,Selected,Lilac,1.1f);
        Art.Label(P+V(165,21),TR("Paused   /   K to resume","일시정지   /   K 다시 진행"),14);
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
