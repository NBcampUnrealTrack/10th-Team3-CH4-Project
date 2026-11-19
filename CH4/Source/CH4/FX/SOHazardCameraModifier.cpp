#include "FX/SOHazardCameraModifier.h"

#include "Camera/CameraTypes.h"

void USOHazardCameraModifier::AddShake(float InStrength, float InDuration)
{
	const float Current = Duration > 0.f ? Strength * (Remaining / Duration) : 0.f;
	if (InStrength >= Current)
	{
		Strength = InStrength;
		Duration = FMath::Max(InDuration, KINDA_SMALL_NUMBER);
		Remaining = Duration;
	}
}

bool USOHazardCameraModifier::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
	Super::ModifyCamera(DeltaTime, InOutPOV);

	if (Remaining <= 0.f)
	{
		return false;
	}

	Remaining = FMath::Max(0.f, Remaining - DeltaTime);
	Clock += DeltaTime;

	// 처음에 세고 끝으로 갈수록 잦아든다
	const float Fade = Remaining / Duration;
	const float Amount = Strength * Fade * Fade;
	InOutPOV.Rotation.Pitch += Amount * 1.2f * FMath::PerlinNoise1D(Clock * 13.f);
	InOutPOV.Rotation.Yaw += Amount * 0.9f * FMath::PerlinNoise1D(Clock * 11.f + 5.3f);
	InOutPOV.Rotation.Roll += Amount * 1.6f * FMath::PerlinNoise1D(Clock * 7.f + 9.1f);
	return false;
}
