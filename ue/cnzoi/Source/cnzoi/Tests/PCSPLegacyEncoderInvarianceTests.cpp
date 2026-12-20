#include "Misc/AutomationTest.h"
#include "Inference/PCSPObservationContract.h"
#include "Mass/PCSPMassFragments.h"
#include "Math/RandomStream.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Commit 98d26bc moved the two runtime observation encoders out of
 * PCSPMassSimulationProcessor.cpp and PCSPObservationComponent.cpp into
 * PCSPObservationContract. No binary from before that commit exists, so a
 * recorded session cannot be replayed against the old code. This test does the
 * next strongest thing: the arithmetic of the old inline encoders is kept here,
 * copied from `98d26bc^` with the original operand types, and compared bit for
 * bit with what the runtime produces now, over every discrete input and a
 * seeded sweep of continuous ones.
 *
 * What it covers: the slot arithmetic, and the type conversions the callers now
 * do when they fill the input structs (uint8 run length -> int32, int32 nearby
 * count -> float, double world time -> float).
 * What it does not cover: how the callers gather world state (zone overlap,
 * neighbour sort, district frame). That code was not moved by the refactor.
 */
namespace PCSPLegacyInvarianceTest
{
	using namespace PCSPObservationContract;

	// --- Mass path, from 98d26bc^ PCSPMassSimulationProcessor.cpp::BuildMassObservation.
	// `UnitPosition` is the value of `Frame.ToUnit(Location)`; ToUnit is unchanged.
	void PreRefactorMass(const FVector2D UnitPosition, float Now, const float NeedValues[8],
		const EPCSPActionType IntentAction, const EPCSPAffordanceCategory IntentCategory,
		const uint8 HistoryRepeatRun, int32 NearbyCount, int32 Population,
		TArray<float>& OutObservation)
	{
		OutObservation.Init(0.f, 33);
		OutObservation[0] = UnitPosition.X;
		OutObservation[1] = UnitPosition.Y;
		OutObservation[2] = FMath::Fmod(Now, 600.f) / 600.f;
		for (int32 Index = 0; Index < 8; ++Index) { OutObservation[3 + Index] = NeedValues[Index]; }

		const int32 CategoryIndex = static_cast<int32>(IntentCategory);
		if (CategoryIndex >= 0 && CategoryIndex <= 6) { OutObservation[11 + CategoryIndex] = 1.f; }
		else if (CategoryIndex >= 7 && CategoryIndex <= 10) { OutObservation[18] = 1.f; }

		OutObservation[19] = Population > 0
			? FMath::Clamp(static_cast<float>(NearbyCount) / Population, 0.f, 0.75f)
			: 0.f;
		OutObservation[20] = (IntentAction == EPCSPActionType::SocializeInitiate
			|| IntentAction == EPCSPActionType::SocializeRespond
			|| IntentAction == EPCSPActionType::RestWithOthers) ? 1.f : 0.f;
		OutObservation[21] = IntentAction == EPCSPActionType::SocializeRespond ? 1.f : 0.f;

		OutObservation[22] = FMath::Min<float>(HistoryRepeatRun, 6.f) / 6.f;
		OutObservation[23] = FMath::Min<float>(HistoryRepeatRun,
			FPCSPMassHistoryFragment::MaxRepeatRun) / FPCSPMassHistoryFragment::MaxRepeatRun;
	}

	/** World state the old component read directly from Owner / World / components. */
	struct FActorWorldState
	{
		bool bOwner = false;
		bool bWorld = false;
		bool bNeeds = false;
		bool bSocial = false;
		/** True when the zone loop found an overlapping zone and broke out. */
		bool bOverlapsZone = false;
		FVector OwnerLocation = FVector::ZeroVector;
		double WorldTimeSeconds = 0.0;
		float NeedValues[8] = {};
		EPCSPAffordanceCategory ZoneCategory = EPCSPAffordanceCategory::None;
		int32 SocialNearbyCount = 0;
		float MeanAffinity = 0.f;
		float RecentInteractionRecency = 0.f;
		TArray<FVector> SortedOthers;
	};

