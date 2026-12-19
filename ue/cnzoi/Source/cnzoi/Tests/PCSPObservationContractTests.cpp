#include "Misc/AutomationTest.h"
#include "Inference/PCSPObservationContract.h"
#include "Inference/PCSPPolicySubsystem.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

/**
 * docs/improvement §2.3 step 2: push the same 4-agent scenes through the v3
 * reference encoder and through the two encoders the runtime ships, compare
 * with the vectors produced by the real Python `_make_obs`, and dump all three
 * so `research/scripts/compare_obs_contract_ue.py` can turn the differences
 * into a per-slot table and a logits delta.
 *
 * Run headless:
 *   UnrealEditor-Cmd cnzoi.uproject -nullrhi -unattended -nosplash
 *     -ExecCmds="Automation RunTests PCSP.ObservationContract; Quit"
 */
namespace PCSPObsContractTest
{
	using namespace PCSPObservationContract;

	FString FixtureDir()
	{
		return FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::ProjectDir(), TEXT("../../research/data/obs_contract")));
	}

	FString DumpPath()
	{
		return FPaths::ConvertRelativePathToFull(
			FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PCSP/ObsContract/ue_observations.json")));
	}

	/** Expected vectors, indexed [scene][agent]. Loaded for comparison only. */
	bool LoadExpected(const FString& Path, TArray<FString>& OutNames,
		TArray<TArray<TArray<float>>>& OutVectors)
	{
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!FFileHelper::LoadFileToString(Text, *Path)
			|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			return false;
		}
		for (const TSharedPtr<FJsonValue>& SceneValue : Root->GetArrayField(TEXT("scenes")))
		{
			const TSharedPtr<FJsonObject> Scene = SceneValue->AsObject();
			OutNames.Add(Scene->GetStringField(TEXT("name")));
			TArray<TArray<float>>& Agents = OutVectors.AddDefaulted_GetRef();
			for (const TSharedPtr<FJsonValue>& AgentValue : Scene->GetArrayField(TEXT("agents")))
			{
				TArray<float>& Vector = Agents.AddDefaulted_GetRef();
				for (const TSharedPtr<FJsonValue>& Value : AgentValue->AsObject()->GetArrayField(TEXT("obs")))
				{
					Vector.Add(static_cast<float>(Value->AsNumber()));
				}
			}
		}
		return true;
	}

	/**
	 * Places a reference scene into the Mass encoder as favourably as the data
	 * allows: position on the same unit square, the 600 s day mapped from the
	 * hour, the previous raw action passed through the runtime's own V3ToUE and
	 * ActionToCategory, the run length taken from novelty_steps (uncapped until
	 * 20, like RepeatRun) and population 4.
	 */
	FLegacyMassInputs ToMassInputs(const FReferenceScene& Scene, const int32 AgentIndex)
	{
		const FReferenceAgent& Agent = Scene.Agents[AgentIndex];
		FLegacyMassInputs Inputs;
		Inputs.UnitPosition = FVector2D(Agent.Cell.X / 5.0, Agent.Cell.Y / 5.0);
		Inputs.Now = Scene.HourOfDay / 24.f * LegacyDaySeconds;
		for (int32 Index = 0; Index < NumNeeds; ++Index) { Inputs.Needs[Index] = Agent.Needs[Index]; }
		Inputs.IntentAction = UPCSPPolicySubsystem::ActionFromModelIndex(Agent.LastRawAction);
		Inputs.IntentCategory = UPCSPPolicySubsystem::ActionToCategory(Inputs.IntentAction);
		Inputs.RepeatRun = Agent.NoveltySteps;
		Inputs.NearbyCount = NearbyCount(Scene, AgentIndex);
		Inputs.Population = NumAgents;
		return Inputs;
	}

	FVector CellToLegacyActorWorld(const FIntPoint& Cell)
	{
		return FVector((Cell.X / 5.0 * 2.0 - 1.0) * LegacyActorWorldHalfSize,
			(Cell.Y / 5.0 * 2.0 - 1.0) * LegacyActorWorldHalfSize, 0.0);
	}

	/**
	 * Places a reference scene into the Actor encoder: the 6000 uu square it
	 * normalises by, a zone only when the agent stands exactly on an object cell,
	 * neighbours nearest-first, and no affinity/recency history (the 4-agent
	 * scene has none).
	 */
	FLegacyActorInputs ToActorInputs(const FReferenceScene& Scene, const int32 AgentIndex)
	{
		const FReferenceAgent& Agent = Scene.Agents[AgentIndex];
		FLegacyActorInputs Inputs;
		Inputs.bHasOwner = Inputs.bHasWorld = Inputs.bHasNeeds = Inputs.bHasSocial = true;
		Inputs.Location = CellToLegacyActorWorld(Agent.Cell);
		Inputs.TimeSeconds = Scene.HourOfDay / 24.f * LegacyDaySeconds;
		for (int32 Index = 0; Index < NumNeeds; ++Index) { Inputs.Needs[Index] = Agent.Needs[Index]; }
		for (int32 Index = 0; Index < NumObjects; ++Index)
		{
			if (Scene.Objects[Index] == Agent.Cell)
			{
				Inputs.ZoneCategory = ObjectCategory(Index);
				break;
			}
		}
		Inputs.SocialNearbyCount = static_cast<float>(NearbyCount(Scene, AgentIndex));

		TArray<int32, TInlineAllocator<3>> Others;
		for (int32 Other = 0; Other < NumAgents; ++Other)
		{
			if (Other != AgentIndex) { Others.Add(Other); }
		}
		Others.StableSort([&Scene, &Agent](const int32 A, const int32 B)
		{
			return (Scene.Agents[A].Cell - Agent.Cell).SizeSquared()
				< (Scene.Agents[B].Cell - Agent.Cell).SizeSquared();
		});
		for (const int32 Other : Others)
		{
			Inputs.NeighborLocations.Add(CellToLegacyActorWorld(Scene.Agents[Other].Cell));
		}
		return Inputs;
	}

	bool IsDiscreteSlot(const int32 Slot)
	{
		return Slot >= FirstDiscreteSlot && Slot <= LastDiscreteSlot;
	}

	void AppendVector(FString& Out, const TCHAR* Key, const TArray<float>& Values, const bool bLast)
	{
		Out += FString::Printf(TEXT("    \"%s\": ["), Key);
		for (int32 Index = 0; Index < Values.Num(); ++Index)
		{
			Out += FString::Printf(TEXT("%s%.9g"), Index ? TEXT(", ") : TEXT(""), Values[Index]);
		}
		Out += bLast ? TEXT("]\n") : TEXT("],\n");
	}

	const FReferenceScene* FindScene(const TArray<FReferenceScene>& Scenes, const TCHAR* Prefix)
	{
		return Scenes.FindByPredicate([Prefix](const FReferenceScene& Scene)
		{
			return Scene.Name.StartsWith(Prefix);
		});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPCSPObservationContractReferenceTest,
	"PCSP.ObservationContract.ReferenceMatchesPython",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPCSPObservationContractReferenceTest::RunTest(const FString& Parameters)
{
	using namespace PCSPObservationContract;
	using namespace PCSPObsContractTest;
	TArray<FReferenceScene> Scenes;
	FString Error;
	if (!LoadReferenceScenes(FPaths::Combine(FixtureDir(), TEXT("v3_base_scenes.inputs.json")), Scenes, Error))
	{
		AddError(FString::Printf(TEXT("fixture inputs: %s"), *Error));
		return false;
	}
	TArray<FString> ExpectedNames;
	TArray<TArray<TArray<float>>> Expected;
	if (!LoadExpected(FPaths::Combine(FixtureDir(), TEXT("v3_base_scenes.expected.json")), ExpectedNames, Expected))
	{
		AddError(TEXT("cannot read v3_base_scenes.expected.json"));
		return false;
	}
	TestEqual(TEXT("Scene count matches expected file"), Scenes.Num(), Expected.Num());

	int32 DiscreteMismatches = 0;
	int32 NonFinite = 0;
	float WorstContinuous = 0.f;
	TArray<float> Observation;
	for (int32 SceneIndex = 0; SceneIndex < Scenes.Num() && SceneIndex < Expected.Num(); ++SceneIndex)
	{
		const FReferenceScene& Scene = Scenes[SceneIndex];
		TestEqual(TEXT("Scene order matches expected file"), Scene.Name, ExpectedNames[SceneIndex]);
		for (int32 AgentIndex = 0; AgentIndex < NumAgents; ++AgentIndex)
		{
			if (!BuildReferenceObservation(Scene, AgentIndex, Observation))
			{
				AddError(FString::Printf(TEXT("%s agent %d rejected"), *Scene.Name, AgentIndex));
				continue;
			}
			const TArray<float>& Want = Expected[SceneIndex][AgentIndex];
			if (Observation.Num() != ObsDim || Want.Num() != ObsDim)
			{
				AddError(FString::Printf(TEXT("%s agent %d has wrong length"), *Scene.Name, AgentIndex));
				continue;
			}
			for (int32 Slot = 0; Slot < ObsDim; ++Slot)
			{
				if (!FMath::IsFinite(Observation[Slot])) { ++NonFinite; continue; }
				if (IsDiscreteSlot(Slot))
				{
					if (Observation[Slot] != Want[Slot])
					{
						++DiscreteMismatches;
						AddError(FString::Printf(TEXT("%s agent %d slot %d: %g != %g"),
							*Scene.Name, AgentIndex, Slot, Observation[Slot], Want[Slot]));
					}
				}
				else
				{
					WorstContinuous = FMath::Max(WorstContinuous, FMath::Abs(Observation[Slot] - Want[Slot]));
				}
			}
		}
	}
	TestEqual(TEXT("Discrete slots 11..21 match exactly"), DiscreteMismatches, 0);
	TestEqual(TEXT("All reference values are finite"), NonFinite, 0);
	TestTrue(FString::Printf(TEXT("Continuous max abs error %g <= 1e-6"), WorstContinuous),
		WorstContinuous <= ContinuousTolerance);
	AddInfo(FString::Printf(TEXT("%d scenes x 4 agents, continuous max abs error %g"),
		Scenes.Num(), WorstContinuous));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPCSPObservationContractRejectionTest,
	"PCSP.ObservationContract.RejectsOutOfContractInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPCSPObservationContractRejectionTest::RunTest(const FString& Parameters)
{
	using namespace PCSPObservationContract;
	using namespace PCSPObsContractTest;
	FReferenceScene Valid;
	Valid.HourOfDay = 8;
	const FIntPoint Objects[NumObjects] = {{0, 0}, {0, 5}, {5, 0}, {4, 5}, {2, 2}, {3, 3}, {0, 3}, {5, 2}};
	for (int32 Index = 0; Index < NumObjects; ++Index) { Valid.Objects[Index] = Objects[Index]; }
	for (FReferenceAgent& Agent : Valid.Agents)
	{
		for (float& Need : Agent.Needs) { Need = 0.7f; }
	}

	TArray<float> Observation;
	TestTrue(TEXT("Valid scene is accepted"), BuildReferenceObservation(Valid, 0, Observation));
	TestEqual(TEXT("Accepted scene yields 33 floats"), Observation.Num(), ObsDim);

	const auto Rejects = [this, &Valid](const TCHAR* What, TFunctionRef<void(FReferenceScene&)> Mutate,
		const int32 AgentIndex = 0)
	{
		FReferenceScene Scene = Valid;
		Mutate(Scene);
		TArray<float> Out;
		Out.Add(1.f);
		TestFalse(What, BuildReferenceObservation(Scene, AgentIndex, Out));
		TestEqual(FString::Printf(TEXT("%s leaves no partial vector"), What), Out.Num(), 0);
	};
	Rejects(TEXT("Agent index 4"), [](FReferenceScene&) {}, 4);
	Rejects(TEXT("Negative agent index"), [](FReferenceScene&) {}, -1);
	Rejects(TEXT("Hour 24"), [](FReferenceScene& Scene) { Scene.HourOfDay = 24; });
	Rejects(TEXT("Off-grid cell"), [](FReferenceScene& Scene) { Scene.Agents[2].Cell = FIntPoint(6, 0); });
	Rejects(TEXT("Raw action 20"), [](FReferenceScene& Scene) { Scene.Agents[1].LastRawAction = 20; });
	Rejects(TEXT("Negative raw action"), [](FReferenceScene& Scene) { Scene.Agents[0].LastRawAction = -1; });
	Rejects(TEXT("Repeat above cap"), [](FReferenceScene& Scene) { Scene.Agents[0].RepeatCount = 7; });
	Rejects(TEXT("Novelty above cap"), [](FReferenceScene& Scene) { Scene.Agents[0].NoveltySteps = 21; });
	Rejects(TEXT("NaN need"), [](FReferenceScene& Scene)
	{
		Scene.Agents[3].Needs[2] = std::numeric_limits<float>::quiet_NaN();
	});
	Rejects(TEXT("Infinite need"), [](FReferenceScene& Scene)
	{
		Scene.Agents[0].Needs[0] = std::numeric_limits<float>::infinity();
	});
	Rejects(TEXT("Need above 1"), [](FReferenceScene& Scene) { Scene.Agents[0].Needs[7] = 1.5f; });

	TArray<FReferenceScene> Scenes;
	FString Error;
	TestFalse(TEXT("Missing fixture path fails"),
		LoadReferenceScenes(FPaths::Combine(FixtureDir(), TEXT("does_not_exist.json")), Scenes, Error));
	// The expected file has the wrong schema for an encoder input and must be refused.
	TestFalse(TEXT("Expected-vector file is refused as input"),
		LoadReferenceScenes(FPaths::Combine(FixtureDir(), TEXT("v3_base_scenes.expected.json")), Scenes, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPCSPObservationContractLegacyDiffTest,
	"PCSP.ObservationContract.LegacyPathsDifferenceIsRecorded",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPCSPObservationContractLegacyDiffTest::RunTest(const FString& Parameters)
{
	using namespace PCSPObservationContract;
	using namespace PCSPObsContractTest;
	TArray<FReferenceScene> Scenes;
	FString Error;
	const FString InputsPath = FPaths::Combine(FixtureDir(), TEXT("v3_base_scenes.inputs.json"));
	if (!LoadReferenceScenes(InputsPath, Scenes, Error))
	{
		AddError(FString::Printf(TEXT("fixture inputs: %s"), *Error));
		return false;
	}

	int32 ActorSlotDiffs[ObsDim] = {};
	int32 MassSlotDiffs[ObsDim] = {};
	int32 Rows = 0;
	TArray<float> Reference, Actor, Mass;
	FString Json = TEXT("{\n \"schema\": \"pcsp.obs_contract.ue_dump/1\",\n");
	Json += TEXT(" \"observation_version\": \"v3_base_33\",\n \"scenes\": [\n");
	for (int32 SceneIndex = 0; SceneIndex < Scenes.Num(); ++SceneIndex)
	{
		const FReferenceScene& Scene = Scenes[SceneIndex];
		Json += FString::Printf(TEXT("  {\"name\": \"%s\", \"agents\": [\n"), *Scene.Name);
		for (int32 AgentIndex = 0; AgentIndex < NumAgents; ++AgentIndex)
		{
			if (!BuildReferenceObservation(Scene, AgentIndex, Reference))
			{
				AddError(FString::Printf(TEXT("%s agent %d rejected"), *Scene.Name, AgentIndex));
				return false;
			}
			BuildLegacyActorObservation(ToActorInputs(Scene, AgentIndex), Actor);
			BuildLegacyMassObservation(ToMassInputs(Scene, AgentIndex), Mass);
			TestEqual(TEXT("Actor vector length"), Actor.Num(), ObsDim);
			TestEqual(TEXT("Mass vector length"), Mass.Num(), ObsDim);
			for (int32 Slot = 0; Slot < ObsDim; ++Slot)
			{
				const float Tolerance = IsDiscreteSlot(Slot) ? 0.f : ContinuousTolerance;
				if (FMath::Abs(Actor[Slot] - Reference[Slot]) > Tolerance) { ++ActorSlotDiffs[Slot]; }
				if (FMath::Abs(Mass[Slot] - Reference[Slot]) > Tolerance) { ++MassSlotDiffs[Slot]; }
			}
			++Rows;
			Json += TEXT("   {\n");
			AppendVector(Json, TEXT("reference"), Reference, false);
			AppendVector(Json, TEXT("legacy_actor"), Actor, false);
			AppendVector(Json, TEXT("legacy_mass"), Mass, true);
			Json += AgentIndex + 1 < NumAgents ? TEXT("   },\n") : TEXT("   }\n");
		}
		Json += SceneIndex + 1 < Scenes.Num() ? TEXT("  ]},\n") : TEXT("  ]}\n");
	}
	Json += TEXT(" ]\n}\n");

	const FString OutPath = DumpPath();
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutPath), true);
	TestTrue(TEXT("Dump written"), FFileHelper::SaveStringToFile(Json, *OutPath,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
	AddInfo(FString::Printf(TEXT("Wrote %d rows to %s"), Rows, *OutPath));

	FString ActorSummary, MassSummary;
	for (int32 Slot = 0; Slot < ObsDim; ++Slot)
	{
		if (ActorSlotDiffs[Slot]) { ActorSummary += FString::Printf(TEXT(" %d:%d"), Slot, ActorSlotDiffs[Slot]); }
		if (MassSlotDiffs[Slot]) { MassSummary += FString::Printf(TEXT(" %d:%d"), Slot, MassSlotDiffs[Slot]); }
	}
	AddInfo(FString::Printf(TEXT("Actor rows differing per slot (of %d):%s"), Rows, *ActorSummary));
	AddInfo(FString::Printf(TEXT("Mass rows differing per slot (of %d):%s"), Rows, *MassSummary));

	// Slots both legacy paths already share with the contract in a 4-agent scene.
	for (int32 Slot = 0; Slot <= 1; ++Slot)
	{
		TestEqual(TEXT("Mass position matches"), MassSlotDiffs[Slot], 0);
		TestEqual(TEXT("Actor position matches"), ActorSlotDiffs[Slot], 0);
	}
	for (int32 Slot = 3; Slot <= 10; ++Slot)
	{
		TestEqual(TEXT("Mass needs match"), MassSlotDiffs[Slot], 0);
		TestEqual(TEXT("Actor needs match"), ActorSlotDiffs[Slot], 0);
	}
	TestEqual(TEXT("Mass nearby share matches at population 4"), MassSlotDiffs[19], 0);
	TestEqual(TEXT("Mass respond flag matches"), MassSlotDiffs[21], 0);

	// Characterisation of the differences this plan sets out to remove. When a
	// later change closes one of these gaps, the matching expectation below is
	// the line to update, together with ue/cnzoi/docs/contracts/observation-contract.md.
	if (const FReferenceScene* Scene = FindScene(Scenes, TEXT("neighbour_order_distance_vs_id")))
	{
		BuildReferenceObservation(*Scene, 0, Reference);
		BuildLegacyMassObservation(ToMassInputs(*Scene, 0), Mass);
		BuildLegacyActorObservation(ToActorInputs(*Scene, 0), Actor);
		for (int32 Slot = 24; Slot < ObsDim; ++Slot)
		{
			TestEqual(TEXT("Mass leaves neighbour slots at zero"), Mass[Slot], 0.f);
		}
		TestEqual(TEXT("Contract slot 24 is agent 1's absolute x"), Reference[24], 1.f);
		// Nearest-first: agent 3 at (2,3) is one cell away in y only.
		TestEqual(TEXT("Actor slot 24 is the NEAREST agent's relative x"), Actor[24], 0.f);
		TestEqual(TEXT("Actor never reports a neighbour action"), Actor[26], 0.f);
		TestTrue(TEXT("Contract reports agent 1's previous action"), Reference[26] > 0.99f);
	}
	if (const FReferenceScene* Scene = FindScene(Scenes, TEXT("last_action_pair_5_14__5_")))
	{
		BuildReferenceObservation(*Scene, 0, Reference);
		BuildLegacyMassObservation(ToMassInputs(*Scene, 0), Mass);
		TestEqual(TEXT("Contract: raw nap is not social"), Reference[20], 0.f);
		TestEqual(TEXT("Mass: nap folded into RestWithOthers reads social"), Mass[20], 1.f);
	}
	if (const FReferenceScene* Scene = FindScene(Scenes, TEXT("map_corners")))
	{
		// Agent 0 stands on bed (0,0): contract slot 11, legacy Rest slot 12.
		BuildReferenceObservation(*Scene, 0, Reference);
		BuildLegacyActorObservation(ToActorInputs(*Scene, 0), Actor);
		TestEqual(TEXT("Contract: slot 11 means nearest object is bed"), Reference[11], 1.f);
		TestEqual(TEXT("Actor: bed zone lights the Rest slot instead"), Actor[12], 1.f);
		TestEqual(TEXT("Actor: slot 11 stays zero on bed"), Actor[11], 0.f);
	}
	if (const FReferenceScene* Scene = FindScene(Scenes, TEXT("midnight_hour_23")))
	{
		BuildReferenceObservation(*Scene, 0, Reference);
		BuildLegacyMassObservation(ToMassInputs(*Scene, 0), Mass);
		BuildLegacyActorObservation(ToActorInputs(*Scene, 0), Actor);
		TestEqual(TEXT("Contract: hour 23 is exactly 1"), Reference[2], 1.f);
		TestTrue(TEXT("Mass: 600 s phase never reaches 1"), Mass[2] < 0.96f);
		TestTrue(TEXT("Actor routine slot can go negative"), Actor[22] < 0.f || Actor[23] < 0.f);
	}
	TestTrue(TEXT("Mass differs from the contract in the object one-hot"), MassSlotDiffs[11] > 0);
	TestTrue(TEXT("Actor differs from the contract in the social flags"), ActorSlotDiffs[20] > 0);
	return true;
}

#endif
