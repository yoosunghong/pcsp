#include "PCSPDemoPlayerController.h"
#include "Containers/Ticker.h"
#include "CanalWeather.h"
#include "Components/Button.h"
#include "AudioMixerBlueprintLibrary.h"
#include "CanalRig.h"
#include "InputKeyEventArgs.h"
#include "GameFramework/CharacterMovementComponent.h"

#include "EngineUtils.h"
#include "Components/InputComponent.h"
#include "PCSPAgentCharacter.h"
#include "PCSPAgentDebugViewModel.h"
#include "PCSPPersonaComponent.h"
#include "UI/PCSPDemoHUDWidgetBase.h"
#include "Inference/PCSPPolicySubsystem.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "GameFramework/SpectatorPawn.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "Blueprint/UserWidget.h"
#include "PCSPMassSpawner.h"
#include "Camera/CameraActor.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Sim/PCSPPerfSamplerSubsystem.h"

APCSPDemoPlayerController::APCSPDemoPlayerController()
{
	bShowMouseCursor = true;
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;
	bAutoManageActiveCameraTarget = false;
	// A paused district can still be inspected: selection, camera blends and the menu keep working.
	bShouldPerformFullTickWhenPaused = true;
}

void APCSPDemoPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	ConfigureFreeCameraPawn(InPawn);
}

void APCSPDemoPlayerController::ConfigureFreeCameraPawn(APawn* InPawn) const
{
	constexpr float PortfolioFreeCameraMaxSpeed = 8000.f;
	constexpr float PortfolioFreeCameraAcceleration = 24000.f;
	constexpr float PortfolioFreeCameraDeceleration = 32000.f;
	if (!InPawn || Cast<APCSPAgentCharacter>(InPawn)) { return; }
	if (UFloatingPawnMovement* Movement = InPawn->FindComponentByClass<UFloatingPawnMovement>())
	{
		Movement->MaxSpeed = PortfolioFreeCameraMaxSpeed;
		Movement->Acceleration = PortfolioFreeCameraAcceleration;
		Movement->Deceleration = PortfolioFreeCameraDeceleration;
	}
}

