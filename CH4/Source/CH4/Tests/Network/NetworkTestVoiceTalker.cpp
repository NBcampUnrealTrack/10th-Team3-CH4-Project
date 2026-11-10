#include "NetworkTestVoiceTalker.h"
#include "Components/AudioComponent.h"

void UNetworkTestVoiceTalker::OnTalkingBegin(UAudioComponent* AudioComponent)
{
	Super::OnTalkingBegin(AudioComponent);
	Playback = AudioComponent;
	SetPlaybackVolume(PlaybackVolume);
}

void UNetworkTestVoiceTalker::SetPlaybackVolume(float Value)
{
	PlaybackVolume = FMath::Clamp(Value, 0.0f, 2.0f);
	if (Playback.IsValid())
	{
		Playback->SetVolumeMultiplier(PlaybackVolume);
	}
}
