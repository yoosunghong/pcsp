#include "PCSPObservationContract.h"

#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> CVarPCSPTrajectoryLogObservations(
	TEXT("pcsp.TrajectoryLogObservations"), 1,
	TEXT("1 writes the 33-float policy observation (\"obs\", \"obs_mode\") into decision rows of ")
	TEXT("agent_*.jsonl and mass_trajectories.jsonl. 0 keeps the earlier row format. 2 also writes the ")
	TEXT("same state through the encoder that is not selected (\"obs_alt\", \"obs_alt_mode\")."),
	ECVF_Default);

static TAutoConsoleVariable<int32> CVarPCSPObservationMode(
	TEXT("pcsp.ObservationMode"), 0,
	TEXT("Encoder for the policy observation: 0 = legacy (legacy_mass / legacy_actor), ")
	TEXT("1 = candidate v3_city_2 (v3 slot meanings on a self-plus-three-nearest scene)."),
	ECVF_Default);

namespace PCSPObservationContract
{
	namespace
	{
		bool IsValidAgentIndex(const int32 AgentIndex)
		{
			return AgentIndex >= 0 && AgentIndex < NumAgents;
		}

		bool IsOnGrid(const FIntPoint& Cell)
		{
			return Cell.X >= 0 && Cell.X < GridSize && Cell.Y >= 0 && Cell.Y < GridSize;
		}

		/** Python divides in double precision and then stores float32; do the same. */
		float Ratio(const double Numerator, const double Denominator)
		{
			return static_cast<float>(Numerator / Denominator);
		}

		bool ReadCell(const TArray<TSharedPtr<FJsonValue>>& Values, FIntPoint& OutCell)
		{
			if (Values.Num() != 2) { return false; }
			OutCell = FIntPoint(static_cast<int32>(Values[0]->AsNumber()),
				static_cast<int32>(Values[1]->AsNumber()));
			return true;
		}
	}

	int32 NearestObjectIndex(const FReferenceScene& Scene, const int32 AgentIndex)
	{
		if (!IsValidAgentIndex(AgentIndex)) { return INDEX_NONE; }
		const FIntPoint Cell = Scene.Agents[AgentIndex].Cell;
		int32 BestIndex = 0;
		int32 BestDistance = TNumericLimits<int32>::Max();
		for (int32 Index = 0; Index < NumObjects; ++Index)
		{
			const int32 Distance = FMath::Abs(Scene.Objects[Index].X - Cell.X)
				+ FMath::Abs(Scene.Objects[Index].Y - Cell.Y);
			// Strict comparison keeps the earliest object on a tie, as numpy.argmin does.
			if (Distance < BestDistance)
			{
				BestDistance = Distance;
				BestIndex = Index;
			}
		}
		return BestIndex;
	}

	int32 NearbyCount(const FReferenceScene& Scene, const int32 AgentIndex)
	{
		if (!IsValidAgentIndex(AgentIndex)) { return 0; }
		const FIntPoint Cell = Scene.Agents[AgentIndex].Cell;
		int32 Count = 0;
		for (int32 Other = 0; Other < NumAgents; ++Other)
		{
			if (Other == AgentIndex) { continue; }
			const FIntPoint Delta = Scene.Agents[Other].Cell - Cell;
			if (FMath::Max(FMath::Abs(Delta.X), FMath::Abs(Delta.Y)) <= 1) { ++Count; }
		}
		return Count;
	}

	bool IsRawActionSocial(const int32 RawAction)
	{
		// socialize_initiate, socialize_respond, rest_with_others. nap (5) is not
		// social even though V3ToUE folds it into RestWithOthers.
		return RawAction == 6 || RawAction == 7 || RawAction == 14;
	}

