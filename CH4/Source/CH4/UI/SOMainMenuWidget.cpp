// SOMainMenuWidget.cpp

#include "UI/SOMainMenuWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Tests/Network/NetworkTestSessionSubsystem.h"

namespace
{
	// HUD·일시정지 메뉴와 같은 팔레트
	const FLinearColor MenuPaper(FColor(0xF3, 0xE9, 0xD2));
	const FLinearColor MenuPaperPressed(FColor(0xE6, 0xD8, 0xBA));
	const FLinearColor MenuInk(FColor(0x3B, 0x2A, 0x1E));
	const FLinearColor MenuInkPressed(FColor(0x2A, 0x1E, 0x15));
	const FLinearColor MenuAccent(FColor(0xE0, 0x78, 0x2F));
	const FLinearColor MenuInkSoft = MenuInk.CopyWithNewOpacity(0.6f);

	FSlateBrush MakeMenuBrush(const FLinearColor& Fill, const FLinearColor& Outline, float OutlineWidth, const FVector4& Radii)
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.TintColor = FSlateColor(Fill);
		Brush.OutlineSettings = FSlateBrushOutlineSettings(Radii, FSlateColor(Outline), OutlineWidth);
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		return Brush;
	}

	FSlateBrush MakeMenuBrush(const FLinearColor& Fill, const FLinearColor& Outline, float OutlineWidth, float Radius)
	{
		return MakeMenuBrush(Fill, Outline, OutlineWidth, FVector4(Radius, Radius, Radius, Radius));
	}

	FSlateFontInfo MakeMenuFont(int32 Size, int32 LetterSpacing = 0)
	{
		FSlateFontInfo Font;
		Font.FontObject = LoadObject<UObject>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto"));
		Font.TypefaceFontName = TEXT("Bold");
		Font.Size = Size;
		Font.LetterSpacing = LetterSpacing;
		return Font;
	}

	UTextBlock* MakeMenuText(UWidgetTree* Tree, const FText& Text, int32 Size, const FLinearColor& Color)
	{
		UTextBlock* Block = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Block->SetText(Text);
		Block->SetFont(MakeMenuFont(Size));
		Block->SetColorAndOpacity(FSlateColor(Color));
		Block->SetShadowColorAndOpacity(FLinearColor::Transparent);
		return Block;
	}

	// 종이 카드 (손으로 그린 느낌이 나게 모서리 반경을 조금씩 다르게)
	UBorder* MakeCard(UWidgetTree* Tree, const FMargin& Padding)
	{
		UBorder* Card = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Card->SetBrush(MakeMenuBrush(MenuPaper, MenuInk, 2.5f, FVector4(18.f, 22.f, 17.f, 20.f)));
		Card->SetPadding(Padding);
		return Card;
	}

	UWidget* MakeDivider(UWidgetTree* Tree)
	{
		USizeBox* Box = Tree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
		Box->SetHeightOverride(2.f);
		UBorder* Line = Tree->ConstructWidget<UBorder>(UBorder::StaticClass());
		Line->SetBrush(MakeMenuBrush(MenuInkSoft, FLinearColor::Transparent, 0.f, 1.f));
		Box->SetContent(Line);
		return Box;
	}
}

// ---------------------------------------------------------------------------
// 방 목록 한 줄
// ---------------------------------------------------------------------------

