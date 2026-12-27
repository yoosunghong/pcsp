#include "CanalWeather.h"
#include "CanalRig.h"
#include "PCSPMassSpawner.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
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
                              TEXT("RunL"), TEXT("RunR"), TEXT("Cloth"), TEXT("Jump"), TEXT("Land")})
    {
        const FString Path = FString::Printf(TEXT("/Game/PCSP/Canal/Audio/SW_%s.SW_%s"), Name, Name);
        if (USoundWave* Wave = LoadObject<USoundWave>(nullptr, *Path)) { Sounds.Add(FName(Name), Wave); }
    }
    RainBed->SetSound(Sounds.FindRef(TEXT("Rain")));
    CrowdBed->SetSound(Sounds.FindRef(TEXT("Crowd")));
    bAudioSmoke = FParse::Param(FCommandLine::Get(), TEXT("PCSP_AudioSmoke"));
}

void ACanalWeather::UpdateSounds(float Dt)
{
    auto* PC = GetWorld()->GetFirstPlayerController();
    if (!PC || Sounds.IsEmpty()) { return; }
    auto* Walker = Cast<ACanalWalker>(PC->GetPawn());
    // Mix one bed from cached crowd positions. No audio sources per Mass entity.
    CrowdTimer -= Dt;
    if (CrowdTimer <= 0)
    {
        CrowdTimer = .2f;
        FVector Listener;
        FRotator Rotation;
        PC->GetPlayerViewPoint(Listener, Rotation);
        if (Walker) { Listener = Walker->GetActorLocation(); }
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
        Cue(Run ? (Plant > 0 ? TEXT("RunR") : TEXT("RunL")) : (Plant > 0 ? TEXT("WalkR") : TEXT("WalkL")),
            Run ? .62f : (Plant > 0 ? .49f : .34f), Pitch);
        Cue(TEXT("Cloth"), Run ? .22f : .13f, Pitch * (Run ? 1.18f : .95f));
    }
    bWasGrounded = !Air || bWasGrounded;
    bInAir = Air;
    Foot = Plant;
}
