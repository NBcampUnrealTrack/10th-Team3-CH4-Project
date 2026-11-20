#include "NetworkTestMenu.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "NetworkTestSessionSubsystem.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	UButton* AddButton(UWidgetTree* Tree, UVerticalBox* Parent, const TCHAR* Caption)
	{
		UButton* Button = Tree->ConstructWidget<UButton>();
		UTextBlock* Label = Tree->ConstructWidget<UTextBlock>();
		Label->SetText(FText::FromString(Caption));
		Label->SetColorAndOpacity(FSlateColor(FLinearColor::Black));
		Button->AddChild(Label);
		Parent->AddChildToVerticalBox(Button)->SetPadding(FMargin(0, 6));
		return Button;
	}
}

void UNetworkTestSessionEntry::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	UButton* Button = WidgetTree->ConstructWidget<UButton>();
	Label = WidgetTree->ConstructWidget<UTextBlock>();
	Label->SetColorAndOpacity(FSlateColor(FLinearColor::Black));
	Button->AddChild(Label);
	WidgetTree->RootWidget = Button;
	Button->OnClicked.AddDynamic(this, &ThisClass::Join);
}

void UNetworkTestSessionEntry::Configure(UNetworkTestSessionSubsystem* InSessions, int32 InResultIndex)
{
	Sessions = InSessions;
	ResultIndex = InResultIndex;
	Label->SetText(FText::FromString(Sessions->GetResultLabel(ResultIndex)));
}

void UNetworkTestSessionEntry::Join()
{
	if (Sessions)
	{
		Sessions->JoinSession(ResultIndex);
	}
}

void UNetworkTestMenu::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	Sessions = GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>();
	UBorder* Background = WidgetTree->ConstructWidget<UBorder>();
	Background->SetBrushColor(FLinearColor(0.025f, 0.035f, 0.055f, 1));
	Background->SetPadding(FMargin(48));
	WidgetTree->RootWidget = Background;
	UVerticalBox* Layout = WidgetTree->ConstructWidget<UVerticalBox>();
	Background->AddChild(Layout);
	UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>();
	Title->SetText(FText::FromString(TEXT("Stick On | Steam 네트워크 테스트")));
	Layout->AddChildToVerticalBox(Title)->SetPadding(FMargin(0, 0, 0, 20));
	HostButton = AddButton(WidgetTree, Layout, TEXT("방 만들기 (2인)"));
	ShowcaseHostButton = AddButton(WidgetTree, Layout, TEXT("협동 전체 플레이 테스트 (2인)"));
	GameplayHostButton = AddButton(WidgetTree, Layout, TEXT("인벤토리·접합 테스트 방 만들기 (2인)"));
	FindButton = AddButton(WidgetTree, Layout, TEXT("방 검색"));
	LeaveButton = AddButton(WidgetTree, Layout, TEXT("세션 정리"));
	HostButton->OnClicked.AddDynamic(this, &ThisClass::Host);
	ShowcaseHostButton->OnClicked.AddDynamic(this, &ThisClass::HostShowcase);
	GameplayHostButton->OnClicked.AddDynamic(this, &ThisClass::HostGameplay);
	FindButton->OnClicked.AddDynamic(this, &ThisClass::Find);
	LeaveButton->OnClicked.AddDynamic(this, &ThisClass::Leave);
	StatusLabel = WidgetTree->ConstructWidget<UTextBlock>();
	StatusLabel->SetAutoWrapText(true);
	Layout->AddChildToVerticalBox(StatusLabel)->SetPadding(FMargin(0, 20));
	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>();
	Layout->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	Results = WidgetTree->ConstructWidget<UVerticalBox>();
	Scroll->AddChild(Results);
}

void UNetworkTestMenu::NativeConstruct()
{
	Super::NativeConstruct();
	Sessions->OnChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
	Refresh();
	UE_LOG(LogTemp, Display, TEXT("NET_TEST_SESSION MenuConstructed"));
}

void UNetworkTestMenu::NativeDestruct()
{
	if (Sessions)
	{
		Sessions->OnChanged.RemoveDynamic(this, &ThisClass::Refresh);
	}
	Super::NativeDestruct();
}

void UNetworkTestMenu::Host()
{
	Sessions->HostSession();
}

void UNetworkTestMenu::Find()
{
	Sessions->FindSessions();
}

void UNetworkTestMenu::HostGameplay()
{
	Sessions->HostSession(true);
}

void UNetworkTestMenu::HostShowcase()
{
	Sessions->HostSession(false, true);
}

void UNetworkTestMenu::Leave()
{
	Sessions->LeaveSession();
}

void UNetworkTestMenu::Refresh()
{
	StatusLabel->SetText(FText::FromString(Sessions->Status));
	HostButton->SetIsEnabled(!Sessions->bBusy);
	ShowcaseHostButton->SetIsEnabled(!Sessions->bBusy);
	GameplayHostButton->SetIsEnabled(!Sessions->bBusy);
	FindButton->SetIsEnabled(!Sessions->bBusy);
	LeaveButton->SetIsEnabled(!Sessions->bBusy);
	Results->ClearChildren();
	if (!Sessions->bBusy)
	{
		for (int32 Index = 0; Index < Sessions->GetResultCount(); ++Index)
		{
			UNetworkTestSessionEntry* Entry = CreateWidget<UNetworkTestSessionEntry>(GetOwningPlayer());
			Entry->Configure(Sessions, Index);
			Results->AddChildToVerticalBox(Entry)->SetPadding(FMargin(0, 4));
		}
	}
}

ANetworkTestMenuPlayerController::ANetworkTestMenuPlayerController()
{
	static ConstructorHelpers::FClassFinder<UNetworkTestMenu> WidgetClass(
		TEXT("/Game/Project/Tests/Network/WBP_NetworkTestMenu"));
	MenuClass = WidgetClass.Succeeded() ? WidgetClass.Class.Get() : UNetworkTestMenu::StaticClass();
}

void ANetworkTestMenuPlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (IsLocalController())
	{
		GetGameInstance()->GetSubsystem<UNetworkTestSessionSubsystem>()->BindWindowClose();
		Menu = CreateWidget<UNetworkTestMenu>(this, MenuClass);
		Menu->AddToViewport();
		FInputModeUIOnly Input;
		Input.SetWidgetToFocus(Menu->TakeWidget());
		SetInputMode(Input);
		bShowMouseCursor = true;
	}
}

ANetworkTestMenuGameMode::ANetworkTestMenuGameMode()
{
	PlayerControllerClass = ANetworkTestMenuPlayerController::StaticClass();
	DefaultPawnClass = nullptr;
}