void USOMainMenuRoomEntry::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	FButtonStyle Style;
	Style.SetNormal(MakeMenuBrush(MenuPaper, MenuInk, 2.f, 12.f));
	Style.SetHovered(MakeMenuBrush(MenuPaper, MenuAccent, 3.f, 12.f));
	Style.SetPressed(MakeMenuBrush(MenuPaperPressed, MenuAccent, 3.f, 12.f));
	Style.SetDisabled(MakeMenuBrush(MenuPaper, MenuInkSoft, 2.f, 12.f));
	Style.SetNormalPadding(FMargin(0.f));
	Style.SetPressedPadding(FMargin(0.f));

	UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	Button->SetStyle(Style);
	Button->OnClicked.AddDynamic(this, &ThisClass::HandleJoinClicked);

	USizeBox* Height = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Height->SetHeightOverride(66.f);
	Height->SetContent(Button);
	WidgetTree->RootWidget = Height;

	// [방장 이름 ........ 1/2  (참가)]
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UButtonSlot* RowSlot = Cast<UButtonSlot>(Button->AddChild(Row)))
	{
		RowSlot->SetPadding(FMargin(20.f, 0.f, 10.f, 0.f));
		RowSlot->SetHorizontalAlignment(HAlign_Fill);
		RowSlot->SetVerticalAlignment(VAlign_Center);
	}

	NameText = MakeMenuText(WidgetTree, FText::GetEmpty(), 20, MenuInk);
	NameText->SetClipping(EWidgetClipping::ClipToBounds);
	if (UHorizontalBoxSlot* NameSlot = Row->AddChildToHorizontalBox(NameText))
	{
		NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		NameSlot->SetVerticalAlignment(VAlign_Center);
	}

	CountText = MakeMenuText(WidgetTree, FText::GetEmpty(), 17, MenuInkSoft);
	if (UHorizontalBoxSlot* CountSlot = Row->AddChildToHorizontalBox(CountText))
	{
		CountSlot->SetVerticalAlignment(VAlign_Center);
		CountSlot->SetPadding(FMargin(12.f, 0.f, 12.f, 0.f));
	}

	UBorder* JoinChip = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	JoinChip->SetBrush(MakeMenuBrush(MenuInk, FLinearColor::Transparent, 0.f, 9.f));
	JoinChip->SetPadding(FMargin(16.f, 5.f, 16.f, 6.f));
	JoinChip->SetContent(MakeMenuText(WidgetTree, NSLOCTEXT("SOMainMenu", "Join", "참가"), 17, MenuPaper));
	if (UHorizontalBoxSlot* JoinSlot = Row->AddChildToHorizontalBox(JoinChip))
	{
		JoinSlot->SetVerticalAlignment(VAlign_Center);
	}
}

void USOMainMenuRoomEntry::Configure(UNetworkTestSessionSubsystem* InSessions, int32 InResultIndex)
{
	Sessions = InSessions;
	ResultIndex = InResultIndex;
	if (!Sessions || !NameText || !CountText)
	{
		return;
	}

	// 세션 코드가 "방장 — 1/2 — 참가" 형태로 주므로 이름과 인원만 나눠서 쓴다
	const FString Label = Sessions->GetResultLabel(ResultIndex);
	TArray<FString> Parts;
	Label.ParseIntoArray(Parts, TEXT(" — "));
	NameText->SetText(FText::FromString(Parts.Num() > 0 ? Parts[0] : Label));
	CountText->SetText(Parts.Num() > 1 ? FText::FromString(Parts[1]) : FText::GetEmpty());
}

void USOMainMenuRoomEntry::HandleJoinClicked()
{
	if (Sessions && !Sessions->bBusy)
	{
		Sessions->JoinSession(ResultIndex);
	}
}

// ---------------------------------------------------------------------------
// 메인 메뉴
// ---------------------------------------------------------------------------

void USOMainMenuWidget::NativeOnInitialized()
{
	BuildLayout();
	Super::NativeOnInitialized();
	SetIsFocusable(true);

	if (UGameInstance* GameInstance = GetGameInstance())
	{
		Sessions = GameInstance->GetSubsystem<UNetworkTestSessionSubsystem>();
	}

	HostButton->OnClicked.AddDynamic(this, &ThisClass::HandleHostClicked);
	FindButton->OnClicked.AddDynamic(this, &ThisClass::HandleFindClicked);
	QuitButton->OnClicked.AddDynamic(this, &ThisClass::HandleQuitClicked);
	CleanupButton->OnClicked.AddDynamic(this, &ThisClass::HandleCleanupClicked);
	SettingsButton->OnClicked.AddDynamic(this, &ThisClass::HandleSettingsClicked);
}

void USOMainMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (Sessions)
	{
		Sessions->OnChanged.AddUniqueDynamic(this, &ThisClass::Refresh);
	}
	IntroElapsed = 0.f;
	Refresh();
}

void USOMainMenuWidget::NativeDestruct()
{
	if (Sessions)
	{
		Sessions->OnChanged.RemoveDynamic(this, &ThisClass::Refresh);
	}
	Super::NativeDestruct();
}

