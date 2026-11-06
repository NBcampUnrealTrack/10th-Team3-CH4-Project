#include "Resource/SOResourceSpawnerComponent.h"

#include "Engine/DataTable.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Resource/SOResourceSpawnRow.h"
#include "SOLogChannels.h"

USOResourceSpawnerComponent::USOResourceSpawnerComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

bool USOResourceSpawnerComponent::SpawnResources(int32 MatchId, int32 TotalCount)
{
	ClearResources();

	UWorld* World = GetWorld();
	if (!World || TotalCount <= 0)
	{
		return false;
	}

	// 표가 비어 있으면 배치 안 함
	if (SpawnEntries && SpawnEntries->GetRowMap().IsEmpty())
	{
		UE_LOG(LogSOLevel, Log, TEXT("%s is empty, no resources spawned"), *GetNameSafe(SpawnEntries));
		return false;
	}

	TArray<ATargetPoint*> SpawnPoints;
	for (TActorIterator<ATargetPoint> It(World); It; ++It)
	{
		if (It->ActorHasTag(SpawnPointTag))
		{
			SpawnPoints.Add(*It);
		}
	}

	if (SpawnPoints.Num() < TotalCount)
	{
		UE_LOG(LogSOLevel, Error, TEXT("Not enough spawn points: %d/%d (tag %s)"), SpawnPoints.Num(), TotalCount, *SpawnPointTag.ToString());
		return false;
	}

	const int32 Seed = FMath::Rand();
	FRandomStream Stream(Seed);

	TArray<UClass*> Classes;
	if (!PickClasses(TotalCount, Stream, Classes))
	{
		return false;
	}

	for (int32 Index = SpawnPoints.Num() - 1; Index > 0; --Index)
	{
		SpawnPoints.Swap(Index, Stream.RandRange(0, Index));
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

	for (int32 Index = 0; Index < TotalCount; ++Index)
	{
		if (AActor* Resource = World->SpawnActor<AActor>(Classes[Index], SpawnPoints[Index]->GetActorTransform(), SpawnParams))
		{
			Resources.Add(Resource);
		}
	}

	UE_LOG(LogSOLevel, Log, TEXT("Match %d: spawned %d/%d resources (seed %d)"), MatchId, Resources.Num(), TotalCount, Seed);
	return Resources.Num() == TotalCount;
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

bool USOResourceSpawnerComponent::PickClasses(int32 TotalCount, FRandomStream& Stream, TArray<UClass*>& OutClasses) const
{
	if (!SpawnEntries)
	{
		UE_LOG(LogSOLevel, Error, TEXT("No spawn table on %s"), *GetNameSafe(GetOwner()));
		return false;
	}

	struct FEntry
	{
		UClass* Class = nullptr;
		float Weight = 0.f;
		int32 MaxCount = 0;
		int32 Count = 0;
	};

	TArray<FEntry> Entries;
	SpawnEntries->ForeachRow<FSOResourceSpawnRow>(TEXT("ResourceSpawn"),
		[&Entries, &OutClasses](const FName& RowName, const FSOResourceSpawnRow& Row)
		{
			UClass* ResourceClass = Row.ResourceClass.LoadSynchronous();
			if (!ResourceClass)
			{
				UE_LOG(LogSOLevel, Warning, TEXT("Row %s has no class"), *RowName.ToString());
				return;
			}

			FEntry& Entry = Entries.AddDefaulted_GetRef();
			Entry.Class = ResourceClass;
			Entry.Weight = Row.Weight;
			Entry.MaxCount = Row.MaxCount;
			for (int32 Index = 0; Index < Row.MinCount; ++Index)
			{
				OutClasses.Add(ResourceClass);
				++Entry.Count;
			}
		});

	if (OutClasses.Num() > TotalCount)
	{
		UE_LOG(LogSOLevel, Error, TEXT("MinCount sum %d exceeds total %d"), OutClasses.Num(), TotalCount);
		return false;
	}

	while (OutClasses.Num() < TotalCount)
	{
		float TotalWeight = 0.f;
		for (const FEntry& Entry : Entries)
		{
			if (Entry.Weight > 0.f && (Entry.MaxCount <= 0 || Entry.Count < Entry.MaxCount))
			{
				TotalWeight += Entry.Weight;
			}
		}

		if (TotalWeight <= 0.f)
		{
			UE_LOG(LogSOLevel, Error, TEXT("Can't fill %d resources (filled %d)"), TotalCount, OutClasses.Num());
			return false;
		}

		float Roll = Stream.FRandRange(0.f, TotalWeight);
		for (FEntry& Entry : Entries)
		{
			if (Entry.Weight <= 0.f || (Entry.MaxCount > 0 && Entry.Count >= Entry.MaxCount))
			{
				continue;
			}

			Roll -= Entry.Weight;
			if (Roll <= 0.f)
			{
				OutClasses.Add(Entry.Class);
				++Entry.Count;
				break;
			}
		}
	}

	return true;
}
