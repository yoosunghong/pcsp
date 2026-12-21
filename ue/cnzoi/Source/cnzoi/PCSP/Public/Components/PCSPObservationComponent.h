#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PCSPObservationComponent.generated.h"

class UPCSPNeedsComponent;
class UPCSPSocialContextComponent;

UCLASS(ClassGroup=(PCSP), meta=(BlueprintSpawnableComponent))
class CNZOI_API UPCSPObservationComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPCSPObservationComponent();

	virtual void BeginPlay() override;

	// Assemble a fixed-length, normalized observation vector.
	UFUNCTION(BlueprintCallable, Category="PCSP|Observation")
	const TArray<float>& BuildObservation();

	UFUNCTION(BlueprintCallable, Category="PCSP|Observation")
	const TArray<float>& GetLastObservation() const { return LastObservation; }

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="PCSP|Observation")
	int32 ObservationDim = 40;

	/** Name of the encoder that built the last observation (`legacy_actor` or PCSPObservationContract::CityObsMode). */
	const TCHAR* GetLastObsMode() const { return LastObsMode; }

	/** The same state through the other encoder; empty unless pcsp.TrajectoryLogObservations is 2. */
	const TArray<float>& GetLastAlternateObservation() const { return LastAlternateObservation; }
	const TCHAR* GetLastAlternateObsMode() const { return LastAlternateObsMode; }

	/**
	 * Tell the component which raw model index (0..19, or INDEX_NONE when no model
	 * chose the action) the decision that used the last observation produced. The
	 * city encoder reads it for this agent and for its neighbours.
	 */
	void NotePolicyDecision(int32 RawActionIndex);
	int32 GetLastRawAction() const { return LastRawAction; }

protected:
	UPROPERTY() TObjectPtr<UPCSPNeedsComponent> Needs;
	UPROPERTY() TObjectPtr<UPCSPSocialContextComponent> Social;

	TArray<float> LastObservation;
	const TCHAR* LastObsMode = nullptr;
	TArray<float> LastAlternateObservation;
	const TCHAR* LastAlternateObsMode = nullptr;

	int32 LastRawAction = INDEX_NONE;
	/** v3 repeat counter over raw indices; see FPCSPMassHistoryFragment::RawRepeatRun. */
	int32 RawRepeatRun = 0;
};
