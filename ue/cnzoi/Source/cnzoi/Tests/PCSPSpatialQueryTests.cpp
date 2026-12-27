#include "Misc/AutomationTest.h"
#include "Math/RandomStream.h"
#include "Sim/PCSPSpatialQuerySubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPCSPSpatialGridTest, "PCSP.Spatial.GridMatchesFullScan",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPCSPSpatialGridTest::RunTest(const FString& Parameters)
{
	using FSubsystem = UPCSPSpatialQuerySubsystem;
	FRandomStream Random(7);
	// Sparse to crowded, including fewer agents than the candidate list holds.
	for (const int32 Count : {1, 2, 5, 40, 300})
	{
		for (const float HalfSize : {500.f, 5000.f, 40000.f})
		{
			TArray<FSubsystem::FSnapshotEntry> Snapshot;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				Snapshot.Add({FVector3f(Random.FRandRange(-HalfSize, HalfSize),
					Random.FRandRange(-HalfSize, HalfSize), Random.FRandRange(-200.f, 200.f)), 800.f});
			}
			const FSubsystem::FJobResult Result = FSubsystem::BuildGridResults(Snapshot, 800.f);
			for (int32 Owner = 0; Owner < Count; ++Owner)
			{
				TArray<int32> Order;
				TSet<int32> Nearby;
				auto DistSq = [&](const int32 Index)
				{
					return FVector3f::DistSquared(Snapshot[Owner].Position, Snapshot[Index].Position);
				};
				for (int32 Index = 0; Index < Count; ++Index)
				{
					if (Index == Owner) { continue; }
					Order.Add(Index);
					if (DistSq(Index) <= FMath::Square(800.f)) { Nearby.Add(Index); }
				}
				Order.Sort([&](const int32 A, const int32 B) { return DistSq(A) < DistSq(B); });
				Order.SetNum(FMath::Min(Order.Num(), FSubsystem::NearestCandidateCount));
				const FString Label = FString::Printf(TEXT("n=%d half=%.0f owner=%d"), Count, HalfSize, Owner);
				TestTrue(Label + TEXT(" nearest"), Result.PerActor[Owner].Nearest == Order);
				const TSet<int32> Got(Result.PerActor[Owner].Nearby);
				TestTrue(Label + TEXT(" nearby"), Got.Num() == Nearby.Num() && Got.Includes(Nearby));
			}
		}
	}
	return true;
}
#endif
