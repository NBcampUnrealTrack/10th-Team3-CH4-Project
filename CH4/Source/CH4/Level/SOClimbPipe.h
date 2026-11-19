// ============================================================================
// SOClimbPipe.h
//
// [역할]
//   벽에 붙은 세로 배관. 맵에 놓으면 바로 등반할 수 있다 (USOHoldingPipeComponent 가 잡는 "Pipe" 태그를 스스로 단다).
//
// [배치]
//   - 피벗 = 배관 바닥 중심. 높이(Height)만큼 위로 자란다.
//   - 화살표(+X)가 플레이어 쪽, 반대쪽(-X)이 벽. 받침대가 WallGap 만큼 벽 쪽으로 뻗는다.
//   - 꼭대기는 올라설 곳(옥상 난간 등) 높이에 맞춘다. 손 위치가 배관 끝을 넘으면 앞·위로 튀어 올라 넘어간다.
//
// [네트워크]
//   맵에 놓인 정적 액터라 복제하지 않는다 (서버·클라이언트 모두 맵에서 같은 액터를 읽는다).
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SOClimbPipe.generated.h"

class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UArrowComponent;

UCLASS(meta = (DisplayName = "SO Climb Pipe"))
class CH4_API ASOClimbPipe : public AActor
{
	GENERATED_BODY()

public:
	ASOClimbPipe();

	virtual void OnConstruction(const FTransform& Transform) override;

	// 등반 판정에 쓰는 태그 (USOHoldingPipeComponent 와 같아야 한다)
	static const FName PipeTag;

protected:
	// 배관 길이 (cm)
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pipe", meta = (ClampMin = "100", Units = "cm"))
	float Height = 600.f;

	// 배관 반지름 (cm). 너무 가늘면 화면 가운데로 겨누기 어렵다
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pipe", meta = (ClampMin = "4", ClampMax = "30", Units = "cm"))
	float Radius = 10.f;

	// 배관 표면에서 벽까지 거리 (cm). 받침대 길이
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pipe", meta = (ClampMin = "0", Units = "cm"))
	float WallGap = 12.f;

	// 받침대 간격 (cm). 0 이면 받침대 없음
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pipe", meta = (ClampMin = "0", Units = "cm"))
	float BracketSpacing = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pipe")
	TObjectPtr<UMaterialInterface> PipeMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Pipe")
	TObjectPtr<UMaterialInterface> BracketMaterial;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pipe")
	TObjectPtr<USceneComponent> Root;

	// 몸통. 플레이어 충돌 + Visibility 막기(잡기·등반 판정)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pipe")
	TObjectPtr<UStaticMeshComponent> Body;

	// 벽 고정 받침대 (장식, 충돌 없음: 등반 판정 선이 받침대에 걸리면 떨어지므로)
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pipe")
	TObjectPtr<UInstancedStaticMeshComponent> Brackets;

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	TObjectPtr<UArrowComponent> FacingArrow;
#endif
};
