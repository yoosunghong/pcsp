#include "PCSPObservationComponent.h"
#include "PCSPObservationContract.h"
#include "PCSPNeedsComponent.h"
#include "PCSPSocialContextComponent.h"
#include "PCSPAffordanceSubsystem.h"
#include "PCSPAffordanceZone.h"
#include "PCSPTypes.h"
#include "PCSPSpatialQuerySubsystem.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/BoxComponent.h"
#include "Kismet/GameplayStatics.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

// ---------------------------------------------------------------------------
// v3 observation layout (33 floats, 4-agent training format)
//
//  [0:2]   position_xy   — normalized to [0,1] over a 6000 UU district
//  [2]     time          — fraction of synthetic day [0,1]
//  [3:11]  needs         — 8 need values [0,1]
//  [11:19] zone_onehot   — 8 affordance categories (current zone, or all-zero)
//  [19:22] social        — (nearby_norm, mean_affinity, recency)
//  [22:24] routine       — sin/cos of a 24-h behavioural cycle
//  [24:33] neighbors     — 3 nearest agents × (rel_x, rel_y, action_norm)
// ---------------------------------------------------------------------------

static constexpr int32 ActorObservationDim = 33;

UPCSPObservationComponent::UPCSPObservationComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	ObservationDim = ActorObservationDim;
}

void UPCSPObservationComponent::BeginPlay()
{
	Super::BeginPlay();
	if (AActor* Owner = GetOwner())
	{
		Needs  = Owner->FindComponentByClass<UPCSPNeedsComponent>();
		Social = Owner->FindComponentByClass<UPCSPSocialContextComponent>();
	}
	LastObservation.Init(0.f, ActorObservationDim);
}

