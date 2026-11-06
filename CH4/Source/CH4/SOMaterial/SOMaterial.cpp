#include "SOMaterial.h"

#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Net/UnrealNetwork.h"
#include "UObject/CoreNet.h"

namespace
{
	const FName GrabPointTag(TEXT("GrabPoint"));
	const FName GripSocketName(TEXT("Grip_A"));
	constexpr double PoseInterval = 0.05;
	constexpr float NormalReleaseDistance = 20.0f;
	constexpr float ForcedReleaseDistance = 50.0f;
	const FName EndSocketNames[] = { TEXT("End_0"), TEXT("End_1") };
	const FName NoJointTag(TEXT("NoJoint"));
}

bool FMaterialRepState::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	uint8 StateValue = static_cast<uint8>(State);
	Ar << StateValue << Location << Rotation << SampleTime << StateRevision;

	UObject* LeaderObject = Leader.Get();
	const bool bLeaderMapped = Map->SerializeObject(Ar, ACharacter::StaticClass(), LeaderObject);

	if (Ar.IsLoading())
	{
		State = static_cast<EMaterialState>(StateValue);
		Leader = Cast<ACharacter>(LeaderObject);
	}

	bOutSuccess = !Ar.IsError();
	return bLeaderMapped;
}

ASOMaterial::ASOMaterial()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
	bReplicates = true;
	SetReplicateMovement(false);
	SetNetUpdateFrequency(30.0f);

	MeshComponent = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MeshComponent"));
	SetRootComponent(MeshComponent);
	MeshComponent->SetCollisionProfileName(TEXT("PhysicsActor"));
}

void ASOMaterial::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, RepState);
	DOREPLIFETIME(ThisClass, Assistant);
	DOREPLIFETIME(ThisClass, Joints);
}

void ASOMaterial::BeginPlay()
{
	Super::BeginPlay();
	SetReplicateMovement(false);

	if (HasAuthority())
	{
		MeshComponent->SetNotifyRigidBodyCollision(true);
		MeshComponent->OnComponentHit.AddDynamic(this, &ThisClass::OnMaterialHit);
	}
	else
	{
		MeshComponent->SetSimulatePhysics(false);
	}

	ApplyCollision(GetState());

	if (HasAuthority())
	{
		MeshComponent->SetSimulatePhysics(GetState() == EMaterialState::Free);
		PublishPose(true);
	}
	else if (bHasClientSample && GetState() != EMaterialState::Carried)
	{
		SetMaterialPose(ClientBlendTo);
	}
}

void ASOMaterial::SetState(EMaterialState NewState, ACharacter* NewLeader)
{
	if (!HasAuthority() || NewState == EMaterialState::PendingRelease)
	{
		return;
	}

	if (NewState == EMaterialState::Carried && Joints.Num() > 0)
	{
		return;
	}

	const bool bNeedsLeader = NewState == EMaterialState::Carried ||
		NewState == EMaterialState::Supported;

	if (bNeedsLeader && !IsValid(NewLeader))
	{
		return;
	}

	NewLeader = bNeedsLeader ? NewLeader : nullptr;

	if (GetState() == NewState && GetLeader() == NewLeader)
	{
		return;
	}

	if (NewState == EMaterialState::Free)
	{
		if (GetState() == EMaterialState::Carried)
		{
			TryRelease(GetLeader(), false);
			return;
		}

		const FTransform Desired = GetActorTransform();
		FTransform ReleasePose;
		if (FindReleasePose(Desired, true, ReleasePose))
		{
			ReleaseFromPose(ReleasePose);
		}
		else
		{
			EnterPendingRelease(Desired);
		}
		return;
	}

	FTransform CarryPose;
	if (NewState == EMaterialState::Carried && !GetCarryTransform(NewLeader, CarryPose))
	{
		return;
	}

	MeshComponent->SetSimulatePhysics(false);
	bWatchPawnContact = false;
	LastPawnContact.Reset();
	LastClearCarryPose.Reset();

	RepState.State = NewState;
	RepState.Leader = NewLeader;
	++RepState.StateRevision;

	if (NewState == EMaterialState::Carried)
	{
		ApplyCollision(NewState);
		SetMaterialPose(CarryPose);
		bool bNonPawnBlocker;
		if (!HasReleaseBlocker(CarryPose, bNonPawnBlocker))
		{
			LastClearCarryPose = CarryPose;
		}
	}
	else
	{
		Assistant = nullptr;
		ApplyCollision(NewState);
	}

	PublishPose(true);
}

