#include "Environment/SOFloatingDebris.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"

ASOFloatingDebris::ASOFloatingDebris()
{
	SetMobility(EComponentMobility::Movable);

	// 플레이어·트레이스와 안 부딪힘. 지형과 다른 잔해에만 부딪힘
	UStaticMeshComponent* Mesh = GetStaticMeshComponent();
	Mesh->SetCollisionProfileName(UCollisionProfile::CustomCollisionProfileName);
	Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Mesh->SetCollisionObjectType(ECC_PhysicsBody);
	Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
	Mesh->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
	Mesh->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
	Mesh->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
	Mesh->CanCharacterStepUpOn = ECB_No;
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->SetSimulatePhysics(true);
}

void ASOFloatingDebris::Reset()
{
	Super::Reset();

	SetActorTransform(InitialTransform, false, nullptr, ETeleportType::ResetPhysics);

	UStaticMeshComponent* Mesh = GetStaticMeshComponent();
	if (Mesh && Mesh->IsSimulatingPhysics())
	{
		Mesh->SetPhysicsLinearVelocity(FVector::ZeroVector);
		Mesh->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
	}
}

void ASOFloatingDebris::BeginPlay()
{
	Super::BeginPlay();

	InitialTransform = GetActorTransform();
}
