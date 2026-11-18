// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SOBackpack.generated.h"

class USOInventoryComponent;
class UStaticMeshComponent;

UCLASS()
class CH4_API ASOBackpack : public AActor
{
	GENERATED_BODY()
	
public:	
	// Sets default values for this actor's properties
	ASOBackpack();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	// Called when the game starts or when spawned
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Backpack")
	TObjectPtr<UStaticMeshComponent> MeshComponent;

	UPROPERTY(VisibleAnywhere, Category = "Backpack")
	TObjectPtr<USOInventoryComponent> InventoryComponent;

	// 멨을 때 메는 사람 루트(캡슐 중심) 기준 위치. 메시 등판 = +X
	UPROPERTY(EditDefaultsOnly, Category = "Backpack")
	FTransform EquipOffset = FTransform(FVector(-24.f, 0.f, -8.f));

	UPROPERTY(ReplicatedUsing = OnRep_IsEquipped)
	bool bIsEquipped = false;

public:
	UFUNCTION(BlueprintPure, Category = "Backpack")
	USOInventoryComponent* GetInventoryComponent() const { return InventoryComponent; }

	UFUNCTION()
	void OnRep_IsEquipped();

	void Equip(AActor* Wearer);

private:
	void ApplyEquippedState(bool bNewIsEquipped);
};
