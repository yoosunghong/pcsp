#include "CanalRig.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/PackageName.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"

/** One authored clip sampled to mesh bone space at 30 frames per second. */
struct FCanalClip
{
    TArray<TArray<FTransform>> Frames;
    float Speed = 0.f; // Ground speed in cm/s at unit scale that keeps the feet planted.
    bool bLoop = true;
    bool IsValid() const { return Frames.Num() > 1; }
    float Length() const { return (Frames.Num() - 1) / 30.f; }

    void Sample(float Seconds, TArray<FTransform>& Out) const
    {
        const int32 Last = Frames.Num() - 1;
        float Frame = Seconds * 30.f;
        Frame = bLoop ? FMath::Fmod(Frame, float(Last)) : FMath::Clamp(Frame, 0.f, float(Last));
        if (Frame < 0) { Frame += Last; }
        const int32 A = FMath::Min(int32(Frame), Last - 1);
        const float Alpha = Frame - A;
        Out = Frames[A];
        for (int32 I = 0; I < Out.Num(); ++I) { Out[I].BlendWith(Frames[A + 1][I], Alpha); }
    }
};

struct FCanalClips
{
    enum { Idle, Walk, Run, JumpStart, JumpAir, Land, Count };
    FCanalClip Clip[Count];
};

static void Blend(TArray<FTransform>& Pose, const FCanalClip& Clip, float Seconds, float Weight, TArray<FTransform>& Scratch)
{
    if (!Clip.IsValid() || Weight <= .001f) { return; }
    Clip.Sample(Seconds, Scratch);
    for (int32 I = 0; I < Pose.Num(); ++I) { Pose[I].BlendWith(Scratch[I], Weight); }
}

static TSharedPtr<const FCanalClips> LoadClips(const TCHAR* Name, const USkeletalMesh& Mesh)
{
    static TMap<FString, TSharedPtr<const FCanalClips>> Cache;
    if (const auto* Found = Cache.Find(Name)) { return *Found; }
    const FReferenceSkeleton& Ref = Mesh.GetRefSkeleton();
    const USkeleton* Skeleton = Mesh.GetSkeleton();
    auto Clips = MakeShared<FCanalClips>();
    static const TCHAR* Keys[] = { TEXT("Idle"), TEXT("Walk"), TEXT("Run"), TEXT("JumpStart"), TEXT("JumpAir"), TEXT("Land") };
    for (int32 C = 0; C < FCanalClips::Count && Skeleton; ++C)
    {
        const FString Path = FString::Printf(TEXT("/Game/PCSP/Canal/Anim/A_%s_%s.A_%s_%s"), Name, Keys[C], Name, Keys[C]);
        // Citizens have no jump clips. Look before loading to keep the log quiet.
        if (!FPackageName::DoesPackageExist(FPackageName::ObjectPathToPackageName(Path))) { continue; }
        const UAnimSequence* Sequence = LoadObject<UAnimSequence>(nullptr, *Path);
        if (!Sequence || Sequence->GetSkeleton() != Skeleton) { continue; }
        FCanalClip& Clip = Clips->Clip[C];
        Clip.bLoop = C != FCanalClips::JumpStart && C != FCanalClips::Land;
        Clip.Speed = Sequence->EvaluateCurveData(TEXT("Stride"), FAnimExtractContext(0.));
        const int32 Count = FMath::Max(2, FMath::RoundToInt32(Sequence->GetPlayLength() * 30.f) + 1);
        Clip.Frames.SetNum(Count);
        for (int32 Frame = 0; Frame < Count; ++Frame)
        {
            Clip.Frames[Frame] = Ref.GetRefBonePose();
            const FAnimExtractContext Context(FMath::Min(double(Frame) / 30., double(Sequence->GetPlayLength())));
            for (int32 Bone = 0; Bone < Ref.GetNum(); ++Bone)
            {
                const int32 Track = Skeleton->GetReferenceSkeleton().FindBoneIndex(Ref.GetBoneName(Bone));
                if (Track != INDEX_NONE)
                {
                    Sequence->GetBoneTransform(Clip.Frames[Frame][Bone], FSkeletonPoseBoneIndex(Track), Context, false);
                }
            }
        }
    }
    if (!Clips->Clip[FCanalClips::Idle].IsValid() || !Clips->Clip[FCanalClips::Walk].IsValid())
    {
        UE_LOG(LogTemp, Warning, TEXT("Canal: missing Idle or Walk clip for %s. Run tools/bake_canal.py."), Name);
    }
    return Cache.Add(Name, Clips);
}