void APCSPDemoPlayerController::BeginPlay()
{
	// Super invokes the Blueprint BeginPlay graph, which may create the legacy
	// HUD immediately. The read-only adapter must already exist at that point.
	GetViewModel();
	Super::BeginPlay();
	ConfigureFreeCameraPawn(GetPawn() ? GetPawn() : GetSpectatorPawn());

	FInputModeGameAndUI InputMode;
	InputMode.SetHideCursorDuringCapture(true);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(InputMode);
	ApplySky();

	if (DemoHudClass && !DemoHud)
	{
		DemoHud = CreateWidget<UPCSPDemoHUDWidgetBase>(this, DemoHudClass);
		if (DemoHud)
		{
			DemoHud->AddToPlayerScreen(10);
		}
	}
	BeginDemo();
	if (FParse::Param(FCommandLine::Get(), TEXT("PCSP_DemoSmoke")))
	{
		GetWorld()->GetTimerManager().SetTimer(DemoSmokeTimer, this,
			&APCSPDemoPlayerController::RunMassDemoSmokeCheck, 6.f, false);
	}
#if !UE_BUILD_SHIPPING
	if (FParse::Param(FCommandLine::Get(), TEXT("PCSP_CanalSmoke")))
	{
		GetWorld()->GetTimerManager().SetTimer(DemoSmokeTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			const int32 RawStep = DemoSmokeFrame++;
			const bool bStudy = FParse::Param(FCommandLine::Get(), TEXT("PCSP_WeatherStudy"));
			if (bStudy && RawStep>=6 && RawStep<14)
			{
				const int32 Index = (RawStep-6)/2;
				const TCHAR* Names[] = {TEXT("DaySnow"),TEXT("ClearDawn"),TEXT("ClearSunset"),TEXT("ClearNight")};
				if (RawStep%2==0)
				{
					TimePreset = Index;
					WeatherPreset = Index==0 ? 3 : 1;
					ApplySky();
				}
				else
				{
					FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() /
						FString::Printf(TEXT("Canal/%s.png"), Names[Index]), true, false);
				}
				return;
			}
			const int32 Step = bStudy && RawStep>=14 ? RawStep-8 : RawStep;
			if (Step == 0) { CycleTime(); CycleWeather(); }
			if (FParse::Param(FCommandLine::Get(), TEXT("PCSP_AudioSmoke")))
			{
				if (Step == 1) { UAudioMixerBlueprintLibrary::StartRecordingOutput(this, 10.f); }
				if (Step == 5)
				{
					UAudioMixerBlueprintLibrary::StopRecordingOutput(this, EAudioRecordingExportType::WavFile, TEXT("CanalMix"), TEXT(""));
				}
			}
			// Exercise the same input path as a keyboard, including the jump edges.
			if (Step == 2)
			{
				InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::V, IE_Pressed, 1.f));
				InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W, IE_Pressed, 1.f));
				CycleTime();
				CycleWeather();
			}
			if (Step == 4) { CycleTime(); CycleWeather(); }
			if (Step == 3 && InStreet())
			{
				UE_LOG(LogTemp, Display, TEXT("CanalSmoke moving speed=%.1f at %s"),
					GetPawn()->GetVelocity().Size2D(), *GetPawn()->GetActorLocation().ToString());
				InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::V, IE_Released, 0.f));
				InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftShift, IE_Pressed, 1.f));
				FTimerHandle JumpTimer;
				GetWorld()->GetTimerManager().SetTimer(JumpTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
				{
					if (!InStreet()) { return; }
					UE_LOG(LogTemp, Display, TEXT("CanalSmoke sprint=%.1f"), Walker->GetVelocity().Size2D());
					InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::SpaceBar, IE_Pressed, 1.f));
				}), .8f, false);
				FTimerHandle AirTimer;
				GetWorld()->GetTimerManager().SetTimer(AirTimer, FTimerDelegate::CreateWeakLambda(this, [this]()
				{
					if (!InStreet()) { return; }
					UE_LOG(LogTemp, Display, TEXT("CanalSmoke airborne=%d"), Walker->GetCharacterMovement()->IsFalling());
					FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Canal/Jump.png"), true, false);
					for (FKey Key : { EKeys::SpaceBar, EKeys::LeftShift, EKeys::W })
					{
						InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Released, 0.f));
					}
				}), 1.2f, false);
			}
			if (Step == 5 && InStreet())
			{
				UE_LOG(LogTemp, Display, TEXT("CanalSmoke landed=%d"), Walker->GetCharacterMovement()->IsMovingOnGround()
					&& Walker->GetVelocity().IsNearlyZero());
				// Check the other three directions relative to the orbit camera.
				InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::A, IE_Pressed, 1.f));
				for (int32 I = 0; I < 3; ++I)
				{
					FTimerHandle DirectionTimer;
					GetWorld()->GetTimerManager().SetTimer(DirectionTimer, FTimerDelegate::CreateWeakLambda(this, [this,I]()
					{
						if (!InStreet()) { return; }
						const FKey Keys[] = { EKeys::A, EKeys::D, EKeys::S };
						const FRotator Heading(0, GetControlRotation().Yaw, 0);
						const FVector Motion = Heading.UnrotateVector(Walker->GetVelocity().GetSafeNormal2D());
						const double Along = I == 0 ? -Motion.Y : I == 1 ? Motion.Y : -Motion.X;
						UE_LOG(LogTemp, Display, TEXT("CanalSmoke direction=%s aligned=%d"), *Keys[I].ToString(), Along > .95);
						InputKey(FInputKeyEventArgs::CreateSimulated(Keys[I], IE_Released, 0.f));
						if (I < 2) { InputKey(FInputKeyEventArgs::CreateSimulated(Keys[I+1], IE_Pressed, 1.f)); }
						else { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Canal/Backstep.png"), true, false); }
					}), .5f*(I+1), false);
				}
			}
			if (Step == 6)
			{
				UE_LOG(LogTemp, Display, TEXT("CanalSmoke street=%d time=%d weather=%d hud=%d"),
					InStreet(), TimePreset, WeatherPreset, DemoHud && DemoHud->IsPolicyBadgeVisible());
				if (InStreet()) { ToggleStreet(); }
				TimePreset = 0;
				WeatherPreset = 0;
				ApplySky();
				FocusNearestAgent();
			}
			if (Step%2 == 1)
			{
				FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() /
					FString::Printf(TEXT("Canal/Frame%d.png"), Step), true, false);
			}
			if (Step == 8)
			{
				UE_LOG(LogTemp, Display, TEXT("CanalSmoke follow=%d"), IsThirdPersonCameraActive());
				// Press a real button and open the menu once for their sounds.
				if (UButton* Details = DemoHud ? Cast<UButton>(DemoHud->GetWidgetFromName(TEXT("PortfolioDetails"))) : nullptr)
				{
					Details->OnClicked.Broadcast();
				}
				ToggleMenu();
				GetWorld()->GetTimerManager().ClearTimer(DemoSmokeTimer);
				ConsoleCommand(TEXT("quit"));
			}
		}), 2.f, true, 8.f);
	}
