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
    int32 CitizenId() const { return LastId; }
    void Animate(float Dt, float Speed, float YawRate, float Vertical, bool bAir, bool bGesture);
    void Present(const FTransform& Transform, int32 Id, float Speed, bool bGesture, float Dt);

private:
    FQuat Facing = FQuat::Identity;
    float Phase = 0, Time = 0, Pace = 0, Lift = 0, Landing = 0, LastFall = 0;
    float PreviousYaw = 0;
    FVector Spring = FVector::ZeroVector, Velocity = FVector::ZeroVector;
    int32 LastId = INDEX_NONE;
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
