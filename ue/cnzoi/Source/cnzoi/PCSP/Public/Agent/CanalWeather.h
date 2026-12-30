#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CanalWeather.generated.h"

/** One visual rig per local Victoria session. No simulation or policy state. */
UCLASS(NotBlueprintable, Transient)
class ACanalWeather : public AActor
{
    GENERATED_BODY()
public:
    ACanalWeather();
    virtual void BeginPlay() override;
    virtual void Tick(float Dt) override;
    void Select(int32 Time, int32 Weather);
    /** One interface cue from the Canal sound bank. Safe in maps without the weather actor. */
    static void PlayInterface(const UObject* Context, const TCHAR* Name, float Volume = .5f);

private:
    void LoadSounds();
    void UpdateSounds(float Dt);
    void UpdateCitizenSteps(const FVector& Listener);
    UPROPERTY() TObjectPtr<class UAudioComponent> RainBed;
    UPROPERTY() TObjectPtr<class UAudioComponent> CrowdBed;
    UPROPERTY() TObjectPtr<class UAudioComponent> WindBed;
    UPROPERTY() TObjectPtr<class UAudioComponent> BirdBed;
    UPROPERTY() TObjectPtr<class UAudioComponent> CanalBed;
    UPROPERTY() TObjectPtr<class USoundAttenuation> StepRange;
    UPROPERTY() TObjectPtr<class USoundConcurrency> StepLimit;
    UPROPERTY() TMap<FName, TObjectPtr<class USoundWave>> Sounds;
    FRandomStream FoleyRandom{713};
    float CrowdGoal = 0, CrowdLevel = 0, CrowdTimer = 0;
    bool bInAir = false, bWasGrounded = false, bAudioSmoke = false;
    int32 Foot = 0;

    void UpdateSky(float Rain, float Snow);
    void UpdateLamps();
    UPROPERTY() TObjectPtr<class UStaticMeshComponent> Precipitation;
    UPROPERTY() TArray<TObjectPtr<class UPointLightComponent>> Lamps;
    UPROPERTY() TObjectPtr<class UMaterialParameterCollectionInstance> Sky;
    UPROPERTY() TObjectPtr<class UMaterialParameterCollectionInstance> WeatherControl;
    TWeakObjectPtr<class UDirectionalLightComponent> Sun;
    TWeakObjectPtr<class USkyLightComponent> Fill;
    TWeakObjectPtr<class UExponentialHeightFogComponent> Fog;
    TArray<FVector> Sockets;
    FVector Weights = FVector::ZeroVector; // Morning, sunset, night. Remainder is day.
    FVector Previous = FVector::ZeroVector;
    FVector Target = FVector::ZeroVector;
    FVector2D Water = FVector2D::ZeroVector;
    FVector2D LastWater = FVector2D::ZeroVector;
    int32 Forecast = 0;
    float LightAge = 0, WeatherAge = 0, LampAge = 0, LampPower = 0;
    bool bSettled = false;
};