#endif
	if (FParse::Param(FCommandLine::Get(), TEXT("PCSP_PerformanceSmoke")))
	{
		GetWorld()->GetTimerManager().SetTimer(DemoSmokeTimer, this,
			&APCSPDemoPlayerController::RunPerformanceSmokeStep, 6.f, false);
	}
}

void APCSPDemoPlayerController::RunPerformanceSmokeStep()
{
	if (!DemoHud) { UE_LOG(LogTemp, Error, TEXT("PCSPPerformanceSmoke: missing HUD")); return; }
	if (PerformanceSmokeStep == 0) { FocusNearestAgent(); DemoHud->RecordBTOnly(); }
	else if (PerformanceSmokeStep == 1) { DemoHud->RecordPCSP(); }
	else if (PerformanceSmokeStep == 2) { DemoHud->RecordNoPersona(); }
	else if (PerformanceSmokeStep == 3)
	{
		const auto* Perf = GetWorld()->GetSubsystem<UPCSPPerfSamplerSubsystem>();
		bool bPassed = Perf != nullptr && !Perf->HasWriteError();
		for (const EPCSPPolicyMode Mode : {EPCSPPolicyMode::HybridPCSP, EPCSPPolicyMode::BTOnly, EPCSPPolicyMode::HybridNoPersona})
		{
			const FPCSPPerfRun* Run = Perf ? Perf->LatestRun(Mode) : nullptr;
			bPassed &= Run && Run->Points.Num() >= 2 && Run->MeanFPS() > 0.f && Run->MeanCPU() >= 0.f && Run->MeanCPU() <= 100.f;
			if (Run) { UE_LOG(LogTemp, Display, TEXT("PCSPPerformanceSmoke: mode=%s points=%d seconds=%.2f cpu=%.2f fps=%.2f"),
				*UPCSPPolicySubsystem::PolicyModeName(Mode), Run->Points.Num(), Run->RecordedSeconds, Run->MeanCPU(), Run->MeanFPS()); }
		}
		UE_LOG(LogTemp, Display, TEXT("PCSPPerformanceSmoke: result=%s"), bPassed ? TEXT("PASS") : TEXT("FAIL"));
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("PCSP/Validation/performance_comparison.png"), true, false);
	}
	else
	{
		DemoHud->TogglePerformance();
		FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("PCSP/Validation/distribution_widget.png"), true, false);
		return;
	}
	++PerformanceSmokeStep;
	GetWorld()->GetTimerManager().SetTimer(DemoSmokeTimer, this,
		&APCSPDemoPlayerController::RunPerformanceSmokeStep, PerformanceSmokeStep == 4 ? 2.f : 12.f, false);
}

UPCSPAgentDebugViewModel* APCSPDemoPlayerController::GetViewModel() const
{
	// HUD creation can precede native BeginPlay (e.g. level/Blueprint startup).
	// This is a lazy cache, not a mutation of observed simulation state.
	if (!ViewModel)
	{
		APCSPDemoPlayerController* MutableThis = const_cast<APCSPDemoPlayerController*>(this);
		MutableThis->ViewModel = NewObject<UPCSPAgentDebugViewModel>(MutableThis, TEXT("PCSPDebugViewModel"));
	}
	return ViewModel;
}

void APCSPDemoPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (!InputComponent) { return; }

	// Legacy key bindings — no Enhanced Input asset authoring required for the demo.
	// Shift detection on Tab is done inside HandleCycleNext via IsInputKeyDown.
	InputComponent->BindKey(EKeys::F,   IE_Pressed, this, &APCSPDemoPlayerController::HandleFocusKey);
	InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &APCSPDemoPlayerController::HandleCycleNext);
	InputComponent->BindKey(EKeys::H,   IE_Pressed, this, &APCSPDemoPlayerController::HandleToggleHud);
	InputComponent->BindKey(EKeys::V, IE_Pressed, this, &APCSPDemoPlayerController::ToggleStreet);
	InputComponent->BindKey(EKeys::T, IE_Pressed, this, &APCSPDemoPlayerController::CycleTime);
	InputComponent->BindKey(EKeys::Y, IE_Pressed, this, &APCSPDemoPlayerController::CycleWeather);
	InputComponent->BindKey(EKeys::Z,   IE_Pressed, this, &APCSPDemoPlayerController::HandleToggleZoneOverlay);
	InputComponent->BindKey(EKeys::P,   IE_Pressed, this, &APCSPDemoPlayerController::HandleCyclePolicyMode);
	InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this,
		&APCSPDemoPlayerController::SelectAgentUnderCursor);
	for (const FKey Key : { EKeys::Escape, EKeys::M })
	{
		InputComponent->BindKey(Key, IE_Pressed, this, &APCSPDemoPlayerController::ToggleMenu);
	}
	InputComponent->BindKey(EKeys::K, IE_Pressed, this, &APCSPDemoPlayerController::TogglePause);
	InputComponent->BindKey(EKeys::R, IE_Pressed, this, &APCSPDemoPlayerController::RestartDemo);
	InputComponent->BindKey(EKeys::L, IE_Pressed, this, &APCSPDemoPlayerController::ToggleLanguage);
	const FKey ViewKeys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four };
	for (int32 View = 0; View < UE_ARRAY_COUNT(ViewKeys); ++View)
	{
		FInputKeyBinding Binding(FInputChord(ViewKeys[View]), IE_Pressed);
		Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [this, View]() { ShowView(View); });
		InputComponent->KeyBindings.Add(MoveTemp(Binding));
	}
	// Keys arrive inside the world tick, where Mass can be in the middle of a phase: no resident can
	// be read then, and pausing would leave it stuck there. Each key therefore acts after the frame.
	for (FInputKeyBinding& Binding : InputComponent->KeyBindings)
	{
		Binding.bExecuteWhenPaused = true;
		// Copies share the bound function, so take it out before binding a new one.
		const FInputActionUnifiedDelegate Action = Binding.KeyDelegate;
		Binding.KeyDelegate = FInputActionUnifiedDelegate();
		Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [this, Action, Key = Binding.Chord.Key]()
		{
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [Action, Key](float)
			{
				Action.Execute(Key);
				return false;
			}));
		});
	}
}

/**
 * Cycles `pcsp.PolicyMode` 0 -> 1 -> 2 -> 0 live.
 *
 * The CVar is read per decision, so the crowd changes over within one decision
 * interval and no restart is needed. This is the demo's sharpest moment: the
 * same model driving the same crowd collapses to a single behaviour once the
 * persona vector is zeroed, so the switch has to be reachable while watching.
 */
void APCSPDemoPlayerController::HandleCyclePolicyMode()
{
	static IConsoleVariable* PolicyModeVar =
		IConsoleManager::Get().FindConsoleVariable(TEXT("pcsp.PolicyMode"));
	if (!PolicyModeVar) { return; }

	const int32 Next = (PolicyModeVar->GetInt() + 1) % 3;
	PolicyModeVar->Set(Next, ECVF_SetByConsole);
	UE_LOG(LogTemp, Log, TEXT("PCSPDemo: policy mode -> %s"),
		*UPCSPPolicySubsystem::PolicyModeName(static_cast<EPCSPPolicyMode>(Next)));
	// Repaint now rather than waiting up to 100 ms for the HUD's own timer, so the
	// badge changes on the same frame as the keypress.
	if (DemoHud) { DemoHud->RefreshHud(); }
}

void APCSPDemoPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (IsValid(Atmosphere)) { Atmosphere->Destroy(); }
	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(DemoSmokeTimer); }
	if (DemoHud) { DemoHud->RemoveFromParent(); }
	Super::EndPlay(EndPlayReason);
}

