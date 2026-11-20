#pragma once

#include "CoreMinimal.h"
#include "Engine/StaticMeshActor.h"
#include "SOFloatingDebris.generated.h"

// 물에 떠다니는 잔해. 보기용이라 클라마다 따로 시뮬
// 레벨 리셋 시 처음 위치로 복귀
UCLASS()
class CH4_API ASOFloatingDebris : public AStaticMeshActor
{
	GENERATED_BODY()

public:
	ASOFloatingDebris();

	virtual void Reset() override;

protected:
	virtual void BeginPlay() override;

private:
	FTransform InitialTransform;
};