void USOMainMenuWidget::BuildLayout()
{
	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (WidgetTree->RootWidget)
	{
		return;
	}

	UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Root"));
	WidgetTree->RootWidget = Root;

	// [메인 카드] [방 목록 카드] 를 화면 왼쪽 가운데에
	UHorizontalBox* Cards = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UOverlaySlot* CardsSlot = Root->AddChildToOverlay(Cards))
	{
		CardsSlot->SetHorizontalAlignment(HAlign_Left);
		CardsSlot->SetVerticalAlignment(VAlign_Center);
		CardsSlot->SetPadding(FMargin(LeftMargin, 0.f, 0.f, 0.f));
	}

	// ---- 메인 카드 ----
	USizeBox* MainSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("MainCard"));
	MainSize->SetWidthOverride(460.f);
	MainCard = MainSize;
	if (UHorizontalBoxSlot* MainSlot = Cards->AddChildToHorizontalBox(MainSize))
	{
		MainSlot->SetVerticalAlignment(VAlign_Center);
	}

	UBorder* Main = MakeCard(WidgetTree, FMargin(36.f, 38.f, 36.f, 28.f));
	MainSize->SetContent(Main);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Main->SetContent(Column);

	UTextBlock* Title = MakeMenuText(WidgetTree, TitleText, 62, MenuInk);
	Title->SetFont(MakeMenuFont(62, 60));
	Column->AddChildToVerticalBox(Title);

	// 타이틀 밑 주황 밑줄
	USizeBox* Underline = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Underline->SetWidthOverride(64.f);
	Underline->SetHeightOverride(5.f);
	UBorder* UnderlineFill = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
	UnderlineFill->SetBrush(MakeMenuBrush(MenuAccent, FLinearColor::Transparent, 0.f, 2.5f));
	Underline->SetContent(UnderlineFill);
	if (UVerticalBoxSlot* UnderlineSlot = Column->AddChildToVerticalBox(Underline))
	{
		UnderlineSlot->SetHorizontalAlignment(HAlign_Left);
		UnderlineSlot->SetPadding(FMargin(3.f, 4.f, 0.f, 20.f));
	}

	HostButton = MakeMenuButton(Column, NSLOCTEXT("SOMainMenu", "Host", "방 만들기"), true);
	FindButton = MakeMenuButton(Column, NSLOCTEXT("SOMainMenu", "Find", "방 찾기"), false);
	SettingsButton = MakeMenuButton(Column, NSLOCTEXT("SOMainMenu", "Settings", "설정"), false);
	QuitButton = MakeMenuButton(Column, NSLOCTEXT("SOMainMenu", "Quit", "게임 종료"), false);

	if (UVerticalBoxSlot* DividerSlot = Column->AddChildToVerticalBox(MakeDivider(WidgetTree)))
	{
		DividerSlot->SetPadding(FMargin(0.f, 24.f, 0.f, 14.f));
	}

	// 상태 문구 (세션 코드의 Status) + 오른쪽에 작은 "세션 정리"
	UHorizontalBox* StatusRow = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	Column->AddChildToVerticalBox(StatusRow);

	StatusText = MakeMenuText(WidgetTree, FText::GetEmpty(), 16, MenuInkSoft);
	StatusText->SetAutoWrapText(true);
	if (UHorizontalBoxSlot* StatusSlot = StatusRow->AddChildToHorizontalBox(StatusText))
	{
		StatusSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		StatusSlot->SetVerticalAlignment(VAlign_Center);
	}

	FButtonStyle LinkStyle;
	LinkStyle.SetNormal(MakeMenuBrush(FLinearColor::Transparent, MenuInkSoft, 1.5f, 8.f));
	LinkStyle.SetHovered(MakeMenuBrush(FLinearColor::Transparent, MenuAccent, 2.f, 8.f));
	LinkStyle.SetPressed(MakeMenuBrush(MenuPaperPressed, MenuAccent, 2.f, 8.f));
	LinkStyle.SetDisabled(MakeMenuBrush(FLinearColor::Transparent, MenuInkSoft, 1.5f, 8.f));
	LinkStyle.SetNormalPadding(FMargin(12.f, 5.f));
	LinkStyle.SetPressedPadding(FMargin(12.f, 5.f));
	CleanupButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	CleanupButton->SetStyle(LinkStyle);
	CleanupButton->SetToolTipText(NSLOCTEXT("SOMainMenu", "CleanupTip", "방 만들기·찾기가 안 될 때 남은 세션을 정리합니다"));
	CleanupButton->AddChild(MakeMenuText(WidgetTree, NSLOCTEXT("SOMainMenu", "Cleanup", "세션 정리"), 15, MenuInkSoft));
	if (UHorizontalBoxSlot* CleanupSlot = StatusRow->AddChildToHorizontalBox(CleanupButton))
	{
		CleanupSlot->SetVerticalAlignment(VAlign_Center);
		CleanupSlot->SetPadding(FMargin(10.f, 0.f, 0.f, 0.f));
	}

	// ---- 방 목록 카드 ----
	USizeBox* RoomsSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("RoomsCard"));
	RoomsSize->SetWidthOverride(520.f);
	RoomsSize->SetVisibility(ESlateVisibility::Collapsed);
	RoomsCard = RoomsSize;
	if (UHorizontalBoxSlot* RoomsSlot = Cards->AddChildToHorizontalBox(RoomsSize))
	{
		RoomsSlot->SetVerticalAlignment(VAlign_Center);
		RoomsSlot->SetPadding(FMargin(28.f, 0.f, 0.f, 0.f));
	}

	UBorder* Rooms = MakeCard(WidgetTree, FMargin(30.f, 28.f, 30.f, 30.f));
	RoomsSize->SetContent(Rooms);

	UVerticalBox* RoomsColumn = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Rooms->SetContent(RoomsColumn);

	RoomsTitleText = MakeMenuText(WidgetTree, NSLOCTEXT("SOMainMenu", "Rooms", "방 목록"), 26, MenuInk);
	if (UVerticalBoxSlot* RoomsTitleSlot = RoomsColumn->AddChildToVerticalBox(RoomsTitleText))
	{
		RoomsTitleSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	}

	RoomsEmptyText = MakeMenuText(WidgetTree, FText::GetEmpty(), 18, MenuInkSoft);
	RoomsEmptyText->SetAutoWrapText(true);
	if (UVerticalBoxSlot* EmptySlot = RoomsColumn->AddChildToVerticalBox(RoomsEmptyText))
	{
		EmptySlot->SetPadding(FMargin(0.f, 8.f, 0.f, 8.f));
	}

	USizeBox* ListSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	ListSize->SetMaxDesiredHeight(440.f);
	RoomsColumn->AddChildToVerticalBox(ListSize);

	UScrollBox* Scroll = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass());
	ListSize->SetContent(Scroll);
	RoomList = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Scroll->AddChild(RoomList);
}