void APCSPDemoPlayerController::RunMassDemoSmokeCheck()
{
	FocusNearestAgent();
	for (TActorIterator<APCSPMassSpawner> It(GetWorld()); It; ++It)
	{
		TArray<FPCSPMassAgentSnapshot> Snapshots;
		It->GetAllAgentSnapshots(Snapshots);
		for (const FPCSPMassAgentSnapshot& Snapshot : Snapshots)
		{
			if (Snapshot.bMoving)
			{
				ObserveMassAgent(*It, Snapshot.StableIndex, true);
				break;
			}
		}
		break;
	}
	if (DemoHud) { DemoHud->RefreshHud(); }
	const FPCSPHudAgentSnapshot Snapshot = GetViewModel()->BuildSnapshot(8);
	const int32 HudAgentCount = DemoHud ? DemoHud->GetRunSnapshot().AgentCount : 0;
	const float VisualScale = GetObservedAgentVisualScale();
	const float MarkerHeight = DemoHud ? DemoHud->SelectionMarkerHeight * VisualScale : 0.f;
	// The policy badge is built natively rather than authored, so nothing in the
	// WBP asset would catch it regressing. Assert it exists and is visible here.
	const bool bBadgeVisible = DemoHud && DemoHud->IsPolicyBadgeVisible();
	if (DemoHud)
	{
		DemoHud->PinComparison();
		const bool bPinned = DemoHud->HasPinnedComparison();
		CycleAgent(1);
		DemoHud->RefreshHud();
		const bool bSurvivedSelection = DemoHud->HasPinnedComparison();
		DemoHud->ToggleDetails();
		DemoHud->ToggleDetails();
		DemoHud->ClearComparison();
		const bool bCleared = !DemoHud->HasPinnedComparison();
		DemoHud->PinComparison();
		CycleAgent(1);
		DemoHud->RefreshHud();
		UE_LOG(LogTemp, Display, TEXT("PCSPPortfolioSmoke: pin=%s selection=%s clear=%s"),
			bPinned ? TEXT("PASS") : TEXT("FAIL"), bSurvivedSelection ? TEXT("PASS") : TEXT("FAIL"),
			bCleared ? TEXT("PASS") : TEXT("FAIL"));
	}
	const bool bPassed = Snapshot.bMassEntity && Snapshot.Needs.Num() == 8
		&& HudAgentCount > 0 && IsThirdPersonCameraActive() && bBadgeVisible;
	UE_LOG(LogTemp, Display,
		TEXT("PCSPMassDemoSmoke: result=%s selected_mass=%s stable_index=%d needs=%d history=%d hud_agents=%d follow_camera=%s policy_badge=%s policy_mode=%s visual_scale=%.2f marker_height=%.1f camera_distance=%.1f camera_height=%.1f look_at_height=%.1f"),
		bPassed ? TEXT("PASS") : TEXT("FAIL"), Snapshot.bMassEntity ? TEXT("true") : TEXT("false"),
		Snapshot.StableIndex, Snapshot.Needs.Num(), Snapshot.RecentEvents.Num(), HudAgentCount,
		IsThirdPersonCameraActive() ? TEXT("true") : TEXT("false"),
		bBadgeVisible ? TEXT("visible") : TEXT("MISSING"),
		*UPCSPPolicySubsystem::PolicyModeName(UPCSPPolicySubsystem::GetPolicyMode()), VisualScale,
		MarkerHeight, MassFollowDistance * VisualScale, MassFollowHeight * VisualScale,
		MassLookAtHeight * VisualScale);
	GetWorld()->GetTimerManager().SetTimer(DemoSmokeTimer, this,
		&APCSPDemoPlayerController::CaptureMassDemoSmokeFrame, 0.6f, false);
}

void APCSPDemoPlayerController::CaptureMassDemoSmokeFrame()
{
	if (DemoSmokeFrame == 2 && DemoHud) { DemoHud->ToggleDetails(); }
	++DemoSmokeFrame;
	const FString Path = FPaths::ProjectSavedDir() / TEXT("PCSP/Validation")
		/ FString::Printf(TEXT("mass_demo_frame_%02d.png"), DemoSmokeFrame);
	FScreenshotRequest::RequestScreenshot(Path, true, false);
	if (DemoSmokeFrame < 3)
	{
		GetWorld()->GetTimerManager().SetTimer(DemoSmokeTimer, this,
			&APCSPDemoPlayerController::CaptureMassDemoSmokeFrame, 0.4f, false);
	}
}

