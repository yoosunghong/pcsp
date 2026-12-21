#include "Misc/AutomationTest.h"
#include "Inference/PCSPObservationContract.h"
#include "Inference/PCSPPolicySubsystem.h"
#include "Mass/PCSPMassFragments.h"
#include "Components/PCSPTrajectoryLogComponent.h"
#include "Dom/JsonObject.h"
#include "HAL/IConsoleManager.h"
#include "Math/RandomStream.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Candidate city encoder `v3_city_2` (pcsp.ObservationMode 1).
 *
 * Two properties are pinned here:
 *   1. On a real v3 scene it writes exactly what the v3 reference encoder writes.
 *   2. Whatever the city hands it, every slot holds a value v3 training can
 *      produce for that slot.
 * Neither says anything about behaviour in the city.
 */
namespace PCSPCityObservationTest
{
	using namespace PCSPObservationContract;

	uint32 Bits(const float Value)
	{
		uint32 Out = 0;
		FMemory::Memcpy(&Out, &Value, sizeof(uint32));
		return Out;
	}

	/**
	 * A v3 scene handed to the city encoder the way the runtime would: cell centres,
	 * mid-hour, zones for objects. Slot 19 reads world distances, so the scene is
	 * laid out with one v3 cell = CityNearbyRadius, the mapping the encoder assumes.
	 */
	FCityInputs FromReferenceScene(const FReferenceScene& Scene, const int32 AgentIndex)
	{
		const auto CellCentre = [](const FIntPoint& Cell)
		{
			return FVector2D((Cell.X + 0.5) / GridSize, (Cell.Y + 0.5) / GridSize);
		};
		const FReferenceAgent& Self = Scene.Agents[AgentIndex];
		TArray<FCityZone> Zones;
		for (int32 Object = 0; Object < NumObjects; ++Object)
		{
			Zones.Add({ObjectCategory(Object), FVector2D(Scene.Objects[Object])});
		}
		// Categories without a v3 object, placed on top of the agent: must be ignored.
		Zones.Add({EPCSPAffordanceCategory::Social, FVector2D(Self.Cell)});
		Zones.Add({EPCSPAffordanceCategory::Shop, FVector2D(Self.Cell)});
		Zones.Add({EPCSPAffordanceCategory::Idle, FVector2D(Self.Cell)});

		FCityInputs Inputs;
		Inputs.UnitPosition = CellCentre(Self.Cell);
		Inputs.TimeSeconds = static_cast<float>((Scene.HourOfDay + 0.5) / 24.0 * LegacyDaySeconds);
		for (int32 Need = 0; Need < NumNeeds; ++Need) { Inputs.Needs[Need] = Self.Needs[Need]; }
		Inputs.NearestObject = NearestCityObject(FVector2D(Self.Cell), Zones);
		Inputs.LastRawAction = Self.LastRawAction;
		Inputs.RawRepeatRun = Self.NoveltySteps;
		for (int32 Other = 0; Other < NumAgents; ++Other)
		{
			if (Other == AgentIndex) { continue; }
			const FIntPoint Delta = Scene.Agents[Other].Cell - Self.Cell;
			Inputs.Neighbors.Add({CellCentre(Scene.Agents[Other].Cell), Scene.Agents[Other].LastRawAction,
				FMath::Max(FMath::Abs(Delta.X), FMath::Abs(Delta.Y)) * CityNearbyRadius});
		}
		return Inputs;
	}

	/** True when Value is exactly float(k / Denominator) for an integer k in [0, MaxK]. */
	bool IsOnSupport(const float Value, const int32 Denominator, const int32 MaxK)
	{
		if (!FMath::IsFinite(Value)) { return false; }
		const int32 K = FMath::RoundToInt(Value * Denominator);
		return K >= 0 && K <= MaxK
			&& Bits(Value) == Bits(static_cast<float>(static_cast<double>(K) / Denominator));
	}