bool UCanalRig::Dress(int32 Index)
{
    static const TCHAR* Names[] = { TEXT("Player"), TEXT("CitizenA"), TEXT("CitizenB") };
    if (Index < 0 || Index >= UE_ARRAY_COUNT(Names)) { return false; }
    if (Index == Costume) { return true; }
    const FString Path = FString::Printf(TEXT("/Game/PCSP/Canal/SK_%s.SK_%s"), Names[Index], Names[Index]);
    USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *Path);
    if (!Mesh) { return false; }
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetCanEverAffectNavigation(false);
    const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
    // Average the two feet to cancel toe-out in the imported bind pose.
    FVector Forward = FVector::ZeroVector;
    for (FName Key : { FName(TEXT("ToeL")), FName(TEXT("ToeR")) })
    {
        const int32 Toe = Ref.FindBoneIndex(Key);
        if (Toe == INDEX_NONE) { return false; }
        FTransform Foot = FTransform::Identity;
        for (int32 I = Ref.GetParentIndex(Toe); I != INDEX_NONE; I = Ref.GetParentIndex(I))
        {
            Foot *= Ref.GetRefBonePose()[I];
        }
        Forward += Foot.TransformVector(Ref.GetRefBonePose()[Toe].GetTranslation());
    }
    SetSkinnedAssetAndUpdate(Mesh, true);
    Facing = FRotator(0, -Forward.Rotation().Yaw, 0).Quaternion();
    SetRelativeRotation(Facing);
    Costume = Index;
    Clips = LoadClips(Names[Index], *Mesh);
    return true;
}

float UCanalRig::GaitSpeed(bool bRun) const
{
    const float Speed = Clips ? Clips->Clip[bRun ? FCanalClips::Run : FCanalClips::Walk].Speed : 0.f;
    return Speed > 1.f ? Speed : bRun ? 340.f : 106.f;
}