	bool BuildReferenceObservation(const FReferenceScene& Scene, const int32 AgentIndex,
		TArray<float>& OutObservation)
	{
		OutObservation.Reset();
		if (!IsValidAgentIndex(AgentIndex)) { return false; }
		if (Scene.HourOfDay < 0 || Scene.HourOfDay > LastHourOfDay) { return false; }
		for (const FReferenceAgent& Agent : Scene.Agents)
		{
			if (!IsOnGrid(Agent.Cell)) { return false; }
			if (Agent.LastRawAction < 0 || Agent.LastRawAction >= NumRawActions) { return false; }
			if (Agent.RepeatCount < 0 || Agent.RepeatCount > MaxRepeat) { return false; }
			if (Agent.NoveltySteps < 0 || Agent.NoveltySteps > MaxNovelSteps) { return false; }
			for (const float Need : Agent.Needs)
			{
				if (!FMath::IsFinite(Need) || Need < 0.f || Need > 1.f) { return false; }
			}
		}

		const FReferenceAgent& Self = Scene.Agents[AgentIndex];
		const double Scale = static_cast<double>(GridSize - 1);
		OutObservation.Reserve(ObsDim);

		// [0:3] grid position and hour.
		OutObservation.Add(Ratio(Self.Cell.X, Scale));
		OutObservation.Add(Ratio(Self.Cell.Y, Scale));
		OutObservation.Add(Ratio(Scene.HourOfDay, static_cast<double>(LastHourOfDay)));

		// [3:11] needs.
		for (const float Need : Self.Needs) { OutObservation.Add(Need); }

		// [11:19] one-hot of the Manhattan-nearest object (never all-zero).
		const int32 Nearest = NearestObjectIndex(Scene, AgentIndex);
		for (int32 Index = 0; Index < NumObjects; ++Index)
		{
			OutObservation.Add(Index == Nearest ? 1.f : 0.f);
		}

		// [19:24] nearby share, two flags on the agent's own previous RAW action,
		// then the two separately capped repeat counters.
		OutObservation.Add(Ratio(NearbyCount(Scene, AgentIndex), static_cast<double>(NumAgents)));
		OutObservation.Add(IsRawActionSocial(Self.LastRawAction) ? 1.f : 0.f);
		OutObservation.Add(Self.LastRawAction == 7 ? 1.f : 0.f);
		OutObservation.Add(Ratio(Self.RepeatCount, static_cast<double>(MaxRepeat)));
		OutObservation.Add(Ratio(Self.NoveltySteps, static_cast<double>(MaxNovelSteps)));

		// [24:33] the other three agents in FIXED index order, absolute coordinates,
		// previous raw action / 19.
		for (int32 Other = 0; Other < NumAgents; ++Other)
		{
			if (Other == AgentIndex) { continue; }
			const FReferenceAgent& Agent = Scene.Agents[Other];
			OutObservation.Add(Ratio(Agent.Cell.X, Scale));
			OutObservation.Add(Ratio(Agent.Cell.Y, Scale));
			OutObservation.Add(Ratio(Agent.LastRawAction, static_cast<double>(NumRawActions - 1)));
		}

		check(OutObservation.Num() == ObsDim);
		return true;
	}

