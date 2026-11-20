#include "NetworkTestTarget.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Net/UnrealNetwork.h"
#include "NetworkTestGameMode.h"
#include "UObject/ConstructorHelpers.h"

ANetworkTestTarget::ANetworkTestTarget()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	UStaticMeshComponent* Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("TestTargetBody"));
	SetRootComponent(Body);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetRelativeScale3D(FVector(0.4f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube"));
	Body->SetStaticMesh(Cube.Object);
}

void ANetworkTestTarget::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ANetworkTestTarget, Activation);
}

void ANetworkTestTarget::OnRep_Activation()
{
	SetActorScale3D(FVector(Activation.ActivationCount == 0 ? 0.4f : 0.7f));
	UE_LOG(LogNetworkTest, Display, TEXT("NET_TEST Target Index=%d Count=%d Activator=%d Mock=1"),
		Activation.TargetIndex, Activation.ActivationCount, Activation.ActivatorId);
}

void ANetworkTestTarget::PublishActivation()
{
	check(HasAuthority());
	OnRep_Activation();
	ForceNetUpdate();
}
