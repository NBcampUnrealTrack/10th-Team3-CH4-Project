// SOPlayerController.h

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SOPlayerController.generated.h"

class UInputAction;
class UInputMappingContext;
class USOHUDWidget;
class USOPauseMenuWidget;

/**
 * 로컬 플레이어 UI(HUD, 일시정지 메뉴) 생성과 연결 담당.
 * 리슨 서버에서 서버 쪽 원격 클라이언트 컨트롤러는 위젯을 만들지 않음.
 */
UCLASS()
class CH4_API ASOPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "SO|UI")
	USOHUDWidget* GetHUDWidget() const { return HUDWidget; }

	UFUNCTION(BlueprintPure, Category = "SO|UI")
	bool IsPauseMenuOpen() const;

	UFUNCTION(BlueprintCallable, Category = "SO|UI")
	void TogglePauseMenu();

	UFUNCTION(BlueprintCallable, Category = "SO|UI")
	void OpenPauseMenu();

	UFUNCTION(BlueprintCallable, Category = "SO|UI")
	void ClosePauseMenu();

	virtual void SetPawn(APawn* InPawn) override;
	virtual void ReceivedPlayer() override;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void SetupInputComponent() override;

	UPROPERTY(EditDefaultsOnly, Category = "SO|UI")
	TSubclassOf<USOHUDWidget> HUDWidgetClass;

	UPROPERTY(EditDefaultsOnly, Category = "SO|UI")
	TSubclassOf<USOPauseMenuWidget> PauseMenuClass;

	// 일시정지 토글 입력. 캐릭터 IMC와 별개로 컨트롤러가 추가함
	UPROPERTY(EditDefaultsOnly, Category = "SO|UI|Input")
	TObjectPtr<UInputMappingContext> UIMappingContext;

	UPROPERTY(EditDefaultsOnly, Category = "SO|UI|Input")
	TObjectPtr<UInputAction> PauseAction;

	UPROPERTY(EditDefaultsOnly, Category = "SO|UI|Input")
	int32 UIMappingPriority = 1;

	UPROPERTY(EditDefaultsOnly, Category = "SO|UI")
	int32 HUDZOrder = 0;

	UPROPERTY(EditDefaultsOnly, Category = "SO|UI")
	int32 PauseMenuZOrder = 100;

private:
	void EnsureLocalUI();
	void AddUIMappingContext();
	void HandlePauseInput();

	UPROPERTY(Transient)
	TObjectPtr<USOHUDWidget> HUDWidget;

	UPROPERTY(Transient)
	TObjectPtr<USOPauseMenuWidget> PauseMenu;
};
