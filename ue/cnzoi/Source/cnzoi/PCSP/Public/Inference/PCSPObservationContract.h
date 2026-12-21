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
	 * v3 object -> UE affordance category table. Used to place a reference scene
	 * into the legacy encoders, and (inverted, CityObjectIndex) by the city
	 * encoder. A choice made on the UE side; v3 training never saw UE categories.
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

	/**
	 * Candidate city encoder, version `v3_city_2`. Selected by `pcsp.ObservationMode 1`;
	 * the default (0) keeps the two legacy encoders.
	 *
	 * It turns a city state into the 4-agent v3 scene "self plus the three nearest
	 * agents" and writes it with the v3 slot meanings, quantising every slot to a
	 * value v3 training can produce:
	 *
	 *   [0:2]   district-normalised position -> 6x6 cell / 5
	 *   [2]     600 s day -> hour 0..23 / 23
	 *   [3:11]  needs, clamped to [0,1]
	 *   [11:19] one-hot of the Manhattan-nearest zone whose category maps to a v3
	 *           object (CityObjectIndex); all-zero only on a map with no such zone
	 *   [19]    how many of the three neighbours are within CityNearbyRadius
	 *           (Chebyshev, world units) / 4
	 *   [20:22] flags on the agent's own previous RAW model index
	 *   [22:24] run of equal raw indices, capped at 6 and at 20
	 *   [24:33] the three neighbours: cell / 5, cell / 5, raw index / 19
	 *
	 * The slot meanings match v3, but the joint distribution does not: v3 has four
	 * agents and eight fixed objects, the city has a crowd and many zones. No
	 * behaviour result exists for this mode yet.
	 *
	 * `v3_city_1` (2026-12-20) counted the neighbours within one 6x6 cell for
	 * slot 19. A city cell is tens of metres wide, so in every logged row all three
	 * neighbours were inside it and the slot was a constant 0.75. `v3_city_2` maps a
	 * v3 cell to the interaction radius instead; every other slot is unchanged.
	 */
	inline constexpr const TCHAR* CityObsMode = TEXT("v3_city_2");
	inline constexpr int32 CityNeighborCount = NumAgents - 1;

	/**
	 * Slot 19 "nearby" box half-size in world units (uu): v3's "within one cell
	 * (Chebyshev)" with one v3 cell taken as the interaction radius. 800 uu is the
	 * default `UPCSPSocialContextComponent::PerceptionRadius` and the Mass
	 * neighbourhood radius the HUD shows, so slot 19 counts the agents the rest of
	 * the runtime already calls nearby.
	 */
	inline constexpr double CityNearbyRadius = 800.;

	enum class EObservationMode : uint8
	{
		Legacy = 0,
		City = 1,
	};

	/** `pcsp.ObservationMode`; any value other than 1 is Legacy. */
	CNZOI_API EObservationMode GetObservationMode();

	/** v3 object index (0..7) a UE category stands for, the inverse of ObjectCategory. Social, Shop, Idle and None have none. */
	CNZOI_API int32 CityObjectIndex(EPCSPAffordanceCategory Category);

	/** Unit coordinate -> v3 grid cell 0..5. Out-of-range values clamp; NaN is cell 0. */
	CNZOI_API int32 CityGridCell(double Unit);

	/** Seconds on the 600 s day -> v3 hour 0..23. Negative or non-finite time is hour 0. */
	CNZOI_API int32 CityHourOfDay(float TimeSeconds);

	/** max(|dx|, |dy|) between two world locations, the distance slot 19 compares with CityNearbyRadius. */
	CNZOI_API double CityChebyshevDistance(const FVector2D& A, const FVector2D& B);

	/** Raw model index, or v3's initial last action (0) when there is none (no decision yet, needs fallback, BTOnly). */
	CNZOI_API int32 CityRawAction(int32 RawActionIndex);

	struct FCityZone
	{
		EPCSPAffordanceCategory Category = EPCSPAffordanceCategory::None;
		FVector2D Location = FVector2D::ZeroVector;
	};

	/**
	 * v3 object index of the Manhattan-nearest mapped zone, measured in the given
	 * coordinates. The lower object index wins a tie, as numpy.argmin does over the
	 * v3 object list. INDEX_NONE when no zone maps to an object.
	 */
	CNZOI_API int32 NearestCityObject(const FVector2D& Location, TConstArrayView<FCityZone> Zones);

	/**
	 * District frame: the bounding box of the zone locations, the same rule the
	 * Mass processor uses for its legacy position slots. An axis with no spread
	 * falls back to the legacy +-3000 uu around it.
	 */
	struct FCityFrame
	{
		static constexpr double FallbackHalfSize = 3000.;

		FVector2D Origin = FVector2D(-FallbackHalfSize, -FallbackHalfSize);
		FVector2D Extent = FVector2D(2. * FallbackHalfSize, 2. * FallbackHalfSize);

		CNZOI_API void BuildFromZones(TConstArrayView<FCityZone> Zones);
		CNZOI_API FVector2D ToUnit(const FVector2D& Location) const;
	};

	struct FCityNeighbor
	{
		/** District-normalised position; the encoder quantises it. */
		FVector2D UnitPosition = FVector2D::ZeroVector;
		int32 LastRawAction = INDEX_NONE;
		/**
		 * CityChebyshevDistance to the agent, in world units. Counted in slot 19
		 * when <= CityNearbyRadius. Left unset, the neighbour is far.
		 */
		double ChebyshevDistance = TNumericLimits<double>::Max();
	};

	struct FCityInputs
	{
		FVector2D UnitPosition = FVector2D::ZeroVector;
		float TimeSeconds = 0.f;
		float Needs[NumNeeds] = {};
		/** From NearestCityObject. */
		int32 NearestObject = INDEX_NONE;
		/** The agent's own previous raw model index. */
		int32 LastRawAction = INDEX_NONE;
		/** v3 repeat counter before its caps: consecutive decisions equal to the one before. */
		int32 RawRepeatRun = 0;
		/**
		 * Up to three other agents, in the order they are written. The callers pass
		 * the three nearest, ordered by a stable id as v3 orders agents by index.
		 * Missing entries are written as an agent at cell (0,0) with raw action 0.
		 */
		TArray<FCityNeighbor, TInlineAllocator<CityNeighborCount>> Neighbors;
	};

	CNZOI_API void BuildCityObservation(const FCityInputs& Inputs, TArray<float>& OutObservation);

	/**
	 * `pcsp.TrajectoryLogObservations`: 0 keeps the earlier rows, 1 (default)
	 * writes the vector the policy was given, 2 also writes the same state
	 * through the encoder that is not selected (`"obs_alt_mode"`, `"obs_alt"`).
	 */
	CNZOI_API bool ShouldLogObservations();
	CNZOI_API bool ShouldLogAlternateObservation();

	/**
	 * Appends `"obs_mode":"<mode>","obs":[...]` (no leading or trailing comma), or
	 * `"obs_alt_mode"` / `"obs_alt"` when bAlternate.
	 * Values use 9 significant digits, which round-trips a float32 exactly; a
	 * non-finite value is written as null so the line stays valid JSON.
	 */
	CNZOI_API void AppendObservationLogFields(FString& Out, TConstArrayView<float> Observation,
		const TCHAR* ObsMode, bool bAlternate = false);

	/** World half-extent and day length baked into the legacy Actor encoder. */
	inline constexpr float LegacyActorWorldHalfSize = 3000.f;
	inline constexpr float LegacyDaySeconds = 600.f;
}
