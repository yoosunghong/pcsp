#include "Misc/AutomationTest.h"
#include "Inference/PCSPPolicySubsystem.h"
#include "Inference/PCSPPersonaCache.h"
#include "NNE.h"
#include "NNEModelData.h"
#include "NNERuntimeCPU.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * UE NNE (NNERuntimeORTCpu) logits against the logits Python onnxruntime
 * produced for the same 76 rows, stored in
 * `research/data/obs_contract/v3_base_scenes.expected.json`.
 *
 * Three UE paths are measured:
 *   individual   UPCSPPolicySubsystem::RunInferenceWithLogits, the shipped sync path
 *   zero persona the same call under pcsp.PolicyMode 2 (HybridNoPersona)
 *   batch        one dynamic [76, *] RunSync, as the async worker issues it,
 *                in fixture order and in reverse order
 *
 * The expected vectors are inputs here by design: this test is about the model
 * runtime, not about an encoder, so it feeds the Python observation unchanged.
 */
namespace PCSPNNELogitsTest
{
	constexpr int32 ObsDim = 33;
	constexpr int32 PersonaDim = 64;
	constexpr int32 NActions = 20;
	/** `tolerances.logits_max_abs_error` in results/obs_contract/export_manifest.json. */
	constexpr float LogitsTolerance = 1e-3f;

	struct FRow
	{
		FString Scene;
		int32 Agent = 0;
		int32 PersonaId = 0;
		TArray<float> Obs;
		TArray<float> LogitsOnnx;
		TArray<float> LogitsOnnxZeroPersona;
	};

