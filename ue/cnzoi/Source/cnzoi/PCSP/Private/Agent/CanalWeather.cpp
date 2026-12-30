#include "CanalWeather.h"
#include "Components/AudioComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

ACanalWeather::ACanalWeather()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    Precipitation = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Precipitation"));
    SetRootComponent(Precipitation);
    Precipitation->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Precipitation->SetCanEverAffectNavigation(false);
    Precipitation->SetCastShadow(false);
    Precipitation->SetVisibility(false);
    // The vertex shader wraps the field around the view anywhere in the district.
    Precipitation->SetBoundsScale(40.f);
    RainBed = CreateDefaultSubobject<UAudioComponent>(TEXT("RainBed"));
    CrowdBed = CreateDefaultSubobject<UAudioComponent>(TEXT("CrowdBed"));
    WindBed = CreateDefaultSubobject<UAudioComponent>(TEXT("WindBed"));
    BirdBed = CreateDefaultSubobject<UAudioComponent>(TEXT("BirdBed"));
    CanalBed = CreateDefaultSubobject<UAudioComponent>(TEXT("CanalBed"));
    for (auto* Bed : {RainBed.Get(), CrowdBed.Get(), WindBed.Get(), BirdBed.Get(), CanalBed.Get()})
    {
        Bed->SetupAttachment(Precipitation);
        Bed->bAutoActivate = false;
        Bed->bAllowSpatialization = false;
    }
}

void ACanalWeather::BeginPlay()
{
    Super::BeginPlay();
    LoadSounds();
    auto Collection = [this](const TCHAR* Path) -> UMaterialParameterCollectionInstance*
    {
        auto* Asset = LoadObject<UMaterialParameterCollection>(nullptr, Path);
        return Asset ? GetWorld()->GetParameterCollectionInstance(Asset) : nullptr;
    };
    Sky = Collection(TEXT("/Game/PCSP/Canal/MPC_Canal.MPC_Canal"));
    WeatherControl = Collection(TEXT("/Game/PCSP/Victoria/MPC_VictoriaWeather.MPC_VictoriaWeather"));
    Precipitation->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,
        TEXT("/Game/PCSP/Victoria/SM_Precipitation.SM_Precipitation")));
    for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
    {
        Sun = It->FindComponentByClass<UDirectionalLightComponent>();
        if (Sun.IsValid()) { Sun->SetMobility(EComponentMobility::Movable); break; }
    }
    for (TActorIterator<ASkyLight> It(GetWorld()); It; ++It)
    {
        Fill = It->GetLightComponent();
        break;
    }
    for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It)
    {
        Fog = It->FindComponentByClass<UExponentialHeightFogComponent>();
        break;
    }
    for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
    {
        const UStaticMeshComponent* Part = It->GetStaticMeshComponent();
        const UStaticMesh* Mesh = Part ? Part->GetStaticMesh() : nullptr;
        if (!Mesh) { continue; }
        if (Mesh->GetFName() == TEXT("SM_Lamp"))
        {
            Sockets.Add(Part->GetComponentTransform().TransformPosition(FVector(0,0,511)));
        }
        if (Mesh->GetFName() == TEXT("SM_Bridge"))
        {
            for (double X : {-935.,935.})
            {
                for (double Y : {-1030.,1230.})
                {
                    Sockets.Add(Part->GetComponentTransform().TransformPosition(FVector(X,Y,385)));
                }
            }
        }
    }
    // The rig owns a small pool, independent of the total number of lamps on the map.
    for (int32 I = 0; I < FMath::Min(12,Sockets.Num()); ++I)
    {
        UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
        Light->SetMobility(EComponentMobility::Movable);
        Light->SetCastShadows(false);
        Light->SetIntensityUnits(ELightUnits::Candelas);
        Light->SetIntensity(0);
        Light->SetAttenuationRadius(1280);
        Light->SetSourceRadius(56);
        Light->SetLightColor(FLinearColor(1.f,.542f,.243f));
        Light->SetVolumetricScatteringIntensity(.64f);
        Light->RegisterComponent();
        Lamps.Add(Light);
    }
    UE_LOG(LogTemp, Display, TEXT("Victoria sky: sun=%d fill=%d fog=%d fixtures=%d field=%d"),
        Sun.IsValid(), Fill.IsValid(), Fog.IsValid(), Sockets.Num(), Precipitation->GetStaticMesh()!=nullptr);
}

void ACanalWeather::Select(int32 Time, int32 Weather)
{
    const FVector NewTarget(Time==1,Time==2,Time==3);
    if (!Target.Equals(NewTarget))
    {
        Previous = Weights;
        Target = NewTarget;
        LightAge = 0;
    }
    if (Forecast != Weather)
    {
        LastWater = Water;
        Forecast = Weather;
        WeatherAge = 0;
    }
    bSettled = false;
}

