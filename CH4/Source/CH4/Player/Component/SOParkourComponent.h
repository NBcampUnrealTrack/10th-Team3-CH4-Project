// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SOParkourComponent.generated.h"

class ACharacter;

UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class CH4_API USOParkourComponent : public UActorComponent  
{
	GENERATED_BODY()

#if WITH_DEV_AUTOMATION_TESTS
	friend class FSOTraversalUprightTest;
#endif

public:
	USOParkourComponent();

	virtual void BeginPlay() override;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

private:
	UPROPERTY()
	TObjectPtr<ACharacter> OwnerActor;

	UPROPERTY(ReplicatedUsing = OnRep_InGrabbed, BlueprintReadOnly, meta = (AllowPrivateAccess = "true"))
	uint8 bIsGrabbed : 1;

	FVector TargetGrabLocation;
	FRotator TargetGrabRotation;

	FTimerHandle GrabTraceTimerHandle;
	FTimerHandle GrabTransitionTimerHandle;

public:
	void SetbIsGrabbed(bool Temp) { bIsGrabbed = Temp; }
	bool GetbIsGrabbed() { return bIsGrabbed; }
	void StartGrabTrace();
	void DetachLedge();
	void StopGrabTrace();

private:
	void GrabTrace();

	void UpdateGrabTransition();
	
	UFUNCTION()
	void OnRep_InGrabbed();

	UFUNCTION(Server, Reliable)
	void Server_Grab(FVector GrabLocation, FRotator GrabRotation);

	UFUNCTION(Server, Reliable)
	void Server_StopGrab();
};
