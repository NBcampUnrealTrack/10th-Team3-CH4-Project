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
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"

namespace
{
	// HUD와 같은 팔레트 (종이 / 잉크 / 강조 주황)
	const FLinearColor PaperColor(FColor(0xF3, 0xE9, 0xD2));
	const FLinearColor PaperPressedColor(FColor(0xE6, 0xD8, 0xBA));
	const FLinearColor InkColor(FColor(0x3B, 0x2A, 0x1E));
	const FLinearColor InkPressedColor(FColor(0x2A, 0x1E, 0x15));
	const FLinearColor AccentColor(FColor(0xE0, 0x78, 0x2F));

	FSlateBrush MakeRoundedBrush(const FLinearColor& Fill, const FLinearColor& Outline, float OutlineWidth, float Radius)
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.TintColor = FSlateColor(Fill);
		Brush.OutlineSettings = FSlateBrushOutlineSettings(FVector4(Radius, Radius, Radius, Radius), FSlateColor(Outline), OutlineWidth);
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		return Brush;
	}

	FSlateFontInfo MakeMenuFont(int32 Size)
	{
		FSlateFontInfo Font;
		Font.FontObject = LoadObject<UObject>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto"));
		Font.TypefaceFontName = TEXT("Bold");
		Font.Size = Size;
		return Font;
	}

	UTextBlock* MakeText(UWidgetTree* Tree, const FText& Text, int32 Size, const FLinearColor& Color)
	{
		UTextBlock* Block = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Block->SetText(Text);
		Block->SetFont(MakeMenuFont(Size));
		Block->SetColorAndOpacity(FSlateColor(Color));
		Block->SetShadowColorAndOpacity(FLinearColor::Transparent);
		Block->SetJustification(ETextJustify::Center);
		return Block;
	}
}

void USOPauseMenuWidget::NativeOnInitialized()
{
	// WBP에 위젯이 없으면 기본 레이아웃을 만든다 (Btn_* 를 채운 뒤 아래에서 클릭 연결)
	BuildDefaultLayout();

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

	// 열림 연출: 페이드 + 살짝 커지기
	if (PanelRoot && OpenFadeTime > 0.f)
	{
		OpenElapsed = 0.f;
		SetRenderOpacity(0.f);
		PanelRoot->SetRenderScale(FVector2D(OpenStartScale));
	}
}

void USOPauseMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (OpenElapsed < 0.f || !PanelRoot)
	{
		return;
	}

	OpenElapsed = FMath::Min(OpenElapsed + InDeltaTime, OpenFadeTime);
	const float T = OpenFadeTime > 0.f ? OpenElapsed / OpenFadeTime : 1.f;
	const float Eased = 1.f - FMath::Square(1.f - T); // 처음엔 빠르게, 끝에서 부드럽게
	SetRenderOpacity(Eased);
	PanelRoot->SetRenderScale(FVector2D(FMath::Lerp(OpenStartScale, 1.f, Eased)));
	if (T >= 1.f)
	{
		OpenElapsed = -1.f;
	}
}

