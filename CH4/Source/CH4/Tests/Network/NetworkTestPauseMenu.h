#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "NetworkTestPauseMenu.generated.h"

class UTextBlock;
class UButton;

UCLASS()
class CH4_API UNetworkTestPauseMenu : public UUserWidget
{
	GENERATED_BODY()
protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
private:
	UFUNCTION() void Resume();
	UFUNCTION() void ToggleVoice();
	UFUNCTION() void SensitivityChanged(float Value);
	UFUNCTION() void VolumeChanged(float Value);
	UFUNCTION() void Leave();
	UFUNCTION() void Quit();
	UFUNCTION() void Refresh();
	UPROPERTY() TObjectPtr<UTextBlock> ModeLabel;
	UPROPERTY() TObjectPtr<UTextBlock> SensitivityLabel;
	UPROPERTY() TObjectPtr<UTextBlock> VolumeLabel;
	UPROPERTY() TObjectPtr<UTextBlock> StatusLabel;
	UPROPERTY() TObjectPtr<UButton> LeaveButton;
	UPROPERTY() TObjectPtr<UButton> QuitButton;
};