	// --- Actor path, from 98d26bc^ PCSPObservationComponent.cpp::BuildObservation.
	void PreRefactorActor(const FActorWorldState& State, TArray<float>& LastObservation)
	{
		static constexpr int32 V3_OBS_DIM      = 33;
		static constexpr float WORLD_HALF_SIZE = 3000.f;
		static constexpr float DAY_SECONDS     = 600.f;

		LastObservation.Reset();
		LastObservation.Reserve(V3_OBS_DIM);

		if (State.bOwner)
		{
			const FVector Loc = State.OwnerLocation;
			LastObservation.Add(FMath::Clamp((Loc.X / WORLD_HALF_SIZE + 1.f) * 0.5f, 0.f, 1.f));
			LastObservation.Add(FMath::Clamp((Loc.Y / WORLD_HALF_SIZE + 1.f) * 0.5f, 0.f, 1.f));
		}
		else
		{
			LastObservation.Add(0.5f);
			LastObservation.Add(0.5f);
		}

		if (State.bWorld)
		{
			const float T     = State.WorldTimeSeconds;
			const float Phase = FMath::Fmod(T, DAY_SECONDS) / DAY_SECONDS;
			LastObservation.Add(Phase);
		}
		else
		{
			LastObservation.Add(0.f);
		}

		if (State.bNeeds)
		{
			for (int32 i = 0; i < 8; ++i) { LastObservation.Add(State.NeedValues[i]); }
		}
		else
		{
			for (int32 i = 0; i < 8; ++i) { LastObservation.Add(1.f); }
		}

		{
			float ZoneHot[8] = {};
			if (State.bOwner && State.bWorld && State.bOverlapsZone)
			{
				const int32 Cat = static_cast<int32>(State.ZoneCategory);
				if (Cat >= 0 && Cat <= 6)      { ZoneHot[Cat] = 1.f; }
				else if (Cat >= 7 && Cat <= 10) { ZoneHot[7]   = 1.f; }
			}
			for (float v : ZoneHot) { LastObservation.Add(v); }
		}

		if (State.bSocial)
		{
			LastObservation.Add(FMath::Clamp(State.SocialNearbyCount / 10.f, 0.f, 1.f));
			LastObservation.Add(State.MeanAffinity);
			LastObservation.Add(State.RecentInteractionRecency);
		}
		else
		{
			LastObservation.Add(0.f);
			LastObservation.Add(0.f);
			LastObservation.Add(0.f);
		}

		if (State.bWorld)
		{
			const float T         = State.WorldTimeSeconds;
			const float CycleLen  = DAY_SECONDS * 3.f;
			const float Phase2PI  = (FMath::Fmod(T, CycleLen) / CycleLen) * 2.f * PI;
			LastObservation.Add(FMath::Sin(Phase2PI));
			LastObservation.Add(FMath::Cos(Phase2PI));
		}
		else
		{
			LastObservation.Add(0.f);
			LastObservation.Add(0.f);
		}

		constexpr int32 MaxNeighbors = 3;
		for (int32 n = 0; n < MaxNeighbors; ++n)
		{
			if (State.bOwner && State.SortedOthers.IsValidIndex(n))
			{
				const FVector RelXY = (State.SortedOthers[n] - State.OwnerLocation);
				LastObservation.Add(FMath::Clamp(RelXY.X / WORLD_HALF_SIZE, -1.f, 1.f));
				LastObservation.Add(FMath::Clamp(RelXY.Y / WORLD_HALF_SIZE, -1.f, 1.f));
				LastObservation.Add(0.f);
			}
			else
			{
				LastObservation.Add(0.f);
				LastObservation.Add(0.f);
				LastObservation.Add(0.f);
			}
		}

		LastObservation.SetNum(V3_OBS_DIM);
	}

