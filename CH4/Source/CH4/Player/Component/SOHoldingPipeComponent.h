// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SOHoldingPipeComponent.generated.h"


UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class CH4_API USOHoldingPipeComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	// Sets default values for this component's properties
	USOHoldingPipeComponent();

protected:
	virtual void BeginPlay() override;

public:
	bool TryGrab();

	void GrabPipe();

	bool IsPipeInFront();

	void ExitPipe();

private:
	UPROPERTY()
	class ASOPlayerCharacter* OwnerActor;

	UPROPERTY()
	TObjectPtr<AActor> CurrentPipe;
	
};