void ASOMaterial::ApplyCollision(EMaterialState State)
{
	const bool bCarried = State == EMaterialState::Carried;
	const bool bPending = State == EMaterialState::PendingRelease;
	const bool bUsePhysicsCollision = HasAuthority() && !bPending;

	MeshComponent->SetCollisionEnabled(bUsePhysicsCollision
		? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::QueryOnly);
	MeshComponent->SetCollisionResponseToChannel(ECC_Pawn,
		bCarried || bPending ? ECR_Ignore : ECR_Block);
}

bool ASOMaterial::GetCarryTransform(ACharacter* Character, FTransform& OutTransform) const
{
	const USceneComponent* GrabPoint = IsValid(Character)
		? Character->FindComponentByTag<USceneComponent>(GrabPointTag) : nullptr;
	if (!GrabPoint || !MeshComponent->DoesSocketExist(GripSocketName))
	{
		return false;
	}

	const FTransform Grip = MeshComponent->GetSocketTransform(GripSocketName, RTS_Component);
	const FQuat Rotation = GrabPoint->GetComponentQuat() * Grip.GetRotation().Inverse();
	const FVector Offset = Rotation.RotateVector(Grip.GetLocation() * GetActorScale3D());
	OutTransform = FTransform(Rotation, GrabPoint->GetComponentLocation() - Offset, GetActorScale3D());
	return true;
}

void ASOMaterial::SetMaterialPose(const FTransform& Transform)
{
	SetActorLocationAndRotation(Transform.GetLocation(), Transform.GetRotation(),
		false, nullptr, ETeleportType::TeleportPhysics);
}

bool ASOMaterial::HasReleaseBlocker(const FTransform& Transform, bool& bNonPawnBlocker) const
{
	bNonPawnBlocker = false;
	TArray<FOverlapResult> Overlaps;
	const FComponentQueryParams Params(SCENE_QUERY_STAT(MaterialReleaseOverlap), this);
	GetWorld()->ComponentOverlapMulti(Overlaps, MeshComponent, Transform.GetLocation(),
		Transform.GetRotation(), Params, FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects));

	bool bBlocked = false;
	for (const FOverlapResult& Result : Overlaps)
	{
		const UPrimitiveComponent* Other = Result.GetComponent();
		if (!IsValid(Other))
		{
			continue;
		}

		const ECollisionChannel Channel = Other->GetCollisionObjectType();
		const ECollisionResponse MaterialResponse = Channel == ECC_Pawn
			? ECR_Block : MeshComponent->GetCollisionResponseToChannel(Channel);

		if (MaterialResponse == ECR_Block &&
			Other->GetCollisionResponseToChannel(MeshComponent->GetCollisionObjectType()) == ECR_Block)
		{
			bBlocked = true;
			bNonPawnBlocker |= Channel != ECC_Pawn;
		}
	}
	return bBlocked;
}

bool ASOMaterial::IsReleasePathClear(const FTransform& From, const FVector& To) const
{
	TArray<FHitResult> Hits;
	FComponentQueryParams Params(SCENE_QUERY_STAT(MaterialReleasePath), this);
	Params.bFindInitialOverlaps = true;

	// Ignore pawns in the path query itself so a pawn cannot hide a wall hit.
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		Params.AddIgnoredActor(*It);
	}

	return !GetWorld()->ComponentSweepMulti(Hits, MeshComponent, From.GetLocation(), To,
		From.GetRotation(), Params);
}