UButton* USOMainMenuWidget::MakeMenuButton(UVerticalBox* Parent, const FText& Label, bool bPrimary)
{
	// 일시정지 메뉴와 같은 규칙: 주 버튼은 잉크로 채움, 나머지는 테두리만. 올리면 테두리가 주황
	const FLinearColor Fill = bPrimary ? MenuInk : MenuPaper;
	const FLinearColor PressedFill = bPrimary ? MenuInkPressed : MenuPaperPressed;
	const FLinearColor TextColor = bPrimary ? MenuPaper : MenuInk;
	constexpr float Radius = 15.f;

	FButtonStyle Style;
	Style.SetNormal(MakeMenuBrush(Fill, MenuInk, 2.f, Radius));
	Style.SetHovered(MakeMenuBrush(Fill, MenuAccent, 3.f, Radius));
	Style.SetPressed(MakeMenuBrush(PressedFill, MenuAccent, 3.f, Radius));
	Style.SetDisabled(MakeMenuBrush(Fill, MenuInk, 2.f, Radius));
	Style.SetNormalPadding(FMargin(0.f));
	Style.SetPressedPadding(FMargin(0.f));

	UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass());
	Button->SetStyle(Style);

	USizeBox* Height = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
	Height->SetHeightOverride(66.f);
	Height->SetContent(Button);
	if (UVerticalBoxSlot* RowSlot = Parent->AddChildToVerticalBox(Height))
	{
		RowSlot->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
		RowSlot->SetHorizontalAlignment(HAlign_Fill);
	}

	UTextBlock* Text = MakeMenuText(WidgetTree, Label, 24, TextColor);
	if (UButtonSlot* ContentSlot = Cast<UButtonSlot>(Button->AddChild(Text)))
	{
		ContentSlot->SetHorizontalAlignment(HAlign_Center);
		ContentSlot->SetVerticalAlignment(VAlign_Center);
	}
	return Button;
}

void USOMainMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	auto EaseOut = [](float T) { return 1.f - FMath::Square(1.f - FMath::Clamp(T, 0.f, 1.f)); };

	// 처음 뜰 때: 메인 카드가 페이드 + 왼쪽에서 밀려 들어온다
	if (MainCard && IntroElapsed < IntroTime)
	{
		IntroElapsed = FMath::Min(IntroElapsed + InDeltaTime, IntroTime);
		const float E = IntroTime > 0.f ? EaseOut(IntroElapsed / IntroTime) : 1.f;
		MainCard->SetRenderOpacity(E);
		MainCard->SetRenderTranslation(FVector2D((1.f - E) * -32.f, 0.f));
	}

	// 방 목록 카드: 나타날 때 같은 연출
	if (RoomsCard && RoomsIntro < 1.f)
	{
		RoomsIntro = FMath::Min(RoomsIntro + InDeltaTime / 0.3f, 1.f);
		const float E = EaseOut(RoomsIntro);
		RoomsCard->SetRenderOpacity(E);
		RoomsCard->SetRenderTranslation(FVector2D((1.f - E) * -20.f, 0.f));
	}
}

