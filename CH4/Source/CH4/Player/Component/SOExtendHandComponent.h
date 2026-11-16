// SOExtendHandComponent.h

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SOExtendHandComponent.generated.h"

class ACharacter;

// 손잡아주기: 두 플레이어가 서로를 바라보며 우클릭을 누르고 있으면 아래에 있는 플레이어를 위 플레이어 쪽으로 끌어올린다.
// 소유 클라이언트가 누름 상태만 서버로 보내고, 판정과 끌어올리기는 서버가 한다.
UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class CH4_API USOExtendHandComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USOExtendHandComponent();

	// 소유 클라이언트에서 호출: 우클릭 누름/뗌
	void SetPullHeld(bool bHeld);

	bool IsPullHeld() const { return bPullHeld; }

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(Server, Reliable)
	void Server_SetPullHeld(bool bHeld);

	// 서버: 누름 상태를 바꾸고 틱을 켜고 끈다
	void ApplyPullHeld(bool bHeld);

	// 서버: 이 플레이어가 Other를 바라보고 있는지 (거리·시야각·가림)
	bool IsFacing(const ACharacter* Other) const;

	// 서버: Lower를 Upper 쪽으로 끌어올린다
	void PullUp(ACharacter* Lower, const ACharacter* Upper) const;

public:
	UPROPERTY()
	TObjectPtr<ACharacter> OwnerActor;

	// 서로 끌어당길 수 있는 최대 거리 (시점 기준)
	UPROPERTY(EditAnywhere, Category = "ExtendHand")
	float PullRange = 350.f;

	// 상대를 바라본다고 인정하는 시야각 (도, 조준 방향 기준 반각)
	UPROPERTY(EditAnywhere, Category = "ExtendHand")
	float FacingHalfAngle = 30.f;

	// 끌어올린 뒤 위 플레이어 높이보다 이만큼 더 올린다
	UPROPERTY(EditAnywhere, Category = "ExtendHand")
	float PullExtraHeight = 60.f;

	// 끌어올릴 때 수평 속도 상한
	UPROPERTY(EditAnywhere, Category = "ExtendHand")
	float PullMaxHorizontalSpeed = 600.f;

	// 한 번 끌어올린 뒤 다시 끌어올리기까지 대기 (초)
	UPROPERTY(EditAnywhere, Category = "ExtendHand")
	float PullCooldown = 1.0f;

private:
	UPROPERTY(Replicated)
	bool bPullHeld = false;

	// 서버: 마지막으로 끌어올린 시각
	double LastPullTime = -1000.0;
};