	/** Empty when every slot is inside the v3 training support, else the first offending slot. */
	FString SupportViolation(const TArray<float>& Obs)
	{
		if (Obs.Num() != ObsDim) { return TEXT("wrong length"); }
		const auto Bad = [&Obs](const int32 Slot)
		{
			return FString::Printf(TEXT("slot %d = %.9g"), Slot, Obs[Slot]);
		};
		if (!IsOnSupport(Obs[0], 5, 5)) { return Bad(0); }
		if (!IsOnSupport(Obs[1], 5, 5)) { return Bad(1); }
		if (!IsOnSupport(Obs[2], 23, 23)) { return Bad(2); }
		for (int32 Slot = 3; Slot < 11; ++Slot)
		{
			if (!(Obs[Slot] >= 0.f && Obs[Slot] <= 1.f)) { return Bad(Slot); }
		}
		int32 Hot = 0;
		for (int32 Slot = 11; Slot < 19; ++Slot)
		{
			if (Obs[Slot] != 0.f && Obs[Slot] != 1.f) { return Bad(Slot); }
			Hot += Obs[Slot] == 1.f ? 1 : 0;
		}
		if (Hot > 1) { return TEXT("more than one object slot set"); }
		if (!IsOnSupport(Obs[19], 4, 3)) { return Bad(19); }
		if (Obs[20] != 0.f && Obs[20] != 1.f) { return Bad(20); }
		if (Obs[21] != 0.f && Obs[21] != 1.f) { return Bad(21); }
		if (Obs[21] == 1.f && Obs[20] != 1.f) { return TEXT("slot 21 set without slot 20"); }
		if (!IsOnSupport(Obs[22], 6, 6)) { return Bad(22); }
		if (!IsOnSupport(Obs[23], 20, 20)) { return Bad(23); }
		// v3 raises both counters together, so slot 22 is slot 23's run capped at 6.
		if (FMath::RoundToInt(Obs[22] * 6) != FMath::Min(6, FMath::RoundToInt(Obs[23] * 20)))
		{
			return TEXT("slots 22 and 23 disagree");
		}
		for (int32 Neighbor = 0; Neighbor < CityNeighborCount; ++Neighbor)
		{
			const int32 Base = 24 + Neighbor * 3;
			if (!IsOnSupport(Obs[Base], 5, 5)) { return Bad(Base); }
			if (!IsOnSupport(Obs[Base + 1], 5, 5)) { return Bad(Base + 1); }
			if (!IsOnSupport(Obs[Base + 2], 19, 19)) { return Bad(Base + 2); }
		}
		return FString();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPCSPCityModeMatchesReferenceTest,
	"PCSP.ObservationContract.CityModeMatchesReferenceOnV3Scenes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPCSPCityModeMatchesReferenceTest::RunTest(const FString& Parameters)
{
	using namespace PCSPCityObservationTest;

	const FString InputsPath = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(),
		TEXT("../../research/data/obs_contract/v3_base_scenes.inputs.json")));
	TArray<FReferenceScene> Scenes;
	FString Error;
	if (!TestTrue(FString::Printf(TEXT("Fixture loads (%s)"), *Error),
		LoadReferenceScenes(InputsPath, Scenes, Error)))
	{
		return false;
	}