void UCanalRig::Present(const FTransform& Transform, int32 Id, float Speed, bool bGesture, float Dt)
{
    const float Yaw = Transform.Rotator().Yaw;
    if (LastId != Id)
    {
        PreviousYaw = Yaw;
        // Stagger neighbours so a crowd never breathes or steps in unison.
        Time = FMath::Fmod(Id * .719f, 30.f);
        Stride = FMath::Frac(Id * .383f);
        Pace = Speed;
        HeardFoot = PlantedFoot();
        PassingSide = PassingOffset = FVector::ZeroVector;
        LastId = Id;
    }
    // Player is outside the research population. Let near rigs step around her in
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
    if (Costume == INDEX_NONE || !GetSkinnedAsset() || !Clips) { return; }
    const FReferenceSkeleton& Ref = CastChecked<USkeletalMesh>(GetSkinnedAsset())->GetRefSkeleton();
    const TArray<FTransform>& Rest = Ref.GetRefBonePose();
    if (BoneSpaceTransforms.Num() != Rest.Num()) { return; }
    const FCanalClip* Clip = Clips->Clip;
    const FCanalClip& Idle = Clip[FCanalClips::Idle];
    const FCanalClip& Walk = Clip[FCanalClips::Walk];
    const FCanalClip& Run = Clip[FCanalClips::Run];
    if (!Idle.IsValid() || !Walk.IsValid())
    {
        BoneSpaceTransforms = Rest;
        MarkRefreshTransformDirty();
        return;
    }
    Dt = FMath::Clamp(Dt, 0.f, .1f);
    Time += Dt;
    Pace = FMath::FInterpTo(Pace, Speed, Dt, 9.f);
    Lift = FMath::FInterpTo(Lift, bAir ? 1.f : 0.f, Dt, bAir ? 16.f : 20.f);
    if (bAir) { Air = bWasAir ? Air + Dt : 0.f; }
    else if (bWasAir)
    {
        Landed = 0.f;
        Impact = FMath::Clamp(-LastFall / 420.f, .35f, 1.f);
    }
    else { Landed += Dt; }
    bWasAir = bAir;
    LastFall = Vertical;

    // Walk and run share a cycle. Mix cadence with speed so the planted foot never slides.
    const bool bCanRun = Run.IsValid() && Run.Speed > Walk.Speed;
    const float Jog = bCanRun ? FMath::SmoothStep(Walk.Speed * 1.3f, Run.Speed * .9f, Pace) : 0.f;
    const float Natural = FMath::Max(1.f, FMath::Lerp(Walk.Speed, bCanRun ? Run.Speed : Walk.Speed, Jog));
    const float Cycle = FMath::Lerp(Walk.Length(), bCanRun ? Run.Length() : Walk.Length(), Jog);
    const float Moving = FMath::SmoothStep(0.f, Walk.Speed * .55f, Pace);
    if (Moving > 0)
    {
        Stride = FMath::Frac(Stride + Dt * FMath::Clamp(Pace / Natural, .55f, 1.7f) / Cycle);
    }

    TArray<FTransform> Pose, Gait, Scratch;
    Idle.Sample(Time, Pose);
    if (Moving > .001f)
    {
        Walk.Sample(Stride * Walk.Length(), Gait);
        if (bCanRun) { Blend(Gait, Run, Stride * Run.Length(), Jog, Scratch); }
        for (int32 I = 0; I < Pose.Num(); ++I) { Pose[I].BlendWith(Gait[I], Moving); }
    }
    // Leave the ground from the last frame of the launch, hang in the tuck, then absorb the landing.
    const FCanalClip& Launch = Clip[FCanalClips::JumpStart];
    const FCanalClip& Hang = Clip[FCanalClips::JumpAir];
    const FCanalClip& Settle = Clip[FCanalClips::Land];
    if (Hang.IsValid())
    {
        Blend(Pose, Hang, Air, Lift, Scratch);
        if (Launch.IsValid()) { Blend(Pose, Launch, Launch.Length(), Lift * (1 - FMath::SmoothStep(0.f, .16f, Air)), Scratch); }
    }
    if (Settle.IsValid() && Landed < Settle.Length())
    {
        const float Fade = 1 - FMath::SmoothStep(Settle.Length() * .45f, Settle.Length(), Landed);
        Blend(Pose, Settle, Landed, Impact * Fade * (1 - .55f * Moving) * (1 - Lift), Scratch);
    }
    BoneSpaceTransforms = MoveTemp(Pose);

    // Layer small avatar-space offsets over the clips: a lean into turns and a talking hand.
    Lean = FMath::FInterpTo(Lean, FMath::Clamp(YawRate / 240.f, -1.f, 1.f) * Moving, Dt, 6.f);
    const float Talk = bGesture ? (1 - Moving) : 0.f;
    if (FMath::Abs(Lean) > .01f || Talk > .01f)
    {
        TArray<FQuat, TInlineAllocator<72>> Bases;
        for (int32 I = 0; I < Rest.Num(); ++I)
        {
            const int32 Parent = Ref.GetParentIndex(I);
            Bases.Add((Parent == INDEX_NONE ? Facing : Bases[Parent]) * Rest[I].GetRotation());
        }
        auto Offset = [&](FName Key, float Pitch, float Yaw = 0, float Roll = 0)
        {
            const int32 I = Ref.FindBoneIndex(Key);
            if (I == INDEX_NONE) { return; }
            const FQuat Delta = FRotator(Pitch, Yaw, Roll).Quaternion();
            BoneSpaceTransforms[I].SetRotation(BoneSpaceTransforms[I].GetRotation() * Bases[I].Inverse() * Delta * Bases[I]);
        };
        Offset(TEXT("Chest"), 0, 0, -7 * Lean);
        Offset(TEXT("Neck"), 0, 9 * Lean);
        const float Beat = Talk * (.55f + .45f * FMath::Sin(Time * 2.6f));
        Offset(TEXT("ArmR"), 30 * Beat, 0, 10 * Beat);
        Offset(TEXT("ElbowR"), 58 * Beat);
        Offset(TEXT("WristR"), 0, 14 * Talk * FMath::Sin(Time * 3.4f));
    }
    MarkRefreshTransformDirty();
}

ACanalWalker::ACanalWalker()
{
    PrimaryActorTick.bCanEverTick = true;
    GetCapsuleComponent()->InitCapsuleSize(33, 88);
    Body = CreateDefaultSubobject<UCanalRig>(TEXT("Player"));
    Body->SetupAttachment(GetRootComponent());
    Body->SetRelativeLocation(FVector(0,0,-88));
    USpringArmComponent* Arm = CreateDefaultSubobject<USpringArmComponent>(TEXT("Orbit"));
    Arm->SetupAttachment(GetRootComponent());
    Arm->SetRelativeLocation(FVector(0,0,30));
    Arm->TargetArmLength = 435;
    Arm->bUsePawnControlRotation = true;
    Arm->bEnableCameraLag = true;
    Arm->CameraLagSpeed = 12;
    UCameraComponent* Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("StreetCamera"));
    Camera->SetupAttachment(Arm, USpringArmComponent::SocketName);
    Camera->FieldOfView = 67;
    bUseControllerRotationYaw = false;
    GetCharacterMovement()->bOrientRotationToMovement = true;
    GetCharacterMovement()->RotationRate = FRotator(0,440,0);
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