	bool LoadReferenceScenes(const FString& InputsPath, TArray<FReferenceScene>& OutScenes,
		FString& OutError)
	{
		OutScenes.Reset();
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *InputsPath))
		{
			OutError = FString::Printf(TEXT("cannot read %s"), *InputsPath);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("%s is not valid JSON"), *InputsPath);
			return false;
		}
		if (Root->GetStringField(TEXT("schema")) != TEXT("pcsp.obs_contract.inputs/1")
			|| Root->GetStringField(TEXT("observation_version")) != TEXT("v3_base_33"))
		{
			OutError = TEXT("unexpected schema or observation_version");
			return false;
		}
		if (Root->GetIntegerField(TEXT("grid_size")) != GridSize
			|| Root->GetIntegerField(TEXT("n_agents")) != NumAgents
			|| Root->GetIntegerField(TEXT("n_actions")) != NumRawActions
			|| Root->GetIntegerField(TEXT("obs_dim")) != ObsDim
			|| Root->GetIntegerField(TEXT("max_repeat")) != MaxRepeat
			|| Root->GetIntegerField(TEXT("max_novel_steps")) != MaxNovelSteps)
		{
			OutError = TEXT("fixture constants differ from PCSPObservationContract constants");
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>& Objects = Root->GetArrayField(TEXT("world_objects"));
		if (Objects.Num() != NumObjects)
		{
			OutError = TEXT("world_objects must have 8 entries");
			return false;
		}
		FIntPoint ObjectCells[NumObjects];
		for (int32 Index = 0; Index < NumObjects; ++Index)
		{
			const TSharedPtr<FJsonObject> Object = Objects[Index]->AsObject();
			ObjectCells[Index] = FIntPoint(Object->GetIntegerField(TEXT("x")),
				Object->GetIntegerField(TEXT("y")));
		}

		for (const TSharedPtr<FJsonValue>& SceneValue : Root->GetArrayField(TEXT("scenes")))
		{
			const TSharedPtr<FJsonObject> SceneObject = SceneValue->AsObject();
			FReferenceScene& Scene = OutScenes.AddDefaulted_GetRef();
			Scene.Name = SceneObject->GetStringField(TEXT("name"));
			Scene.HourOfDay = SceneObject->GetIntegerField(TEXT("time_of_day"));
			for (int32 Index = 0; Index < NumObjects; ++Index) { Scene.Objects[Index] = ObjectCells[Index]; }

			const TArray<TSharedPtr<FJsonValue>>& Agents = SceneObject->GetArrayField(TEXT("agents"));
			if (Agents.Num() != NumAgents)
			{
				OutError = FString::Printf(TEXT("scene %s does not have 4 agents"), *Scene.Name);
				return false;
			}
			for (int32 Index = 0; Index < NumAgents; ++Index)
			{
				const TSharedPtr<FJsonObject> AgentObject = Agents[Index]->AsObject();
				FReferenceAgent& Agent = Scene.Agents[Index];
				const TArray<TSharedPtr<FJsonValue>>& Needs = AgentObject->GetArrayField(TEXT("needs"));
				if (!ReadCell(AgentObject->GetArrayField(TEXT("position")), Agent.Cell)
					|| Needs.Num() != NumNeeds)
				{
					OutError = FString::Printf(TEXT("scene %s agent %d is malformed"), *Scene.Name, Index);
					return false;
				}
				for (int32 Need = 0; Need < NumNeeds; ++Need)
				{
					Agent.Needs[Need] = static_cast<float>(Needs[Need]->AsNumber());
				}
				Agent.LastRawAction = AgentObject->GetIntegerField(TEXT("last_action"));
				Agent.RepeatCount = AgentObject->GetIntegerField(TEXT("repeat_count"));
				Agent.NoveltySteps = AgentObject->GetIntegerField(TEXT("novelty_steps"));
				Agent.PersonaId = AgentObject->GetIntegerField(TEXT("persona_id"));
			}
		}
		if (OutScenes.IsEmpty())
		{
			OutError = TEXT("fixture has no scenes");
			return false;
		}
		return true;
	}

	EPCSPAffordanceCategory ObjectCategory(const int32 ObjectIndex)
	{
		static constexpr EPCSPAffordanceCategory Table[NumObjects] = {
			EPCSPAffordanceCategory::Rest,      // bed
			EPCSPAffordanceCategory::Eat,       // kitchen
			EPCSPAffordanceCategory::Exercise,  // gym
			EPCSPAffordanceCategory::Study,     // library
			EPCSPAffordanceCategory::Work,      // desk
			EPCSPAffordanceCategory::Leisure,   // sofa
			EPCSPAffordanceCategory::Hygiene,   // bathroom
			EPCSPAffordanceCategory::Observe,   // park
		};
		return ObjectIndex >= 0 && ObjectIndex < NumObjects ? Table[ObjectIndex]
			: EPCSPAffordanceCategory::None;
	}

	bool ShouldLogObservations()
	{
		return CVarPCSPTrajectoryLogObservations.GetValueOnAnyThread() != 0;
	}

	bool ShouldLogAlternateObservation()
	{
		return CVarPCSPTrajectoryLogObservations.GetValueOnAnyThread() == 2;
	}

	EObservationMode GetObservationMode()
	{
		return CVarPCSPObservationMode.GetValueOnAnyThread() == 1
			? EObservationMode::City : EObservationMode::Legacy;
	}

	int32 CityObjectIndex(const EPCSPAffordanceCategory Category)
	{
		for (int32 Index = 0; Index < NumObjects; ++Index)
		{
			if (ObjectCategory(Index) == Category) { return Index; }
		}
		return INDEX_NONE;
	}

	int32 CityGridCell(const double Unit)
	{
		// The comparison is false for NaN, which therefore lands in cell 0.
		if (!(Unit > 0.)) { return 0; }
		return FMath::Min(GridSize - 1, static_cast<int32>(FMath::Min(Unit, 1.) * GridSize));
	}

	int32 CityHourOfDay(const float TimeSeconds)
	{
		if (!FMath::IsFinite(TimeSeconds) || TimeSeconds <= 0.f) { return 0; }
		const double DayFraction = FMath::Fmod(static_cast<double>(TimeSeconds),
			static_cast<double>(LegacyDaySeconds)) / static_cast<double>(LegacyDaySeconds);
		return FMath::Clamp(static_cast<int32>(DayFraction * (LastHourOfDay + 1)), 0, LastHourOfDay);
	}

	double CityChebyshevDistance(const FVector2D& A, const FVector2D& B)
	{
		return FMath::Max(FMath::Abs(A.X - B.X), FMath::Abs(A.Y - B.Y));
	}

	int32 CityRawAction(const int32 RawActionIndex)
	{
		return RawActionIndex >= 0 && RawActionIndex < NumRawActions ? RawActionIndex : 0;
	}

	int32 NearestCityObject(const FVector2D& Location, const TConstArrayView<FCityZone> Zones)
	{
		int32 BestObject = INDEX_NONE;
		double BestDistance = TNumericLimits<double>::Max();
		for (const FCityZone& Zone : Zones)
		{
			const int32 Object = CityObjectIndex(Zone.Category);
			if (Object == INDEX_NONE) { continue; }
			const double Distance = FMath::Abs(Zone.Location.X - Location.X)
				+ FMath::Abs(Zone.Location.Y - Location.Y);
			if (Distance < BestDistance || (Distance == BestDistance && Object < BestObject))
			{
				BestDistance = Distance;
				BestObject = Object;
			}
		}
		return BestObject;
	}

	void FCityFrame::BuildFromZones(const TConstArrayView<FCityZone> Zones)
	{
		FBox2D Bounds(ForceInit);
		for (const FCityZone& Zone : Zones) { Bounds += Zone.Location; }
		if (!Bounds.bIsValid) { return; }
		const FVector2D Size = Bounds.GetSize();
		Origin = Bounds.Min;
		Extent = FVector2D(Size.X > 1. ? Size.X : 2. * FallbackHalfSize,
			Size.Y > 1. ? Size.Y : 2. * FallbackHalfSize);
		if (Size.X <= 1.) { Origin.X = Bounds.Min.X - FallbackHalfSize; }
		if (Size.Y <= 1.) { Origin.Y = Bounds.Min.Y - FallbackHalfSize; }
	}

	FVector2D FCityFrame::ToUnit(const FVector2D& Location) const
	{
		return FVector2D(FMath::Clamp((Location.X - Origin.X) / Extent.X, 0., 1.),
			FMath::Clamp((Location.Y - Origin.Y) / Extent.Y, 0., 1.));
	}

	void BuildCityObservation(const FCityInputs& Inputs, TArray<float>& OutObservation)
	{
		OutObservation.Reset();
		OutObservation.Reserve(ObsDim);
		const double Scale = static_cast<double>(GridSize - 1);
		const FIntPoint SelfCell(CityGridCell(Inputs.UnitPosition.X), CityGridCell(Inputs.UnitPosition.Y));

		// [0:3]
		OutObservation.Add(Ratio(SelfCell.X, Scale));
		OutObservation.Add(Ratio(SelfCell.Y, Scale));
		OutObservation.Add(Ratio(CityHourOfDay(Inputs.TimeSeconds), static_cast<double>(LastHourOfDay)));

		// [3:11] a NaN need is written as 0, the depleted end.
		for (const float Need : Inputs.Needs)
		{
			OutObservation.Add(Need > 0.f ? FMath::Min(Need, 1.f) : 0.f);
		}

		// [11:19]
		for (int32 Index = 0; Index < NumObjects; ++Index)
		{
			OutObservation.Add(Index == Inputs.NearestObject ? 1.f : 0.f);
		}

		// [19:24]
		FIntPoint NeighborCells[CityNeighborCount];
		int32 NeighborActions[CityNeighborCount];
		int32 Nearby = 0;
		for (int32 Index = 0; Index < CityNeighborCount; ++Index)
		{
			NeighborCells[Index] = FIntPoint::ZeroValue;
			NeighborActions[Index] = 0;
			if (!Inputs.Neighbors.IsValidIndex(Index)) { continue; }
			const FCityNeighbor& Neighbor = Inputs.Neighbors[Index];
			NeighborCells[Index] = FIntPoint(CityGridCell(Neighbor.UnitPosition.X),
				CityGridCell(Neighbor.UnitPosition.Y));
			NeighborActions[Index] = CityRawAction(Neighbor.LastRawAction);
			// v3: within one cell (Chebyshev). Here one cell is CityNearbyRadius of
			// world distance; the comparison is false for NaN, which counts as far.
			if (Neighbor.ChebyshevDistance <= CityNearbyRadius) { ++Nearby; }
		}
		const int32 LastRawAction = CityRawAction(Inputs.LastRawAction);
		const int32 Run = FMath::Max(0, Inputs.RawRepeatRun);
		OutObservation.Add(Ratio(Nearby, static_cast<double>(NumAgents)));
		OutObservation.Add(IsRawActionSocial(LastRawAction) ? 1.f : 0.f);
		OutObservation.Add(LastRawAction == 7 ? 1.f : 0.f);
		OutObservation.Add(Ratio(FMath::Min(Run, MaxRepeat), static_cast<double>(MaxRepeat)));
		OutObservation.Add(Ratio(FMath::Min(Run, MaxNovelSteps), static_cast<double>(MaxNovelSteps)));

		// [24:33]
		for (int32 Index = 0; Index < CityNeighborCount; ++Index)
		{
			OutObservation.Add(Ratio(NeighborCells[Index].X, Scale));
			OutObservation.Add(Ratio(NeighborCells[Index].Y, Scale));
			OutObservation.Add(Ratio(NeighborActions[Index], static_cast<double>(NumRawActions - 1)));
		}
		check(OutObservation.Num() == ObsDim);
	}

	void AppendObservationLogFields(FString& Out, const TConstArrayView<float> Observation,
		const TCHAR* ObsMode, const bool bAlternate)
	{
		Out += bAlternate ? TEXT("\"obs_alt_mode\":\"") : TEXT("\"obs_mode\":\"");
		Out += ObsMode;
		Out += bAlternate ? TEXT("\",\"obs_alt\":[") : TEXT("\",\"obs\":[");
		for (int32 Index = 0; Index < Observation.Num(); ++Index)
		{
			if (Index > 0) { Out += TEXT(","); }
			if (FMath::IsFinite(Observation[Index]))
			{
				Out += FString::Printf(TEXT("%.9g"), Observation[Index]);
			}
			else
			{
				Out += TEXT("null");
			}
		}
		Out += TEXT("]");
	}

	int32 LegacyCategorySlot(const EPCSPAffordanceCategory Category)
	{
		// 11 UE categories -> 8 slots: Eat..Social keep their enum order, and
		// Leisure/Shop/Observe/Idle share the last slot. Slot 11 therefore means
		// Eat here, while the trained policy reads slot 11 as "nearest is bed".
		const int32 CategoryIndex = static_cast<int32>(Category);
		if (CategoryIndex >= 0 && CategoryIndex <= 6) { return 11 + CategoryIndex; }
		if (CategoryIndex >= 7 && CategoryIndex <= 10) { return 18; }
		return INDEX_NONE;
	}

	void BuildLegacyMassObservation(const FLegacyMassInputs& Inputs, TArray<float>& OutObservation)
	{
		OutObservation.Init(0.f, ObsDim);
		OutObservation[0] = Inputs.UnitPosition.X;
		OutObservation[1] = Inputs.UnitPosition.Y;
		OutObservation[2] = FMath::Fmod(Inputs.Now, LegacyDaySeconds) / LegacyDaySeconds;
		for (int32 Index = 0; Index < NumNeeds; ++Index) { OutObservation[3 + Index] = Inputs.Needs[Index]; }

		const int32 CategorySlot = LegacyCategorySlot(Inputs.IntentCategory);
		if (CategorySlot != INDEX_NONE) { OutObservation[CategorySlot] = 1.f; }

		// [19:22] social context, per `mini_inzoi_v3.py:96-104`: the nearby share of
		// the population, then two binary flags about the agent's OWN last action.
		// This slot used to carry `Population/1024` (a constant 1.0 at the default
		// crowd size) and a hardcoded 0.5, so it was both non-local and outside the
		// training support. Normalising the local count by the live population
		// reproduces the training ratio at any crowd size; v3 tops out at 3 of 4
		// neighbours, so clamp there rather than let a dense plaza exceed it.
		OutObservation[19] = Inputs.Population > 0
			? FMath::Clamp(static_cast<float>(Inputs.NearbyCount) / Inputs.Population, 0.f, 0.75f)
			: 0.f;
		// v3 indices 6, 7 and 14 — socialize_initiate, socialize_respond,
		// rest_with_others. The caller passes the previous decision, because the
		// observation is always built before CompleteDecision overwrites Intent.
		// Known gap: IntentAction is the UE action, so raw nap (5) also reads as
		// RestWithOthers here. The contract test records that difference.
		OutObservation[20] = (Inputs.IntentAction == EPCSPActionType::SocializeInitiate
			|| Inputs.IntentAction == EPCSPActionType::SocializeRespond
			|| Inputs.IntentAction == EPCSPActionType::RestWithOthers) ? 1.f : 0.f;
		OutObservation[21] = Inputs.IntentAction == EPCSPActionType::SocializeRespond ? 1.f : 0.f;

		// [22:24] routine — repeat_count / MAX_REPEAT and novelty_steps /
		// MAX_NOVEL_STEPS. Both reset together in v3, so one run length drives both.
		// The previous sin/cos pair fed the model negative values, which the
		// training distribution never contains.
		const float RepeatRun = static_cast<float>(Inputs.RepeatRun);
		OutObservation[22] = FMath::Min<float>(RepeatRun, static_cast<float>(MaxRepeat))
			/ static_cast<float>(MaxRepeat);
		OutObservation[23] = FMath::Min<float>(RepeatRun, static_cast<float>(MaxNovelSteps))
			/ static_cast<float>(MaxNovelSteps);
		// [24:33] other agents: left at zero by this path.
	}

	void BuildLegacyActorObservation(const FLegacyActorInputs& Inputs, TArray<float>& OutObservation)
	{
		OutObservation.Reset();
		OutObservation.Reserve(ObsDim);

		// [0:2] position — normalized to [-1,1] then mapped to [0,1]
		if (Inputs.bHasOwner)
		{
			// Kept in double until the final store, exactly as the component did.
			OutObservation.Add(static_cast<float>(FMath::Clamp(
				(Inputs.Location.X / LegacyActorWorldHalfSize + 1.f) * 0.5f, 0.f, 1.f)));
			OutObservation.Add(static_cast<float>(FMath::Clamp(
				(Inputs.Location.Y / LegacyActorWorldHalfSize + 1.f) * 0.5f, 0.f, 1.f)));
		}
		else
		{
			OutObservation.Add(0.5f);
			OutObservation.Add(0.5f);
		}

		// [2] time — fraction of synthetic day
		OutObservation.Add(Inputs.bHasWorld
			? FMath::Fmod(Inputs.TimeSeconds, LegacyDaySeconds) / LegacyDaySeconds : 0.f);

		// [3:11] needs (8)
		for (int32 Index = 0; Index < NumNeeds; ++Index)
		{
			OutObservation.Add(Inputs.bHasNeeds ? Inputs.Needs[Index] : 1.f);
		}

		// [11:19] one-hot of the zone the agent currently stands in, or all-zero.
		{
			float ZoneHot[NumObjects] = {};
			const int32 CategorySlot = LegacyCategorySlot(Inputs.ZoneCategory);
			if (CategorySlot != INDEX_NONE) { ZoneHot[CategorySlot - 11] = 1.f; }
			for (const float Value : ZoneHot) { OutObservation.Add(Value); }
		}

		// [19:22] social (3): nearby_count_norm, mean_affinity, recency
		if (Inputs.bHasSocial)
		{
			OutObservation.Add(FMath::Clamp(Inputs.SocialNearbyCount / 10.f, 0.f, 1.f));
			OutObservation.Add(Inputs.MeanAffinity);
			OutObservation.Add(Inputs.RecentInteractionRecency);
		}
		else
		{
			OutObservation.Add(0.f);
			OutObservation.Add(0.f);
			OutObservation.Add(0.f);
		}

		// [22:24] routine — sin/cos of a slower behavioural cycle (3x the day)
		if (Inputs.bHasWorld)
		{
			const float CycleLen = LegacyDaySeconds * 3.f;
			const float Phase2PI = (FMath::Fmod(Inputs.TimeSeconds, CycleLen) / CycleLen) * 2.f * PI;
			OutObservation.Add(FMath::Sin(Phase2PI));
			OutObservation.Add(FMath::Cos(Phase2PI));
		}
		else
		{
			OutObservation.Add(0.f);
			OutObservation.Add(0.f);
		}

		// [24:33] 3 nearest neighbours × (rel_x, rel_y, action placeholder 0)
		constexpr int32 MaxNeighbors = 3;
		for (int32 Index = 0; Index < MaxNeighbors; ++Index)
		{
			if (Inputs.bHasOwner && Inputs.NeighborLocations.IsValidIndex(Index))
			{
				const FVector RelXY = Inputs.NeighborLocations[Index] - Inputs.Location;
				OutObservation.Add(static_cast<float>(
					FMath::Clamp(RelXY.X / LegacyActorWorldHalfSize, -1.f, 1.f)));
				OutObservation.Add(static_cast<float>(
					FMath::Clamp(RelXY.Y / LegacyActorWorldHalfSize, -1.f, 1.f)));
				OutObservation.Add(0.f);
			}
			else
			{
				OutObservation.Add(0.f);
				OutObservation.Add(0.f);
				OutObservation.Add(0.f);
			}
		}

		OutObservation.SetNum(ObsDim);
	}
}
