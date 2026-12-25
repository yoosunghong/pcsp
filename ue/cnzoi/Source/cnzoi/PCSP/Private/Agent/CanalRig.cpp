#include "CanalRig.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"

bool UCanalRig::Dress(int32 Index)
{
    if (Index == Costume) { return true; }
    static const TCHAR* Names[] = { TEXT("Lyra"), TEXT("Iris"), TEXT("Bram"), TEXT("Celia") };
    const FString Path = FString::Printf(TEXT("/Game/PCSP/Canal/SK_%s.SK_%s"), Names[Index], Names[Index]);
    USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *Path);
    if (!Mesh) { return false; }
    SetSkinnedAssetAndUpdate(Mesh, true);
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetCanEverAffectNavigation(false);
    const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
    const int32 Toe = Ref.FindBoneIndex(TEXT("ToeL"));
    if (Toe == INDEX_NONE || Ref.FindBoneIndex(TEXT("Head")) == INDEX_NONE) { return false; }
    // Resolve the FBX scene axis from a segment pointing towards the toes.
    FTransform Foot = FTransform::Identity;
    for (int32 I = Ref.GetParentIndex(Toe); I != INDEX_NONE; I = Ref.GetParentIndex(I))
    {
        Foot *= Ref.GetRefBonePose()[I];
    }
    const FVector Forward = Foot.TransformVector(Ref.GetRefBonePose()[Toe].GetTranslation());
    Facing = FRotator(0, -Forward.Rotation().Yaw, 0).Quaternion();
    SetRelativeRotation(Facing);
    Costume = Index;
    return true;
}

void UCanalRig::Present(const FTransform& Transform, int32 Id, float Speed, bool bGesture, float Dt)
{
    const float Yaw = Transform.Rotator().Yaw;
    if (LastId != Id)
    {
        PreviousYaw = Yaw;
        Time = FMath::Fmod(Id * .719f, 30.f);
        Phase = Time;
        Pace = Speed;
        Spring = Velocity = FVector::ZeroVector;
        PassingSide = PassingOffset = FVector::ZeroVector;
        LastId = Id;
    }
    // Lyra is outside the research population. Let near rigs step around her in
    // street view without feeding camera input into navigation or trajectory logs.
    FVector TargetOffset = FVector::ZeroVector;
    const auto* PC = GetWorld()->GetFirstPlayerController();
    const auto* Walker = PC ? Cast<ACanalWalker>(PC->GetPawn()) : nullptr;
    const double Scale = Transform.GetScale3D().X;
    if (Walker)
    {
        const FVector Delta = (Transform.GetLocation()-Walker->GetActorLocation()) / Scale;
        if (Delta.SizeSquared2D() < 240.*240. && FMath::Abs(Delta.Z+88.) < 130.)
        {
            const FVector Course = (Speed * Transform.GetRotation().GetForwardVector()
                - Walker->GetVelocity()/Scale).GetSafeNormal2D();
            if (PassingSide.IsNearlyZero())
            {
                FVector Side = Course.IsNearlyZero() ? Delta.GetSafeNormal2D() : FVector(-Course.Y,Course.X,0);
                if (Side.IsNearlyZero()) { Side = FVector::RightVector; }
                PassingSide = FVector::DotProduct(Side,Delta) < 0 ? -Side : Side;
            }
            const double Lateral = FVector::DotProduct(Delta,PassingSide);
            const double Along = FMath::Abs(Delta.X*PassingSide.Y-Delta.Y*PassingSide.X);
            const double Clearance = FMath::Clamp(76.-Lateral, 0., 95.);
            TargetOffset = PassingSide * Scale * Clearance * (1.-FMath::SmoothStep(55.,205.,Along))
                * FMath::SmoothStep(-115.,-30.,Lateral);
        }
        else { PassingSide = FVector::ZeroVector; }
    }
    else { PassingSide = FVector::ZeroVector; }
    PassingOffset = FMath::VInterpTo(PassingOffset,TargetOffset,Dt,11.f);
    SetWorldTransform(FTransform(Transform.GetRotation() * Facing, Transform.GetLocation()+PassingOffset, Transform.GetScale3D()));
    Animate(Dt, Speed, FMath::FindDeltaAngleDegrees(PreviousYaw, Yaw) / FMath::Max(.001f, Dt), 0, false, bGesture);
    PreviousYaw = Yaw;
}