void USOPauseMenuWidget::BuildDefaultLayout()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (WidgetTree->RootWidget)
	{
		return; // WBP에서 직접 만든 레이아웃이 있으면 그걸 쓴다
	}

	// 화면 전체: 잉크 30% 막. 뒤 게임 화면이 보이게 옅게, 클릭은 막는다
	UBorder* Dim = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Dim"));
	Dim->SetBrush(MakeRoundedBrush(FLinearColor(InkColor.R, InkColor.G, InkColor.B, 0.3f), FLinearColor::Transparent, 0.f, 0.f));
	Dim->SetPadding(FMargin(0.f));
	Dim->SetHorizontalAlignment(HAlign_Center);
	Dim->SetVerticalAlignment(VAlign_Center);
	Dim->SetVisibility(ESlateVisibility::Visible);
	WidgetTree->RootWidget = Dim;

	// 가운데 종이 패널 (폭 240, 테두리 2, 모서리 16)
	USizeBox* PanelSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("PanelSize"));
	PanelSize->SetWidthOverride(240.f);
	PanelSize->SetRenderTransformPivot(FVector2D(0.5f, 0.5f));
	Dim->SetContent(PanelSize);
	PanelRoot = PanelSize;

	UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Panel"));
	Panel->SetBrush(MakeRoundedBrush(PaperColor, InkColor, 2.f, 16.f));
	Panel->SetPadding(FMargin(16.f, 24.f, 16.f, 16.f));
	PanelSize->SetContent(Panel);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Column"));
	Panel->SetContent(Column);

	UTextBlock* Title = MakeText(WidgetTree, TitleText, 20, InkColor);
	if (UVerticalBoxSlot* TitleSlot = Column->AddChildToVerticalBox(Title))
	{
		TitleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
		TitleSlot->SetHorizontalAlignment(HAlign_Center);
	}

	Btn_Resume = MakeMenuButton(Column, ResumeText, true, true);
	Btn_Leave = MakeMenuButton(Column, LeaveText, false, false);
	Btn_Quit = MakeMenuButton(Column, QuitText, false, false);
}

UButton* USOPauseMenuWidget::MakeMenuButton(UVerticalBox* Parent, const FText& Label, bool bPrimary, bool bShowEscKey)
{
	// 기본: 계속하기는 잉크로 채움, 나머지는 테두리만. 마우스를 올리면 테두리가 강조 주황
	const FLinearColor Fill = bPrimary ? InkColor : PaperColor;
	const FLinearColor PressedFill = bPrimary ? InkPressedColor : PaperPressedColor;
	const FLinearColor TextColor = bPrimary ? PaperColor : InkColor;
	constexpr float Radius = 12.f;

	FButtonStyle Style;
	Style.SetNormal(MakeRoundedBrush(Fill, InkColor, 2.f, Radius));
	Style.SetHovered(MakeRoundedBrush(Fill, AccentColor, 3.f, Radius));
	Style.SetPressed(MakeRoundedBrush(PressedFill, AccentColor, 3.f, Radius));
	Style.SetDisabled(MakeRoundedBrush(Fill, InkColor, 2.f, Radius));
	Style.SetNormalPadding(FMargin(0.f));
	Style.SetPressedPadding(FMargin(0.f));

	UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	Button->SetStyle(Style);

	// 버튼 높이 44
	USizeBox* Height = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Height->SetHeightOverride(44.f);
	Height->SetContent(Button);
	if (UVerticalBoxSlot* RowSlot = Parent->AddChildToVerticalBox(Height))
	{
		RowSlot->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
		RowSlot->SetHorizontalAlignment(HAlign_Fill);
	}

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UButtonSlot* ContentSlot = Cast<UButtonSlot>(Button->AddChild(Row)))
	{
		ContentSlot->SetPadding(FMargin(0.f));
		ContentSlot->SetHorizontalAlignment(HAlign_Center);
		ContentSlot->SetVerticalAlignment(VAlign_Center);
	}

	if (UHorizontalBoxSlot* TextSlot = Row->AddChildToHorizontalBox(MakeText(WidgetTree, Label, 16, TextColor)))
	{
		TextSlot->SetVerticalAlignment(VAlign_Center);
	}

	// Esc 키 표시 (계속하기 옆)
	if (bShowEscKey)
	{
		UBorder* KeyCap = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
		KeyCap->SetBrush(MakeRoundedBrush(PaperColor, FLinearColor::Transparent, 0.f, 8.f));
		KeyCap->SetPadding(FMargin(6.f, 1.f, 6.f, 1.f));
		KeyCap->SetContent(MakeText(WidgetTree, NSLOCTEXT("SOPauseMenu", "EscKey", "Esc"), 12, InkColor));
		if (UHorizontalBoxSlot* KeySlot = Row->AddChildToHorizontalBox(KeyCap))
		{
			KeySlot->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
			KeySlot->SetVerticalAlignment(VAlign_Center);
		}
	}

	return Button;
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
