// ============================================================================
// SOMainMenuGameMode.h
//
// [역할]
//   메인 메뉴 레벨(L_MainMenu) 전용 게임 모드와 컨트롤러.
//   캐릭터 없이 카메라만 배경을 천천히 돌고, 그 위에 USOMainMenuWidget을 띄운다.
//
// [에디터 설정]
//   L_MainMenu > World Settings > GameMode Override = SOMainMenuGameMode
//   카메라가 돌 중심: 레벨에 Actor Tag "MenuOrbit"인 액터를 둔다 (없으면 OrbitCenter 값 사용)
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "SOMainMenuGameMode.generated.h"

class ACameraActor;
class USOMainMenuWidget;

UCLASS()
class CH4_API ASOMainMenuPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ASOMainMenuPlayerController();

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu")
	TSubclassOf<USOMainMenuWidget> MenuWidgetClass;

	// 카메라가 도는 중심 (Tag "MenuOrbit" 액터가 있으면 그 위치)
	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu|Camera")
	FVector OrbitCenter = FVector(0.f, 0.f, 1500.f);

	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu|Camera")
	float OrbitRadius = 6500.f;

	// 중심보다 얼마나 위/아래에서 보는지
	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu|Camera")
	float OrbitHeight = 700.f;

	// 초당 회전 각도
	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu|Camera")
	float OrbitDegreesPerSecond = 2.5f;

	// 메뉴가 왼쪽에 있으니 건물이 화면 오른쪽에 오도록 시선을 돌리는 각도
	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu|Camera")
	float LookYawOffset = -14.f;

	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu|Camera")
	float CameraFOV = 55.f;

private:
	void UpdateCamera();

	UPROPERTY(Transient)
	TObjectPtr<USOMainMenuWidget> Menu;

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> MenuCamera;

	FVector Center = FVector::ZeroVector;
	float OrbitAngle = 200.f;
};

UCLASS()
class CH4_API ASOMainMenuGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASOMainMenuGameMode();
};