void UCanalRig::Animate(float Dt, float Speed, float YawRate, float Vertical, bool bAir, bool bGesture)
{
    if (Costume == INDEX_NONE || !GetSkinnedAsset()) { return; }
    const FReferenceSkeleton& Ref = CastChecked<USkeletalMesh>(GetSkinnedAsset())->GetRefSkeleton();
    const TArray<FTransform>& Rest = Ref.GetRefBonePose();
    if (BoneSpaceTransforms.Num() != Rest.Num()) { return; }
    BoneSpaceTransforms = Rest;
    Dt = FMath::Clamp(Dt, 0.f, .1f);
    Time += Dt;
    Pace = FMath::FInterpTo(Pace, Speed, Dt, 10.f);
    Lift = FMath::FInterpTo(Lift, bAir ? 1.f : 0.f, Dt, 12.f);
    if (!bAir && LastFall < -80.f) { Landing = FMath::Min(1.f, -LastFall / 520.f); }
    LastFall = Vertical;
    Landing *= FMath::Exp(-9.f * Dt);
    const float Run = FMath::SmoothStep(210.f, 490.f, Pace);
    const float Walk = FMath::SmoothStep(0.f, 110.f, Pace) * (1 - Lift);
    const float Turn = FMath::Clamp(YawRate / 270.f, -1.f, 1.f);
    Phase = FMath::Fmod(Phase + Dt * 2 * PI * Pace / FMath::Lerp(146.f, 287.f, Run), 2 * PI);
    const float Step = Walk * FMath::Sin(Phase);
    const float Bounce = Walk * FMath::Square(FMath::Cos(Phase));
    const float Breath = FMath::Sin(Time * 2.37f);
    // Integrate angular drag with a bounded timestep, including impulse on footfall.
    const FVector Goal(10 * Walk + 24 * Run + Vertical * .026f + Bounce * 4 - Landing * 16,
                       -23 * Turn + 4 * Step, 8 * Walk + 22 * Run + 5 * Bounce);
    for (float Remaining = Dt; Remaining > 0.f;)
    {
        const float H = FMath::Min(.008f, Remaining);
        Velocity += ((Goal - Spring) * 112. - Velocity * 13.) * H;
        Spring += Velocity * H;
        Remaining -= H;
    }
    // Convert avatar-space rotations to the imported parent basis once per joint.
    TArray<FQuat, TInlineAllocator<48>> Bases;
    for (int32 I = 0; I < Rest.Num(); ++I)
    {
        const int32 Parent = Ref.GetParentIndex(I);
        Bases.Add((Parent == INDEX_NONE ? Facing : Bases[Parent]) * Rest[I].GetRotation());
    }
    auto Pose = [&](FName Key, float Pitch, float Yaw = 0, float Roll = 0)
    {
        const int32 I = Ref.FindBoneIndex(Key);
        if (I == INDEX_NONE) { return; }
        const FQuat Delta = FRotator(Pitch, Yaw, Roll).Quaternion();
        BoneSpaceTransforms[I].SetRotation(Rest[I].GetRotation() * Bases[I].Inverse() * Delta * Bases[I]);
    };
    const int32 Hips = Ref.FindBoneIndex(TEXT("Hips"));
    if (Hips == INDEX_NONE) { return; }
    const FVector Bob(0, 2.3*Step, .41*Breath + Bounce*(3+4*Run) - Walk*3 - 8*Landing);
    BoneSpaceTransforms[Hips].AddToTranslation(Bases[Hips].UnrotateVector(Bob));
    Pose(TEXT("Hips"), 0, -6*Step, Step*2);
    Pose(TEXT("Chest"), -3*Walk-10*Run-7*Landing+Breath, 13*Step, -8*Turn*Walk);
    Pose(TEXT("Neck"), 2*Walk+5*Run, -5*Step+Turn*13);
    Pose(TEXT("Head"), Breath + 2*FMath::Sin(1.54f*Time), (1-Walk)*10*FMath::Sin(.89f*Time));
    const int32 Lid = Ref.FindBoneIndex(TEXT("Blink"));
    if (Lid != INDEX_NONE)
    {
        const float Blink = FMath::Clamp(FMath::Abs(FMath::Fmod(Time, 3.93f)-1.72f)*12, .065f, 1.f);
        const FVector Up = Bases[Lid].UnrotateVector(FVector::UpVector).GetAbs();
        BoneSpaceTransforms[Lid].SetScale3D(Rest[Lid].GetScale3D()*(FVector::OneVector-Up*(1-Blink)));
    }
    Pose(TEXT("Fringe"), Spring.X*.13f+Breath, Spring.Y*.25f);
    for (int32 Side : {-1,1})
    {
        const bool L = Side < 0;
        const float Swing = Side * Step;
        const float Recover = Walk * FMath::Max(0.f, Side * FMath::Cos(Phase));
        const float Knee = (32+37*Run)*Recover + 6*Walk + (L ? 55 : 37)*Lift + Landing*27;
        const float Thigh = Swing*(24+18*Run) + Knee*.46f + Lift*(L ? 30 : -18);
        Pose(L ? TEXT("ThighL") : TEXT("ThighR"), Thigh);
        Pose(L ? TEXT("KneeL") : TEXT("KneeR"), -Knee);
        Pose(L ? TEXT("FootL") : TEXT("FootR"), (Knee-Thigh)*.84f - 15*Recover - 18*Lift);
        const float Gesture = bGesture && !L ? (1-Walk)*(.5f+.5f*FMath::Sin(Time*3)) : 0;
        Pose(L ? TEXT("ArmL") : TEXT("ArmR"), -Swing*(22+19*Run)-10*Run+Gesture*38, 0,
             Side*(3+22*Lift+Gesture*14));
        Pose(L ? TEXT("ElbowL") : TEXT("ElbowR"), 8+42*Run+Gesture*62+9*Walk-5*Swing);
        Pose(L ? TEXT("WristL") : TEXT("WristR"), -7*Swing, Gesture*18);
        Pose(L ? TEXT("LockL") : TEXT("LockR"), -Spring.X*.68f+Breath*2, 0, Spring.Y*.51f);
        Pose(L ? TEXT("TipL") : TEXT("TipR"), -Spring.X*.4f+Velocity.X*.045f, Side*Breath, Spring.Y*.47f);
        Pose(L ? TEXT("TailL") : TEXT("TailR"), -Spring.Z-9*FMath::Abs(Swing), Spring.Y*.28f, Side*Walk*6);
        Pose(L ? TEXT("HemL") : TEXT("HemR"), -Spring.Z*.38f-4*Swing+Velocity.Z*.05f, 0, Spring.Y*.49f);
    }
    MarkRefreshTransformDirty();
}

