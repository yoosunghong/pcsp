#include "PCSPDemoPlayerController.h"
#include "CanalRig.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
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
    Walker->FindComponentByClass<USpringArmComponent>()->TargetArmLength = 389.f*Scale;
    Walker->GetCharacterMovement()->MaxAcceleration = 2048.f*Scale;
    Walker->GetCharacterMovement()->JumpZVelocity = 450.f*Scale;
    Walker->GetCharacterMovement()->GravityScale = Scale;
    SurveyPawn = GetPawn();
    SurveyRotation = GetControlRotation();
    bThirdPersonCameraActive = false;
    Possess(Walker);
    Walker->SetActorRotation(FRotator(0,34,0));
    SetControlRotation(FRotator(-10,34,0));
    SetViewTargetWithBlend(Walker, ViewBlendTime);
    UE_LOG(LogTemp, Display, TEXT("Canal: street view at %s, scale %.2f"), *Ground.Location.ToString(), Scale);
}

void APCSPDemoPlayerController::UpdateStreet(float Dt)
{
    auto Axis = [this](FKey Plus, FKey Minus)
    {
        return float(IsInputKeyDown(Plus)) - float(IsInputKeyDown(Minus));
    };
    float X = 0, Y = 0;
    if (IsInputKeyDown(EKeys::RightMouseButton)) { GetInputMouseDelta(X,Y); }
    const FRotator Current = GetControlRotation().GetNormalized();
    const float Yaw = Current.Yaw + Axis(EKeys::E,EKeys::Q)*Dt*115.f + X*.26f;
    SetControlRotation(FRotator(FMath::Clamp(float(Current.Pitch)+Y*.22f,-61.f,34.f),Yaw,0));
    const FRotator Heading(0,Yaw,0);
    Walker->GetCharacterMovement()->MaxWalkSpeed =
        (IsInputKeyDown(EKeys::LeftShift) ? 490.f : 165.f) * Walker->GetActorScale3D().X;
    float ForwardInput = Axis(EKeys::W,EKeys::S);
#if !UE_BUILD_SHIPPING
    if (DemoSmokeFrame == 3 && FParse::Param(FCommandLine::Get(), TEXT("PCSP_CanalSmoke")))
    {
        ForwardInput = .6f;
    }
#endif
    Walker->AddMovementInput(Heading.Vector(), ForwardInput);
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
    auto Collection = [this](const TCHAR* Path) -> UMaterialParameterCollectionInstance*
    {
        auto* Asset = LoadObject<UMaterialParameterCollection>(nullptr, Path);
        return Asset ? GetWorld()->GetParameterCollectionInstance(Asset) : nullptr;
    };
    if (auto* Victoria = Collection(TEXT("/Game/PCSP/Victoria/MPC_VictoriaWeather.MPC_VictoriaWeather")))
    {
        Victoria->SetScalarParameterValue(TEXT("Rain"), WeatherPreset==0 ? -1.f : WeatherPreset==2 ? 1.f : 0.f);
    }
    if (auto* Sky = Collection(TEXT("/Game/PCSP/Canal/MPC_Canal.MPC_Canal")))
    {
        Sky->SetScalarParameterValue(TEXT("Snow"), WeatherPreset==3 ? 1.f : 0.f);
        Sky->SetScalarParameterValue(TEXT("Sunset"), TimePreset==2 ? 1.f : 0.f);
        Sky->SetScalarParameterValue(TEXT("Night"), TimePreset==3 ? 1.f : 0.f);
    }
    struct FLight { float Pitch, Yaw, Lux, Fill; FColor Tint; };
    static const FLight Lights[] = {
        {-30,145,8.9f,1.46f,{255,234,207}}, {-17,52,7.3f,1.62f,{255,222,182}},
        {-9,213,6.6f,1.35f,{255,167,102}}, {-39,311,1.3f,.65f,{152,190,255}} };
    const auto& Key = Lights[TimePreset];
    const float Clouds = WeatherPreset==3 ? .55f : WeatherPreset==2 ? .72f : 1.f;
    for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
    {
        auto* Sun = It->FindComponentByClass<UDirectionalLightComponent>();
        if (!Sun) { continue; }
        Sun->SetMobility(EComponentMobility::Movable);
        It->SetActorRotation(FRotator(Key.Pitch,Key.Yaw,0));
        Sun->SetIntensity(Key.Lux*Clouds);
        Sun->SetLightColor(FLinearColor::FromSRGBColor(Key.Tint));
    }
    for (TActorIterator<ASkyLight> It(GetWorld()); It; ++It)
    {
        It->GetLightComponent()->SetIntensity(Key.Fill);
    }
    UE_LOG(LogTemp, Display, TEXT("Canal: time=%d weather=%d"), TimePreset, WeatherPreset);
}
