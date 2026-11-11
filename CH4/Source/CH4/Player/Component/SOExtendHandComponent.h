// SOExtendHandComponent.h

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SOExtendHandComponent.generated.h"


UCLASS( ClassGroup=(Custom), meta=(BlueprintSpawnableComponent) )
class CH4_API USOExtendHandComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	USOExtendHandComponent();

	void TryPlayerGrab();

	void SetbIsGrabbing(bool Temp);
protected:
	virtual void BeginPlay() override;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps);

	void CravingPlayer(ACharacter* OtherActor);

	UFUNCTION(Server, Reliable)
	void Server_CravingPlayer(ACharacter* OtherActor);
	
	UFUNCTION(Server, Reliable)
	void Server_SetbIsGrabbing(bool Temp);

	void OnRep_GrabPlayer();
public:	
	UPROPERTY()
	TObjectPtr<ACharacter> OwnerActor;

	UPROPERTY(EditAnywhere)
	float GrabRadius;
	
	UPROPERTY(EditAnywhere)
	float BreakDistance;

	FName HandSocket = TEXT("Hand_r");

	UPROPERTY(Replicated)
	bool bIsGrabbing = true;
};
