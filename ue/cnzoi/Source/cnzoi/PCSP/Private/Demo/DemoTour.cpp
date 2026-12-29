// -DemoTour=<folder>: the downloadable demo presses its own buttons and keys, saves a picture
// of every view with frame rate and memory, writes tour.txt there and quits.
#include "PCSPTypes.h"

#if PCSP_PORTABLE_DEMO
#include "PCSPDemoPlayerController.h"
#include "Blueprint/UserWidget.h"
#include "Components/Button.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMemory.h"
#include "Inference/PCSPPolicySubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "Sim/PCSPEvaluationSubsystem.h"
#include "UI/CanalText.h"
#include "UI/PCSPDemoHUDWidgetBase.h"
#include "UnrealClient.h"

class FPCSPDemoTour
{
public:
    explicit FPCSPDemoTour(const FString& InFolder) : Folder(InFolder), Start(FPlatformTime::Seconds())
    {
        auto Click = [this](auto Which) { return [this, Which]() { Press(Which(*Hud())); }; };
        auto Menu = [Click](int32 I) { return Click([I](UPCSPDemoHUDWidgetBase& H) { return H.MenuButtons[I].Get(); }); };
        auto Dock = [Click](int32 I) { return Click([I](UPCSPDemoHUDWidgetBase& H) { return H.DockButtons[I].Get(); }); };
        auto Top = [Click](int32 I) { return Click([I](UPCSPDemoHUDWidgetBase& H) { return H.CanalControls[I].Get(); }); };
        auto Tap = [this](FKey Which) { return [this, Which]() { Send(Which, true); Send(Which, false); }; };
        auto Hold = [this](FKey Which, bool bDown) { return [this, Which, bDown]() { Send(Which, bDown); }; };
        auto View = [this](int32 I) { return [this, I]() { return PC()->CurrentView() == I && !PC()->IsMenuOpen(); }; };
        auto MenuIs = [this](bool bOpen) { return [this, bOpen]() { return PC()->IsMenuOpen() == bOpen; }; };
        auto Paused = [this](bool bOn) { return [this, bOn]() { return PC()->IsPaused() == bOn; }; };
        auto Policy = [](int32 I) { return [I]() { return int32(UPCSPPolicySubsystem::GetPolicyMode()) == I; }; };
        auto Mark = [this]() { Place = PC()->GetPawn()->GetActorLocation(); Facing = PC()->GetControlRotation(); };
        auto Moved = [this]() { return FVector::Dist(Place, PC()->GetPawn()->GetActorLocation()) > 100.; };
        auto Always = []() { return true; };

        Check(TEXT("menu opens at start"), []() {}, MenuIs(true));
        Shot(TEXT("1-menu"), 8.f);
        Check(TEXT("click language"), [this, Menu]() { bWasKorean = CanalText::Korean(); Menu(6)(); }, [this]() { return CanalText::Korean() != bWasKorean; });
        Shot(TEXT("1-menu-other-language"), 1.f);
        Check(TEXT("L language back"), Tap(EKeys::L), [this]() { return CanalText::Korean() == bWasKorean; });
        Check(TEXT("click graphics"), [this, Menu]() { Level = PC()->GetQuality(); Menu(5)(); }, [this]() { return PC()->GetQuality() == (Level + 1) % 3; });
        Check(TEXT("click graphics again"), Menu(5), [this]() { return PC()->GetQuality() == (Level + 2) % 3; });
        Check(TEXT("click graphics back"), Menu(5), [this]() { return PC()->GetQuality() == Level; });
        Check(TEXT("click start"), Menu(10), MenuIs(false));
        Shot(TEXT("2-observe"), 15.f);
        Check(TEXT("W flies"), [Mark, Hold]() { Mark(); Hold(EKeys::W, true)(); }, Moved);
        Check(TEXT("release W"), Hold(EKeys::W, false), Always);
        Check(TEXT("right drag turns"), [this, Mark]() { Mark(); Drag(); }, [this]() { return !Facing.Equals(PC()->GetControlRotation(), 1.); });
        Check(TEXT("click a resident"), [this]() { ClickResident(); }, [this]() { return Now() - Since > 1. && Hud()->GetAgentSnapshot().PersonaId > 0; }, 10.f);
        Check(TEXT("click follow"), Dock(2), [this]() { return PC()->IsThirdPersonCameraActive(); });
        Check(TEXT("click details"), Dock(3), [this]() { return Hud()->bShowDetails; });
        Shot(TEXT("3-details"), 5.f);
        Check(TEXT("click overview"), Dock(3), [this]() { return !Hud()->bShowDetails; });
        Check(TEXT("click pin"), Dock(0), [this]() { return Hud()->HasPinnedComparison(); });
        Check(TEXT("click clear"), Dock(1), [this]() { return !Hud()->HasPinnedComparison(); });
        Check(TEXT("Esc opens the menu"), Tap(EKeys::Escape), MenuIs(true));
        Check(TEXT("click compare"), Menu(2), View(2));
        Shot(TEXT("4-compare"), 15.f);
        Check(TEXT("Tab changes resident"), [this, Tap]() { Resident = Hud()->GetAgentSnapshot().StableIndex; Tap(EKeys::Tab)(); },
            [this]() { return Hud()->GetAgentSnapshot().StableIndex != Resident; });
        Check(TEXT("P needs rules"), Tap(EKeys::P), Policy(1));
        Check(TEXT("P persona off"), Tap(EKeys::P), Policy(2));
        Check(TEXT("P persona on"), Tap(EKeys::P), Policy(0));
        Check(TEXT("K pauses"), Tap(EKeys::K), Paused(true));
        Shot(TEXT("5-paused"), 1.f);
        Check(TEXT("Esc while paused"), Tap(EKeys::Escape), MenuIs(true));
        Check(TEXT("click resume"), Menu(7), Paused(false));
        Check(TEXT("click walk"), Menu(1), View(1));
        Check(TEXT("walk forward"), [Mark, Hold]() { Mark(); Hold(EKeys::W, true)(); }, Moved);
        Shot(TEXT("6-walk"), 12.f);
        Check(TEXT("stop walking"), Hold(EKeys::W, false), Always);
        Check(TEXT("M frees the pointer"), Tap(EKeys::M), [this]() { return PC()->IsMenuOpen() && PC()->bShowMouseCursor; });
        Check(TEXT("Esc closes the menu"), Tap(EKeys::Escape), [this]() { return !PC()->IsMenuOpen() && !PC()->bShowMouseCursor; });
        Check(TEXT("T sunset"), [Tap]() { Tap(EKeys::T)(); Tap(EKeys::T)(); }, [this]() { return PC()->TimePreset == 2; });
        Check(TEXT("Y rain"), [Tap]() { Tap(EKeys::Y)(); Tap(EKeys::Y)(); }, [this]() { return PC()->WeatherPreset == 2; });
        Shot(TEXT("7-walk-rain"), 8.f);
        Check(TEXT("R restarts and walks again"), [this, Tap]() { World = PC()->GetWorld(); Tap(EKeys::R)(); },
            [this, View]() { return PC()->GetWorld() != World.Get() && PC()->TimePreset == 0 && View(1)(); }, 120.f);
        Check(TEXT("4 performance"), Tap(EKeys::Four), View(3));
        for (int32 I = 0; I < 3; ++I)
        {
            Check(*FString::Printf(TEXT("record variant %d"), I), Click([I](UPCSPDemoHUDWidgetBase& H) { return H.VariantButtons[I].Get(); }),
                [this, I]() { const auto* Run = Eval()->Latest(I); return Run && Run->bComplete; }, 180.f);
        }
        Shot(TEXT("8-performance"), 1.f);
        Check(TEXT("click back"), Dock(4), View(0));
        Check(TEXT("1 returns to the full demo"), Tap(EKeys::One),
            [this, View, Policy]() { return !Eval()->bEvaluationWorld && View(0)() && Policy(0)() && Hud()->GetRunSnapshot().AgentCount == 1024; }, 120.f);
        Check(TEXT("click menu"), Top(3), MenuIs(true));
        Shot(TEXT("9-end"), 1.f);
        Steps.Add({TEXT("click quit"), Menu(9), nullptr, 30.f, true});
    }

