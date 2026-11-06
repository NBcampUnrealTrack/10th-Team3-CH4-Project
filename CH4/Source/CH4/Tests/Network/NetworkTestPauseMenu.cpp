#include "NetworkTestPauseMenu.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "NetworkTestPlayerController.h"
#include "NetworkTestSessionSubsystem.h"

void UNetworkTestPauseMenu::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	UBorder* Background = WidgetTree->ConstructWidget<UBorder>();
	Background->SetBrushColor(FLinearColor(0.02f, 0.03f, 0.05f, 0.96f));
	Background->SetPadding(FMargin(48));
	WidgetTree->RootWidget = Background;
	UVerticalBox* Layout = WidgetTree->ConstructWidget<UVerticalBox>();
	Background->AddChild(Layout);
	auto AddLabel = [&](const FString& Caption)
	{
		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>();
		Label->SetText(FText::FromString(Caption));
		Label->SetAutoWrapText(true);
		Layout->AddChildToVerticalBox(Label)->SetPadding(FMargin(0, 10));
		return Label;
	};
	auto AddButton = [&](const TCHAR* Caption)
	{
		UButton* Button = WidgetTree->ConstructWidget<UButton>();
		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>();
		Label->SetText(FText::FromString(Caption));
		Label->SetColorAndOpacity(FSlateColor(FLinearColor::Black));
		Button->AddChild(Label);
		Layout->AddChildToVerticalBox(Button)->SetPadding(FMargin(0, 6));
		return Button;
	};
	ANetworkTestPlayerController* PC = GetOwningPlayer<ANetworkTestPlayerController>();
	AddLabel(TEXT("Stick On | 게임 메뉴"));
	AddLabel(TEXT("온라인 게임은 멈추지 않습니다. 호스트가 나가면 방이 종료됩니다."));
	AddButton(TEXT("계속하기 (Esc)"))->OnClicked.AddDynamic(this, &ThisClass::Resume);
	ModeLabel = AddLabel(TEXT(""));
	AddButton(TEXT("음성채팅 모드 변경"))->OnClicked.AddDynamic(this, &ThisClass::ToggleVoice);
	SensitivityLabel = AddLabel(TEXT(""));
	USlider* Sensitivity = WidgetTree->ConstructWidget<USlider>();
	Sensitivity->SetValue(PC->VoiceSensitivity);
	Sensitivity->OnValueChanged.AddDynamic(this, &ThisClass::SensitivityChanged);
	Layout->AddChildToVerticalBox(Sensitivity);
	AddLabel(TEXT("감도가 높을수록 작은 목소리에도 반응합니다."));
	VolumeLabel = AddLabel(TEXT(""));
	USlider* Volume = WidgetTree->ConstructWidget<USlider>();
	Volume->SetMinValue(0);
	Volume->SetMaxValue(2);
	Volume->SetValue(PC->RemoteVoiceVolume);
	Volume->OnValueChanged.AddDynamic(this, &ThisClass::VolumeChanged);
	Layout->AddChildToVerticalBox(Volume);
	LeaveButton = AddButton(TEXT("방 나가기"));
	QuitButton = AddButton(TEXT("게임 종료"));
	LeaveButton->OnClicked.AddDynamic(this, &ThisClass::Leave);
	QuitButton->OnClicked.AddDynamic(this, &ThisClass::Quit);
	StatusLabel = AddLabel(TEXT(""));
}

void UNetworkTestPauseMenu::NativeConstruct()
{
	Super::NativeConstruct();
	GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>()->OnChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
	Refresh();
}

void UNetworkTestPauseMenu::NativeDestruct()
{
	GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>()->OnChanged.RemoveDynamic(this, &ThisClass::Refresh);
	Super::NativeDestruct();
}

FReply UNetworkTestPauseMenu::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Escape)
	{
		Resume();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

void UNetworkTestPauseMenu::Resume()
{
	GetOwningPlayer<ANetworkTestPlayerController>()->ToggleGameMenu();
}

void UNetworkTestPauseMenu::ToggleVoice()
{
	GetOwningPlayer<ANetworkTestPlayerController>()->NetworkTestToggleVoiceMode();
	Refresh();
}

void UNetworkTestPauseMenu::SensitivityChanged(float Value)
{
	GetOwningPlayer<ANetworkTestPlayerController>()->SetVoiceSensitivity(Value);
	Refresh();
}

void UNetworkTestPauseMenu::VolumeChanged(float Value)
{
	GetOwningPlayer<ANetworkTestPlayerController>()->SetRemoteVoiceVolume(Value);
	Refresh();
}

void UNetworkTestPauseMenu::Leave()
{
	GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>()->LeaveSession();
}

void UNetworkTestPauseMenu::Quit()
{
	GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>()->QuitGame();
}

void UNetworkTestPauseMenu::Refresh()
{
	const ANetworkTestPlayerController* PC = GetOwningPlayer<ANetworkTestPlayerController>();
	const UNetworkTestSessionSubsystem* Sessions = GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>();
	ModeLabel->SetText(FText::FromString(PC->IsVoiceActivationEnabled() ? TEXT("음성 모드: 음성 감지") : TEXT("음성 모드: V키 눌러 말하기")));
	SensitivityLabel->SetText(FText::FromString(FString::Printf(TEXT("마이크 입력 감도: %.0f%%"), PC->VoiceSensitivity * 100)));
	VolumeLabel->SetText(FText::FromString(FString::Printf(TEXT("상대 음성 볼륨: %.0f%% (0%%: 음소거)"), PC->RemoteVoiceVolume * 100)));
	const bool bExitMessage = Sessions->IsLeaving() || Sessions->Status.Contains(TEXT("실패"))
		|| Sessions->Status.Contains(TEXT("시간 초과")) || Sessions->Status.Contains(TEXT("다시 종료"));
	StatusLabel->SetText(bExitMessage ? FText::FromString(Sessions->Status) : FText::GetEmpty());
	LeaveButton->SetIsEnabled(!Sessions->IsLeaving());
	QuitButton->SetIsEnabled(!Sessions->IsLeaving());
}