bool ASOMaterial::FindReleasePose(
	const FTransform& Desired, bool bForced, FTransform& OutTransform) const
{
	bool bNonPawnBlocker;
	if (!HasReleaseBlocker(Desired, bNonPawnBlocker))
	{
		OutTransform = Desired;
		return true;
	}

	const float MaxDistance = bForced ? ForcedReleaseDistance : NormalReleaseDistance;
	if (!bNonPawnBlocker)
	{
		// The only initial blockers are pawns. Never move the board through geometry.
		for (float Offset = 5.0f; Offset <= MaxDistance; Offset += 5.0f)
		{
			FTransform Candidate = Desired;
			Candidate.AddToTranslation(FVector(0.0, 0.0, Offset));
			bool bCandidateNonPawnBlocker;
			if (!HasReleaseBlocker(Candidate, bCandidateNonPawnBlocker) &&
				IsReleasePathClear(Candidate, Desired.GetLocation()))
			{
				OutTransform = Candidate;
				return true;
			}
		}
	}

	if (bForced && LastClearCarryPose.IsSet())
	{
		const FTransform& Previous = LastClearCarryPose.GetValue();
		bool bPreviousNonPawnBlocker;
		if (FVector::DistSquared(Previous.GetLocation(), Desired.GetLocation()) <= FMath::Square(MaxDistance) &&
			!HasReleaseBlocker(Previous, bPreviousNonPawnBlocker))
		{
			// Recover on the last verified side instead of guessing a direction through a wall.
			OutTransform = Previous;
			return true;
		}
	}

	return false;
}

bool ASOMaterial::TryRelease(ACharacter* Requester, bool bForced)
{
	if (!HasAuthority() || GetState() != EMaterialState::Carried || GetLeader() != Requester)
	{
		return false;
	}

	FTransform Desired = GetActorTransform();
	GetCarryTransform(Requester, Desired);
	FTransform ReleasePose;
	if (FindReleasePose(Desired, bForced, ReleasePose))
	{
		ReleaseFromPose(ReleasePose);
		return true;
	}

	if (bForced)
	{
		EnterPendingRelease(Desired);
		return true;
	}

	return false;
}

bool ASOMaterial::BeginSupport(ACharacter* Requester)
{
	if (!HasAuthority() || GetState() != EMaterialState::Carried || GetLeader() != Requester)
	{
		return false;
	}

	SetState(EMaterialState::Supported, Requester);
	return GetState() == EMaterialState::Supported;
}

bool ASOMaterial::EndSupport(ACharacter* Requester)
{
	if (!HasAuthority() || GetState() != EMaterialState::Supported || GetLeader() != Requester)
	{
		return false;
	}

	const int32 JointCount = Joints.Num();

	if (JointCount >= 2)
	{
		SetState(EMaterialState::Joined, nullptr);
	}
	else if (JointCount == 1)
	{
		SetState(EMaterialState::Cantilever, nullptr);
	}
	else
	{
		SetState(EMaterialState::Free, nullptr);
	}

	return true;
}

bool ASOMaterial::GetEndLocation(int32 EndIndex, FVector& OutLocation) const
{
	if (EndIndex < 0 || EndIndex > 1 || !MeshComponent->DoesSocketExist(EndSocketNames[EndIndex]))
	{
		return false;
	}

	OutLocation = MeshComponent->GetSocketLocation(EndSocketNames[EndIndex]);
	return true;
}

bool ASOMaterial::FindJointSurface(int32 EndIndex, UPrimitiveComponent*& OutSurface) const
{
	OutSurface = nullptr;

	FVector EndLocation;
	
	if (!GetEndLocation(EndIndex, EndLocation))
	{
		return false;
	}

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_WorldStatic);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);

	const FCollisionQueryParams Params(SCENE_QUERY_STAT(MaterialJointSurface), false, this);

	TArray<FOverlapResult> Overlaps;
	GetWorld()->OverlapMultiByObjectType(Overlaps, EndLocation, FQuat::Identity, ObjectParams, FCollisionShape::MakeSphere(JointSurfaceRadius), Params);

	for (const FOverlapResult& Result : Overlaps)
	{
		UPrimitiveComponent* Other = Result.GetComponent();
		AActor* OtherActor = Result.GetActor();

		if (!IsValid(Other) || !IsValid(OtherActor))
		{
			continue;
		}

		if (OtherActor->IsA<ASOMaterial>() || Other->IsSimulatingPhysics())
		{
			continue;
		}

		if (OtherActor->ActorHasTag(NoJointTag) || Other->ComponentHasTag(NoJointTag))
		{
			continue;
		}

		if (Other->GetCollisionResponseToChannel(MeshComponent->GetCollisionObjectType()) != ECR_Block)
		{
			continue;
		}

		OutSurface = Other;
		return true;
	}
	return false;
}