	// --- Current runtime, filling the input structs the way the callers do today.
	void CurrentMass(const FVector2D UnitPosition, float Now, const float NeedValues[8],
		const EPCSPActionType IntentAction, const EPCSPAffordanceCategory IntentCategory,
		const uint8 HistoryRepeatRun, int32 NearbyCount, int32 Population,
		TArray<float>& OutObservation)
	{
		FLegacyMassInputs Inputs;
		Inputs.UnitPosition = UnitPosition;
		Inputs.Now = Now;
		for (int32 Index = 0; Index < 8; ++Index) { Inputs.Needs[Index] = NeedValues[Index]; }
		Inputs.IntentAction = IntentAction;
		Inputs.IntentCategory = IntentCategory;
		Inputs.RepeatRun = HistoryRepeatRun;
		Inputs.NearbyCount = NearbyCount;
		Inputs.Population = Population;
		BuildLegacyMassObservation(Inputs, OutObservation);
	}

	void CurrentActor(const FActorWorldState& State, TArray<float>& OutObservation)
	{
		FLegacyActorInputs Inputs;
		Inputs.bHasOwner = State.bOwner;
		Inputs.bHasWorld = State.bWorld;
		if (State.bOwner) { Inputs.Location = State.OwnerLocation; }
		if (State.bWorld) { Inputs.TimeSeconds = static_cast<float>(State.WorldTimeSeconds); }
		if (State.bNeeds)
		{
			Inputs.bHasNeeds = true;
			for (int32 i = 0; i < 8; ++i) { Inputs.Needs[i] = State.NeedValues[i]; }
		}
		if (State.bOwner && State.bWorld && State.bOverlapsZone)
		{
			Inputs.ZoneCategory = State.ZoneCategory;
		}
		if (State.bSocial)
		{
			Inputs.bHasSocial = true;
			Inputs.SocialNearbyCount = static_cast<float>(State.SocialNearbyCount);
			Inputs.MeanAffinity = State.MeanAffinity;
			Inputs.RecentInteractionRecency = State.RecentInteractionRecency;
		}
		for (int32 n = 0; n < 3 && State.SortedOthers.IsValidIndex(n); ++n)
		{
			Inputs.NeighborLocations.Add(State.SortedOthers[n]);
		}
		BuildLegacyActorObservation(Inputs, OutObservation);
	}

	/** Accumulates bit-level mismatches and whether each slot actually varied. */
	struct FBitComparison
	{
		int64 Cases = 0;
		int64 MismatchedCases = 0;
		int32 SlotMismatches[ObsDim] = {};
		uint32 FirstBits[ObsDim] = {};
		bool bSlotVaried[ObsDim] = {};
		FString FirstMismatch;

		void Add(const TArray<float>& Before, const TArray<float>& After, const FString& What)
		{
			const bool bSizeOk = Before.Num() == ObsDim && After.Num() == ObsDim;
			bool bCaseMismatch = !bSizeOk;
			for (int32 Slot = 0; bSizeOk && Slot < ObsDim; ++Slot)
			{
				uint32 BeforeBits = 0;
				uint32 AfterBits = 0;
				FMemory::Memcpy(&BeforeBits, &Before[Slot], sizeof(uint32));
				FMemory::Memcpy(&AfterBits, &After[Slot], sizeof(uint32));
				if (Cases == 0) { FirstBits[Slot] = BeforeBits; }
				else if (BeforeBits != FirstBits[Slot]) { bSlotVaried[Slot] = true; }
				if (BeforeBits != AfterBits)
				{
					++SlotMismatches[Slot];
					if (!bCaseMismatch && FirstMismatch.IsEmpty())
					{
						FirstMismatch = FString::Printf(TEXT("%s slot %d: before 0x%08x (%g), after 0x%08x (%g)"),
							*What, Slot, BeforeBits, Before[Slot], AfterBits, After[Slot]);
					}
					bCaseMismatch = true;
				}
			}
			if (bCaseMismatch)
			{
				++MismatchedCases;
				if (FirstMismatch.IsEmpty()) { FirstMismatch = What + TEXT(": wrong length"); }
			}
			++Cases;
		}

