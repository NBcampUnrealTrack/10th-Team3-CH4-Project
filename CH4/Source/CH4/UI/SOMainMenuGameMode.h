// ============================================================================
// SOMainMenuGameMode.h
//
// [역할]
//   메인 메뉴 레벨(L_MainMenu) 전용 게임 모드와 컨트롤러.
//   캐릭터 없이 고정 카메라로 게임 맵(L_StickOnCity) 전경을 비추고, 그 위에 USOMainMenuWidget을 띄운다.
//
// [에디터 설정]
//   L_MainMenu > World Settings > GameMode Override = SOMainMenuGameMode
//   L_MainMenu > Levels 에 L_StickOnCity 를 Always Loaded 하위 레벨로 넣는다 (배경)
//   카메라: 레벨에 Actor Tag "MenuCamera"인 카메라를 두면 그 시점 (없으면 CameraLocation → CameraLookAt)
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

protected:
	virtual void BeginPlay() override;

	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu")
	TSubclassOf<USOMainMenuWidget> MenuWidgetClass;

	// 고정 시점: 서쪽 바다 위에서 동쪽으로 물에 잠긴 도시 전경 (맵 가장자리가 안 보이는 각도).
	// 메뉴가 왼쪽에 있으니 두 고층 타워가 화면 가운데~오른쪽에 오게 시선을 둔다
	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu|Camera")
	FVector CameraLocation = FVector(-16000.f, 6000.f, 6000.f);

	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu|Camera")
	FVector CameraLookAt = FVector(10000.f, -1500.f, 3000.f);

	UPROPERTY(EditDefaultsOnly, Category = "SO|MainMenu|Camera")
	float CameraFOV = 55.f;

private:
	UPROPERTY(Transient)
	TObjectPtr<USOMainMenuWidget> Menu;

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> MenuCamera;
};

UCLASS()
class CH4_API ASOMainMenuGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASOMainMenuGameMode();
};