    bool Tick()
    {
        const double Now = FPlatformTime::Seconds();
        ++Frames;
        if (!PC() || !Hud() || Hud()->GetRunSnapshot().AgentCount == 0)
        {
            if (Now - Alive > 180.) { Report(TEXT("FAILED: no residents")); FPlatformMisc::RequestExit(false); return false; }
            return true;
        }
        Alive = Now;
        FStep& Step = Steps[Index];
        if (!bActed)
        {
            if (Now - Since < .4) { return true; }
            if (Index == 0) { FSlateApplication::Get().SetAllUserFocusToGameViewport(); }
            if (Step.bQuit)
            {
                Report(FString::Printf(TEXT("input: %d of %d passed"), Passed, Checks));
                Report(TEXT("quitting through the menu"));
            }
            Since = Now;
            Frames = 0;
            bActed = true;
            Clicked.Empty();
            // Other windows may be in front. Slate drops clicks for an inactive application, so say it is active
            // instead of taking the desktop's focus.
            if (!FSlateApplication::Get().IsActive()) { FSlateApplication::Get().ProcessApplicationActivationEvent(true); }
            if (Step.Act) { Step.Act(); }
            return true;
        }
        if (Step.bQuit)
        {
            if (Now - Since > Step.Limit) { Report(TEXT("FAILED: quit")); FPlatformMisc::RequestExit(true); return false; }
            return true;
        }
        if (Step.bShot)
        {
            if (Now - Since < Step.Limit) { return true; }
            const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
            Report(FString::Printf(TEXT("%s: %.1f fps over %.0f s, resident %llu MB, committed %llu MB"), *Step.Name,
                Frames / (Now - Since), Now - Since, Memory.UsedPhysical >> 20, Memory.UsedVirtual >> 20));
            FScreenshotRequest::RequestScreenshot(Folder / Step.Name + TEXT(".png"), true, false);
            Next(Now);
            return true;
        }
        const bool bPassed = Step.Passed();
        if (!bPassed && Now - Since < Step.Limit) { return true; }
        ++Checks;
        Passed += bPassed;
        if (!bPassed) { Report(TEXT("input FAILED: ") + Step.Name + Clicked); }
        Next(Now);
        return true;
    }

private:
    struct FStep
    {
        FString Name;
        TFunction<void()> Act;
        TFunction<bool()> Passed;
        float Limit = 3.f;
        bool bQuit = false;
        bool bShot = false;
    };
    TArray<FStep> Steps;
    FString Folder;
    double Start, Since = 0, Alive = FPlatformTime::Seconds();
    int32 Index = 0, Frames = 0, Checks = 0, Passed = 0, Level = 0, Resident = 0;
    bool bActed = false, bWasKorean = false;
    FVector Place = FVector::ZeroVector;
    FRotator Facing = FRotator::ZeroRotator;
    TWeakObjectPtr<UWorld> World;
    FString Clicked;

