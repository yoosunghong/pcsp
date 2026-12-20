#include "Misc/AutomationTest.h"
#include "Inference/PCSPObservationContract.h"
#include "Components/PCSPTrajectoryLogComponent.h"
#include "Dom/JsonObject.h"
#include "HAL/IConsoleManager.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

/**
 * The trajectory logs carry the observation the policy was given ("obs") and
 * the encoder that built it ("obs_mode"). A recorded vector is only useful for
 * replay if reading the line back yields the same float32 bits, so that is what
 * this test pins, together with the row format staying as it was when no
 * observation is written.
 */
namespace PCSPObservationLogTest
{
	TSharedPtr<FJsonObject> ParseFields(const FString& Fields)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader =
			TJsonReaderFactory<>::Create(TEXT("{") + Fields + TEXT("}"));
		return FJsonSerializer::Deserialize(Reader, Object) ? Object : nullptr;
	}

	uint32 Bits(const float Value)
	{
		uint32 Out = 0;
		FMemory::Memcpy(&Out, &Value, sizeof(uint32));
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPCSPObservationLogFormatTest,
	"PCSP.ObservationContract.LoggedObservationRoundTrips",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPCSPObservationLogFormatTest::RunTest(const FString& Parameters)
{
	using namespace PCSPObservationContract;
	using namespace PCSPObservationLogTest;

	// A real encoder output, with awkward values put into the continuous slots.
	FLegacyMassInputs Inputs;
	Inputs.UnitPosition = FVector2D(1.0 / 3.0, 0.1);
	Inputs.Now = 1234.567f;
	const float Awkward[NumNeeds] = {0.1f, 1.f / 3.f, 0.99999994f, 1e-7f,
		std::numeric_limits<float>::denorm_min(), std::numeric_limits<float>::max(), -0.f, 16777217.f};
	for (int32 Index = 0; Index < NumNeeds; ++Index) { Inputs.Needs[Index] = Awkward[Index]; }
	Inputs.IntentAction = EPCSPActionType::SocializeRespond;
	Inputs.IntentCategory = EPCSPAffordanceCategory::Social;
	Inputs.RepeatRun = 5;
	Inputs.NearbyCount = 7;
	Inputs.Population = 1024;
	TArray<float> Observation;
	BuildLegacyMassObservation(Inputs, Observation);

	FString Fields;
	AppendObservationLogFields(Fields, Observation, LegacyMassObsMode);
	TestFalse(TEXT("No leading comma"), Fields.StartsWith(TEXT(",")));
	TestFalse(TEXT("No trailing comma"), Fields.EndsWith(TEXT(",")));

	const TSharedPtr<FJsonObject> Parsed = ParseFields(Fields);
	if (!TestTrue(TEXT("Fields parse as JSON"), Parsed.IsValid())) { return false; }
	TestEqual(TEXT("obs_mode"), Parsed->GetStringField(TEXT("obs_mode")), FString(LegacyMassObsMode));
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!TestTrue(TEXT("obs is an array"), Parsed->TryGetArrayField(TEXT("obs"), Values))) { return false; }
	TestEqual(TEXT("obs has 33 values"), Values->Num(), ObsDim);
	int32 BitMismatches = 0;
	for (int32 Slot = 0; Slot < Values->Num() && Slot < Observation.Num(); ++Slot)
	{
		const float ReadBack = static_cast<float>((*Values)[Slot]->AsNumber());
		// JSON has no negative zero guarantee through every reader; compare value there.
		const bool bSame = Observation[Slot] == 0.f ? ReadBack == 0.f
			: Bits(ReadBack) == Bits(Observation[Slot]);
		if (!bSame)
		{
			++BitMismatches;
			AddError(FString::Printf(TEXT("slot %d: wrote %.9g (0x%08x), read %.9g (0x%08x)"), Slot,
				Observation[Slot], Bits(Observation[Slot]), ReadBack, Bits(ReadBack)));
		}
	}
	TestEqual(TEXT("Every logged value reads back to the same float32"), BitMismatches, 0);

	// Non-finite values must not break the line.
	const float NonFinite[] = {0.5f, std::numeric_limits<float>::quiet_NaN(),
		std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()};
	FString NonFiniteFields;
	AppendObservationLogFields(NonFiniteFields, NonFinite, LegacyActorObsMode);
	const TSharedPtr<FJsonObject> NonFiniteParsed = ParseFields(NonFiniteFields);
	if (TestTrue(TEXT("Non-finite line still parses"), NonFiniteParsed.IsValid())
		&& NonFiniteParsed->TryGetArrayField(TEXT("obs"), Values))
	{
		TestEqual(TEXT("Non-finite array length kept"), Values->Num(), 4);
		TestFalse(TEXT("Finite value kept"), (*Values)[0]->IsNull());
		for (int32 Index = 1; Index < Values->Num(); ++Index)
		{
			TestTrue(FString::Printf(TEXT("Non-finite value %d written as null"), Index),
				(*Values)[Index]->IsNull());
		}
	}

	// Actor decision row: unchanged when no observation is passed...
	const float Logits[] = {1.f, 2.5f, -0.25f};
	TestEqual(TEXT("Row format without an observation is the earlier one"),
		UPCSPTrajectoryLogComponent::BuildDecisionExtraFields(Logits, true, 12.5,
			TConstArrayView<float>(), LegacyActorObsMode),
		FString(TEXT("\"policy_action_index\":1,\"logits\":[1.0000,2.5000,-0.2500],\"infer_us\":12.50")));
	TestEqual(TEXT("No fields when nothing is recorded"),
		UPCSPTrajectoryLogComponent::BuildDecisionExtraFields(Logits, false, -1.0,
			TConstArrayView<float>(), nullptr), FString());

	// ...and extended, still valid JSON, when one is.
	const FString WithObs = UPCSPTrajectoryLogComponent::BuildDecisionExtraFields(
		Logits, true, 12.5, Observation, LegacyActorObsMode);
	const TSharedPtr<FJsonObject> WithObsParsed = ParseFields(WithObs);
	if (TestTrue(TEXT("Actor row with observation parses"), WithObsParsed.IsValid()))
	{
		TestEqual(TEXT("Actor obs_mode"), WithObsParsed->GetStringField(TEXT("obs_mode")),
			FString(LegacyActorObsMode));
		TestTrue(TEXT("Actor row keeps logits"), WithObsParsed->HasField(TEXT("logits")));
		TestTrue(TEXT("Actor row keeps infer_us"), WithObsParsed->HasField(TEXT("infer_us")));
		TestTrue(TEXT("Actor row has obs"), WithObsParsed->TryGetArrayField(TEXT("obs"), Values)
			&& Values->Num() == ObsDim);
	}
	const FString ObsOnly = UPCSPTrajectoryLogComponent::BuildDecisionExtraFields(
		Logits, false, -1.0, Observation, LegacyActorObsMode);
	TestTrue(TEXT("Observation-only fields start with obs_mode"),
		ObsOnly.StartsWith(TEXT("\"obs_mode\"")));
	TestTrue(TEXT("Observation-only fields parse"), ParseFields(ObsOnly).IsValid());

	// The console variable gates recording.
	if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(
		TEXT("pcsp.TrajectoryLogObservations")))
	{
		const int32 Saved = Variable->GetInt();
		Variable->Set(0, ECVF_SetByCode);
		TestFalse(TEXT("pcsp.TrajectoryLogObservations 0 disables recording"), ShouldLogObservations());
		Variable->Set(1, ECVF_SetByCode);
		TestTrue(TEXT("pcsp.TrajectoryLogObservations 1 enables recording"), ShouldLogObservations());
		Variable->Set(Saved, ECVF_SetByCode);
	}
	else
	{
		AddError(TEXT("pcsp.TrajectoryLogObservations is not registered"));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
