#pragma once

#include "CoreMinimal.h"
#include "Components/PoseableMeshComponent.h"
#include "GameFramework/Character.h"
#include "CanalRig.generated.h"

/** Centimetre-space rig shared by the walkable avatar and near-field Mass visuals. */
UCLASS()
class UCanalRig : public UPoseableMeshComponent
{
    GENERATED_BODY()
public:
    bool Dress(int32 Index);
    // Both gait clips land the left heel at the start of the cycle and the right at its middle.
    int32 PlantedFoot() const { return Stride < .5f ? -1 : 1; }
    int32 CitizenId() const { return LastId; }
    int32 CostumeIndex() const { return Costume; }
    float GroundPace() const { return Pace; }
    /** True once each time a foot lands. The audio is the only caller. */
    bool TakeStep() { const bool bStep = HeardFoot != PlantedFoot(); HeardFoot = PlantedFoot(); return bStep; }
    /** Ground speed in cm/s at unit scale at which the walk or run clip plants its feet. */
    float GaitSpeed(bool bRun) const;
    void Animate(float Dt, float Speed, float YawRate, float Vertical, bool bAir, bool bGesture);
    void Present(const FTransform& Transform, int32 Id, float Speed, bool bGesture, float Dt);

private:
    FQuat Facing = FQuat::Identity;
    // Stride is the gait cycle from 0 to 1. Air and Landed count seconds in those states.
    float Stride = 0, Time = 0, Pace = 0, Lift = 0, Air = 0, Landed = 10, Impact = 0, LastFall = 0, Lean = 0;
    bool bWasAir = false;
    TSharedPtr<const struct FCanalClips> Clips;
    float PreviousYaw = 0;
    int32 LastId = INDEX_NONE;
    int32 HeardFoot = -1;
    int32 Costume = INDEX_NONE;
    FVector PassingSide = FVector::ZeroVector;
    FVector PassingOffset = FVector::ZeroVector;
};

UCLASS()
class ACanalWalker : public ACharacter
{
    GENERATED_BODY()
public:
    ACanalWalker();
    virtual void Tick(float Dt) override;
    UPROPERTY() TObjectPtr<UCanalRig> Body;
private:
    float PreviousYaw = 0;
};
