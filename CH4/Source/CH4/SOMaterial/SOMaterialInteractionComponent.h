// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SOMaterialInteractionComponent.generated.h"

class ASOMaterial;
class ACharacter;


UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class CH4_API USOMaterialInteractionComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	// Sets default values for this component's properties
	USOMaterialInteractionComponent();
	
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintCallable, Category = "Material")
	void RequestGrab();

	UFUNCTION(BlueprintCallable, Category = "Material")
	void RequestRelease();

	void ForceRelease();

	UFUNCTION(BlueprintPure, Category = "Material")
	ASOMaterial* GetCarriedMaterial() const { return CarriedMaterial; }

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION(Server, Reliable)
	void Server_Grab(ASOMaterial* Material);

	UFUNCTION(Server, Reliable)
	void Server_Release();

	void TryGrab(ASOMaterial* Material);
	void ReleaseCarried(bool bForced);

	ACharacter* GetOwnerCharacter() const;

	UPROPERTY(Replicated)
	TObjectPtr<ASOMaterial> CarriedMaterial;
		
	UPROPERTY(EditDefaultsOnly, Category = "Material")
	float MaxGrabDistance = 250.f;
};
