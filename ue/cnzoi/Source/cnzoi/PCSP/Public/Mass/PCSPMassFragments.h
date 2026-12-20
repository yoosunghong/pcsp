#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "PCSPTypes.h"
#include "PCSPMassFragments.generated.h"

/** Marker for the lightweight PCSP background-crowd archetype. */
USTRUCT()
struct FPCSPMassAgentTag : public FMassTag
{
	GENERATED_BODY()
};

/** Stable identity used for persona lookup, deterministic staggering, and LOD. */
USTRUCT()
struct FPCSPMassPersonaFragment : public FMassFragment
{
	GENERATED_BODY()

	int32 PersonaId = 1;
	int32 StableIndex = 0;
	uint16 Cohort = 0;
};

/** Eight Mini-Inzoi-v3 needs stored inline to keep Mass chunks contiguous. */
USTRUCT()
struct FPCSPMassNeedsFragment : public FMassFragment
{
	GENERATED_BODY()

	float Values[8] = {0.8f, 0.8f, 0.8f, 0.8f, 0.8f, 0.8f, 0.8f, 0.8f};
};

/** Current PCSP semantic decision and interaction timing. */
USTRUCT()
struct FPCSPMassIntentFragment : public FMassFragment
{
	GENERATED_BODY()

	EPCSPActionType Action = EPCSPActionType::IdleReflect;
	EPCSPAffordanceCategory Category = EPCSPAffordanceCategory::Idle;
	/**
	 * Raw model output (0..19) that produced Action, before V3ToUE folds 20
	 * indices into 16 UE actions. INDEX_NONE when no model chose the action
	 * (needs fallback, BTOnly, failed batch). Not read by the legacy encoder.
	 */
	int8 RawActionIndex = INDEX_NONE;
	float NextDecisionTime = 0.f;
	float InteractionEndTime = 0.f;
	bool bInferencePending = false;
};

/** Reserved semantic target; per-entity Recast paths live in the processor. */
USTRUCT()
struct FPCSPMassMoveTargetFragment : public FMassFragment
{
	GENERATED_BODY()

	FVector Target = FVector::ZeroVector;
	float Speed = 250.f;
	/** Physical separation radius, scaled with the representation at spawn. */
	float AgentRadius = 105.f;
	int16 GoalZoneVisualizationIndex = INDEX_NONE;
	int16 ReservedSlotIndex = INDEX_NONE;
	int16 LastCompletedZoneVisualizationIndex = INDEX_NONE;
	int16 FailedZoneVisualizationIndex = INDEX_NONE;
	float FailedZoneRetryTime = 0.f;
	bool bMoving = false;
	/** Target is a free-roam stroll point, not a reserved interaction slot. */
	bool bWandering = false;
};

/** Small in-chunk decision history used by the Mass-aware demo HUD. */
USTRUCT()
struct FPCSPMassHistoryFragment : public FMassFragment
{
	GENERATED_BODY()

	static constexpr int32 Capacity = 8;
	/** v3 `MAX_NOVEL_STEPS`; the widest window either routine observation needs. */
	static constexpr int32 MaxRepeatRun = 20;

	EPCSPActionType Actions[Capacity] = {};
	/** Raw model index stored beside each entry of Actions; INDEX_NONE without a model. */
	int8 RawActionIndices[Capacity] = {-1, -1, -1, -1, -1, -1, -1, -1};
	float Times[Capacity] = {};
	uint8 Count = 0;
	uint8 WriteIndex = 0;
	/** Consecutive repeats of the newest action, feeding obs[22:24]. */
	uint8 RepeatRun = 0;
	/**
	 * v3 repeat counter over RAW indices, for the `v3_city_1` observation: +1 when
	 * a decision's raw index equals the previous one, else 0. As in v3 the first
	 * decision is compared with action 0, and a decision without a model index
	 * counts as 0. Not read by the legacy encoder.
	 */
	uint8 RawRepeatRun = 0;
	/** Monotonic decision count; seeds this agent's softmax draws. */
	uint32 DecisionCount = 0;

	/** Narrows a model index for storage; anything outside the int8 range is INDEX_NONE. */
	static int8 PackRawActionIndex(const int32 RawActionIndex)
	{
		return RawActionIndex >= 0 && RawActionIndex <= MAX_int8
			? static_cast<int8>(RawActionIndex) : static_cast<int8>(INDEX_NONE);
	}

	/** Raw index of the newest decision, or INDEX_NONE when there is none. */
	int32 LatestRawActionIndex() const
	{
		return Count > 0 ? RawActionIndices[(WriteIndex + Capacity - 1) % Capacity] : INDEX_NONE;
	}

	/**
	 * RepeatRun keeps comparing UE actions, as before: two raw indices that fold
	 * into one UE action still count as a repeat for the legacy observation.
	 */
	void AddDecision(const EPCSPActionType Action, const float Time,
		const int32 RawActionIndex = INDEX_NONE)
	{
		const bool bRepeat = Count > 0
			&& Actions[(WriteIndex + Capacity - 1) % Capacity] == Action;
		RepeatRun = bRepeat
			? static_cast<uint8>(FMath::Min<int32>(RepeatRun + 1, MaxRepeatRun)) : 0;

		const int32 PreviousRaw = FMath::Max(0, LatestRawActionIndex());
		const int32 PackedRaw = FMath::Max<int32>(0, PackRawActionIndex(RawActionIndex));
		RawRepeatRun = PreviousRaw == PackedRaw
			? static_cast<uint8>(FMath::Min<int32>(RawRepeatRun + 1, MaxRepeatRun)) : 0;

		++DecisionCount;
		Actions[WriteIndex] = Action;
		RawActionIndices[WriteIndex] = PackRawActionIndex(RawActionIndex);
		Times[WriteIndex] = Time;
		WriteIndex = static_cast<uint8>((WriteIndex + 1) % Capacity);
		Count = static_cast<uint8>(FMath::Min<int32>(Count + 1, Capacity));
	}
};