		int32 SlotsVaried(const int32 First, const int32 Last) const
		{
			int32 Count = 0;
			for (int32 Slot = First; Slot <= Last; ++Slot) { Count += bSlotVaried[Slot] ? 1 : 0; }
			return Count;
		}
	};

	/** Values a float input can take at the edges, including ones outside the contract. */
	const float EdgeFloats[] = {
		0.f, -0.f, 1.f, -1.f, 0.5f, 0.75f, 1e-7f, 599.99994f, 600.f, 600.00006f,
		1799.9999f, 1800.f, -600.f, -1e-3f, 2.5f, 1e9f, -1e9f,
		std::numeric_limits<float>::denorm_min(), std::numeric_limits<float>::max(),
		std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
		std::numeric_limits<float>::quiet_NaN(),
	};

	float PickFloat(FRandomStream& Random, const float Low, const float High)
	{
		// One draw in eight is an edge value rather than an in-range one.
		if (Random.RandRange(0, 7) == 0)
		{
			return EdgeFloats[Random.RandRange(0, UE_ARRAY_COUNT(EdgeFloats) - 1)];
		}
		return Random.FRandRange(Low, High);
	}

	double PickCoordinate(FRandomStream& Random)
	{
		switch (Random.RandRange(0, 9))
		{
		case 0: return 3000.0;
		case 1: return -3000.0;
		case 2: return 0.0;
		case 3: return static_cast<double>(Random.FRandRange(-1.e7f, 1.e7f));
		default:
			// Extra low bits so the double -> float rounding step is exercised.
			return static_cast<double>(Random.FRandRange(-4500.f, 4500.f))
				+ static_cast<double>(Random.FRand()) * 1e-6;
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPCSPLegacyEncoderInvarianceTest,
	"PCSP.ObservationContract.LegacyEncodersMatchPreRefactor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPCSPLegacyEncoderInvarianceTest::RunTest(const FString& Parameters)
{
	using namespace PCSPLegacyInvarianceTest;

	constexpr int32 NumCategories = static_cast<int32>(EPCSPAffordanceCategory::None) + 1;
	constexpr int32 NumActions = static_cast<int32>(EPCSPActionType::None) + 1;
	constexpr int32 RandomCases = 200000;

	TArray<float> Before;
	TArray<float> After;

	// ---- Mass path -------------------------------------------------------
	FBitComparison Mass;
	{
		// Every category x action x run length the fragment can hold.
		const float FixedNeeds[8] = {0.8f, 0.1f, 0.33f, 1.f, 0.f, 0.62f, 0.05f, 0.97f};
		for (int32 Category = 0; Category < NumCategories; ++Category)
		{
			for (int32 Action = 0; Action < NumActions; ++Action)
			{
				for (int32 Run = 0; Run <= 255; ++Run)
				{
					const FVector2D Unit(0.25, 0.75);
					PreRefactorMass(Unit, 123.5f, FixedNeeds, static_cast<EPCSPActionType>(Action),
						static_cast<EPCSPAffordanceCategory>(Category), static_cast<uint8>(Run), 2, 4, Before);
					CurrentMass(Unit, 123.5f, FixedNeeds, static_cast<EPCSPActionType>(Action),
						static_cast<EPCSPAffordanceCategory>(Category), static_cast<uint8>(Run), 2, 4, After);
					Mass.Add(Before, After, FString::Printf(TEXT("mass category %d action %d run %d"),
						Category, Action, Run));
				}
			}
		}

		// Every time edge value, and nearby/population pairs around the clamp.
		const int32 Counts[] = {-1, 0, 1, 2, 3, 4, 767, 768, 769, 1024, 100000, MAX_int32};
		for (const float Now : EdgeFloats)
		{
			for (const int32 Nearby : Counts)
			{
				for (const int32 Population : Counts)
				{
					const FVector2D Unit(1.0, 0.0);
					PreRefactorMass(Unit, Now, FixedNeeds, EPCSPActionType::IdleReflect,
						EPCSPAffordanceCategory::Idle, 3, Nearby, Population, Before);
					CurrentMass(Unit, Now, FixedNeeds, EPCSPActionType::IdleReflect,
						EPCSPAffordanceCategory::Idle, 3, Nearby, Population, After);
					Mass.Add(Before, After, FString::Printf(TEXT("mass now %g nearby %d population %d"),
						Now, Nearby, Population));
				}
			}
		}

		FRandomStream Random(0x50435350);
		for (int32 Case = 0; Case < RandomCases; ++Case)
		{
			const FVector2D Unit(
				static_cast<double>(Random.FRand()) + static_cast<double>(Random.FRand()) * 1e-9,
				Random.RandRange(0, 9) == 0 ? 1.0 : static_cast<double>(Random.FRand()));
			const float Now = PickFloat(Random, 0.f, 20000.f);
			float NeedValues[8];
			for (float& Value : NeedValues) { Value = PickFloat(Random, 0.f, 1.f); }
			const EPCSPActionType Action = static_cast<EPCSPActionType>(Random.RandRange(0, NumActions - 1));
			const EPCSPAffordanceCategory Category =
				static_cast<EPCSPAffordanceCategory>(Random.RandRange(0, NumCategories - 1));
			const uint8 Run = static_cast<uint8>(Random.RandRange(0, 255));
			const int32 Population = Random.RandRange(0, 9) == 0 ? Random.RandRange(-2, 1)
				: Random.RandRange(1, 4096);
			const int32 Nearby = Random.RandRange(-1, FMath::Max(Population, 1) + 2);

			PreRefactorMass(Unit, Now, NeedValues, Action, Category, Run, Nearby, Population, Before);
			CurrentMass(Unit, Now, NeedValues, Action, Category, Run, Nearby, Population, After);
			Mass.Add(Before, After, FString::Printf(TEXT("mass random case %d"), Case));
		}
	}

	// ---- Actor path ------------------------------------------------------
	FBitComparison Actor;
	{
		// Every combination of the four presence flags, zone state and neighbour count.
		for (int32 Flags = 0; Flags < 32; ++Flags)
		{
			for (int32 Category = 0; Category < NumCategories; ++Category)
			{
				for (int32 Neighbors = 0; Neighbors <= 4; ++Neighbors)
				{
					FActorWorldState State;
					State.bOwner = (Flags & 1) != 0;
					State.bWorld = (Flags & 2) != 0;
					State.bNeeds = (Flags & 4) != 0;
					State.bSocial = (Flags & 8) != 0;
					State.bOverlapsZone = (Flags & 16) != 0;
					State.OwnerLocation = FVector(1234.5, -987.25, 90.0);
					State.WorldTimeSeconds = 1234.5678;
					for (int32 i = 0; i < 8; ++i) { State.NeedValues[i] = 0.1f * (i + 1); }
					State.ZoneCategory = static_cast<EPCSPAffordanceCategory>(Category);
					State.SocialNearbyCount = 4;
					State.MeanAffinity = -0.35f;
					State.RecentInteractionRecency = 0.6f;
					for (int32 n = 0; n < Neighbors; ++n)
					{
						State.SortedOthers.Add(FVector(1000.0 * n - 500.0, 250.0 * n, 0.0));
					}
					PreRefactorActor(State, Before);
					CurrentActor(State, After);
					Actor.Add(Before, After, FString::Printf(TEXT("actor flags %d category %d neighbours %d"),
						Flags, Category, Neighbors));
				}
			}
		}

		// World time is a double in the engine; walk values that round differently as float.
		const double Times[] = {0.0, 1e-9, 599.9999999, 600.0, 600.0000001, 1799.9999999, 1800.0,
			1800.0000001, 16777216.0, 16777217.0, 123456.789012345, -5.0, 1e12};
		for (const double Time : Times)
		{
			for (int32 Nearby = -3; Nearby <= 30; ++Nearby)
			{
				FActorWorldState State;
				State.bOwner = State.bWorld = State.bNeeds = State.bSocial = true;
				State.WorldTimeSeconds = Time;
				State.SocialNearbyCount = Nearby;
				PreRefactorActor(State, Before);
				CurrentActor(State, After);
				Actor.Add(Before, After, FString::Printf(TEXT("actor time %.10g nearby %d"), Time, Nearby));
			}
		}

		FRandomStream Random(0x41435452);
		for (int32 Case = 0; Case < RandomCases; ++Case)
		{
			FActorWorldState State;
			State.bOwner = Random.RandRange(0, 15) != 0;
			State.bWorld = Random.RandRange(0, 15) != 0;
			State.bNeeds = Random.RandRange(0, 15) != 0;
			State.bSocial = Random.RandRange(0, 15) != 0;
			State.bOverlapsZone = Random.RandRange(0, 2) != 0;
			State.OwnerLocation = FVector(PickCoordinate(Random), PickCoordinate(Random), PickCoordinate(Random));
			State.WorldTimeSeconds = Random.RandRange(0, 9) == 0
				? static_cast<double>(PickFloat(Random, -100.f, 100.f))
				: static_cast<double>(Random.FRandRange(0.f, 86400.f)) + static_cast<double>(Random.FRand()) * 1e-5;
			for (float& Value : State.NeedValues) { Value = PickFloat(Random, 0.f, 1.f); }
			State.ZoneCategory = static_cast<EPCSPAffordanceCategory>(Random.RandRange(0, NumCategories - 1));
			State.SocialNearbyCount = Random.RandRange(-2, 40);
			State.MeanAffinity = PickFloat(Random, -1.f, 1.f);
			State.RecentInteractionRecency = PickFloat(Random, 0.f, 1.f);
			const int32 Neighbors = Random.RandRange(0, 5);
			for (int32 n = 0; n < Neighbors; ++n)
			{
				State.SortedOthers.Add(FVector(PickCoordinate(Random), PickCoordinate(Random), PickCoordinate(Random)));
			}
			PreRefactorActor(State, Before);
			CurrentActor(State, After);
			Actor.Add(Before, After, FString::Printf(TEXT("actor random case %d"), Case));
		}
	}

	// ---- Verdict ---------------------------------------------------------
	const auto Report = [this](const TCHAR* Name, const FBitComparison& Comparison)
	{
		FString PerSlot;
		for (int32 Slot = 0; Slot < ObsDim; ++Slot)
		{
			if (Comparison.SlotMismatches[Slot] > 0)
			{
				PerSlot += FString::Printf(TEXT(" %d:%d"), Slot, Comparison.SlotMismatches[Slot]);
			}
		}
		AddInfo(FString::Printf(TEXT("%s: %lld cases, %lld with a bit difference%s%s"), Name,
			Comparison.Cases, Comparison.MismatchedCases,
			PerSlot.IsEmpty() ? TEXT("") : TEXT("; per slot"), *PerSlot));
		if (!Comparison.FirstMismatch.IsEmpty())
		{
			AddError(FString::Printf(TEXT("%s first difference: %s"), Name, *Comparison.FirstMismatch));
		}
		TestTrue(FString::Printf(TEXT("%s encoder is bit-identical to the pre-refactor code"), Name),
			Comparison.MismatchedCases == 0);
	};
	Report(TEXT("Mass"), Mass);
	Report(TEXT("Actor"), Actor);

	// Guard against a vacuous pass: the inputs must have moved every slot the
	// encoder writes. Mass leaves 24..32 at zero; Actor leaves the three
	// neighbour action placeholders (26, 29, 32) at zero.
	TestEqual(TEXT("Mass inputs varied slots 0..23"), Mass.SlotsVaried(0, 23), 24);
	TestEqual(TEXT("Mass slots 24..32 stayed constant"), Mass.SlotsVaried(24, 32), 0);
	TestEqual(TEXT("Actor inputs varied every slot except the 3 placeholders"),
		Actor.SlotsVaried(0, ObsDim - 1), ObsDim - 3);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