void APCSPDemoPlayerController::PlayerTick(const float DeltaSeconds)
{
	Super::PlayerTick(DeltaSeconds);
	if (InStreet()) { UpdateStreet(DeltaSeconds); }
}

void APCSPDemoPlayerController::UpdateMassFollowCamera()
{
	APCSPMassSpawner* Spawner = ObservedMassSpawner.Get();
	FPCSPMassAgentSnapshot Snapshot;
	if (!Spawner || !MassFollowCamera
		|| !Spawner->GetAgentSnapshot(ObservedMassStableIndex, Snapshot)) { return; }
	const float VisualScale = Spawner->GetRepresentationScale();
	const FVector LookAt = Snapshot.Location
		+ FVector(0.f, 0.f, MassLookAtHeight * VisualScale);
	const FVector CameraLocation = Snapshot.Location
		- Snapshot.Rotation.Vector() * (MassFollowDistance * VisualScale)
		+ FVector(0.f, 0.f, MassFollowHeight * VisualScale);
	MassFollowCamera->SetActorLocationAndRotation(CameraLocation, (LookAt - CameraLocation).Rotation());
}

float APCSPDemoPlayerController::GetObservedAgentVisualScale() const
{
	if (const APCSPMassSpawner* Spawner = ObservedMassSpawner.Get())
	{
		return Spawner->GetRepresentationScale();
	}
	if (const APCSPAgentCharacter* Agent = ObservedAgent.Get())
	{
		return FMath::Max(0.1f, Agent->GetActorScale3D().GetAbsMax());
	}
	return 1.f;
}

void APCSPDemoPlayerController::SelectAgentUnderCursor()
{
	FHitResult Hit;
	if (GetHitResultUnderCursor(ECC_Visibility, false, Hit))
	{
		if (APCSPMassSpawner* Spawner = Cast<APCSPMassSpawner>(Hit.GetActor()))
		{
			int32 StableIndex = INDEX_NONE;
			if (Spawner->GetStableIndexFromHit(Hit.GetComponent(), Hit.Item, StableIndex))
			{
				ObserveMassAgent(Spawner, StableIndex, bThirdPersonCameraActive);
				return;
			}
		}
	}

	// Static crowd bakes may intentionally omit physics collision. Pick against
	// the Mass body centers as a fallback, without creating per-entity actors.
	FVector RayOrigin;
	FVector RayDirection;
	if (!DeprojectMousePositionToWorld(RayOrigin, RayDirection)) { return; }
	APCSPMassSpawner* BestSpawner = nullptr;
	int32 BestStableIndex = INDEX_NONE;
	float BestDepth = TNumericLimits<float>::Max();
	for (TActorIterator<APCSPMassSpawner> It(GetWorld()); It; ++It)
	{
		const float VisualScale = It->GetRepresentationScale();
		TArray<FPCSPMassAgentSnapshot> Snapshots;
		It->GetAllAgentSnapshots(Snapshots);
		for (const FPCSPMassAgentSnapshot& Snapshot : Snapshots)
		{
			const FVector Center = Snapshot.Location + FVector(0.f, 0.f, 95.f * VisualScale);
			const float Depth = FVector::DotProduct(Center - RayOrigin, RayDirection);
			if (Depth <= 0.f || Depth >= BestDepth) { continue; }
			const float DistanceSq = FVector::DistSquared(Center, RayOrigin + RayDirection * Depth);
			if (DistanceSq > FMath::Square(85.f * VisualScale)) { continue; }
			BestDepth = Depth;
			BestSpawner = *It;
			BestStableIndex = Snapshot.StableIndex;
		}
	}
	if (BestSpawner) { ObserveMassAgent(BestSpawner, BestStableIndex, bThirdPersonCameraActive); }
}

void APCSPDemoPlayerController::HandleFocusKey()
{
	if (bThirdPersonCameraActive) { ClearFocus(); }
	else if (ObservedAgent.IsValid() || ObservedMassSpawner.IsValid()) { SetThirdPersonCameraActive(true); }
	else { FocusNearestAgent(); }
}

