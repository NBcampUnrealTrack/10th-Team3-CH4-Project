#pragma once

#include "CoreMinimal.h"
#include "Environment/SOPushParams.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "SOEnvironmentLibrary.generated.h"

class APawn;
class UPrimitiveComponent;

UCLASS()
class CH4_API USOEnvironmentLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// 건물이나 접합된 자재를 잡고 있으면 true. 로프는 제외
	UFUNCTION(BlueprintPure, Category = "Environment")
	static bool IsHoldingFixed(APawn* Pawn);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Environment")
	static bool PushPawn(APawn* Pawn, const FSOPushParams& PushParams);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Environment")
	static bool PushComponent(UPrimitiveComponent* Component, const FSOPushParams& PushParams);

	// 살아 있는 플레이어만
	static void GetAlivePawns(const UWorld* World, TArray<APawn*>& OutPawns);

	// 범위 안에서 물리 시뮬 중인 물체
	static void GetPhysicsBodies(const UWorld* World, const FVector& Center, const FQuat& Rotation, const FVector& Extent, TArray<UPrimitiveComponent*>& OutComponents);
};
