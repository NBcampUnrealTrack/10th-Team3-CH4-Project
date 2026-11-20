#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SOResourceSpawnerComponent.generated.h"

class UDataTable;

// 그룹 태그 붙은 TargetPoint 중에서 위치 랜덤 선택
UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class CH4_API USOResourceSpawnerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USOResourceSpawnerComponent();

	// 이전 배치 지우고 그룹마다 새로 배치. 개수 못 맞추면 false
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Resource")
	bool SpawnResources(int32 MatchId);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Resource")
	void ClearResources();

	UFUNCTION(BlueprintPure, Category = "Resource")
	TArray<AActor*> GetResources() const;

protected:
	UPROPERTY(EditAnywhere, Category = "Resource", meta = (RequiredAssetDataTags = "RowStructure=/Script/CH4.SOResourceSpawnRow"))
	TObjectPtr<UDataTable> SpawnEntries;

	UPROPERTY(EditAnywhere, Category = "Resource")
	FName SpawnPointTag = TEXT("ResourceSpawn");

	// 그룹 태그 접두사. 예) RG_Z1_Street
	UPROPERTY(EditAnywhere, Category = "Resource")
	FString GroupTagPrefix = TEXT("RG_");

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> Resources;
};