    void Check(const TCHAR* Name, TFunction<void()> Act, TFunction<bool()> Test, float Limit = 3.f) { Steps.Add({Name, MoveTemp(Act), MoveTemp(Test), Limit}); }
    void Shot(const TCHAR* Name, float Seconds) { Steps.Add({Name, nullptr, nullptr, Seconds, false, true}); }
    static double Now() { return FPlatformTime::Seconds(); }
    void Next(double Now) { ++Index; bActed = false; Since = Now; }
    void Report(const FString& Line)
    {
        FFileHelper::SaveStringToFile(FString::Printf(TEXT("%.1f\t%s\n"), FPlatformTime::Seconds() - Start, *Line), *(Folder / TEXT("tour.txt")),
            FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
    }

    APCSPDemoPlayerController* PC() const
    {
        UWorld* Current = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        return Current && Current->HasBegunPlay() ? Cast<APCSPDemoPlayerController>(Current->GetFirstPlayerController()) : nullptr;
    }
    UPCSPDemoHUDWidgetBase* Hud() const { return PC() ? PC()->DemoHud.Get() : nullptr; }
    UPCSPEvaluationSubsystem* Eval() const { return PC()->GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>(); }

    void Send(FKey Which, bool bDown)
    {
        FSlateApplication& Slate = FSlateApplication::Get();
        const FKeyEvent Event(Which, FModifierKeysState(), 0, false, 0, 0);
        if (bDown) { Slate.ProcessKeyDownEvent(Event); } else { Slate.ProcessKeyUpEvent(Event); }
    }
    void Mouse(FVector2D At, FKey Button = EKeys::LeftMouseButton)
    {
        FSlateApplication& Slate = FSlateApplication::Get();
        // A button only accepts a click while hovered. This moves Slate's pointer, not the desktop cursor.
        Slate.ProcessMouseMoveEvent(FPointerEvent(0, At, At - FVector2D(1, 0), TSet<FKey>(), EKeys::Invalid, 0, FModifierKeysState()));
        Slate.ProcessMouseButtonDownEvent(nullptr, FPointerEvent(0, At, At, TSet<FKey>{Button}, Button, 0, FModifierKeysState()));
        Slate.ProcessMouseButtonUpEvent(FPointerEvent(0, At, At, TSet<FKey>(), Button, 0, FModifierKeysState()));
    }
    void Press(const UButton* Button)
    {
        if (!Button) { return; }
        ON_SCOPE_EXIT
        {
            FSlateApplication& Slate = FSlateApplication::Get();
            const TSharedPtr<SWidget> Captor = Slate.GetCursorUser()->GetCursorCaptor();
            const FWidgetPath Under = Slate.LocateWindowUnderMouse(Slate.GetCursorUser()->GetCursorPosition(), Slate.GetInteractiveTopLevelWindows());
            Clicked = FString::Printf(TEXT(" (hovered %d, enabled %d, visible %d, active %d, captor %s, under pointer %s)"), Button->IsHovered(),
                Button->GetIsEnabled(), Button->IsVisible(), Slate.IsActive(), Captor ? *Captor->GetTypeAsString() : TEXT("none"),
                Under.IsValid() ? *Under.GetLastWidget()->GetTypeAsString() : TEXT("nothing"));
        };
        const FGeometry& Geometry = Button->GetCachedGeometry();
        Mouse(FVector2D(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * .5f)));
    }
    void Drag()
    {
        FSlateApplication& Slate = FSlateApplication::Get();
        const FGeometry& Geometry = Hud()->GetCachedGeometry();
        FVector2D At(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * .5f));
        const TSet<FKey> Down{EKeys::RightMouseButton};
        Slate.ProcessMouseButtonDownEvent(nullptr, FPointerEvent(0, At, At, Down, EKeys::RightMouseButton, 0, FModifierKeysState()));
        for (int32 I = 0; I < 10; ++I)
        {
            const FVector2D To = At + FVector2D(12, 0);
            Slate.ProcessMouseMoveEvent(FPointerEvent(0, To, At, Down, EKeys::Invalid, 0, FModifierKeysState()));
            At = To;
        }
        Slate.ProcessMouseButtonUpEvent(FPointerEvent(0, At, At, TSet<FKey>(), EKeys::RightMouseButton, 0, FModifierKeysState()));
    }
    /** Follows someone first so that a body is certain to stand under the pointer, clears the selection and clicks it. */
    void ClickResident()
    {
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this, Tries = 0](float) mutable
        {
            if (!Hud() || (Tries % 24 && Hud()->GetAgentSnapshot().PersonaId > 0) || Tries > 120) { return false; }
            if (Tries++ % 24 == 0)
            {
                PC()->FocusNearestAgent();
                Hud()->RefreshHud();
                const FVector Body = Hud()->GetAgentSnapshot().AgentLocation;
                PC()->ClearObservedAgent();
                Hud()->RefreshHud();
                PC()->GetPawn()->SetActorLocation(Body + FVector(-350, 0, 900));
                PC()->SetControlRotation((Body + FVector(0, 0, 140) - PC()->GetPawn()->GetActorLocation()).Rotation());
                return true;
            }
            // Residents keep walking, so sweep the middle of the picture until one is hit.
            const FGeometry& Geometry = Hud()->GetCachedGeometry();
            const FVector2D Offset((Tries % 8 - 4) * .03, (Tries / 8 % 3 - 1) * .05);
            const FVector2D At(Geometry.LocalToAbsolute(Geometry.GetLocalSize() * (FVector2D(.5, .5) + Offset)));
            Mouse(At);
            return true;
        }), .06f);
    }
};

void StartDemoTour()
{
    static TUniquePtr<FPCSPDemoTour> Tour;
    FString Folder;
    if (Tour || !FParse::Value(FCommandLine::Get(), TEXT("DemoTour="), Folder)) { return; }
    Tour = MakeUnique<FPCSPDemoTour>(Folder);
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float) { return Tour->Tick(); }));
}
#endif
