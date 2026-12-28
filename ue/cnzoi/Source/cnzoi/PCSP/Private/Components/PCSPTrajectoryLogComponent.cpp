#include "PCSPTrajectoryLogComponent.h"
#include "PCSPNeedsComponent.h"
#include "PCSPPersonaComponent.h"
#include "PCSPPolicySubsystem.h"
#include "PCSPObservationContract.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"
#include "HAL/FileManager.h"
#include "UObject/Class.h"

namespace
{
	FString SessionDirectory;
	const TCHAR* EventName(EPCSPTrajectoryEvent E)
	{
		switch (E)
		{
		case EPCSPTrajectoryEvent::Decision:            return TEXT("decision");
		case EPCSPTrajectoryEvent::InteractionComplete: return TEXT("interaction_complete");
		case EPCSPTrajectoryEvent::InteractionFailed:   return TEXT("interaction_failed");
		case EPCSPTrajectoryEvent::MoveFailed:          return TEXT("move_failed");
		}
		return TEXT("unknown");
	}

	FString ActionName(EPCSPActionType A)
	{
		const UEnum* E = StaticEnum<EPCSPActionType>();
		return E ? E->GetNameStringByValue(static_cast<int64>(A)) : FString::FromInt((int32)A);
	}

	FString CategoryName(EPCSPAffordanceCategory C)
	{
		const UEnum* E = StaticEnum<EPCSPAffordanceCategory>();
		return E ? E->GetNameStringByValue(static_cast<int64>(C)) : FString::FromInt((int32)C);
	}

	FString JsonEscaped(FString Value)
	{
		Value.ReplaceInline(TEXT("\\"), TEXT("\\\\"));
		Value.ReplaceInline(TEXT("\""), TEXT("\\\""));
		return Value;
	}
}

UPCSPTrajectoryLogComponent::UPCSPTrajectoryLogComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

FString UPCSPTrajectoryLogComponent::GetSessionDir()
{
	FString& Dir = SessionDirectory;
	if (Dir.IsEmpty())
	{
		const FString Stamp = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
		Dir = FPaths::ProjectSavedDir() / TEXT("PCSP/Logs") / Stamp;
		if (!PCSP_PORTABLE_DEMO) { IFileManager::Get().MakeDirectory(*Dir, /*Tree=*/true); }
		UE_LOG(LogTemp, Log, TEXT("PCSPTrajectoryLog: session dir = %s"), *Dir);
	}
	return Dir;
}

void UPCSPTrajectoryLogComponent::SetEvaluationSessionDir(const FString& Directory)
{
	SessionDirectory = Directory;
	if (!PCSP_PORTABLE_DEMO) { IFileManager::Get().MakeDirectory(*SessionDirectory, true); }
}

bool UPCSPTrajectoryLogComponent::WriteSessionLog(const FString& Text, const FString& Path, const uint32 WriteFlags)
{
	return PCSP_PORTABLE_DEMO || FFileHelper::SaveStringToFile(Text, *Path,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), WriteFlags);
}

void UPCSPTrajectoryLogComponent::BeginPlay()
{
	Super::BeginPlay();

	const UPCSPPersonaComponent* Persona = GetPersona();
	const int32 PersonaId = Persona ? Persona->GetPersonaId() : 0;
	const FString ActorName = GetOwner() ? GetOwner()->GetName() : TEXT("unknown");
	LogFilePath = GetSessionDir() / FString::Printf(TEXT("agent_p%03d_%s.jsonl"),
	                                                PersonaId, *ActorName);

	// Header line — one per file. PersonaText is intentionally omitted to avoid
	// JSON-escaping complexity; downstream tooling can join on persona_id.
	const FString ModeName = UPCSPPolicySubsystem::PolicyModeName(
		UPCSPPolicySubsystem::GetPolicyMode());
	const FString ActiveAblation = JsonEscaped(UPCSPPolicySubsystem::GetActiveAblationTag());
	const FString Header = FString::Printf(
		TEXT("{\"event\":\"session_start\",\"persona_id\":%d,\"actor\":\"%s\",\"t\":%.3f,\"policy_mode\":\"%s\",\"active_ablation\":\"%s\"}"),
		PersonaId, *ActorName,
		GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f,
		*ModeName, *ActiveAblation);
	AppendLine(Header);

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(FlushTimerHandle, this,
			&UPCSPTrajectoryLogComponent::Flush,
			FMath::Max(1.f, PeriodicFlushSeconds), /*bLoop=*/true);
	}
}

void UPCSPTrajectoryLogComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FlushTimerHandle);
	}
	const FString Footer = FString::Printf(
		TEXT("{\"event\":\"session_end\",\"t\":%.3f,\"reason\":%d}"),
		GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f, (int32)Reason);
	AppendLine(Footer);
	Flush();
	Super::EndPlay(Reason);
}

