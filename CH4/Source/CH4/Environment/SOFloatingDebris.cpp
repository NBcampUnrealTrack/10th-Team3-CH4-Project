#include "Environment/SOFloatingDebris.h"

#include "Components/StaticMeshComponent.h"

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
