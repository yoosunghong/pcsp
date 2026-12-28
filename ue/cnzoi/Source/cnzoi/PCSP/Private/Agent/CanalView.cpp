#include "PCSPDemoPlayerController.h"
#include "CanalRig.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "CanalWeather.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputCoreTypes.h"
#include "NavigationSystem.h"
#include "PCSPMassSpawner.h"

bool APCSPDemoPlayerController::InStreet() const
{
    return IsValid(Walker) && GetPawn() == Walker;
}

void APCSPDemoPlayerController::ToggleStreet()
{
    if (InStreet())
    {
        if (!IsValid(SurveyPawn)) { return; }
        Possess(SurveyPawn);
        SetControlRotation(SurveyRotation);
        SetViewTargetWithBlend(SurveyPawn, ViewBlendTime);
        SetStreetCursor(true);
        Walker->Destroy();
        Walker = nullptr;
        return;
    }
    if (!GetPawn() || !HasAuthority()) { return; }
    UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    FNavLocation Ground;
    FVector Origin(45900,11900,0);
    float Scale = 1.f;
    for (TActorIterator<APCSPMassSpawner> It(GetWorld()); It; ++It)
    {
        Scale = It->GetRepresentationScale();
        break;
    }
    if (!Nav || !Nav->ProjectPointToNavigation(Origin, Ground, FVector(1600,1600,1000)))
    {
        UE_LOG(LogTemp, Warning, TEXT("Canal: no walkable surface at the central bridge"));
        return;
    }
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
    Walker = GetWorld()->SpawnActor<ACanalWalker>(ACanalWalker::StaticClass(),
        Ground.Location + FVector(0,0,95*Scale), FRotator::ZeroRotator, Spawn);
    if (!Walker) { return; }
    if (!Walker->Body->Dress(0))
    {
        Walker->Destroy();
        Walker = nullptr;
        return;
    }
    Walker->SetActorScale3D(FVector(Scale));
    Walker->FindComponentByClass<USpringArmComponent>()->TargetArmLength *= Scale;
    // Ease in and out of a stride instead of snapping to full speed.
    Walker->GetCharacterMovement()->MaxAcceleration = 900.f*Scale;
    Walker->GetCharacterMovement()->BrakingDecelerationWalking = 1100.f*Scale;
    Walker->GetCharacterMovement()->JumpZVelocity = 450.f*Scale;
    Walker->GetCharacterMovement()->GravityScale = Scale;
    SurveyPawn = GetPawn();
    SurveyRotation = GetControlRotation();
    bThirdPersonCameraActive = false;
    Possess(Walker);
    // A focused UMG button consumes Space as a click. Return it to gameplay.
    UWidgetBlueprintLibrary::SetFocusToGameViewport();
    SetStreetCursor(false);
    Walker->SetActorRotation(FRotator(0,34,0));
    SetControlRotation(FRotator(-10,34,0));
    SetViewTargetWithBlend(Walker, ViewBlendTime);
    UE_LOG(LogTemp, Display, TEXT("Canal: street view at %s, scale %.2f"), *Ground.Location.ToString(), Scale);
}

void APCSPDemoPlayerController::SetStreetCursor(bool bVisible)
{
    if (bShowMouseCursor == bVisible) { return; }
    bShowMouseCursor = bVisible;
    if (bVisible)
    {
        FInputModeGameAndUI Mode;
        Mode.SetHideCursorDuringCapture(true);
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        SetInputMode(Mode);
    }
    else
    {
        // Capture the mouse so it turns the camera without a held button.
        SetInputMode(FInputModeGameOnly());
    }
}

void APCSPDemoPlayerController::UpdateStreet(float Dt)
{
    auto Axis = [this](FKey Plus, FKey Minus)
    {
        return float(IsInputKeyDown(Plus)) - float(IsInputKeyDown(Minus));
    };
    // The mouse orbits the camera. Hold Alt to free the pointer for the HUD buttons.
    const bool bPointer = IsInputKeyDown(EKeys::LeftAlt) || IsInputKeyDown(EKeys::RightAlt) || bMenuOpen;
    SetStreetCursor(bPointer);
    if (bMenuOpen || IsPaused()) { return; }
    float X = 0, Y = 0;
    if (!bPointer) { GetInputMouseDelta(X,Y); }
    const FRotator Current = GetControlRotation().GetNormalized();
    const float Yaw = Current.Yaw + Axis(EKeys::E,EKeys::Q)*Dt*115.f + X*1.6f;
    SetControlRotation(FRotator(FMath::Clamp(float(Current.Pitch)+Y*1.4f,-61.f,34.f),Yaw,0));
    const FRotator Heading(0,Yaw,0);
    const float Scale = Walker->GetActorScale3D().X;
    const float Wheel = GetInputAnalogKeyState(EKeys::MouseWheelAxis);
    if (!FMath::IsNearlyZero(Wheel))
    {
        auto* Arm = Walker->FindComponentByClass<USpringArmComponent>();
        Arm->TargetArmLength = FMath::Clamp(Arm->TargetArmLength/Scale - Wheel*38.f, 225.f, 620.f)*Scale;
    }
    const bool bSprint = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
    // Stay close to the pace the clips were authored for so the feet hold the ground.
    Walker->GetCharacterMovement()->MaxWalkSpeed = Walker->Body->GaitSpeed(bSprint) * (bSprint ? 1.15f : 1.2f) * Scale;
    Walker->AddMovementInput(Heading.Vector(), Axis(EKeys::W,EKeys::S));
    Walker->AddMovementInput(Heading.RotateVector(FVector::RightVector), Axis(EKeys::D,EKeys::A));
    if (WasInputKeyJustPressed(EKeys::SpaceBar)) { Walker->Jump(); }
    if (WasInputKeyJustReleased(EKeys::SpaceBar)) { Walker->StopJumping(); }
}

void APCSPDemoPlayerController::CycleTime()
{
    TimePreset = (TimePreset+1)%4;
    ApplySky();
}

void APCSPDemoPlayerController::CycleWeather()
{
    WeatherPreset = (WeatherPreset+1)%4;
    ApplySky();
}

void APCSPDemoPlayerController::ApplySky()
{
    if (!IsValid(Atmosphere) && FApp::CanEverRender() && IsLocalController()
        && GetWorld()->GetMapName().Contains(TEXT("PCSPDistrict_Portfolio_Visual")))
    {
        Atmosphere = GetWorld()->SpawnActor<ACanalWeather>();
    }
    if (Atmosphere) { Atmosphere->Select(TimePreset,WeatherPreset); }
    UE_LOG(LogTemp, Display, TEXT("Canal: time=%d weather=%d"), TimePreset, WeatherPreset);
}
