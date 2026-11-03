// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SOPickupItem.generated.h"

class UStaticMeshComponent;

UCLASS()
class CH4_API ASOPickupItem : public AActor
{
	GENERATED_BODY()
	
public:	
	// Sets default values for this actor's properties
	ASOPickupItem();

protected:
	// Called when the game starts or when spawned
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Pickup")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	UPROPERTY(EditAnywhere, Replicated, Category = "Pickup")
	FName ItemID;

	UPROPERTY(EditAnywhere, Replicated, Category = "Pickup")
	int32 Quantity = 1;

	UPROPERTY(EditAnywhere, Replicated, Category = "Pickup")
	int32 RemainingAmount = 0;

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	
	UFUNCTION(BlueprintPure, Category = "Pickup")	
	FName GetItemID() const { return ItemID; }

	UFUNCTION(BlueprintPure, Category = "Pickup")
	int32 GetQuantity() const { return Quantity; }

	UFUNCTION(BlueprintPure, Category = "Pickup")	
	int32 GetRemainingAmount() const { return RemainingAmount; }

	void SetQuantity(int32 NewQuantity);

	void InitItem(FName NewItemID, int32 NewQuantity, int32 NewRemainingAmount);


};
