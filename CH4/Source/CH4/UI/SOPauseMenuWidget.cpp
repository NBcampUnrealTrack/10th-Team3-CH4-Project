// SOPauseMenuWidget.cpp

#include "UI/SOPauseMenuWidget.h"

#include "Components/Button.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Player/Controller/SOPlayerController.h"
#include "Tests/Network/NetworkTestSessionSubsystem.h"

void USOPauseMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	SetIsFocusable(true);

	if (Btn_Resume)
	{
		Btn_Resume->OnClicked.AddDynamic(this, &USOPauseMenuWidget::HandleResumeClicked);
	}
	if (Btn_Leave)
	{
		Btn_Leave->OnClicked.AddDynamic(this, &USOPauseMenuWidget::HandleLeaveClicked);
	}
	if (Btn_Quit)
	{
		Btn_Quit->OnClicked.AddDynamic(this, &USOPauseMenuWidget::HandleQuitClicked);
	}
}

void USOPauseMenuWidget::NotifyOpened()
{
	const bool bHost = IsHost();
	if (Txt_Role)
	{
		Txt_Role->SetText(bHost ? HostRoleText : ClientRoleText);
	}
	OnMenuOpened(bHost);
}

FReply USOPauseMenuWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	// 메뉴에 포커스가 있을 때도 Esc로 닫히게
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		Resume();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

bool USOPauseMenuWidget::IsHost() const
{
	const UWorld* World = GetWorld();
	return World && World->GetNetMode() == NM_ListenServer;
}

void USOPauseMenuWidget::Resume()
{
	if (ASOPlayerController* PC = GetOwningPlayer<ASOPlayerController>())
	{
		PC->ClosePauseMenu();
	}
	else
	{
		RemoveFromParent();
	}
}

void USOPauseMenuWidget::LeaveSession()
{
	// 세션 정리는 기존 세션 서브시스템에 맡김 (호스트면 세션 파괴 후 메뉴 맵으로)
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UNetworkTestSessionSubsystem* Sessions = GameInstance->GetSubsystem<UNetworkTestSessionSubsystem>())
		{
			if (!Sessions->IsLeaving())
			{
				Sessions->LeaveSession();
			}
			return;
		}
	}

	if (APlayerController* PC = GetOwningPlayer())
	{
		PC->ConsoleCommand(TEXT("disconnect"));
	}
}

void USOPauseMenuWidget::QuitGame()
{
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UNetworkTestSessionSubsystem* Sessions = GameInstance->GetSubsystem<UNetworkTestSessionSubsystem>())
		{
			if (!Sessions->IsLeaving())
			{
				Sessions->QuitGame();
			}
			return;
		}
	}

	UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
}

void USOPauseMenuWidget::HandleResumeClicked()
{
	Resume();
}

void USOPauseMenuWidget::HandleLeaveClicked()
{
	LeaveSession();
}

void USOPauseMenuWidget::HandleQuitClicked()
{
	QuitGame();
}
