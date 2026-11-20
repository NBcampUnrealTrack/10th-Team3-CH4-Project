#include "Resource/SOResourceSpawnerComponent.h"

#include "Engine/DataTable.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Resource/SOResourceSpawnRow.h"
#include "SOItem/SOPickupItem.h"
#include "SOLogChannels.h"

USOResourceSpawnerComponent::USOResourceSpawnerComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

bool USOResourceSpawnerComponent::SpawnResources(int32 MatchId)
{
	ClearResources();

	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	if (!SpawnEntries)
	{
		UE_LOG(LogSOLevel, Error, TEXT("No spawn table on %s"), *GetNameSafe(GetOwner()));
		return false;
	}

	// 표가 비어 있으면 배치 안 함
	if (SpawnEntries->GetRowMap().IsEmpty())
	{
		UE_LOG(LogSOLevel, Log, TEXT("%s is empty, no resources spawned"), *GetNameSafe(SpawnEntries));
		return false;
	}

	const int32 Seed = FMath::Rand();
	FRandomStream Stream(Seed);

	TMap<FName, TArray<ATargetPoint*>> Groups;
	for (TActorIterator<ATargetPoint> It(World); It; ++It)
	{
		if (!It->ActorHasTag(SpawnPointTag))
		{
			continue;
		}

		for (const FName& Tag : It->Tags)
		{
			FString GroupName = Tag.ToString();
			if (GroupName.RemoveFromStart(GroupTagPrefix))
			{
				Groups.FindOrAdd(FName(*GroupName)).Add(*It);
			}
		}
	}

	for (TPair<FName, TArray<ATargetPoint*>>& Group : Groups)
	{
		TArray<ATargetPoint*>& Points = Group.Value;
		for (int32 Index = Points.Num() - 1; Index > 0; --Index)
		{
			Points.Swap(Index, Stream.RandRange(0, Index));
		}
	}

	int32 ExpectedCount = 0;
	SpawnEntries->ForeachRow<FSOResourceSpawnRow>(TEXT("ResourceSpawn"),
		[this, World, &Groups, &ExpectedCount](const FName& RowName, const FSOResourceSpawnRow& Row)
		{
			ExpectedCount += Row.Count;

			UClass* ResourceClass = Row.ResourceClass.LoadSynchronous();
			if (!ResourceClass)
			{
				UE_LOG(LogSOLevel, Warning, TEXT("Row %s has no class"), *RowName.ToString());
				return;
			}

			TArray<ATargetPoint*>* Points = Groups.Find(Row.Group);
			const int32 PointCount = Points ? Points->Num() : 0;
			if (PointCount < Row.Count)
			{
				UE_LOG(LogSOLevel, Error, TEXT("Row %s: not enough spawn points in %s (%d/%d)"), *RowName.ToString(), *Row.Group.ToString(), PointCount, Row.Count);
			}

			// 같은 그룹 쓰는 행끼리 위치 안 겹침
			const int32 SpawnCount = FMath::Min(PointCount, Row.Count);
			for (int32 Index = 0; Index < SpawnCount; ++Index)
			{
				const FTransform SpawnTransform = Points->Pop()->GetActorTransform();
				AActor* Resource = World->SpawnActorDeferred<AActor>(ResourceClass, SpawnTransform, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn);
				if (!Resource)
				{
					continue;
				}

				ASOPickupItem* Pickup = Cast<ASOPickupItem>(Resource);
				if (Pickup && Row.Quantity > 0)
				{
					Pickup->SetQuantity(Row.Quantity);
				}

				Resource->FinishSpawning(SpawnTransform);
				Resources.Add(Resource);
			}
		});

	UE_LOG(LogSOLevel, Log, TEXT("Match %d: spawned %d/%d resources (seed %d)"), MatchId, Resources.Num(), ExpectedCount, Seed);
	return Resources.Num() == ExpectedCount;
}

void USOResourceSpawnerComponent::ClearResources()
{
	for (AActor* Resource : Resources)
	{
		if (IsValid(Resource))
		{
			Resource->Destroy();
		}
	}
	Resources.Reset();
}

TArray<AActor*> USOResourceSpawnerComponent::GetResources() const
{
	TArray<AActor*> ValidResources;
	for (AActor* Resource : Resources)
	{
		if (IsValid(Resource))
		{
			ValidResources.Add(Resource);
		}
	}
	return ValidResources;
}
