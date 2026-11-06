#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SOResourceSpawnerComponent.generated.h"

class UDataTable;

// 태그 붙은 TargetPoint 중에서 위치 랜덤 선택
UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class CH4_API USOResourceSpawnerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USOResourceSpawnerComponent();

	// 이전 배치 지우고 새로 배치. 수량 못 맞추면 false
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Resource")
	bool SpawnResources(int32 MatchId, int32 TotalCount);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Resource")
	void ClearResources();

	UFUNCTION(BlueprintPure, Category = "Resource")
	TArray<AActor*> GetResources() const;

protected:
	UPROPERTY(EditAnywhere, Category = "Resource", meta = (RequiredAssetDataTags = "RowStructure=/Script/CH4.SOResourceSpawnRow"))
	TObjectPtr<UDataTable> SpawnEntries;

	UPROPERTY(EditAnywhere, Category = "Resource")
	FName SpawnPointTag = TEXT("ResourceSpawn");

private:
	bool PickClasses(int32 TotalCount, FRandomStream& Stream, TArray<UClass*>& OutClasses) const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> Resources;
};