	bool ReadFloats(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, const int32 Expected,
		TArray<float>& Out)
	{
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Object->TryGetArrayField(Field, Values) || Values->Num() != Expected) { return false; }
		Out.Reset(Expected);
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			Out.Add(static_cast<float>(Value->AsNumber()));
		}
		return true;
	}

	bool LoadRows(const FString& Path, TArray<FRow>& OutRows, FString& OutOnnxSha, FString& OutError)
	{
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!FFileHelper::LoadFileToString(Text, *Path)
			|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("cannot read %s"), *Path);
			return false;
		}
		Root->TryGetStringField(TEXT("onnx_sha256"), OutOnnxSha);
		for (const TSharedPtr<FJsonValue>& SceneValue : Root->GetArrayField(TEXT("scenes")))
		{
			const TSharedPtr<FJsonObject> Scene = SceneValue->AsObject();
			const TArray<TSharedPtr<FJsonValue>>& Agents = Scene->GetArrayField(TEXT("agents"));
			for (int32 AgentIndex = 0; AgentIndex < Agents.Num(); ++AgentIndex)
			{
				const TSharedPtr<FJsonObject> Agent = Agents[AgentIndex]->AsObject();
				FRow& Row = OutRows.AddDefaulted_GetRef();
				Row.Scene = Scene->GetStringField(TEXT("name"));
				Row.Agent = AgentIndex;
				Row.PersonaId = Agent->GetIntegerField(TEXT("persona_id"));
				if (!ReadFloats(Agent, TEXT("obs"), ObsDim, Row.Obs)
					|| !ReadFloats(Agent, TEXT("logits_onnx"), NActions, Row.LogitsOnnx)
					|| !ReadFloats(Agent, TEXT("logits_onnx_zero_persona"), NActions,
						Row.LogitsOnnxZeroPersona))
				{
					OutError = FString::Printf(TEXT("%s agent %d: malformed row"), *Row.Scene, AgentIndex);
					return false;
				}
			}
		}
		if (OutRows.IsEmpty()) { OutError = TEXT("fixture has no rows"); return false; }
		return true;
	}

	/** Earliest maximum, matching numpy's stable argsort on ties. */
	int32 ArgMax(const TConstArrayView<float> Values)
	{
		int32 Best = 0;
		for (int32 Index = 1; Index < Values.Num(); ++Index)
		{
			if (Values[Index] > Values[Best]) { Best = Index; }
		}
		return Best;
	}

	float MaxAbsError(const TConstArrayView<float> A, const TConstArrayView<float> B)
	{
		float Worst = 0.f;
		for (int32 Index = 0; Index < A.Num(); ++Index)
		{
			const float Error = FMath::Abs(A[Index] - B[Index]);
			// A NaN would compare false against every threshold; make it fail loudly.
			Worst = FMath::IsFinite(Error) ? FMath::Max(Worst, Error) : TNumericLimits<float>::Max();
		}
		return Worst;
	}

	/** One dynamic-batch RunSync over Order, written back in fixture row order. */
	bool RunBatch(UE::NNE::IModelInstanceCPU& Instance, const TArray<FRow>& Rows,
		const UPCSPPersonaCache& Personas, const TArray<int32>& Order, TArray<float>& OutLogits)
	{
		const int32 N = Order.Num();
		TArray<float> Obs, Persona, Batched;
		Obs.SetNumZeroed(N * ObsDim);
		Persona.SetNumZeroed(N * PersonaDim);
		Batched.SetNumZeroed(N * NActions);
		for (int32 Slot = 0; Slot < N; ++Slot)
		{
			const FRow& Row = Rows[Order[Slot]];
			const TConstArrayView<float> Embedding = Personas.GetEmbedding(Row.PersonaId);
			if (Embedding.Num() != PersonaDim) { return false; }
			FMemory::Memcpy(Obs.GetData() + Slot * ObsDim, Row.Obs.GetData(), ObsDim * sizeof(float));
			FMemory::Memcpy(Persona.GetData() + Slot * PersonaDim, Embedding.GetData(),
				PersonaDim * sizeof(float));
		}
		const TArray<UE::NNE::FTensorShape> Shapes = {
			UE::NNE::FTensorShape::Make({static_cast<uint32>(N), static_cast<uint32>(ObsDim)}),
			UE::NNE::FTensorShape::Make({static_cast<uint32>(N), static_cast<uint32>(PersonaDim)})};
		if (Instance.SetInputTensorShapes(Shapes) != UE::NNE::EResultStatus::Ok) { return false; }
		const TArray<UE::NNE::FTensorBindingCPU> Inputs = {
			{Obs.GetData(), static_cast<uint64>(Obs.Num() * sizeof(float))},
			{Persona.GetData(), static_cast<uint64>(Persona.Num() * sizeof(float))}};
		const TArray<UE::NNE::FTensorBindingCPU> Outputs = {
			{Batched.GetData(), static_cast<uint64>(Batched.Num() * sizeof(float))}};
		if (Instance.RunSync(Inputs, Outputs) != UE::NNE::EResultStatus::Ok) { return false; }

		OutLogits.SetNumZeroed(Rows.Num() * NActions);
		for (int32 Slot = 0; Slot < N; ++Slot)
		{
			FMemory::Memcpy(OutLogits.GetData() + Order[Slot] * NActions,
				Batched.GetData() + Slot * NActions, NActions * sizeof(float));
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPCSPNNELogitsTest,
	"PCSP.ObservationContract.NNELogitsMatchOnnx",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPCSPNNELogitsTest::RunTest(const FString& Parameters)
{
	using namespace PCSPNNELogitsTest;

	const FString ExpectedPath = FPaths::ConvertRelativePathToFull(FPaths::Combine(
		FPaths::ProjectDir(), TEXT("../../research/data/obs_contract/v3_base_scenes.expected.json")));
	TArray<FRow> Rows;
	FString OnnxSha, Error;
	if (!LoadRows(ExpectedPath, Rows, OnnxSha, Error))
	{
		AddError(Error);
		return false;
	}

	IConsoleVariable* PolicyMode = IConsoleManager::Get().FindConsoleVariable(TEXT("pcsp.PolicyMode"));
	if (!PolicyMode)
	{
		AddError(TEXT("pcsp.PolicyMode is not registered"));
		return false;
	}
	const int32 SavedPolicyMode = PolicyMode->GetInt();

	// The policy subsystem is a world subsystem, so the shipped sync path needs a
	// world. A transient Game world initialises it exactly as a session would.
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("PCSPNNELogitsTestWorld"));
	if (!World || !GEngine)
	{
		AddError(TEXT("could not create a transient world"));
		return false;
	}
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		PolicyMode->Set(SavedPolicyMode, ECVF_SetByCode);
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};

	UPCSPPolicySubsystem* Policy = World->GetSubsystem<UPCSPPolicySubsystem>();
	if (!Policy || !Policy->IsReady() || !Policy->GetPersonaCache())
	{
		AddError(TEXT("UPCSPPolicySubsystem is not ready: model or persona table missing"));
		return false;
	}

	// --- individual, through the shipped sync path --------------------------
	const int32 N = Rows.Num();
	TArray<float> Individual, ZeroPersona, Batched, BatchedReversed;
	Individual.SetNumZeroed(N * NActions);
	ZeroPersona.SetNumZeroed(N * NActions);
	TArray<float> Logits;
	double IgnoredMicros = 0.0;
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		PolicyMode->Set(Pass == 0 ? 0 : 2, ECVF_SetByCode);
		TArray<float>& Target = Pass == 0 ? Individual : ZeroPersona;
		for (int32 Index = 0; Index < N; ++Index)
		{
			Logits.Reset();
			if (Policy->RunInferenceWithLogits(Rows[Index].Obs, Rows[Index].PersonaId, Logits,
					IgnoredMicros, Index) == EPCSPActionType::None
				|| Logits.Num() != NActions)
			{
				AddError(FString::Printf(TEXT("%s agent %d: sync inference failed (mode %d)"),
					*Rows[Index].Scene, Rows[Index].Agent, Pass == 0 ? 0 : 2));
				return false;
			}
			FMemory::Memcpy(Target.GetData() + Index * NActions, Logits.GetData(),
				NActions * sizeof(float));
		}
	}
	PolicyMode->Set(SavedPolicyMode, ECVF_SetByCode);

	// --- batch, on a separate instance of the same model file ---------------
	const TWeakInterfacePtr<INNERuntimeCPU> Runtime =
		UE::NNE::GetRuntime<INNERuntimeCPU>(TEXT("NNERuntimeORTCpu"));
	TArray<uint8> ModelBytes;
	const FString ModelPath = FPaths::ProjectContentDir() / TEXT("PCSP/Models/pcsp_actor.onnx");
	if (!Runtime.IsValid() || !FFileHelper::LoadFileToArray(ModelBytes, *ModelPath))
	{
		AddError(TEXT("NNERuntimeORTCpu or pcsp_actor.onnx unavailable"));
		return false;
	}
	UNNEModelData* ModelData = NewObject<UNNEModelData>(GetTransientPackage(), NAME_None, RF_Transient);
	ModelData->Init(TEXT("onnx"), TConstArrayView64<uint8>(ModelBytes.GetData(), ModelBytes.Num()));
	const TSharedPtr<UE::NNE::IModelCPU> Model = Runtime->CreateModelCPU(ModelData);
	const TSharedPtr<UE::NNE::IModelInstanceCPU> Instance =
		Model.IsValid() ? Model->CreateModelInstanceCPU() : nullptr;
	if (!Instance.IsValid())
	{
		AddError(TEXT("could not create a batch model instance"));
		return false;
	}
	TArray<int32> Forward, Reverse;
	for (int32 Index = 0; Index < N; ++Index)
	{
		Forward.Add(Index);
		Reverse.Add(N - 1 - Index);
	}
	if (!RunBatch(*Instance, Rows, *Policy->GetPersonaCache(), Forward, Batched)
		|| !RunBatch(*Instance, Rows, *Policy->GetPersonaCache(), Reverse, BatchedReversed))
	{
		AddError(TEXT("dynamic-batch RunSync failed"));
		return false;
	}

	// --- compare ------------------------------------------------------------
	float WorstIndividual = 0.f, WorstZero = 0.f, WorstBatch = 0.f, WorstReversed = 0.f;
	float WorstBatchVsIndividual = 0.f;
	int32 Top1Changed = 0;
	FString Csv = TEXT("scene,agent,persona_id,top1_onnx,top1_ue_individual,top1_ue_batch,")
		TEXT("max_abs_error_individual,max_abs_error_zero_persona,max_abs_error_batch,")
		TEXT("max_abs_error_batch_reversed,max_abs_batch_vs_individual,within_tolerance\n");
	for (int32 Index = 0; Index < N; ++Index)
	{
		const FRow& Row = Rows[Index];
		const TConstArrayView<float> Ind(Individual.GetData() + Index * NActions, NActions);
		const TConstArrayView<float> Zero(ZeroPersona.GetData() + Index * NActions, NActions);
		const TConstArrayView<float> Bat(Batched.GetData() + Index * NActions, NActions);
		const TConstArrayView<float> Rev(BatchedReversed.GetData() + Index * NActions, NActions);
		const float EInd = MaxAbsError(Ind, Row.LogitsOnnx);
		const float EZero = MaxAbsError(Zero, Row.LogitsOnnxZeroPersona);
		const float EBat = MaxAbsError(Bat, Row.LogitsOnnx);
		const float ERev = MaxAbsError(Rev, Row.LogitsOnnx);
		const float EBatInd = MaxAbsError(Bat, Ind);
		const int32 TopOnnx = ArgMax(Row.LogitsOnnx);
		const int32 TopInd = ArgMax(Ind);
		const int32 TopBat = ArgMax(Bat);
		const bool bWithin = FMath::Max(FMath::Max(EInd, EZero), FMath::Max(EBat, ERev)) <= LogitsTolerance;
		if (TopInd != TopOnnx || TopBat != TopOnnx || ArgMax(Rev) != TopOnnx) { ++Top1Changed; }
		if (!bWithin)
		{
			AddError(FString::Printf(
				TEXT("%s agent %d: individual %.3e zero-persona %.3e batch %.3e reversed %.3e > %.0e"),
				*Row.Scene, Row.Agent, EInd, EZero, EBat, ERev, LogitsTolerance));
		}
		WorstIndividual = FMath::Max(WorstIndividual, EInd);
		WorstZero = FMath::Max(WorstZero, EZero);
		WorstBatch = FMath::Max(WorstBatch, EBat);
		WorstReversed = FMath::Max(WorstReversed, ERev);
		WorstBatchVsIndividual = FMath::Max(WorstBatchVsIndividual, EBatInd);
		Csv += FString::Printf(TEXT("%s,%d,%d,%d,%d,%d,%.3e,%.3e,%.3e,%.3e,%.3e,%d\n"),
			*Row.Scene, Row.Agent, Row.PersonaId, TopOnnx, TopInd, TopBat,
			EInd, EZero, EBat, ERev, EBatInd, bWithin ? 1 : 0);
	}
	TestEqual(TEXT("Top-1 action unchanged on every row"), Top1Changed, 0);

	const FString OutDir = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("PCSP/ObsContract")));
	IFileManager::Get().MakeDirectory(*OutDir, true);
	TestTrue(TEXT("Per-row CSV written"), FFileHelper::SaveStringToFile(Csv,
		*FPaths::Combine(OutDir, TEXT("logits_ue_nne_vs_onnx.csv")),
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
	AddInfo(FString::Printf(
		TEXT("%d rows vs onnx %s: max abs error individual %.3e, zero-persona %.3e, batch %.3e, ")
		TEXT("reversed batch %.3e, batch vs individual %.3e; top-1 changed %d"),
		N, *OnnxSha.Left(12), WorstIndividual, WorstZero, WorstBatch, WorstReversed,
		WorstBatchVsIndividual, Top1Changed));
	return !HasAnyErrors();
}

#endif
