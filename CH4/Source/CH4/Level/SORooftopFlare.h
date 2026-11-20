#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SORooftopFlare.generated.h"

class USphereComponent;
class UStaticMeshComponent;

// 옥상 조명탄. 범위에 들어오면 바로 클리어
UCLASS()
class CH4_API ASORooftopFlare : public AActor
{
	GENERATED_BODY()

public:
	ASORooftopFlare();

	// 범위 안에 있고 살아 있는 플레이어만
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Level")
	bool TryActivate(APawn* Activator, int32 MatchId);

	UFUNCTION(BlueprintPure, Category = "Level")
	bool IsInRange(const APawn* Pawn) const;

protected:
	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level")
	TObjectPtr<UStaticMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Level")
	TObjectPtr<USphereComponent> InteractionRange;
};