UPCSPNeedsComponent* UPCSPTrajectoryLogComponent::GetNeeds() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UPCSPNeedsComponent>() : nullptr;
}

UPCSPPersonaComponent* UPCSPTrajectoryLogComponent::GetPersona() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<UPCSPPersonaComponent>() : nullptr;
}

void UPCSPTrajectoryLogComponent::AppendLine(const FString& JsonLine)
{
	PendingLines.Add(JsonLine);
}

void UPCSPTrajectoryLogComponent::Flush()
{
	if (PendingLines.Num() == 0 || LogFilePath.IsEmpty()) { return; }

	FString Blob;
	for (const FString& L : PendingLines) { Blob += L; Blob += TEXT("\n"); }

	const uint32 Flags = FILEWRITE_Append | FILEWRITE_AllowRead;
	if (!UPCSPTrajectoryLogComponent::WriteSessionLog(Blob, LogFilePath, Flags))
	{
		UE_LOG(LogTemp, Warning, TEXT("PCSPTrajectoryLog: failed to write %s"), *LogFilePath);
		return;
	}
	PendingLines.Reset();
}

void UPCSPTrajectoryLogComponent::EmitEvent(EPCSPTrajectoryEvent Event,
	EPCSPActionType Action, FGameplayTag Affordance, float Reward,
	EPCSPAffordanceCategory Category, float UrgencyScore, const FString& ExtraField)
{
	const float    T   = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	const FVector  Pos = GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;
	const UPCSPPersonaComponent* Persona = GetPersona();
	const int32 PersonaId = Persona ? Persona->GetPersonaId() : 0;

	// Needs snapshot (8 floats) — mirrors EPCSPNeed order
	FString NeedsBlob = TEXT("[");
	if (const UPCSPNeedsComponent* N = GetNeeds())
	{
		const int32 Count = N->Values.Num();
		for (int32 i = 0; i < Count; ++i)
		{
			NeedsBlob += FString::Printf(TEXT("%s%.3f"), i == 0 ? TEXT("") : TEXT(","), N->Values[i]);
		}
	}
	NeedsBlob += TEXT("]");

	FString Line = FString::Printf(
		TEXT("{\"t\":%.3f,\"persona_id\":%d,\"event\":\"%s\","
		     "\"pos\":[%.1f,%.1f],\"action\":\"%s\",\"affordance\":\"%s\","
		     "\"category\":\"%s\",\"urgency\":%.3f,\"reward\":%.3f,\"needs\":%s"),
		T, PersonaId, EventName(Event),
		Pos.X, Pos.Y, *ActionName(Action), *Affordance.ToString(),
		*CategoryName(Category), UrgencyScore, Reward, *NeedsBlob);

	if (!ExtraField.IsEmpty()) { Line += TEXT(","); Line += ExtraField; }
	Line += TEXT("}");

	AppendLine(Line);

	// In-memory ring buffer mirror — HUD trajectory strip reads from here, so cap
	// the size to avoid unbounded growth in long-running PIE sessions.
	FPCSPTrajectoryEntry E;
	E.TimeSeconds  = T;
	E.Location     = Pos;
	E.EventType    = Event;
	E.Action       = Action;
	E.Category     = Category;
	E.Affordance   = Affordance;
	E.Reward       = Reward;
	E.UrgencyScore = UrgencyScore;
	Entries.Add(MoveTemp(E));
	const int32 Cap = FMath::Max(8, MaxRecentEntries);
	if (Entries.Num() > Cap)
	{
		Entries.RemoveAt(0, Entries.Num() - Cap, EAllowShrinking::No);
	}
}

TArray<FPCSPTrajectoryEntry> UPCSPTrajectoryLogComponent::GetRecentEvents(int32 MaxCount) const
{
	const int32 N = FMath::Clamp(MaxCount, 0, Entries.Num());
	TArray<FPCSPTrajectoryEntry> Out;
	if (N <= 0) { return Out; }
	Out.Reserve(N);
	for (int32 i = Entries.Num() - N; i < Entries.Num(); ++i)
	{
		Out.Add(Entries[i]);
	}
	return Out;
}

void UPCSPTrajectoryLogComponent::RecordDecision(EPCSPActionType Action, float UrgencyScore)
{
	EmitEvent(EPCSPTrajectoryEvent::Decision, Action, FGameplayTag(), 0.f,
	          EPCSPAffordanceCategory::None, UrgencyScore, FString());
}

