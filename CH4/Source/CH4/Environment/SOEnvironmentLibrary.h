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
	// 파이프를 잡고 있으면 true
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

	// 바람·파도·물살이 물체를 미는 거리. 콘솔 so.Hazard.PlankRange 가 0 이상이면 그 값, 아니면 밸런스 값 (0 이하 = 제한 없음)
	static float GetHazardBodyRange(float BalanceRange);

	// 살아 있는 플레이어 중 누구라도 Range 안에 있으면 true. Range 가 0 이하이거나 살아 있는 플레이어가 없으면 항상 true
	static bool IsNearAlivePlayer(const UWorld* World, const FBox& Bounds, float Range);

	// 살아 있는 플레이어 누구에게서도 Range 보다 먼 물체를 뺀다 (멀리 있는 물체를 깨우지 않으려고)
	static void KeepBodiesNearPlayers(const UWorld* World, TArray<UPrimitiveComponent*>& InOutComponents, float Range);
};