void ACanalWeather::Tick(float Dt)
{
    Super::Tick(Dt);
    if (!Sky || !WeatherControl) { return; }
    UpdateSounds(Dt);
    LampAge -= Dt;
    if (!bSettled || Forecast==0)
    {
        LightAge += Dt;
        WeatherAge += Dt;
        const float A = FMath::SmoothStep(0.f,1.55f,LightAge);
        const float B = FMath::SmoothStep(0.f,1.35f,WeatherAge);
        Weights = FMath::Lerp(Previous, Target, A);
        const float Shower = FMath::SmoothStep(.6,.94,-FMath::Cos(GetWorld()->GetTimeSeconds()*.02618f));
        const FVector2D Desired(Forecast==0 ? Shower : Forecast==2 ? 1.f : 0.f, Forecast==3 ? 1.f : 0.f);
        const FVector2D Next = FMath::Lerp(LastWater, Desired, B);
        if (!bSettled || !Next.Equals(Water,.002) || (Next.X==0 && Water.X!=0))
        {
            Water = Next;
            WeatherControl->SetScalarParameterValue(TEXT("Rain"), Forecast==0 && B>=1 ? -1.f : float(Water.X));
            Sky->SetScalarParameterValue(TEXT("Snow"), Water.Y);
            Precipitation->SetVisibility(Water.X+Water.Y>.001);
            UpdateSky(Water.X,Water.Y);
        }
        bSettled = A>=1 && B>=1;
    }
    if (LampAge<=0.f)
    {
        LampAge = .18f;
        UpdateLamps();
    }
}

void ACanalWeather::UpdateSky(float Rain, float Snow)
{
    const float M = Weights.X, S = Weights.Y, N = Weights.Z;
    const float D = FMath::Max(0.f,1-M-S-N);
    const float Cloud = .67f*Rain + .89f*Snow;
    // Sunset follows the saved east boulevard light in build_victorian_city.py.
    const FRotator Angle(-32*D-14*M-9.5*S-37*N, 145*D+63*M+177*S+302*N, 0);
    const FVector Direction = -Angle.Vector();
    Sky->SetVectorParameterValue(TEXT("ToSun"), FLinearColor(Direction.X,Direction.Y,Direction.Z,1));
    Sky->SetScalarParameterValue(TEXT("Morning"), M);
    Sky->SetScalarParameterValue(TEXT("Sunset"), S);
    Sky->SetScalarParameterValue(TEXT("Night"), N);
    if (Sun.IsValid())
    {
        const FLinearColor Tint = FLinearColor(1,.85f,.69f)*D + FLinearColor(1,.69f,.42f)*M
            + FLinearColor::FromSRGBColor(FColor(255,207,151))*S + FLinearColor(.34f,.56f,1)*N;
        Sun->SetWorldRotation(Angle);
        Sun->SetIntensity((9.2f*D+7.7f*M+18.f*S+1.08f*N)*(1-.74f*Cloud));
        Sun->SetLightColor(FMath::Lerp(Tint,FLinearColor(.79f,.87f,1),Cloud*(.7f-.46f*N)));
        Sun->SetLightSourceAngle(1.08f+M*.83f+S*1.07f+Cloud*5.7f);
    }
    if (Fill.IsValid())
    {
        Fill->SetIntensity((1.42f*D+1.70f*M+1.18f*S+.85f*N)*(1+.42f*Snow));
        Fill->SetLightColor(FLinearColor(1-.17f*M-.35f*N,1-.07f*M-.21f*N,1));
    }
    if (Fog.IsValid())
    {
        Fog->SetFogDensity(.032f+.023f*M+.006f*S+.008f*N+.035f*Rain+.075f*Snow);
        Fog->SetStartDistance(FMath::Max(0.f,2200.f-1100.f*M-1300.f*S-1430.f*Cloud));
        Fog->SetVolumetricFogExtinctionScale(.58f+.39f*M+.14f*S+.56f*Cloud);
        Fog->SetVolumetricFogScatteringDistribution(.43f+.25f*S-.22f*Snow);
        Fog->SetFogInscatteringColor(FLinearColor(.51f,.65f,.84f)*D+FLinearColor(.67f,.73f,.82f)*M
            +FLinearColor(.66f,.48f,.55f)*S+FLinearColor(.09f,.154f,.279f)*N);
    }
    LampPower = 10*M+62*S+108*N+Cloud*(16+32*N);
}

void ACanalWeather::UpdateLamps()
{
    APlayerController* PC = GetWorld()->GetFirstPlayerController();
    if (!PC || Lamps.IsEmpty()) { return; }
    FVector Eye;
    FRotator Rotation;
    PC->GetPlayerViewPoint(Eye,Rotation);
    if (LampPower>0)
    {
        Sockets.Sort([Eye](const FVector& A,const FVector& B)
        {
            return FVector::DistSquared(Eye,A)<FVector::DistSquared(Eye,B);
        });
    }
    for (int32 I=0; I<Lamps.Num(); ++I)
    {
        UPointLightComponent* Light = Lamps[I];
        const float Distance = FVector::Distance(Eye,Sockets[I]);
        const float Fade = 1-FMath::SmoothStep(3050.f,5200.f,Distance);
        if (Fade*LampPower>.01f) { Light->SetWorldLocation(Sockets[I]); }
        Light->SetIntensity(LampPower*Fade);
    }
}