	int32 Rows = 0;
	int32 DifferingRows = 0;
	int32 DifferingSlots[ObsDim] = {};
	for (const FReferenceScene& Scene : Scenes)
	{
		for (int32 AgentIndex = 0; AgentIndex < NumAgents; ++AgentIndex)
		{
			TArray<float> Reference;
			TArray<float> City;
			if (!BuildReferenceObservation(Scene, AgentIndex, Reference))
			{
				AddError(FString::Printf(TEXT("%s agent %d: reference encoder refused the scene"),
					*Scene.Name, AgentIndex));
				continue;
			}
			BuildCityObservation(FromReferenceScene(Scene, AgentIndex), City);
			++Rows;
			bool bRowDiffers = City.Num() != ObsDim;
			for (int32 Slot = 0; Slot < ObsDim && Slot < City.Num(); ++Slot)
			{
				if (Bits(City[Slot]) != Bits(Reference[Slot]))
				{
					++DifferingSlots[Slot];
					bRowDiffers = true;
				}
			}
			DifferingRows += bRowDiffers ? 1 : 0;
			const FString Violation = SupportViolation(City);
			if (!Violation.IsEmpty())
			{
				AddError(FString::Printf(TEXT("%s agent %d: %s"), *Scene.Name, AgentIndex, *Violation));
			}
		}
	}
	for (int32 Slot = 0; Slot < ObsDim; ++Slot)
	{
		if (DifferingSlots[Slot] > 0)
		{
			AddError(FString::Printf(TEXT("slot %d differs from the v3 reference in %d rows"),
				Slot, DifferingSlots[Slot]));
		}
	}
	TestEqual(TEXT("All 76 fixture rows were compared"), Rows, 76);
	TestEqual(TEXT("Rows where the city encoder differs from the v3 reference by any bit"), DifferingRows, 0);
	AddInfo(FString::Printf(TEXT("%s vs v3 reference: %d rows, %d differing"), CityObsMode, Rows, DifferingRows));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPCSPCityModeSupportTest,
	"PCSP.ObservationContract.CityModeStaysOnV3Support",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPCSPCityModeSupportTest::RunTest(const FString& Parameters)
{
	using namespace PCSPCityObservationTest;
	const float NaN = std::numeric_limits<float>::quiet_NaN();
	const float Inf = std::numeric_limits<float>::infinity();

	// Quantisers.
	TestEqual(TEXT("unit 0 -> cell 0"), CityGridCell(0.), 0);
	TestEqual(TEXT("unit 1 -> cell 5"), CityGridCell(1.), 5);
	TestEqual(TEXT("unit just under 1/6 -> cell 0"), CityGridCell(0.1666), 0);
	TestEqual(TEXT("unit 1/6 and a bit -> cell 1"), CityGridCell(0.1667), 1);
	TestEqual(TEXT("unit below 0 clamps"), CityGridCell(-3.), 0);
	TestEqual(TEXT("unit above 1 clamps"), CityGridCell(42.), 5);
	TestEqual(TEXT("NaN unit -> cell 0"), CityGridCell(std::numeric_limits<double>::quiet_NaN()), 0);
	TestEqual(TEXT("t 0 -> hour 0"), CityHourOfDay(0.f), 0);
	TestEqual(TEXT("t 599.9 -> hour 23"), CityHourOfDay(599.9f), 23);
	TestEqual(TEXT("t 600 wraps to hour 0"), CityHourOfDay(600.f), 0);
	TestEqual(TEXT("t 325 -> hour 13"), CityHourOfDay(325.f), 13);
	TestEqual(TEXT("negative t -> hour 0"), CityHourOfDay(-5.f), 0);
	TestEqual(TEXT("NaN t -> hour 0"), CityHourOfDay(NaN), 0);
	TestEqual(TEXT("no raw action -> 0"), CityRawAction(INDEX_NONE), 0);
	TestEqual(TEXT("raw 20 is outside the model -> 0"), CityRawAction(20), 0);
	TestEqual(TEXT("raw 19 kept"), CityRawAction(19), 19);

	// Category table: the eight mapped categories invert ObjectCategory; the rest have no object.
	for (int32 Object = 0; Object < NumObjects; ++Object)
	{
		TestEqual(FString::Printf(TEXT("object %d round-trips"), Object),
			CityObjectIndex(ObjectCategory(Object)), Object);
	}
	for (const EPCSPAffordanceCategory Unmapped : {EPCSPAffordanceCategory::Social,
		EPCSPAffordanceCategory::Shop, EPCSPAffordanceCategory::Idle, EPCSPAffordanceCategory::None})
	{
		TestEqual(TEXT("unmapped category has no object"), CityObjectIndex(Unmapped), INDEX_NONE);
	}

	// Nearest zone: Manhattan, unmapped ignored, lower object index on a tie.
	{
		const FCityZone OnlyUnmapped[] = {{EPCSPAffordanceCategory::Social, FVector2D(0., 0.)}};
		TestEqual(TEXT("no mapped zone -> none"), NearestCityObject(FVector2D::ZeroVector, OnlyUnmapped),
			INDEX_NONE);
		const FCityZone Zones[] = {
			{EPCSPAffordanceCategory::Shop, FVector2D(1., 0.)},        // nearest, but unmapped
			{EPCSPAffordanceCategory::Observe, FVector2D(100., 0.)},   // park (7), Manhattan 100
			{EPCSPAffordanceCategory::Eat, FVector2D(60., 40.)},       // kitchen (1), Manhattan 100, Euclid 72
			{EPCSPAffordanceCategory::Work, FVector2D(70., 70.)},      // desk (4), Manhattan 140, Euclid 99
		};
		TestEqual(TEXT("tie goes to the lower object index"), NearestCityObject(FVector2D::ZeroVector, Zones), 1);
		const FCityZone Manhattan[] = {
			{EPCSPAffordanceCategory::Work, FVector2D(70., 70.)},      // Euclid 99, Manhattan 140
			{EPCSPAffordanceCategory::Observe, FVector2D(120., 0.)},   // Euclid 120, Manhattan 120
		};
		TestEqual(TEXT("distance is Manhattan, not Euclidean"),
			NearestCityObject(FVector2D::ZeroVector, Manhattan), 7);
	}

	// District frame.
	{
		const FCityZone Zones[] = {{EPCSPAffordanceCategory::Eat, FVector2D(16000., -2000.)},
			{EPCSPAffordanceCategory::Rest, FVector2D(74000., 55000.)}};
		FCityFrame Frame;
		Frame.BuildFromZones(Zones);
		TestTrue(TEXT("frame min corner -> (0,0)"), Frame.ToUnit(FVector2D(16000., -2000.)).IsNearlyZero());
		TestTrue(TEXT("frame max corner -> (1,1)"),
			Frame.ToUnit(FVector2D(74000., 55000.)).Equals(FVector2D(1., 1.)));
		TestTrue(TEXT("outside the frame clamps"),
			Frame.ToUnit(FVector2D(1e7, -1e7)).Equals(FVector2D(1., 0.)));
		FCityFrame Empty;
		Empty.BuildFromZones(TConstArrayView<FCityZone>());
		TestTrue(TEXT("no zones keeps the +-3000 frame"),
			Empty.ToUnit(FVector2D(0., 0.)).Equals(FVector2D(0.5, 0.5)));
	}

	// Fewer than three neighbours, no raw action anywhere, no mapped zone.
	{
		FCityInputs Inputs;
		Inputs.UnitPosition = FVector2D(0.99, 0.99);
		Inputs.Neighbors.Add({FVector2D(0.99, 0.99), 14, 120.});
		TArray<float> Obs;
		BuildCityObservation(Inputs, Obs);
		TestEqual(TEXT("sparse scene stays on support"), SupportViolation(Obs), FString());
		float ObjectSum = 0.f;
		for (int32 Slot = 11; Slot < 19; ++Slot) { ObjectSum += Obs[Slot]; }
		TestEqual(TEXT("no mapped zone leaves the object slots at zero"), ObjectSum, 0.f);
		TestEqual(TEXT("one neighbour within the radius -> 1/4"), Obs[19], 0.25f);
		TestEqual(TEXT("own previous action missing -> not social"), Obs[20], 0.f);
		TestEqual(TEXT("present neighbour's raw action"), Obs[26], static_cast<float>(14.0 / 19.0));
		for (int32 Slot = 27; Slot < 33; ++Slot)
		{
			TestEqual(FString::Printf(TEXT("missing neighbour slot %d is zero"), Slot), Obs[Slot], 0.f);
		}
	}

	// Slot 19: world distance, not the cell. The v3_city_1 rule counted all of these.
	{
		TestEqual(TEXT("Chebyshev distance"), CityChebyshevDistance(FVector2D(0., 0.), FVector2D(-300., 700.)), 700.);
		FCityInputs Inputs;
		Inputs.UnitPosition = FVector2D(0.5, 0.5);
		Inputs.Neighbors.Add({FVector2D(0.5, 0.5), 0, CityNearbyRadius});         // on the edge: near
		Inputs.Neighbors.Add({FVector2D(0.5, 0.5), 0, CityNearbyRadius + 1.});    // same cell, outside the radius
		Inputs.Neighbors.Add({FVector2D(0.5, 0.5), 0});                           // distance unset: far
		TArray<float> Obs;
		BuildCityObservation(Inputs, Obs);
		TestEqual(TEXT("only the neighbour within the radius counts"), Obs[19], 0.25f);
		Inputs.Neighbors[1].ChebyshevDistance = std::numeric_limits<double>::quiet_NaN();
		BuildCityObservation(Inputs, Obs);
		TestEqual(TEXT("NaN distance is far"), Obs[19], 0.25f);
		for (FCityNeighbor& Neighbor : Inputs.Neighbors) { Neighbor.ChebyshevDistance = 0.; }
		BuildCityObservation(Inputs, Obs);
		TestEqual(TEXT("three near neighbours -> 3/4"), Obs[19], 0.75f);
	}

	// Random city states, including out-of-range and non-finite inputs.
	FRandomStream Random(20261220);
	const float Odd[] = {NaN, Inf, -Inf, -1.f, 0.f, 1.f, 2.f, -0.f, 1e30f};
	const auto Coordinate = [&Random, &Odd]() -> double
	{
		return Random.FRand() < 0.05f ? Odd[Random.RandRange(0, UE_ARRAY_COUNT(Odd) - 1)]
			: Random.FRandRange(-0.2f, 1.2f);
	};
	int32 Violations = 0;
	bool bSlotMoved[ObsDim] = {};
	TArray<float> First;
	constexpr int32 Cases = 200000;
	for (int32 Case = 0; Case < Cases; ++Case)
	{
		FCityInputs Inputs;
		Inputs.UnitPosition = FVector2D(Coordinate(), Coordinate());
		Inputs.TimeSeconds = Random.FRand() < 0.05f ? Odd[Random.RandRange(0, UE_ARRAY_COUNT(Odd) - 1)]
			: Random.FRandRange(0.f, 5000.f);
		for (float& Need : Inputs.Needs)
		{
			Need = Random.FRand() < 0.05f ? Odd[Random.RandRange(0, UE_ARRAY_COUNT(Odd) - 1)]
				: Random.FRandRange(-0.1f, 1.1f);
		}
		Inputs.NearestObject = Random.RandRange(-2, NumObjects + 1);
		Inputs.LastRawAction = Random.RandRange(-2, NumRawActions + 2);
		Inputs.RawRepeatRun = Random.RandRange(-3, 40);
		const int32 NeighborCount = Random.RandRange(0, CityNeighborCount);
		for (int32 Index = 0; Index < NeighborCount; ++Index)
		{
			const double Distance = Random.FRand() < 0.05f ? Odd[Random.RandRange(0, UE_ARRAY_COUNT(Odd) - 1)]
				: Random.FRandRange(-100.f, static_cast<float>(3. * CityNearbyRadius));
			Inputs.Neighbors.Add({FVector2D(Coordinate(), Coordinate()),
				Random.RandRange(-2, NumRawActions + 2), Distance});
		}
		TArray<float> Obs;
		BuildCityObservation(Inputs, Obs);
		const FString Violation = SupportViolation(Obs);
		if (!Violation.IsEmpty())
		{
			if (++Violations <= 5) { AddError(FString::Printf(TEXT("case %d: %s"), Case, *Violation)); }
		}
		if (First.IsEmpty()) { First = Obs; }
		for (int32 Slot = 0; Slot < ObsDim && Slot < Obs.Num(); ++Slot)
		{
			bSlotMoved[Slot] |= Bits(Obs[Slot]) != Bits(First[Slot]);
		}
	}
	TestEqual(TEXT("Random city states outside the v3 support"), Violations, 0);
	for (int32 Slot = 0; Slot < ObsDim; ++Slot)
	{
		TestTrue(FString::Printf(TEXT("slot %d was exercised"), Slot), bSlotMoved[Slot]);
	}

	// Raw repeat counter kept by the Mass history: the v3 rule, on raw indices.
	{
		FPCSPMassHistoryFragment History;
		const auto Run = [&History](const int32 Raw)
		{
			History.AddDecision(Raw == INDEX_NONE ? EPCSPActionType::IdleReflect
				: UPCSPPolicySubsystem::ActionFromModelIndex(Raw), 0.f, Raw);
			return static_cast<int32>(History.RawRepeatRun);
		};
		TestEqual(TEXT("first decision 0 repeats v3's initial action 0"), Run(0), 1);
		TestEqual(TEXT("0 again"), Run(0), 2);
		TestEqual(TEXT("different raw index resets"), Run(5), 0);
		// Raw 5 (nap) and 14 (rest_with_others) fold into one UE action; raw counting keeps them apart.
		TestEqual(TEXT("raw 14 after raw 5 is not a repeat"), Run(14), 0);
		TestEqual(TEXT("raw 14 again"), Run(14), 1);
		TestEqual(TEXT("no model index counts as action 0"), Run(INDEX_NONE), 0);
		TestEqual(TEXT("action 0 after no model index"), Run(0), 1);
		for (int32 Step = 0; Step < 40; ++Step) { Run(0); }
		TestEqual(TEXT("capped at 20"), static_cast<int32>(History.RawRepeatRun), 20);
	}

	// Mode variable and names.
	TestEqual(TEXT("mode name"), FString(CityObsMode), FString(TEXT("v3_city_2")));
	if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("pcsp.ObservationMode")))
	{
		const int32 Saved = Variable->GetInt();
		TestEqual(TEXT("pcsp.ObservationMode defaults to legacy"), Saved, 0);
		Variable->Set(1, ECVF_SetByCode);
		TestTrue(TEXT("1 selects the city encoder"), GetObservationMode() == EObservationMode::City);
		Variable->Set(7, ECVF_SetByCode);
		TestTrue(TEXT("an unknown value is legacy"), GetObservationMode() == EObservationMode::Legacy);
		Variable->Set(Saved, ECVF_SetByCode);
	}
	else
	{
		AddError(TEXT("pcsp.ObservationMode is not registered"));
	}

	// Alternate vector in the log row.
	{
		const float Sent[] = {0.25f, 0.5f};
		const float Other[] = {0.75f};
		const FString Fields = UPCSPTrajectoryLogComponent::BuildDecisionExtraFields(
			TConstArrayView<float>(), false, -1.0, Sent, LegacyActorObsMode, Other, CityObsMode);
		TSharedPtr<FJsonObject> Parsed;
		const bool bParsed = FJsonSerializer::Deserialize(
			TJsonReaderFactory<>::Create(TEXT("{") + Fields + TEXT("}")), Parsed) && Parsed.IsValid();
		if (TestTrue(TEXT("Row with an alternate vector parses"), bParsed))
		{
			TestEqual(TEXT("obs_mode"), Parsed->GetStringField(TEXT("obs_mode")), FString(LegacyActorObsMode));
			TestEqual(TEXT("obs_alt_mode"), Parsed->GetStringField(TEXT("obs_alt_mode")), FString(CityObsMode));
			TestEqual(TEXT("obs length"), Parsed->GetArrayField(TEXT("obs")).Num(), 2);
			TestEqual(TEXT("obs_alt length"), Parsed->GetArrayField(TEXT("obs_alt")).Num(), 1);
		}
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(
			TEXT("pcsp.TrajectoryLogObservations")))
		{
			const int32 Saved = Variable->GetInt();
			Variable->Set(1, ECVF_SetByCode);
			TestFalse(TEXT("1 does not log the alternate vector"), ShouldLogAlternateObservation());
			Variable->Set(2, ECVF_SetByCode);
			TestTrue(TEXT("2 logs the alternate vector"),
				ShouldLogObservations() && ShouldLogAlternateObservation());
			Variable->Set(Saved, ECVF_SetByCode);
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