bool ASOMaterial::HasJoinAtEnd(int32 EndIndex) const
{
	for (const FSOJointRecord& Joint : Joints)
	{
		if (Joint.EndIndex == EndIndex)
		{
			return true;
		}
	}
	return false;
}

bool ASOMaterial::AddJoint(int32 EndIndex, FName ItemID, float MaxDurability, bool bUnbreakable, UPrimitiveComponent* Surface)
{
	if (!HasAuthority() || GetState() != EMaterialState::Supported || HasJoinAtEnd(EndIndex) || !IsValid(Surface))
	{
		return false;
	}

	FSOJointRecord Record;
	Record.EndIndex = EndIndex;
	Record.ItemID = ItemID;
	Record.MaxDurability = MaxDurability;
	Record.Durability = MaxDurability;
	Record.bUnbreakable = bUnbreakable;
	Record.AttachedTo = Surface;

	Joints.Add(Record);
	NotifyJointsChanged();
	return true;
}

void ASOMaterial::EnterPendingRelease(const FTransform& Desired)
{
	MeshComponent->SetSimulatePhysics(false);
	RepState.State = EMaterialState::PendingRelease;
	RepState.Leader = nullptr;
	Assistant = nullptr;
	++RepState.StateRevision;

	SetMaterialPose(Desired);
	ApplyCollision(GetState());
	PublishPose(true);
}

void ASOMaterial::ReleaseFromPose(const FTransform& Transform)
{
	MeshComponent->SetSimulatePhysics(false);
	SetMaterialPose(Transform);

	RepState.State = EMaterialState::Free;
	RepState.Leader = nullptr;
	Assistant = nullptr;
	++RepState.StateRevision;

	ApplyCollision(GetState());
	LastClearCarryPose.Reset();
	LastPawnContact.Reset();
	bWatchPawnContact = false;

	MeshComponent->SetSimulatePhysics(true);
	MeshComponent->SetPhysicsLinearVelocity(FVector::ZeroVector);
	MeshComponent->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
	MeshComponent->WakeAllRigidBodies();
	bWasAwake = MeshComponent->IsAnyRigidBodyAwake();
	PublishPose(true);
}

void ASOMaterial::PublishPose(bool bForceUpdate)
{
	RepState.Location = GetActorLocation();
	RepState.Rotation = GetActorQuat();
	RepState.SampleTime = GetWorld()->GetTimeSeconds();

	if (bForceUpdate)
	{
		ForceNetUpdate();
	}
}

void ASOMaterial::OnRep_Joints()
{
	NotifyJointsChanged();
}

void ASOMaterial::NotifyJointsChanged()
{
	OnJointsChanged.Broadcast();
}

void ASOMaterial::OnRep_Material()
{
	const FTransform NewPose(RepState.Rotation, RepState.Location, GetActorScale3D());
	const bool bNewState = !bHasClientSample || LastClientRevision != RepState.StateRevision;

	if (bNewState)
	{
		MeshComponent->SetSimulatePhysics(false);
		ApplyCollision(GetState());
	}

	ClientBlendFrom = bNewState ? NewPose : GetActorTransform();
	ClientBlendTo = NewPose;
	ClientBlendElapsed = 0.0f;
	ClientBlendDuration = bNewState ? 0.0f :
		static_cast<float>(FMath::Clamp(RepState.SampleTime - LastClientSampleTime, 0.02, 0.15));

	bHasClientSample = true;
	LastClientRevision = RepState.StateRevision;
	LastClientSampleTime = RepState.SampleTime;

	if (bNewState)
	{
		UpdateClientPose(0.0f);
	}
}