void UPCSPTrajectoryLogComponent::RecordDecisionWithLogits(EPCSPActionType Action,
	float UrgencyScore, TArrayView<const float> Logits, double InferenceMicros,
	TConstArrayView<float> Observation, const TCHAR* ObsMode,
	TConstArrayView<float> AltObservation, const TCHAR* AltObsMode)
{
	const bool bIncludeLogits =
		UPCSPPolicySubsystem::GetPolicyMode() != EPCSPPolicyMode::BTOnly;
	const bool bIncludeObservation = PCSPObservationContract::ShouldLogObservations();
	const FString Extra = BuildDecisionExtraFields(Logits, bIncludeLogits, InferenceMicros,
		bIncludeObservation ? Observation : TConstArrayView<float>(), ObsMode,
		bIncludeObservation ? AltObservation : TConstArrayView<float>(), AltObsMode);
	EmitEvent(EPCSPTrajectoryEvent::Decision, Action, FGameplayTag(), 0.f,
	          EPCSPAffordanceCategory::None, UrgencyScore, Extra);
}

FString UPCSPTrajectoryLogComponent::BuildDecisionExtraFields(TConstArrayView<float> Logits,
	const bool bIncludeLogits, const double InferenceMicros,
	TConstArrayView<float> Observation, const TCHAR* ObsMode,
	TConstArrayView<float> AltObservation, const TCHAR* AltObsMode)
{
	FString Extra;
	if (Logits.Num() > 0 && bIncludeLogits)
	{
		int32 PolicyActionIndex = 0;
		for (int32 i = 1; i < Logits.Num(); ++i)
		{
			if (Logits[i] > Logits[PolicyActionIndex]) { PolicyActionIndex = i; }
		}
		Extra = FString::Printf(TEXT("\"policy_action_index\":%d,\"logits\":["),
			PolicyActionIndex);
		for (int32 i = 0; i < Logits.Num(); ++i)
		{
			Extra += FString::Printf(TEXT("%s%.4f"), i == 0 ? TEXT("") : TEXT(","), Logits[i]);
		}
		Extra += TEXT("]");
	}
	if (InferenceMicros >= 0.0)
	{
		if (!Extra.IsEmpty()) { Extra += TEXT(","); }
		Extra += FString::Printf(TEXT("\"infer_us\":%.2f"), InferenceMicros);
	}
	if (Observation.Num() > 0 && ObsMode != nullptr)
	{
		if (!Extra.IsEmpty()) { Extra += TEXT(","); }
		PCSPObservationContract::AppendObservationLogFields(Extra, Observation, ObsMode);
		if (AltObservation.Num() > 0 && AltObsMode != nullptr)
		{
			Extra += TEXT(",");
			PCSPObservationContract::AppendObservationLogFields(Extra, AltObservation, AltObsMode, true);
		}
	}
	return Extra;
}

void UPCSPTrajectoryLogComponent::RecordInteractionComplete(EPCSPActionType Action,
	FGameplayTag Affordance, EPCSPAffordanceCategory Category, float Reward)
{
	EmitEvent(EPCSPTrajectoryEvent::InteractionComplete, Action, Affordance, Reward,
	          Category, 0.f, FString());
}

void UPCSPTrajectoryLogComponent::RecordInteractionFailed(EPCSPActionType Action,
	FGameplayTag Affordance, const FString& Reason)
{
	const FString Extra = FString::Printf(TEXT("\"reason\":\"%s\""), *Reason);
	EmitEvent(EPCSPTrajectoryEvent::InteractionFailed, Action, Affordance, 0.f,
	          EPCSPAffordanceCategory::None, 0.f, Extra);
}

void UPCSPTrajectoryLogComponent::RecordMoveFailed(EPCSPActionType Action, int32 RetryCount,
	const FString& FailureReason, FGameplayTag IntendedZoneTag, float DistanceToTarget)
{
	// JSON-escape just the characters that can appear in our reason strings.
	FString SafeReason = FailureReason;
	SafeReason.ReplaceInline(TEXT("\\"), TEXT("\\\\"));
	SafeReason.ReplaceInline(TEXT("\""), TEXT("\\\""));

	FString Extra = FString::Printf(
		TEXT("\"retry_count\":%d,\"failure_reason\":\"%s\""),
		RetryCount, *SafeReason);

	if (IntendedZoneTag.IsValid())
	{
		Extra += FString::Printf(TEXT(",\"intended_zone\":\"%s\""), *IntendedZoneTag.ToString());
	}
	if (DistanceToTarget >= 0.f)
	{
		Extra += FString::Printf(TEXT(",\"distance_to_target\":%.1f"), DistanceToTarget);
	}

	EmitEvent(EPCSPTrajectoryEvent::MoveFailed, Action, FGameplayTag(), 0.f,
	          EPCSPAffordanceCategory::None, 0.f, Extra);
}
