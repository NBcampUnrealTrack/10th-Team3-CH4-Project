// ============================================================================
// SOSpectateWidget.h
//
// [역할]
//   죽은 뒤 관전 중일 때 화면 아래에 뜨는 안내.
//   [쓰러졌어요]  ○○ 관전 중
//   클릭: 다음 사람
//   ASOPlayerController 가 관전을 시작할 때 띄우고, 보는 사람이 바뀌면 SetTargetName 을 부른다.
//   WBP 로 바꿔 끼울 수 있다 (Txt_Target 이름의 TextBlock 이 있으면 그걸 쓴다).
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SOSpectateWidget.generated.h"

class UTextBlock;

UCLASS(Blueprintable)
class CH4_API USOSpectateWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetTargetName(const FText& Name);

protected:
	virtual void NativeOnInitialized() override;

	UPROPERTY(meta = (BindWidgetOptional))
	TObjectPtr<UTextBlock> Txt_Target;

private:
	void BuildDefaultLayout();
};
