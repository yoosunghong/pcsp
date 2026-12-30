#include "CanalWeather.h"
#include "CanalRig.h"
#include "PCSPMassSpawner.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundWave.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

float APCSPMassSpawner::GetCrowdPresence(const FVector& Listener) const
{
    const float Radius = 1450.f * GetRepresentationScale();
    float Weight = 0.f;
    for (const auto& Sample : RepresentationSamples)
    {
        if (!Sample.bValid) { continue; }
        const float D2 = FVector::DistSquared(Listener, Sample.EntityTransform.GetLocation());
        Weight += FMath::Square(FMath::Max(0.f, 1.f - D2 / FMath::Square(Radius)));
        if (Weight >= 8.f) { return 1.f; }
    }
    return FMath::Sqrt(Weight / 8.f);
}

void ACanalWeather::LoadSounds()
{
    if (!GetWorld()->AllowAudioPlayback()) { return; }
    for (const TCHAR* Name : {TEXT("Rain"), TEXT("Crowd"), TEXT("WalkL"), TEXT("WalkR"),
                              TEXT("RunL"), TEXT("RunR"), TEXT("Cloth"), TEXT("Jump"), TEXT("Land"),
                              TEXT("HeelL"), TEXT("HeelR"), TEXT("BootL"), TEXT("BootR"), TEXT("SnowL"), TEXT("SnowR"),
                              TEXT("Splash"), TEXT("Wind"), TEXT("Birds"), TEXT("Canal")})
    {
        const FString Path = FString::Printf(TEXT("/Game/PCSP/Canal/Audio/SW_%s.SW_%s"), Name, Name);
        if (USoundWave* Wave = LoadObject<USoundWave>(nullptr, *Path)) { Sounds.Add(FName(Name), Wave); }
    }
    RainBed->SetSound(Sounds.FindRef(TEXT("Rain")));
    CrowdBed->SetSound(Sounds.FindRef(TEXT("Crowd")));
    WindBed->SetSound(Sounds.FindRef(TEXT("Wind")));
    BirdBed->SetSound(Sounds.FindRef(TEXT("Birds")));
    CanalBed->SetSound(Sounds.FindRef(TEXT("Canal")));
    StepRange = NewObject<USoundAttenuation>(this);
    StepRange->Attenuation.bAttenuate = true;
    StepRange->Attenuation.bSpatialize = true;
    StepRange->Attenuation.AttenuationShapeExtents = FVector(350.f, 0, 0);
    StepRange->Attenuation.FalloffDistance = 1650.f;
    StepLimit = NewObject<USoundConcurrency>(this);
    StepLimit->Concurrency.MaxCount = 8;
    StepLimit->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopFarthestThenOldest;
    bAudioSmoke = FParse::Param(FCommandLine::Get(), TEXT("PCSP_AudioSmoke"));
}

void ACanalWeather::PlayInterface(const UObject* Context, const TCHAR* Name, float Volume)
{
    const UWorld* World = Context ? Context->GetWorld() : nullptr;
    if (!World || !World->AllowAudioPlayback()) { return; }
    const FString Path = FString::Printf(TEXT("/Game/PCSP/Canal/Audio/SW_%s.SW_%s"), Name, Name);
    if (USoundWave* Wave = LoadObject<USoundWave>(nullptr, *Path))
    {
        UGameplayStatics::PlaySound2D(Context, Wave, Volume);
        if (FParse::Param(FCommandLine::Get(), TEXT("PCSP_AudioSmoke")))
        {
            UE_LOG(LogTemp, Display, TEXT("CanalAudio interface=%s"), Name);
        }
    }
}

void ACanalWeather::UpdateCitizenSteps(const FVector& Listener)
{
    const float Range = StepRange->Attenuation.AttenuationShapeExtents.X + StepRange->Attenuation.FalloffDistance;
    for (TActorIterator<APCSPMassSpawner> It(GetWorld()); It; ++It)
    {
        for (UCanalRig* Rig : It->GetCloseCast())
        {
            // Take the step even when it is out of range, so walking closer never replays an old one.
            if (!Rig || !Rig->IsVisible() || !Rig->TakeStep() || Rig->GroundPace() < 30.f) { continue; }
            const FVector Spot = Rig->GetComponentLocation();
            if (FVector::DistSquared(Spot, Listener) > FMath::Square(Range)) { continue; }
            const bool Right = Rig->PlantedFoot() > 0;
            const bool Heel = Rig->CostumeIndex() == 1;
            const FName Name = Water.Y > .5f ? (Right ? TEXT("SnowR") : TEXT("SnowL"))
                : Heel ? (Right ? TEXT("HeelR") : TEXT("HeelL")) : (Right ? TEXT("BootR") : TEXT("BootL"));
            USoundWave* Wave = Sounds.FindRef(Name);
            if (!Wave) { continue; }
            // Each resident keeps a slightly different pitch, with a little variation per step.
            const float Pitch = .93f + .14f * FMath::Frac(Rig->CitizenId() * .618f) + FoleyRandom.FRandRange(-.03f, .03f);
            UGameplayStatics::PlaySoundAtLocation(this, Wave, Spot, FRotator::ZeroRotator,
                Heel ? .42f : .5f, Pitch, 0.f, StepRange, StepLimit);
            if (bAudioSmoke) { UE_LOG(LogTemp, Display, TEXT("CanalAudio citizen=%s"), *Name.ToString()); }
        }
    }
}