ACanalWalker::ACanalWalker()
{
    PrimaryActorTick.bCanEverTick = true;
    GetCapsuleComponent()->InitCapsuleSize(33, 88);
    Body = CreateDefaultSubobject<UCanalRig>(TEXT("Lyra"));
    Body->SetupAttachment(GetRootComponent());
    Body->SetRelativeLocation(FVector(0,0,-88));
    USpringArmComponent* Arm = CreateDefaultSubobject<USpringArmComponent>(TEXT("Orbit"));
    Arm->SetupAttachment(GetRootComponent());
    Arm->SetRelativeLocation(FVector(0,0,42));
    Arm->TargetArmLength = 315;
    Arm->bUsePawnControlRotation = true;
    Arm->bEnableCameraLag = true;
    Arm->CameraLagSpeed = 12;
    UCameraComponent* Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("StreetCamera"));
    Camera->SetupAttachment(Arm, USpringArmComponent::SocketName);
    Camera->FieldOfView = 67;
    bUseControllerRotationYaw = false;
    GetCharacterMovement()->bOrientRotationToMovement = true;
    GetCharacterMovement()->RotationRate = FRotator(0,580,0);
    GetCharacterMovement()->JumpZVelocity = 450;
    GetCharacterMovement()->AirControl = .38f;
}

void ACanalWalker::Tick(float Dt)
{
    Super::Tick(Dt);
    const float Yaw = GetActorRotation().Yaw;
    const FVector Motion = GetVelocity() / GetActorScale3D().X;
    Body->Animate(Dt, Motion.Size2D(), FMath::FindDeltaAngleDegrees(PreviousYaw,Yaw)/FMath::Max(.001f,Dt),
        Motion.Z, GetCharacterMovement()->IsFalling(), false);
    PreviousYaw = Yaw;
}
