// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SOHoldingPipeComponent.generated.h"


UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class CH4_API USOHoldingPipeComponent : public UActorComponent
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FSOTraversalUprightTest;
#endif

public:	
	// Sets default values for this component's properties
	USOHoldingPipeComponent();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

public:
	bool TryGrab();

	void GrabPipe();

	bool IsPipeInFront();

	void ExitPipe();

	bool GetbHasPipe() { return bHasPipe; }

protected:
	UPROPERTY(ReplicatedUsing = OnRep_GrabPipe, BlueprintReadOnly)
	uint8 bHasPipe : 1;

	// Extra visual adjustment after compensating for the capsule's pipe clearance.
	// Positive values move the hands closer to the pipe; negative values move them back.
	UPROPERTY(EditAnywhere, Category = "Pipe Climbing", meta = (Units = "cm"))
	float PipeGripForwardOffset = 0.f;

private:
	UPROPERTY()
	class ASOPlayerCharacter* OwnerActor;

	UPROPERTY()
	TObjectPtr<AActor> CurrentPipe;

	void SetPipeMeshOffsetEnabled(bool bEnabled);
	FVector AppliedPipeMeshOffset = FVector::ZeroVector;
	bool bPipeMeshOffsetApplied = false;
	
protected:
	UFUNCTION()
	void OnRep_GrabPipe();

	UFUNCTION(Server, Reliable)
	void Server_GrabPipe(FVector TargetLoc, FRotator TargetRot, AActor* GrabbedPipe);

	UFUNCTION(Server, Reliable)
	void Server_ExitPipe();
};
