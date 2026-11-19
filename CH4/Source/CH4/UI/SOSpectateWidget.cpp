// SOSpectateWidget.cpp

#include "UI/SOSpectateWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UI/SOUIStyle.h"

namespace SOSpectateUI
{
	UTextBlock* SpectateText(UWidgetTree* Tree, const FText& Text, int32 Size, const FLinearColor& Color)
	{
		UTextBlock* Block = Tree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
		Block->SetText(Text);
		Block->SetFont(SOUI::MakeFont(Size));
		Block->SetColorAndOpacity(FSlateColor(Color));
		Block->SetShadowColorAndOpacity(FLinearColor::Transparent);
		Block->SetJustification(ETextJustify::Center);
		return Block;
	}
}

void USOSpectateWidget::NativeOnInitialized()
{
	BuildDefaultLayout();
	Super::NativeOnInitialized();
}

void USOSpectateWidget::SetTargetName(const FText& Name)
{
	if (Txt_Target)
	{
		Txt_Target->SetText(FText::Format(NSLOCTEXT("SOSpectate", "Watching", "{0} 관전 중"), Name));
	}
}

void USOSpectateWidget::BuildDefaultLayout()
{
	using namespace SOSpectateUI;

	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
	}
	if (WidgetTree->RootWidget)
	{
		return; // WBP 레이아웃이 있으면 그걸 쓴다
	}

	// 화면 전체(클릭 통과) → 아래 가운데에 종이 알약
	UBorder* Root = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Root"));
	Root->SetBrush(SOUI::MakeBrush(FLinearColor::Transparent, FLinearColor::Transparent, 0.f, 0.f));
	Root->SetPadding(FMargin(0.f, 0.f, 0.f, 64.f));
	Root->SetHorizontalAlignment(HAlign_Center);
	Root->SetVerticalAlignment(VAlign_Bottom);
	Root->SetVisibility(ESlateVisibility::HitTestInvisible);
	WidgetTree->RootWidget = Root;

	UBorder* Pill = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Pill"));
	Pill->SetBrush(SOUI::MakeBrush(SOUI::Paper, SOUI::Ink, 2.f, 14.f));
	Pill->SetPadding(FMargin(16.f, 8.f, 16.f, 8.f));
	Root->SetContent(Pill);

	UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
	Pill->SetContent(Column);

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass());
	if (UVerticalBoxSlot* RowSlot = Column->AddChildToVerticalBox(Row))
	{
		RowSlot->SetHorizontalAlignment(HAlign_Center);
	}

	// [쓰러졌어요] 빨간 꼬리표
	UBorder* Tag = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Tag"));
	Tag->SetBrush(SOUI::MakeBrush(SOUI::Alert, SOUI::Ink, 1.5f, 6.f));
	Tag->SetPadding(FMargin(8.f, 2.f, 8.f, 2.f));
	Tag->SetContent(SpectateText(WidgetTree, NSLOCTEXT("SOSpectate", "Down", "쓰러졌어요"), 13, SOUI::Paper));
	if (UHorizontalBoxSlot* TagSlot = Row->AddChildToHorizontalBox(Tag))
	{
		TagSlot->SetVerticalAlignment(VAlign_Center);
		TagSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
	}

	Txt_Target = SpectateText(WidgetTree, FText::GetEmpty(), 17, SOUI::Ink);
	if (UHorizontalBoxSlot* NameSlot = Row->AddChildToHorizontalBox(Txt_Target))
	{
		NameSlot->SetVerticalAlignment(VAlign_Center);
	}

	UTextBlock* Hint = SpectateText(WidgetTree, NSLOCTEXT("SOSpectate", "Hint", "마우스: 시점 돌리기   클릭: 다음 사람"), 12, SOUI::InkSoft);
	if (UVerticalBoxSlot* HintSlot = Column->AddChildToVerticalBox(Hint))
	{
		HintSlot->SetHorizontalAlignment(HAlign_Center);
		HintSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
	}
}
