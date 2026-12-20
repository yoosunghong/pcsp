#pragma once

#include "CoreMinimal.h"
#include "PCSPTypes.h"

/**
 * Observation contract between Mini-Inzoi v3 (base) and the UE runtime.
 *
 * The deployed `full` policy was trained on the 33-float vector produced by
 * `research/src/env/mini_inzoi_v3.py::MiniInzoiV3Env._make_obs` for a 4-agent
 * scene. This header holds three pure encoders over plain structs so the same
 * state can be pushed through each of them and compared slot by slot:
 *
 *   BuildReferenceObservation    the v3-base contract, mirrored from `_make_obs`
 *   BuildLegacyMassObservation   what the Mass processor sends today
 *   BuildLegacyActorObservation  what the Actor/BT component sends today
 *
 * The two legacy encoders are the runtime's own code paths (the processor and
 * the component call them), so a difference reported by the contract test is a
 * difference in the shipped behaviour, not in a copy of it.
 *
 * Reference scenes live in `research/data/obs_contract/`. The `.inputs.json`
 * file is the only one an encoder may read; `.expected.json` is for comparison.
 */
namespace PCSPObservationContract
{
	inline constexpr int32 ObsDim = 33;
	inline constexpr int32 NumAgents = 4;
	inline constexpr int32 NumNeeds = 8;
	inline constexpr int32 NumObjects = 8;
	inline constexpr int32 NumRawActions = 20;
	inline constexpr int32 GridSize = 6;
	inline constexpr int32 MaxRepeat = 6;
	inline constexpr int32 MaxNovelSteps = 20;
	inline constexpr int32 LastHourOfDay = 23;

	/** Slots whose training support is a finite set; these must match exactly. */
	inline constexpr int32 FirstDiscreteSlot = 11;
	inline constexpr int32 LastDiscreteSlot = 21;

	/** Tolerances proposed in docs/improvement/design.json. */
	inline constexpr float ContinuousTolerance = 1e-6f;

	struct FReferenceAgent
	{
		FIntPoint Cell = FIntPoint::ZeroValue;
		float Needs[NumNeeds] = {};
		/** Raw v3 action index 0..19, before V3ToUE folds 20 actions into 16. */
		int32 LastRawAction = 0;
		int32 RepeatCount = 0;
		int32 NoveltySteps = 0;
		int32 PersonaId = 1;
	};

	struct FReferenceScene
	{
		FString Name;
		int32 HourOfDay = 0;
		FReferenceAgent Agents[NumAgents];
		/** bed, kitchen, gym, library, desk, sofa, bathroom, park — order is part of the contract. */
		FIntPoint Objects[NumObjects];
	};

	/** Manhattan-nearest object; the earlier object wins a tie (numpy argmin). */
	CNZOI_API int32 NearestObjectIndex(const FReferenceScene& Scene, int32 AgentIndex);

	/** Other agents within Chebyshev distance 1 on the grid. */
	CNZOI_API int32 NearbyCount(const FReferenceScene& Scene, int32 AgentIndex);

	/** Raw v3 action -> the three social/last-action facts v3 observes. */
	CNZOI_API bool IsRawActionSocial(int32 RawAction);

	/**
	 * v3-base reference encoder. Returns false and leaves OutObservation empty
	 * when the scene is outside the contract (bad index, off-grid cell, raw
	 * action outside 0..19, non-finite or out-of-range need).
	 */
	CNZOI_API bool BuildReferenceObservation(const FReferenceScene& Scene, int32 AgentIndex,
		TArray<float>& OutObservation);

	/** Reads `v3_base_scenes.inputs.json`. Never reads expected vectors. */
	CNZOI_API bool LoadReferenceScenes(const FString& InputsPath, TArray<FReferenceScene>& OutScenes,
		FString& OutError);

	/**
	 * Proposed object -> UE affordance category table used to place a reference
	 * scene into the legacy encoders. It is an adapter choice, not something the
	 * shipped city already guarantees; see docs/contracts/observation-contract.md.
	 */
	CNZOI_API EPCSPAffordanceCategory ObjectCategory(int32 ObjectIndex);

	/** Slot 11..18 index the legacy encoders light up for a UE category, or INDEX_NONE. */
	CNZOI_API int32 LegacyCategorySlot(EPCSPAffordanceCategory Category);

	struct FLegacyMassInputs
	{
		/** District-normalised position, already clamped to [0,1] by the caller's frame. */
		FVector2D UnitPosition = FVector2D::ZeroVector;
		float Now = 0.f;
		float Needs[NumNeeds] = {};
		/** Previous decision, i.e. Intent before CompleteDecision overwrites it. */
		EPCSPActionType IntentAction = EPCSPActionType::IdleReflect;
		EPCSPAffordanceCategory IntentCategory = EPCSPAffordanceCategory::Idle;
		int32 RepeatRun = 0;
		int32 NearbyCount = 0;
		int32 Population = 0;
	};

	/** The observation the Mass processor builds today. */
	CNZOI_API void BuildLegacyMassObservation(const FLegacyMassInputs& Inputs,
		TArray<float>& OutObservation);

	struct FLegacyActorInputs
	{
		bool bHasOwner = false;
		bool bHasWorld = false;
		bool bHasNeeds = false;
		bool bHasSocial = false;
		FVector Location = FVector::ZeroVector;
		float TimeSeconds = 0.f;
		float Needs[NumNeeds] = {};
		/** Category of the first zone the agent overlaps; None when outside every zone. */
		EPCSPAffordanceCategory ZoneCategory = EPCSPAffordanceCategory::None;
		float SocialNearbyCount = 0.f;
		float MeanAffinity = 0.f;
		float RecentInteractionRecency = 0.f;
		/** Other characters, nearest first; only the first three are read. */
		TArray<FVector, TInlineAllocator<3>> NeighborLocations;
	};

	/** The observation the Actor/BT observation component builds today. */
	CNZOI_API void BuildLegacyActorObservation(const FLegacyActorInputs& Inputs,
		TArray<float>& OutObservation);

	/**
	 * Names written to the trajectory logs as "obs_mode", so a recorded vector
	 * can be tied to the encoder that produced it. A new encoder gets a new name.
	 */
	inline constexpr const TCHAR* LegacyMassObsMode = TEXT("legacy_mass");
	inline constexpr const TCHAR* LegacyActorObsMode = TEXT("legacy_actor");

	/** `pcsp.TrajectoryLogObservations`: whether decision rows carry the observation. */
	CNZOI_API bool ShouldLogObservations();

	/**
	 * Appends `"obs_mode":"<mode>","obs":[...]` (no leading or trailing comma).
	 * Values use 9 significant digits, which round-trips a float32 exactly; a
	 * non-finite value is written as null so the line stays valid JSON.
	 */
	CNZOI_API void AppendObservationLogFields(FString& Out, TConstArrayView<float> Observation,
		const TCHAR* ObsMode);

	/** World half-extent and day length baked into the legacy Actor encoder. */
	inline constexpr float LegacyActorWorldHalfSize = 3000.f;
	inline constexpr float LegacyDaySeconds = 600.f;
}
