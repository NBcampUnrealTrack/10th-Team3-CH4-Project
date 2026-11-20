#include "Player/Controller/SOSpectateCamera.h"

#include "Camera/CameraComponent.h"
#include "GameFramework/SpringArmComponent.h"

ASOSpectateCamera::ASOSpectateCamera()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	SetCanBeDamaged(false);

	Pivot = CreateDefaultSubobject<USceneComponent>(TEXT("Pivot"));
	SetRootComponent(Pivot);

	Arm = CreateDefaultSubobject<USpringArmComponent>(TEXT("Arm"));
	Arm->SetupAttachment(Pivot);
	Arm->TargetArmLength = 380.f;
	Arm->ProbeSize = 12.f;
	// 캐릭터 캡슐은 Visibility 를 무시하므로, 보고 있는 팀원 몸에 걸려 카메라가 당겨지지 않는다 (벽·판자에는 걸린다)
	Arm->ProbeChannel = ECC_Visibility;
	Arm->bDoCollisionTest = true;
	Arm->bUsePawnControlRotation = false;
	Arm->bInheritPitch = true;
	Arm->bInheritYaw = true;
	Arm->bInheritRoll = false;
	// 팀원을 바꿀 때 휙 순간이동하지 않고 따라가게
	Arm->bEnableCameraLag = true;
	Arm->CameraLagSpeed = 8.f;
	Arm->CameraLagMaxDistance = 0.f;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Arm, USpringArmComponent::SocketName);
	Camera->bUsePawnControlRotation = false;
}