void APCSPDemoPlayerController::HandleCycleNext()
{
	const bool bShift = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
	CycleAgent(bShift ? -1 : +1);
}
void APCSPDemoPlayerController::HandleCyclePrev() { CycleAgent(-1); }
void APCSPDemoPlayerController::HandleToggleHud()          { OnHudToggle.Broadcast(); }
void APCSPDemoPlayerController::HandleToggleZoneOverlay()  { OnZoneOverlayToggle.Broadcast(); }

void APCSPDemoPlayerController::GatherAgentsSortedByPersona(TArray<APCSPAgentCharacter*>& Out) const
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	for (TActorIterator<APCSPAgentCharacter> It(World); It; ++It)
	{
		APCSPAgentCharacter* A = *It;
		if (!IsValid(A)) { continue; }
		if (!A->FindComponentByClass<UPCSPPersonaComponent>()) { continue; }
		Out.Add(A);
	}
	Out.Sort([](const APCSPAgentCharacter& Lhs, const APCSPAgentCharacter& Rhs)
	{
		const UPCSPPersonaComponent* L = Lhs.FindComponentByClass<UPCSPPersonaComponent>();
		const UPCSPPersonaComponent* R = Rhs.FindComponentByClass<UPCSPPersonaComponent>();
		const int32 Li = L ? L->GetPersonaId() : 0;
		const int32 Ri = R ? R->GetPersonaId() : 0;
		return Li < Ri;
	});
}

void APCSPDemoPlayerController::FocusNearestAgent()
{
	UWorld* World = GetWorld();
	if (!World) { return; }

	FVector Origin = FVector::ZeroVector;
	FRotator UnusedRot;
	GetPlayerViewPoint(Origin, UnusedRot);

	// Mass is the primary population. Prefer it whenever a live Mass spawner exists.
	APCSPMassSpawner* BestMassSpawner = nullptr;
	int32 BestMassIndex = INDEX_NONE;
	float BestMassDistance = TNumericLimits<float>::Max();
	for (TActorIterator<APCSPMassSpawner> It(World); It; ++It)
	{
		int32 StableIndex;
		float DistanceSq;
		if (It->FindNearestAgent(Origin, StableIndex, DistanceSq) && DistanceSq < BestMassDistance)
		{
			BestMassDistance = DistanceSq;
			BestMassSpawner = *It;
			BestMassIndex = StableIndex;
		}
	}
	if (BestMassSpawner)
	{
		ObserveMassAgent(BestMassSpawner, BestMassIndex, true);
		return;
	}

	APCSPAgentCharacter* Best = nullptr;
	float BestDistSq = FLT_MAX;
	int32 BestId = TNumericLimits<int32>::Max();

	for (TActorIterator<APCSPAgentCharacter> It(World); It; ++It)
	{
		APCSPAgentCharacter* A = *It;
		if (!IsValid(A)) { continue; }
		const UPCSPPersonaComponent* P = A->FindComponentByClass<UPCSPPersonaComponent>();
		if (!P) { continue; }

		const float DistSq = FVector::DistSquared(Origin, A->GetActorLocation());
		const int32 Id = P->GetPersonaId();
		if (DistSq < BestDistSq || (FMath::IsNearlyEqual(DistSq, BestDistSq) && Id < BestId))
		{
			BestDistSq = DistSq;
			Best       = A;
			BestId     = Id;
		}
	}

	if (Best) { SetObservedAgent(Best, true); }
}

void APCSPDemoPlayerController::ObserveAgent(APCSPAgentCharacter* NewAgent, bool bActivateCamera)
{
	SetObservedAgent(NewAgent, bActivateCamera);
}

