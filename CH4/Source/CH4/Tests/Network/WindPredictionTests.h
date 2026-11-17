#pragma once

#include "CoreMinimal.h"
#include "Environment/SOWindDirector.h"
#include "GameFramework/GameMode.h"
#include "Player/Character/SOPlayerCharacter.h"
#include "WindPredictionTests.generated.h"

// Opt-in fixture: /Engine/Maps/Entry?game=/Script/CH4.SOWindTestGameMode
UCLASS(NotBlueprintable, Transient)
class ASOWindTestDirector : public ASOWindDirector
{
	GENERATED_BODY()
public:
	ASOWindTestDirector();
	virtual void BeginPlay() override;
};

UCLASS(NotBlueprintable, Transient)
class ASOWindTestCharacter : public ASOPlayerCharacter
{
	GENERATED_BODY()
public:
	ASOWindTestCharacter();
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* Input) override {}
private:
	int32 LastSample = INDEX_NONE;
	bool bJumped = false;
	bool bCorrected = false;
};

UCLASS(NotBlueprintable, Transient)
class ASOWindTestGameMode : public AGameMode
{
	GENERATED_BODY()
public:
	ASOWindTestGameMode();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void RestartPlayer(AController* Player) override;
private:
	int32 NextSpawn = 0;
};