void ASOMaterial::UpdateClientPose(float DeltaSeconds)
{
	if (!bHasClientSample)
	{
		return;
	}

	if (GetState() == EMaterialState::Carried)
	{
		FTransform CarryPose;
		SetMaterialPose(GetCarryTransform(GetLeader(), CarryPose) ? CarryPose : ClientBlendTo);
		return;
	}

	ClientBlendElapsed += DeltaSeconds;
	const float Alpha = ClientBlendDuration > 0.0f
		? FMath::Clamp(ClientBlendElapsed / ClientBlendDuration, 0.0f, 1.0f) : 1.0f;
	const FQuat Rotation = FQuat::Slerp(ClientBlendFrom.GetRotation(), ClientBlendTo.GetRotation(), Alpha);
	const FVector Location = FMath::Lerp(ClientBlendFrom.GetLocation(), ClientBlendTo.GetLocation(), Alpha);
	SetMaterialPose(FTransform(Rotation, Location, GetActorScale3D()));
}

void ASOMaterial::OnMaterialHit(
	UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
	FVector NormalImpulse, const FHitResult& Hit)
{
	if (GetState() == EMaterialState::Free)
	{
		if (UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(OtherComponent))
		{
			LastPawnContact = Capsule;
			bWatchPawnContact = true;
		}
	}
}

void ASOMaterial::CheckSleepingPawnSupport()
{
	if (!bWatchPawnContact)
	{
		return;
	}

	TArray<FHitResult> Hits;
	FComponentQueryParams Params(SCENE_QUERY_STAT(MaterialPawnSupport), this);
	Params.bFindInitialOverlaps = true;
	const FVector Location = GetActorLocation();
	GetWorld()->ComponentSweepMulti(Hits, MeshComponent, Location + FVector(0.0, 0.0, 2.0),
		Location - FVector(0.0, 0.0, 4.0), GetActorQuat(), Params);

	const UCapsuleComponent* Capsule = LastPawnContact.Get();
	for (const FHitResult& Hit : Hits)
	{
		if (Capsule && Hit.GetComponent() == Capsule)
		{
			return;
		}
	}

	LastPawnContact.Reset();
	bWatchPawnContact = false;
	MeshComponent->WakeAllRigidBodies();
}

void ASOMaterial::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (!HasAuthority())
	{
		UpdateClientPose(DeltaSeconds);
		return;
	}

	if (GetState() == EMaterialState::Carried)
	{
		FTransform CarryPose;
		if (GetCarryTransform(GetLeader(), CarryPose))
		{
			SetMaterialPose(CarryPose);
		}
	}

	const double Now = GetWorld()->GetTimeSeconds();
	if (Now < NextServerUpdate)
	{
		return;
	}
	NextServerUpdate = Now + PoseInterval;

	if (GetState() == EMaterialState::Carried)
	{
		const FTransform CarryPose = GetActorTransform();
		bool bNonPawnBlocker;
		if (!HasReleaseBlocker(CarryPose, bNonPawnBlocker))
		{
			LastClearCarryPose = CarryPose;
		}
	}
	else if (GetState() == EMaterialState::PendingRelease)
	{
		FTransform ReleasePose;
		if (FindReleasePose(GetActorTransform(), true, ReleasePose))
		{
			ReleaseFromPose(ReleasePose);
		}
	}
	else if (GetState() == EMaterialState::Free)
	{
		if (!MeshComponent->IsAnyRigidBodyAwake())
		{
			CheckSleepingPawnSupport();
		}

		const bool bAwake = MeshComponent->IsAnyRigidBodyAwake();
		if (bAwake || bAwake != bWasAwake ||
			!RepState.Location.Equals(GetActorLocation(), 0.1) ||
			!RepState.Rotation.Equals(GetActorQuat(), 0.001))
		{
			PublishPose(bAwake != bWasAwake);
		}
		bWasAwake = bAwake;
	}
	else if (!RepState.Location.Equals(GetActorLocation(), 0.1) ||
		!RepState.Rotation.Equals(GetActorQuat(), 0.001))
	{
		PublishPose(false);
	}
}