void USOMainMenuWidget::Refresh()
{
	const bool bBusy = Sessions && Sessions->bBusy;

	if (StatusText)
	{
		StatusText->SetText(Sessions ? FText::FromString(Sessions->Status)
			: NSLOCTEXT("SOMainMenu", "NoSessions", "세션 기능을 찾을 수 없습니다."));
		// 처음 안내 문구("Steam에 로그인한 뒤 ...")만 숨긴다.
		// 주의: UNetworkTestSessionSubsystem::Status 기본값 문구에 기대고 있다. 팀원이 그 문구를 바꾸면 안내가 다시 보인다
		//       (세션 쪽에 "대기 상태" 플래그가 생기면 그걸로 바꾼다)
		const bool bIdleHint = Sessions && Sessions->Status.Contains(TEXT("로그인한 뒤"));
		StatusText->SetVisibility(bIdleHint ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
	}

	// 진행 중엔 버튼을 잠그고 흐리게 (종료는 언제든 누를 수 있다)
	for (UButton* Button : { HostButton.Get(), FindButton.Get(), CleanupButton.Get() })
	{
		if (Button)
		{
			Button->SetIsEnabled(Sessions && !bBusy);
			Button->SetRenderOpacity(Sessions && !bBusy ? 1.f : 0.45f);
		}
	}

	// 방 목록 카드
	if (!RoomsCard || !RoomList)
	{
		return;
	}
	const bool bWasVisible = RoomsCard->GetVisibility() != ESlateVisibility::Collapsed;
	RoomsCard->SetVisibility(bShowRooms ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	if (bShowRooms && !bWasVisible)
	{
		RoomsIntro = 0.f;
		RoomsCard->SetRenderOpacity(0.f);
	}

	RoomList->ClearChildren();
	const int32 Count = (Sessions && !bBusy) ? Sessions->GetResultCount() : 0;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		USOMainMenuRoomEntry* Entry = CreateWidget<USOMainMenuRoomEntry>(GetOwningPlayer(), USOMainMenuRoomEntry::StaticClass());
		if (!Entry)
		{
			continue;
		}
		Entry->Configure(Sessions, Index);
		if (UVerticalBoxSlot* EntrySlot = RoomList->AddChildToVerticalBox(Entry))
		{
			EntrySlot->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
		}
	}

	if (RoomsTitleText)
	{
		RoomsTitleText->SetText(Count > 0
			? FText::Format(NSLOCTEXT("SOMainMenu", "RoomsCount", "방 목록 · {0}"), FText::AsNumber(Count))
			: NSLOCTEXT("SOMainMenu", "Rooms", "방 목록"));
	}
	if (RoomsEmptyText)
	{
		RoomsEmptyText->SetText(bBusy ? NSLOCTEXT("SOMainMenu", "Searching", "찾는 중...")
			: NSLOCTEXT("SOMainMenu", "NoRooms", "참가할 수 있는 방이 없어요.\n'방 찾기'를 다시 눌러 보세요."));
		RoomsEmptyText->SetVisibility(Count > 0 ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void USOMainMenuWidget::HandleHostClicked()
{
	if (Sessions && !Sessions->bBusy)
	{
		bShowRooms = false;
		Sessions->HostSession();
		Refresh();
	}
}

void USOMainMenuWidget::HandleFindClicked()
{
	if (Sessions && !Sessions->bBusy)
	{
		bShowRooms = true;
		Sessions->FindSessions();
		Refresh();
	}
}

void USOMainMenuWidget::HandleCleanupClicked()
{
	if (Sessions && !Sessions->bBusy && !Sessions->IsLeaving())
	{
		bShowRooms = false;
		Sessions->LeaveSession();
		Refresh();
	}
}

void USOMainMenuWidget::HandleSettingsClicked()
{
	// 설정 화면은 팀원이 연결한다
	OnSettingsClicked.Broadcast();
}

void USOMainMenuWidget::HandleQuitClicked()
{
	if (Sessions)
	{
		if (!Sessions->IsLeaving())
		{
			Sessions->QuitGame();
		}
		return;
	}
	if (APlayerController* PC = GetOwningPlayer())
	{
		PC->ConsoleCommand(TEXT("quit"));
	}
}
