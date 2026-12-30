// The parts of the demo controller a first-time player needs: menu, views, pause, restart, quit.
#include "PCSPDemoPlayerController.h"
#include "CanalWeather.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameUserSettings.h"
#include "Kismet/KismetSystemLibrary.h"
#include "PCSPMassSpawner.h"
#include "Sim/PCSPEvaluationSubsystem.h"
#include "Sim/PCSPPerfSamplerSubsystem.h"
#include "UI/CanalText.h"
#include "UI/PCSPDemoHUDWidgetBase.h"

#if PCSP_PORTABLE_DEMO
void StartDemoTour();
#endif

namespace
{
UPCSPEvaluationSubsystem* Evaluation(const UObject* Context)
{
    return Context->GetWorld()->GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>();
}
}

void APCSPDemoPlayerController::BeginDemo()
{
    auto* Eval = Evaluation(this);
    if (!Eval) { return; }
    WantedView = Eval->OpenView;
    Eval->OpenView = INDEX_NONE;
    // Between frames, because residents cannot be read while Mass is processing inside a world tick.
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
    {
        if (WantedView != INDEX_NONE && TryView(WantedView)) { WantedView = INDEX_NONE; }
        if (bThirdPersonCameraActive && ObservedMassSpawner.IsValid() && !(DemoHud && DemoHud->IsPerformanceOpen()))
        {
            UpdateMassFollowCamera();
        }
        return true;
    }));
#if PCSP_PORTABLE_DEMO
    UGameUserSettings* Settings = GEngine->GetGameUserSettings();
    // Let the first start pick a level this PC can hold.
    if (Settings && Settings->GetLastGPUBenchmarkResult() < 0.f && FApp::CanEverRender())
    {
        Settings->RunHardwareBenchmark();
        Settings->ApplyHardwareBenchmarkResults();
        Settings->SetOverallScalabilityLevel(FMath::Clamp(Settings->GetOverallScalabilityLevel(), 0, 2));
        Settings->ApplySettings(false);
    }
    bMenuOpen = !Eval->bMenuSeen;
    if (DemoHud) { DemoHud->RefreshHud(); }
    StartDemoTour();
#endif
}

void APCSPDemoPlayerController::ToggleMenu()
{
    bMenuOpen = !bMenuOpen;
    ACanalWeather::PlayInterface(this, TEXT("Page"), .4f);
    if (!bMenuOpen)
    {
        if (auto* Eval = Evaluation(this)) { Eval->bMenuSeen = true; }
        UWidgetBlueprintLibrary::SetFocusToGameViewport();
    }
    if (DemoHud)
    {
        // The menu also brings back an interface hidden with H.
        if (bMenuOpen) { DemoHud->SetVisibility(ESlateVisibility::SelfHitTestInvisible); }
        DemoHud->RefreshHud();
    }
}

int32 APCSPDemoPlayerController::CurrentView() const
{
    return InStreet() ? 1 : !DemoHud ? 0 : DemoHud->IsPerformanceOpen() ? 3 : DemoHud->HasPinnedComparison() ? 2 : 0;
}

void APCSPDemoPlayerController::ShowView(int32 View)
{
    if (IsPaused()) { SetPause(false); }
    if (bMenuOpen) { ToggleMenu(); }
    auto* Eval = Evaluation(this);
    if (View != 3 && Eval && Eval->bEvaluationWorld)
    {
        Eval->RestartDemo(View);
        return;
    }
    WantedView = View;
}

bool APCSPDemoPlayerController::TryView(int32 View)
{
    if (!DemoHud) { return false; }
    APCSPMassSpawner* Crowd = nullptr;
    for (TActorIterator<APCSPMassSpawner> It(GetWorld()); It && !Crowd; ++It)
    {
        if (It->GetSpawnedEntityCount() > 1) { Crowd = *It; }
    }
    if ((View == 1 || View == 2) && !Crowd) { return false; }
    DemoHud->ShowPerformance(View == 3);
    if (View == 1)
    {
        if (!InStreet()) { ToggleStreet(); }
        DemoHud->RefreshHud();
        return InStreet();
    }
    if (InStreet()) { ToggleStreet(); }
    if (View == 0)
    {
        if (ObservedMassSpawner.IsValid()) { ObservedMassSpawner->SetHighlightedAgent(INDEX_NONE); }
        ClearObservedAgent();
        DemoHud->ClearComparison();
    }
    if (View == 2)
    {
        // Pin the nearest resident, then follow someone who chose differently in the same moment.
        FocusNearestAgent();
        DemoHud->RefreshHud();
        DemoHud->PinComparison();
        if (!DemoHud->HasPinnedComparison()) { return false; }
        FPCSPMassAgentSnapshot First, Other;
        const int32 Start = ObservedMassStableIndex, Count = Crowd->GetSpawnedEntityCount();
        int32 Pick = (Start + 1) % Count;
        if (Crowd->GetAgentSnapshot(Start, First))
        {
            for (int32 I = 1; I < Count; ++I)
            {
                const int32 Index = (Start + I) % Count;
                if (Crowd->GetAgentSnapshot(Index, Other) && Other.Action != First.Action) { Pick = Index; break; }
            }
        }
        ObserveMassAgent(Crowd, Pick, true);
    }
    DemoHud->RefreshHud();
    return true;
}

void APCSPDemoPlayerController::TogglePause()
{
    const bool bPause = !IsPaused();
    if (bPause)
    {
        // A recording with a hole in it is not a measurement.
        if (auto* Perf = GetWorld()->GetSubsystem<UPCSPPerfSamplerSubsystem>()) { Perf->StopEvaluationForReplay(); }
    }
    SetPause(bPause);
    if (DemoHud) { DemoHud->RefreshHud(); }
}

void APCSPDemoPlayerController::RestartDemo()
{
    const int32 View = CurrentView();
    SetPause(false);
    if (bMenuOpen) { ToggleMenu(); }
    if (auto* Eval = Evaluation(this)) { Eval->RestartDemo(View); }
}

void APCSPDemoPlayerController::ToggleLanguage()
{
    CanalText::SetKorean(!CanalText::Korean());
    if (DemoHud) { DemoHud->RefreshHud(); }
}

int32 APCSPDemoPlayerController::GetQuality()
{
    const UGameUserSettings* Settings = GEngine->GetGameUserSettings();
    const int32 Level = Settings ? Settings->GetOverallScalabilityLevel() : -1;
    return Level < 0 ? 2 : FMath::Min(Level, 2);
}

void APCSPDemoPlayerController::CycleQuality()
{
    if (UGameUserSettings* Settings = GEngine->GetGameUserSettings())
    {
        Settings->SetOverallScalabilityLevel((GetQuality() + 1) % 3);
        Settings->ApplySettings(false);
    }
    if (DemoHud) { DemoHud->RefreshHud(); }
}

void APCSPDemoPlayerController::QuitDemo()
{
    UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
}

void APCSPDemoPlayerController::LeaveEvaluationCamera()
{
    if (!bThirdPersonCameraActive && !InStreet()) { ClearFocus(); }
}
