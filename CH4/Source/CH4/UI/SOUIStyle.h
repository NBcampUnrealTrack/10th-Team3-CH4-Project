// ============================================================================
// SOUIStyle.h
//
// [역할]
//   C++로 만드는 UI(HUD·일시정지·메인 메뉴)가 같이 쓰는 종이/잉크 팔레트, 둥근 상자 브러시, 폰트.
//   색이나 폰트를 바꿀 때는 여기 한 곳만 고친다 (예: OK Mallang 폰트로 교체 → MakeFont)
// ============================================================================

#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateTypes.h"
#include "Sound/SoundBase.h"

namespace SOUI
{
	inline const FLinearColor Paper(FColor(0xF3, 0xE9, 0xD2));
	inline const FLinearColor PaperPressed(FColor(0xE6, 0xD8, 0xBA));
	inline const FLinearColor Ink(FColor(0x3B, 0x2A, 0x1E));
	inline const FLinearColor InkPressed(FColor(0x2A, 0x1E, 0x15));
	inline const FLinearColor InkSoft = Ink.CopyWithNewOpacity(0.6f);
	inline const FLinearColor Accent(FColor(0xE0, 0x78, 0x2F));
	inline const FLinearColor Alert(FColor(0xC9, 0x45, 0x2F));

	// 둥근 상자 (모서리마다 반지름)
	inline FSlateBrush MakeBrush(const FLinearColor& Fill, const FLinearColor& Outline, float OutlineWidth, const FVector4& Radii)
	{
		FSlateBrush Brush;
		Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
		Brush.TintColor = FSlateColor(Fill);
		Brush.OutlineSettings = FSlateBrushOutlineSettings(Radii, FSlateColor(Outline), OutlineWidth);
		Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
		return Brush;
	}

	// 둥근 상자 (네 모서리 같은 반지름)
	inline FSlateBrush MakeBrush(const FLinearColor& Fill, const FLinearColor& Outline, float OutlineWidth, float Radius)
	{
		return MakeBrush(Fill, Outline, OutlineWidth, FVector4(Radius, Radius, Radius, Radius));
	}

	// 버튼에 누름·올림 소리를 넣는다 (/Game/Stick_On/Audio/Game/SW_SOUIClick, SW_SOUIHover. 없으면 무음)
	inline void ApplyButtonSounds(FButtonStyle& Style)
	{
		static TWeakObjectPtr<USoundBase> Click;
		static TWeakObjectPtr<USoundBase> Hover;
		static bool bLoaded = false;
		if (!bLoaded || (!Click.IsValid() && !Hover.IsValid()))
		{
			bLoaded = true;
			Click = LoadObject<USoundBase>(nullptr, TEXT("/Game/Stick_On/Audio/Game/SW_SOUIClick.SW_SOUIClick"), nullptr, LOAD_NoWarn | LOAD_Quiet);
			Hover = LoadObject<USoundBase>(nullptr, TEXT("/Game/Stick_On/Audio/Game/SW_SOUIHover.SW_SOUIHover"), nullptr, LOAD_NoWarn | LOAD_Quiet);
		}
		if (Click.IsValid())
		{
			FSlateSound Sound;
			Sound.SetResourceObject(Click.Get());
			Style.SetPressedSound(Sound);
		}
		if (Hover.IsValid())
		{
			FSlateSound Sound;
			Sound.SetResourceObject(Hover.Get());
			Style.SetHoveredSound(Sound);
		}
	}

	// UI 공용 폰트 (지금은 엔진 Roboto Bold, 한글은 대체 글꼴로 그려진다)
	inline FSlateFontInfo MakeFont(int32 Size, int32 LetterSpacing = 0)
	{
		static TWeakObjectPtr<UObject> CachedFont;
		if (!CachedFont.IsValid())
		{
			CachedFont = LoadObject<UObject>(nullptr, TEXT("/Engine/EngineFonts/Roboto.Roboto"));
		}

		FSlateFontInfo Font;
		Font.FontObject = CachedFont.Get();
		Font.TypefaceFontName = TEXT("Bold");
		Font.Size = Size;
		Font.LetterSpacing = LetterSpacing;
		return Font;
	}
}