void ACanalWeather::UpdateSounds(float Dt)
{
    auto* PC = GetWorld()->GetFirstPlayerController();
    if (!PC || Sounds.IsEmpty()) { return; }
    auto* Walker = Cast<ACanalWalker>(PC->GetPawn());
    // Mix one bed from cached crowd positions. No audio sources per Mass entity.
    FVector Listener;
    FRotator Rotation;
    PC->GetPlayerViewPoint(Listener, Rotation);
    UpdateCitizenSteps(Listener);
    if (Walker) { Listener = Walker->GetActorLocation(); }
    CrowdTimer -= Dt;
    if (CrowdTimer <= 0)
    {
        CrowdTimer = .2f;
        CrowdGoal = 0.f;
        for (TActorIterator<APCSPMassSpawner> It(GetWorld()); It; ++It)
        {
            CrowdGoal = FMath::Max(CrowdGoal, It->GetCrowdPresence(Listener));
        }
    }
    CrowdLevel = FMath::FInterpTo(CrowdLevel, CrowdGoal, Dt, 3.f);
    auto Bed = [this](UAudioComponent* Source, float Volume)
    {
        if (!Source->Sound) { return; }
        if (Volume < .001f)
        {
            if (Source->IsPlaying()) { Source->Stop(); }
            return;
        }
        Source->SetVolumeMultiplier(Volume);
        if (!Source->IsPlaying())
        {
            Source->Play();
            if (bAudioSmoke) { UE_LOG(LogTemp, Display, TEXT("CanalAudio bed=%s"), *Source->Sound->GetName()); }
        }
    };
    Bed(RainBed, Water.X * .5f);
    Bed(CrowdBed, CrowdLevel * .38f);
    // Birds sing in dry daylight. Wind carries the snow and stays faint at night.
    const float Night = Weights.Z;
    Bed(WindBed, .5f * Water.Y + .10f * Night * (1 - Water.Y));
    Bed(BirdBed, .26f * (1 - Night) * (1 - .6f * Weights.Y) * (1 - Water.X) * (1 - Water.Y));
    // The basin from expand_dieselpunk_city.py. Update it if the canal moves.
    static const FBox Canal(FVector(45000,-17400,-450), FVector(46800,39800,0));
    const float Shore = FMath::Sqrt(Canal.ComputeSquaredDistanceToPoint(Listener));
    Bed(CanalBed, .34f * FMath::Square(1 - FMath::Clamp(Shore / 3200.f, 0.f, 1.f)));
    if (!Walker) { bInAir = bWasGrounded = false; Foot = 0; return; }

    auto Cue = [this](FName Name, float Volume, float Pitch)
    {
        if (USoundWave* Wave = Sounds.FindRef(Name))
        {
            UGameplayStatics::PlaySound2D(this, Wave, Volume, Pitch);
            if (bAudioSmoke) { UE_LOG(LogTemp, Display, TEXT("CanalAudio cue=%s"), *Name.ToString()); }
        }
    };
    const bool Air = Walker->GetCharacterMovement()->IsFalling();
    const float Speed = Walker->GetVelocity().Size2D() / Walker->GetActorScale3D().X;
    const int32 Plant = Walker->Body->PlantedFoot();
    if (Air && !bInAir && Walker->GetVelocity().Z > 0)
    {
        Cue(TEXT("Jump"), .74f, 1.f);
    }
    if (bInAir && !Air && bWasGrounded)
    {
        Cue(TEXT("Land"), .82f, .98f);
    }
    else if (!Air && Speed > 55.f && Plant != Foot)
    {
        const bool Run = Speed > 285.f;
        const float Pitch = FoleyRandom.FRandRange(.94f, 1.06f);
        if (Water.Y > .5f)
        {
            Cue(Plant > 0 ? TEXT("SnowR") : TEXT("SnowL"), Run ? .62f : .46f, Pitch);
        }
        else
        {
            Cue(Run ? (Plant > 0 ? TEXT("RunR") : TEXT("RunL")) : (Plant > 0 ? TEXT("WalkR") : TEXT("WalkL")),
                Run ? .62f : (Plant > 0 ? .49f : .34f), Pitch);
            if (Water.X > .4f) { Cue(TEXT("Splash"), (Run ? .34f : .2f) * Water.X, Pitch); }
        }
        Cue(TEXT("Cloth"), Run ? .22f : .13f, Pitch * (Run ? 1.18f : .95f));
    }
    bWasGrounded = !Air || bWasGrounded;
    bInAir = Air;
    Foot = Plant;
}
