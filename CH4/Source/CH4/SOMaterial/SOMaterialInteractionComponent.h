// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SOMaterialInteractionComponent.generated.h"

class ASOMaterial;
class ACharacter;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSupportChanged, bool, bIsSupporting);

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

	UFUNCTION(BlueprintCallable, Category = "Material")
	void RequestToggleSupport();

	UFUNCTION(BlueprintPure, Category = "Material")
	ASOMaterial* GetSupportedMaterial() const { return SupportedMaterial; }

	UFUNCTION(BlueprintPure, Category = "Material")
	bool IsSupporting() const { return SupportedMaterial != nullptr; }

	UPROPERTY(BlueprintAssignable, Category = "Material")
	FOnSupportChanged OnSupportChanged;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION(Server, Reliable)
	void Server_Grab(ASOMaterial* Material);

	UFUNCTION(Server, Reliable)
	void Server_Release();

	void TryGrab(ASOMaterial* Material);
	void ReleaseCarried(bool bForced);

	UFUNCTION(Server, Reliable)
	void Server_BeginSupport();

	UFUNCTION(Server, Reliable)
	void Server_EndSupport();

	void BeginSupport();
	void EndSupport();
	void CheckSupportMove();
	void NotifySupportChanged();

	UFUNCTION()
	void OnRep_SupportedMaterial();

	ACharacter* GetOwnerCharacter() const;

	UPROPERTY(Replicated)
	TObjectPtr<ASOMaterial> CarriedMaterial;
		
	UPROPERTY(EditDefaultsOnly, Category = "Material")
	float MaxGrabDistance = 250.f;

	UPROPERTY(ReplicatedUsing = OnRep_SupportedMaterial)
	TObjectPtr<ASOMaterial> SupportedMaterial;

	UPROPERTY(EditDefaultsOnly, Category = "Material")
	float MaxSupportMoveDistance = 100.f;

	UPROPERTY(EditDefaultsOnly, Category = "Material")
	float SupportCheckInterval = 0.25f;

	FVector SupportStartLocation = FVector::ZeroVector;
	FTimerHandle SupportCheckTimer;
};
