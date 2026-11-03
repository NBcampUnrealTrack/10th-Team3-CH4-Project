// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SOMaterial.generated.h"

class UStaticMeshComponent;
class ACharacter;

UENUM(BlueprintType)
enum class EMaterialState : uint8
{
	Free,
	Carried,
	Supported,
	Joined,
	Cantilever
};


UCLASS()
class CH4_API ASOMaterial : public AActor
{
	GENERATED_BODY()
	
public:	
	// Sets default values for this actor's properties
	ASOMaterial();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintCallable, Category = "Material")
	void SetState(EMaterialState NewState, ACharacter* NewLeader);

	UFUNCTION(BlueprintPure, Category = "Material")
	EMaterialState GetState() const { return State; }

	UFUNCTION(BlueprintPure, Category = "Material")
	ACharacter* GetLeader() const { return Leader; }

	UFUNCTION(BlueprintPure, Category = "Material")
	ACharacter* GetAssistant() const { return Assistant; }

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Material")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	UPROPERTY(ReplicatedUsing = OnRep_State)
	EMaterialState State;

	UPROPERTY(ReplicatedUsing = OnRep_Leader)
	ACharacter* Leader;

	UPROPERTY(Replicated)
	ACharacter* Assistant;

	UFUNCTION()
	void OnRep_State();

	UFUNCTION()
	void OnRep_Leader();

	void ApplyState();

	USceneComponent* FindGrabPoint(ACharacter* Character) const;

private:
	bool bDropDiagArmed = false;
	void LogDropDiag(const TCHAR* Event, const FString& Detail = FString()) const;

protected:
	virtual void OnRep_ReplicatedMovement() override;
	virtual void OnRep_AttachmentReplication() override;

};
