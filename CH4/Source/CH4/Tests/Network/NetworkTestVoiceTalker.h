#pragma once

#include "CoreMinimal.h"
#include "Net/VoiceConfig.h"
#include "NetworkTestVoiceTalker.generated.h"

UCLASS()
class CH4_API UNetworkTestVoiceTalker : public UVOIPTalker
{
	GENERATED_BODY()
public:
	virtual void OnTalkingBegin(UAudioComponent* AudioComponent) override;
	void SetPlaybackVolume(float Value);
private:
	float PlaybackVolume = 1.0f;
	TWeakObjectPtr<UAudioComponent> Playback;
};
