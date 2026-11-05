// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Kismet/KismetSystemLibrary.h"

#include "SOParkourComponent.generated.h"

UENUM(BlueprintType)
enum class EParkourArrowType : uint8
{
	Center = 0, Ceil, Floor, Left, Right, Land, Max,
};

UENUM(BlueprintType)
enum class EParkourType : uint8
{
	Ledge = 0, 
	Climb, 
	Max UMETA(Hiddent),
};

USTRUCT(BlueprintType)
struct FParkourData : public FTableRowBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere)
	EParkourType Type;

	UPROPERTY(EditAnywhere)
	FName SectionName = NAME_None;

	UPROPERTY(EditAnywhere)
	float PlayRatio = 1.0f;

	UPROPERTY(EditAnywhere)
	float MinDistance;

	UPROPERTY(EditAnywhere)
	float MaxDistance;

	UPROPERTY(EditAnywhere)
	float MinHeight;

	UPROPERTY(EditAnywhere)
	float MaxHeight;

	UPROPERTY(EditAnywhere)
	bool bFixedCamera;

public:
	//void PlayeMontage(class Acharacter* InCharacter);
};

UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class CH4_API USOParkourComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	// Sets default values for this component's properties
	USOParkourComponent();

protected:
	UPROPERTY(EditAnywhere, Category = "Parkour | Data")
	FParkourData ClimbData;
	
	UPROPERTY(EditAnywhere, Category = "Parkour | Data")
	FParkourData LedgeData;

protected:
	virtual void BeginPlay() override;

public:	
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION()
	bool IsExecuting() const { return Type != EParkourType::Max; }

private:
	UPROPERTY(EditAnywhere, Category = "Trace")
	float TraceDistance = 250.0f;

	UPROPERTY(EditAnywhere, Category = "Trace")
	TEnumAsByte<EDrawDebugTrace::Type> DebugType;

	UPROPERTY(EditAnywhere, Category = "Trace")
	float AvailableFrontAngle = 15;

	float NormalTolerance = 0.05f;
private:
	void LineTrace(EParkourArrowType InType);

private:
	void ResetObstacle();

	void CheckTrace_Center();
	void CheckTrace_Ceil();
	void CheckTrace_Floor();
	void CheckTrace_LeftRight();
		
private:
	bool Check_Obstacle();

public:
	bool DoParkour();
	void End_DoParkour();

private:
	bool Check_ClimbMode() const;
	bool Check_LedgMode() const;
	bool Check_Common(const FParkourData& InData) const;
	
	void DoParkour_Climb();
	void DoParkour_Ledge();
	
	void End_DoParkour_Climb();
	void End_DoParkour_Ledge();

private:
	TObjectPtr<class ASOPlayerCharacter> OwnerCharacter;
	TArray<TObjectPtr<class UArrowComponent>> Arrows;

	FHitResult HitResults[(int32)EParkourArrowType::Max];

private:
	AActor* HitObstacle;
	FVector HitObstacleExtent;
	float HitDistance = 0.0f;
	float ToFrontYaw = 0.0f;
	float HitObstacleTop = 0.0f;

private:
	EParkourType Type;
};