void APCSPDemoPlayerController::ObserveMassAgent(APCSPMassSpawner* Spawner,
	const int32 StableIndex, const bool bActivateCamera)
{
	FPCSPMassAgentSnapshot Snapshot;
	if (!Spawner || !Spawner->GetAgentSnapshot(StableIndex, Snapshot)) { return; }
	ObservedAgent.Reset();
	if (APCSPMassSpawner* Previous = ObservedMassSpawner.Get(); Previous && Previous != Spawner)
	{
		Previous->SetHighlightedAgent(INDEX_NONE);
	}
	if (ObservedMassSpawner != Spawner || ObservedMassStableIndex != StableIndex)
	{
		ACanalWeather::PlayInterface(this, TEXT("Select"), .42f);
	}
	ObservedMassSpawner = Spawner;
	ObservedMassStableIndex = StableIndex;
	Spawner->SetHighlightedAgent(StableIndex);
	if (ViewModel) { ViewModel->SetMassAgent(Spawner, StableIndex); }
	SetThirdPersonCameraActive(bActivateCamera);
	OnObservedAgentChanged.Broadcast(nullptr);
}

void APCSPDemoPlayerController::ToggleThirdPersonCamera()
{
	if (!ObservedAgent.IsValid() && !ObservedMassSpawner.IsValid())
	{
		FocusNearestAgent();
		return;
	}
	SetThirdPersonCameraActive(!bThirdPersonCameraActive);
}

void APCSPDemoPlayerController::CycleAgent(int32 Delta)
{
	for (TActorIterator<APCSPMassSpawner> It(GetWorld()); It; ++It)
	{
		const int32 Count = It->GetSpawnedEntityCount();
		if (Count <= 0) { continue; }
		const int32 Current = ObservedMassSpawner.Get() == *It ? ObservedMassStableIndex : INDEX_NONE;
		const int32 Next = Current == INDEX_NONE ? 0 : ((Current + Delta) % Count + Count) % Count;
		ObserveMassAgent(*It, Next, bThirdPersonCameraActive);
		return;
	}
	TArray<APCSPAgentCharacter*> Sorted;
	GatherAgentsSortedByPersona(Sorted);
	if (Sorted.Num() == 0) { return; }

	int32 Idx = Sorted.IndexOfByKey(ObservedAgent.Get());
	if (Idx == INDEX_NONE) { Idx = 0; }
	else
	{
		Idx = (Idx + Delta + Sorted.Num()) % Sorted.Num();
	}
	SetObservedAgent(Sorted[Idx], bThirdPersonCameraActive);
}

void APCSPDemoPlayerController::ClearFocus()
{
	APawn* P = GetPawn();
	if (!P) { P = GetSpectatorPawn(); }
	if (P)
	{
		SetViewTargetWithBlend(P, ViewBlendTime);
	}
	bThirdPersonCameraActive = false;
}

void APCSPDemoPlayerController::ClearObservedAgent()
{
	ClearFocus();
	SetObservedAgent(nullptr, false);
}

void APCSPDemoPlayerController::SetThirdPersonCameraActive(bool bActive)
{
	if (bActive && InStreet()) { ToggleStreet(); }
	if (bActive && ObservedMassSpawner.IsValid())
	{
		if (!MassFollowCamera && GetWorld())
		{
			MassFollowCamera = GetWorld()->SpawnActor<ACameraActor>();
		}
		if (MassFollowCamera)
		{
			UpdateMassFollowCamera();
			SetViewTargetWithBlend(MassFollowCamera, ViewBlendTime);
			bThirdPersonCameraActive = true;
			return;
		}
	}
	APCSPAgentCharacter* Agent = ObservedAgent.Get();
	if (bActive && Agent)
	{
		SetViewTargetWithBlend(Agent, ViewBlendTime);
		bThirdPersonCameraActive = true;
		return;
	}

	APawn* P = GetPawn();
	if (!P) { P = GetSpectatorPawn(); }
	if (P)
	{
		SetViewTargetWithBlend(P, ViewBlendTime);
	}
	bThirdPersonCameraActive = false;
}

void APCSPDemoPlayerController::SetObservedAgent(APCSPAgentCharacter* NewAgent, bool bActivateCamera)
{
	if (ObservedAgent.Get() == NewAgent && !ObservedMassSpawner.IsValid())
	{
		if (bActivateCamera)
		{
			SetThirdPersonCameraActive(true);
		}
		return;
	}
	ObservedAgent = NewAgent;
	ObservedMassSpawner.Reset();
	ObservedMassStableIndex = INDEX_NONE;
	if (ViewModel) { ViewModel->SetAgent(NewAgent); }
	SetThirdPersonCameraActive(bActivateCamera && NewAgent != nullptr);
	OnObservedAgentChanged.Broadcast(NewAgent);
}