const TArray<float>& UPCSPObservationComponent::BuildObservation()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(PCSP_Observation_Build);

	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();

	// Gather world state here; the slot layout itself lives in
	// PCSPObservationContract::BuildLegacyActorObservation so the contract test
	// exercises exactly what this component sends to the policy.
	PCSPObservationContract::FLegacyActorInputs Inputs;
	Inputs.bHasOwner = Owner != nullptr;
	Inputs.bHasWorld = World != nullptr;
	if (Owner) { Inputs.Location = Owner->GetActorLocation(); }
	if (World) { Inputs.TimeSeconds = static_cast<float>(World->GetTimeSeconds()); }

	// [3:11] needs (8)
	if (Needs)
	{
		Inputs.bHasNeeds = true;
		for (int32 i = 0; i < static_cast<int32>(EPCSPNeed::Count); ++i)
		{
			Inputs.Needs[i] = Needs->GetNeed(static_cast<EPCSPNeed>(i));
		}
	}

	const bool bCityMode = PCSPObservationContract::GetObservationMode()
		== PCSPObservationContract::EObservationMode::City;
	const bool bBuildAlternate = PCSPObservationContract::ShouldLogObservations()
		&& PCSPObservationContract::ShouldLogAlternateObservation();
	const bool bNeedCityState = bCityMode || bBuildAlternate;
	TArray<PCSPObservationContract::FCityZone> CityZones;

	// [11:19] category of the first zone whose box the agent overlaps
	if (Owner && World)
	{
		UPCSPAffordanceSubsystem* Sub = World->GetSubsystem<UPCSPAffordanceSubsystem>();
		if (Sub)
		{
			if (bNeedCityState)
			{
				for (const TWeakObjectPtr<APCSPAffordanceZone>& Weak : Sub->GetAllZones())
				{
					if (const APCSPAffordanceZone* Zone = Weak.Get())
					{
						CityZones.Add({Zone->Category, FVector2D(Zone->GetActorLocation())});
					}
				}
			}
			for (const TWeakObjectPtr<APCSPAffordanceZone>& Weak : Sub->GetAllZones())
			{
				APCSPAffordanceZone* Zone = Weak.Get();
				if (!Zone) { continue; }
				UBoxComponent* Box = Zone->Bounds;
				if (Box && Box->IsOverlappingActor(Owner))
				{
					Inputs.ZoneCategory = Zone->Category;
					break;
				}
			}
		}
	}

	// [19:22] social summary
	if (Social)
	{
		const FPCSPSocialSummary& S = Social->GetSummary();
		Inputs.bHasSocial = true;
		Inputs.SocialNearbyCount = static_cast<float>(S.NearbyCount);
		Inputs.MeanAffinity = S.MeanAffinity;
		Inputs.RecentInteractionRecency = S.RecentInteractionRecency;
	}

	// [24:33] 3 nearest neighbours.
	// Collect all PCSP characters in the world, sort by distance, take closest 3.
	TArray<AActor*> Others;
	{
		bool bUsedAsyncResult = false;
		if (Owner && World && UPCSPSpatialQuerySubsystem::IsAsyncEnabled())
		{
			if (const UPCSPSpatialQuerySubsystem* Spatial =
				World->GetSubsystem<UPCSPSpatialQuerySubsystem>())
			{
				TArray<AActor*> Nearby;
				bUsedAsyncResult = Spatial->GetQueryResult(Owner, Nearby, Others);
			}
		}
		if (Owner && World && !bUsedAsyncResult)
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(PCSP_Spatial_NearestNeighbors_Legacy);
			UGameplayStatics::GetAllActorsOfClass(World, ACharacter::StaticClass(), Others);
			Others.Remove(Owner);
			const FVector SelfLoc = Owner->GetActorLocation();
			Others.Sort([&](const AActor& A, const AActor& B) {
				return FVector::DistSquared(SelfLoc, A.GetActorLocation())
				     < FVector::DistSquared(SelfLoc, B.GetActorLocation());
			});
		}

		constexpr int32 MaxNeighbors = 3;
		for (int32 n = 0; n < MaxNeighbors && Others.IsValidIndex(n); ++n)
		{
			Inputs.NeighborLocations.Add(Others[n]->GetActorLocation());
		}
	}

	LastAlternateObservation.Reset();
	LastAlternateObsMode = nullptr;
	if (!bNeedCityState)
	{
		PCSPObservationContract::BuildLegacyActorObservation(Inputs, LastObservation);
		LastObsMode = PCSPObservationContract::LegacyActorObsMode;
		return LastObservation;
	}

	// Candidate city encoder (CityObsMode): the same world state as a self-plus-three-nearest v3
	// scene in the district frame the zones span.
	PCSPObservationContract::FCityInputs City;
	{
		using namespace PCSPObservationContract;
		FCityFrame Frame;
		Frame.BuildFromZones(CityZones);
		const FVector2D Location2D(Inputs.Location);
		City.UnitPosition = Frame.ToUnit(Location2D);
		City.TimeSeconds = Inputs.TimeSeconds;
		for (int32 Index = 0; Index < NumNeeds; ++Index)
		{
			City.Needs[Index] = Inputs.bHasNeeds ? Inputs.Needs[Index] : 1.f;
		}
		City.NearestObject = NearestCityObject(Location2D, CityZones);
		City.LastRawAction = LastRawAction;
		City.RawRepeatRun = RawRepeatRun;

		// The three nearest PCSP agents (Others is nearest first), then ordered by
		// name: Actor agents have no numeric index, and v3 orders agents by index.
		TArray<const AActor*, TInlineAllocator<CityNeighborCount>> Nearest;
		for (const AActor* Other : Others)
		{
			if (Nearest.Num() >= CityNeighborCount) { break; }
			if (Other && Other->FindComponentByClass<UPCSPObservationComponent>())
			{
				Nearest.Add(Other);
			}
		}
		Nearest.Sort([](const AActor& A, const AActor& B)
		{
			return A.GetFName().LexicalLess(B.GetFName());
		});
		for (const AActor* Other : Nearest)
		{
			FCityNeighbor& Neighbor = City.Neighbors.AddDefaulted_GetRef();
			const FVector2D OtherLocation(Other->GetActorLocation());
			Neighbor.UnitPosition = Frame.ToUnit(OtherLocation);
			Neighbor.ChebyshevDistance = CityChebyshevDistance(Location2D, OtherLocation);
			Neighbor.LastRawAction =
				Other->FindComponentByClass<UPCSPObservationComponent>()->GetLastRawAction();
		}
	}

	if (bCityMode)
	{
		PCSPObservationContract::BuildCityObservation(City, LastObservation);
		LastObsMode = PCSPObservationContract::CityObsMode;
		if (bBuildAlternate)
		{
			PCSPObservationContract::BuildLegacyActorObservation(Inputs, LastAlternateObservation);
			LastAlternateObsMode = PCSPObservationContract::LegacyActorObsMode;
		}
	}
	else
	{
		PCSPObservationContract::BuildLegacyActorObservation(Inputs, LastObservation);
		LastObsMode = PCSPObservationContract::LegacyActorObsMode;
		PCSPObservationContract::BuildCityObservation(City, LastAlternateObservation);
		LastAlternateObsMode = PCSPObservationContract::CityObsMode;
	}
	return LastObservation;
}

void UPCSPObservationComponent::NotePolicyDecision(const int32 RawActionIndex)
{
	const int32 Previous = PCSPObservationContract::CityRawAction(LastRawAction);
	const int32 Current = PCSPObservationContract::CityRawAction(RawActionIndex);
	RawRepeatRun = Previous == Current
		? FMath::Min(RawRepeatRun + 1, PCSPObservationContract::MaxNovelSteps) : 0;
	LastRawAction = RawActionIndex;
}
