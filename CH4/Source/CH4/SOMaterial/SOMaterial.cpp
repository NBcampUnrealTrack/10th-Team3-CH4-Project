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
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"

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

constexpr double CarryForwardOffset = 100.0f;
FVector GetCarryTargetLocation(const ACharacter& Character, const USceneComponent& Hand)
{
	const FVector Forward = Character.GetBaseAimRotation().Vector();
	return Hand.GetComponentLocation() + Forward * CarryForwardOffset;
}

bool FMaterialRepState::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	uint8 StateValue = static_cast<uint8>(State);

	Ar << StateValue << Location << Rotation << SampleTime << StateRevision;

	const EMaterialState SerializedState = static_cast<EMaterialState>(StateValue);

	if (SerializedState == EMaterialState::Carried ||
		SerializedState == EMaterialState::Supported)
	{
		Ar << GrabLocalPoint;
	}

	else if (Ar.IsLoading())
	{
		GrabLocalPoint = FVector::ZeroVector;
	}

	bool bPreviewLocationOk = true;

	if (SerializedState == EMaterialState::Carried)
	{
		FRotator PreviewRotation = CarryPreviewRotation.Rotator();
		uint8 BlockedBit = bCarryPreviewBlocked ? 1 : 0;

		Ar << CarryPreviewLocation;
		PreviewRotation.SerializeCompressedShort(Ar);
		Ar.SerializeBits(&BlockedBit, 1);

		if (Ar.IsLoading())
		{
			CarryPreviewRotation = PreviewRotation.Quaternion();
			bCarryPreviewBlocked = BlockedBit != 0;
		}
	}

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

	// 미리보기
	CarryPreviewMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CarryPreviewMesh"));
	CarryPreviewMesh->SetupAttachment(MeshComponent);
	CarryPreviewMesh->SetAbsolute(true, true, true);
	CarryPreviewMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CarryPreviewMesh->SetGenerateOverlapEvents(false);
	CarryPreviewMesh->SetCanEverAffectNavigation(false);
	CarryPreviewMesh->SetCastShadow(false);
	CarryPreviewMesh->SetVisibility(false);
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
	SetStateInternal(NewState, NewLeader, nullptr);
}

void ASOMaterial::ApplyCollision(EMaterialState State)
{
	const bool bPending = State == EMaterialState::PendingRelease;
	const bool bUsePhysicsCollision = HasAuthority() && !bPending;

	MeshComponent->SetCollisionEnabled(bUsePhysicsCollision
		? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::QueryOnly);
	MeshComponent->SetCollisionResponseToChannel(ECC_Pawn, bPending ? ECR_Ignore : ECR_Block);

	if (HasAuthority())
	{
		MeshComponent->SetUseCCD(State == EMaterialState::Free);
	}
}

bool ASOMaterial::GetCarryTransform(
	ACharacter* Character, FTransform& OutTransform) const
{
	const USceneComponent* Hand = IsValid(Character)
		? Character->FindComponentByTag<USceneComponent>(GrabPointTag)
		: nullptr;

	if (!Hand)
	{
		return false;
	}

	OutTransform = MakeCarryTransform(
		*Character, *Hand, RepState.GrabLocalPoint, CarryTargetRotation);
	return true;
}
FTransform ASOMaterial::MakeCarryTransform(
	const ACharacter& Character, const USceneComponent& Hand,
	const FVector& LocalGrabPoint, const FQuat& TargetRotation) const
{
	const FVector Scale = GetActorScale3D();
	const FVector WorldOffset = TargetRotation.RotateVector(LocalGrabPoint * Scale);
	const FVector Target = GetCarryTargetLocation(Character, Hand);

	return FTransform(TargetRotation, Target - WorldOffset, Scale);
}

void ASOMaterial::RotateCarryTarget(const ACharacter& Requester, float YawDegrees, float PitchDegrees)
{
	if (!HasAuthority() || GetState() != EMaterialState::Carried || GetLeader() != &Requester 
		|| !FMath::IsFinite(YawDegrees) || !FMath::IsFinite(PitchDegrees))
	{
		return;
	}

	constexpr float MaxDegreesPerRequest = 12.f;
	const double Yaw = FMath::Clamp(YawDegrees, -MaxDegreesPerRequest, MaxDegreesPerRequest);
	const double Pitch = FMath::Clamp(PitchDegrees, -MaxDegreesPerRequest, MaxDegreesPerRequest);
	const FVector ViewRight = FRotator(0.0, Requester.GetBaseAimRotation().Yaw + 90.0, 0.0).Vector();

	const FQuat YawDelta(FVector::UpVector, FMath::DegreesToRadians(Yaw));
	const FQuat PitchDelta(ViewRight, FMath::DegreesToRadians(-Pitch));

	CarryTargetRotation = (PitchDelta * YawDelta * CarryTargetRotation).GetNormalized();
}

void ASOMaterial::SetStateInternal(EMaterialState NewState, ACharacter* NewLeader, const FVector* NewGrabLocalPoint)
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

	FVector NextGrabPoint = RepState.GrabLocalPoint;
	FQuat NextTargetRotation = GetActorQuat();
	FTransform CarryPose;

	if (NewState == EMaterialState::Carried)
	{
		const USceneComponent* Hand = NewLeader->FindComponentByTag<USceneComponent>(GrabPointTag);

		if (!Hand)
		{
			return;
		}

		if (NewGrabLocalPoint)
		{
			// 처음 클릭한 표면 지점과 현재 판자의 방향을 보존한다.
			NextGrabPoint = *NewGrabLocalPoint;
		}
		else if (GetState() != EMaterialState::Supported &&GetState() != EMaterialState::Carried)
		{
			// 클릭 위치를 받지 않는 기존 SetState 호출의 소켓 경로다.
			if (!MeshComponent->DoesSocketExist(GripSocketName))
			{
				return;
			}

			const FTransform Grip = MeshComponent->GetSocketTransform(GripSocketName, RTS_Component);
			NextGrabPoint = Grip.GetLocation();
			NextTargetRotation = (Hand->GetComponentQuat() * Grip.GetRotation().Inverse()).GetNormalized();
		}

		RepState.CarryPreviewLocation = CarryPose.GetLocation();
		RepState.CarryPreviewRotation = CarryPose.GetRotation();

		bool bPreviewNonPawnBlocker = false;
		RepState.bCarryPreviewBlocked = HasReleaseBlocker(CarryPose, bPreviewNonPawnBlocker);

		CarryPose = MakeCarryTransform(*NewLeader, *Hand, NextGrabPoint, NextTargetRotation);

		if (GetState() == EMaterialState::Supported)
		{
			if (GetLeader() != NewLeader || HasRider())
			{
				return;
			}

			bool bNonPawnBlocker = false;
			if (HasReleaseBlocker(CarryPose, bNonPawnBlocker))
			{
				return;
			}
		}
	}

	if (NewState == EMaterialState::Supported)
	{
		const FVector GrabWorldPoint = GetActorTransform().TransformPosition(NextGrabPoint);
		SupportedReachOffset = GrabWorldPoint - NewLeader->GetActorLocation();
	}

	MeshComponent->SetSimulatePhysics(false);
	bWatchPawnContact = false;
	LastPawnContact.Reset();
	LastClearCarryPose.Reset();

	RepState.State = NewState;
	RepState.Leader = NewLeader;
	RepState.GrabLocalPoint = bNeedsLeader ? NextGrabPoint : FVector::ZeroVector;
	CarryTargetRotation = NextTargetRotation;
	++RepState.StateRevision;

	if (NewState == EMaterialState::Carried)
	{
		ApplyCollision(NewState);
		CarryPose = GetActorTransform();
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

bool ASOMaterial::TryBeginCarryAt(
	ACharacter* Character, const FVector& LocalGrabPoint)
{
	if (!HasAuthority() || GetState() != EMaterialState::Free ||
		LocalGrabPoint.ContainsNaN())
	{
		return false;
	}

	SetStateInternal(EMaterialState::Carried, Character, &LocalGrabPoint);
	return GetState() == EMaterialState::Carried && GetLeader() == Character;
}

bool ASOMaterial::TryRelease(ACharacter* Requester, bool bForced)
{
	if (!HasAuthority() || GetState() != EMaterialState::Carried || GetLeader() != Requester)
	{
		return false;
	}

	const FTransform Desired = GetActorTransform();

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
	if (!HasAuthority() || !IsValid(Requester) || GetState() != EMaterialState::Carried || GetLeader() != Requester)
	{
		return false;
	}

	bool bNonPawnBlocker = false;
	if (HasReleaseBlocker(GetActorTransform(), bNonPawnBlocker))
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

bool ASOMaterial::TryGetSupporReachRatio(
	ACharacter* Requester, float MaxDistance, float& OutRatio) const
{
	if (!IsValid(Requester) || MaxDistance <= 0.f || GetLeader() != Requester)
	{
		return false;
	}

	const FVector GrabWorldPoint =
		GetActorTransform().TransformPosition(RepState.GrabLocalPoint);

	if (GetState() == EMaterialState::Supported)
	{
		const FVector ReachTarget = Requester->GetActorLocation() + SupportedReachOffset;
		OutRatio = static_cast<float>(FVector::Dist(ReachTarget, GrabWorldPoint) / MaxDistance);
		return true;
	}

	if (GetState() != EMaterialState::Carried)
	{
		return false;
	}

	const USceneComponent* Hand =Requester->FindComponentByTag<USceneComponent>(GrabPointTag);

	if (!Hand)
	{
		return false;
	}

	const FVector CarryTarget = GetCarryTargetLocation(*Requester, *Hand);

	OutRatio = static_cast<float>(FVector::Dist(CarryTarget, GrabWorldPoint) / MaxDistance);

	return true;
}

bool ASOMaterial::HasRider() const
{
	//발판이 쓰이고 있는지 확인
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		if (It->GetMovementBase() == MeshComponent.Get())
		{
			return true;
		}
	}
	return false;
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

bool ASOMaterial::IsStaticJointFaceInContact(
	int32 EndIndex, UPrimitiveComponent* Surface,
	const FVector& FacePoint, const FVector& FaceNormal,
	double MaxGap) const
{
	if (!IsValid(Surface) ||
		Surface->GetMobility() != EComponentMobility::Static ||
		Surface->IsSimulatingPhysics() ||
		Surface->GetCollisionResponseToChannel(
			MeshComponent->GetCollisionObjectType()) != ECR_Block ||
		FacePoint.ContainsNaN() || FaceNormal.ContainsNaN())
	{
		return false;
	}

	const AActor* SurfaceActor = Surface->GetOwner();
	if (!IsValid(SurfaceActor) || SurfaceActor->IsA<ASOMaterial>() ||
		SurfaceActor->ActorHasTag(NoJointTag) || Surface->ComponentHasTag(NoJointTag))
	{
		return false;
	}

	FVector EndWorld;
	FVector OtherEndWorld;
	const UStaticMesh* Mesh = MeshComponent->GetStaticMesh();
	if (!Mesh || !GetEndLocation(EndIndex, EndWorld) ||
		!GetEndLocation(1 - EndIndex, OtherEndWorld))
	{
		return false;
	}

	const FVector Normal = FaceNormal.GetSafeNormal();
	if (Normal.IsNearlyZero())
	{
		return false;
	}

	const FTransform MeshTransform = MeshComponent->GetComponentTransform();
	const FVector LocalLength = MeshTransform.InverseTransformVector(
		OtherEndWorld - EndWorld).GetAbs();
	const FVector Extent = Mesh->GetBounds().BoxExtent;

	int32 LengthAxis = LocalLength.X >= LocalLength.Y ? 0 : 1;
	if (LocalLength.Z > LocalLength[LengthAxis])
	{
		LengthAxis = 2;
	}

	const int32 AxisA = (LengthAxis + 1) % 3;
	const int32 AxisB = (LengthAxis + 2) % 3;
	const int32 WidthAxis = Extent[AxisA] >= Extent[AxisB] ? AxisA : AxisB;

	FVector LocalWidthOffset = FVector::ZeroVector;
	LocalWidthOffset[WidthAxis] = Extent[WidthAxis] * 0.65;
	const FVector WidthOffset = MeshTransform.TransformVector(LocalWidthOffset);

	const FCollisionQueryParams Params(
		SCENE_QUERY_STAT(MaterialStaticJointFace), false);
	int32 ContactCount = 0;

	for (int32 SampleIndex = -1; SampleIndex <= 1; ++SampleIndex)
	{
		const FVector Sample = EndWorld + WidthOffset * SampleIndex;
		const double Gap = FVector::DotProduct(Sample - FacePoint, Normal);
		if (Gap < -2.0 || Gap > MaxGap)
		{
			continue;
		}

		const FVector OnPlane = Sample - Normal * Gap;
		FHitResult Hit;
		if (Surface->LineTraceComponent(
			Hit, OnPlane + Normal * 4.0, OnPlane - Normal * 4.0, Params) &&
			FVector::DotProduct(Hit.ImpactNormal, Normal) >= 0.98 &&
			FMath::Abs(FVector::DotProduct(Hit.ImpactPoint - FacePoint, Normal)) <= 1.0)
		{
			++ContactCount;
		}
	}

	return ContactCount >= 2;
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

bool ASOMaterial::TryCommitStaticJoint(
	int32 EndIndex, FName ItemID, float MaxDurability, bool bUnbreakable,
	UPrimitiveComponent* Surface, const FVector& FacePoint,
	const FVector& FaceNormal, TFunctionRef<bool()> ConsumeMaterial)
{
	if (!HasAuthority() || Joints.Num() != 0 ||
		(GetState() != EMaterialState::Free &&
			GetState() != EMaterialState::Supported) ||
		!IsStaticJointFaceInContact(EndIndex, Surface, FacePoint, FaceNormal, 7.0))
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
	Record.FacePoint = FacePoint;
	Record.FaceNormal = FaceNormal;

	// 차감이 성공하기 전에는 접합 완료 알림을 보내지 않는다.
	Joints.Add(Record);
	if (!ConsumeMaterial())
	{
		Joints.Pop();
		return false;
	}

	SetState(EMaterialState::Cantilever, nullptr);
	NotifyJointsChanged();
	return true;
}

void ASOMaterial::EnterPendingRelease(const FTransform& Desired)
{
	MeshComponent->SetSimulatePhysics(false);
	RepState.State = EMaterialState::PendingRelease;
	RepState.Leader = nullptr;
	RepState.GrabLocalPoint = FVector::ZeroVector;
	Assistant = nullptr;
	++RepState.StateRevision;

	SetMaterialPose(Desired);
	ApplyCollision(GetState());
	PublishPose(true);
}

void ASOMaterial::SlideOffPawn(const UCapsuleComponent& Capsule)
{
	constexpr double SlideSpeed = 140.0;
	constexpr double SlideCooldown = 0.25;

	const double Now = GetWorld()->GetTimeSeconds();

	if (Now < NextPawnSlideTime)
	{
		return;
	}

	const FVector Away = MeshComponent->GetCenterOfMass() - Capsule.GetComponentLocation();

	const FVector SlideDirection = Away.SizeSquared2D() > FMath::Square(5.0) ? Away.GetSafeNormal2D() : Capsule.GetRightVector().GetSafeNormal2D();

	const double CurrentSlideSpeed = FVector::DotProduct(MeshComponent->GetPhysicsLinearVelocity(), SlideDirection);

	if (CurrentSlideSpeed < SlideSpeed)
	{
		MeshComponent->AddImpulse(
			SlideDirection * (SlideSpeed - CurrentSlideSpeed),
			NAME_None,
			true
		);
		NextPawnSlideTime = Now + SlideCooldown;
	}
}

void ASOMaterial::ReleaseFromPose(const FTransform& Transform)
{
	MeshComponent->SetSimulatePhysics(false);
	SetMaterialPose(Transform);

	RepState.State = EMaterialState::Free;
	RepState.Leader = nullptr;
	RepState.GrabLocalPoint = FVector::ZeroVector;
	Assistant = nullptr;
	++RepState.StateRevision;

	ApplyCollision(GetState());
	LastClearCarryPose.Reset();
	LastPawnContact.Reset();
	bWatchPawnContact = false;
	NextPawnSlideTime = 0.0;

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
	RefreshCarryPreview();

	if (bForceUpdate)
	{
		ForceNetUpdate();
	}
}

void ASOMaterial::RefreshCarryPreview()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	UStaticMesh* SourceMesh = MeshComponent->GetStaticMesh();
	if (GetState() != EMaterialState::Carried || !CarryPreviewMaterial || !SourceMesh)
	{
		CarryPreviewMesh->SetVisibility(false);
		return;
	}

	bool bAssignMaterial = false;
	if (!CarryPreviewMID)
	{
		CarryPreviewMID = UMaterialInstanceDynamic::Create( CarryPreviewMaterial, this);
		bAssignMaterial = true;
	}

	if (!CarryPreviewMID)
	{
		return;
	}

	if (CarryPreviewMesh->GetStaticMesh() != SourceMesh)
	{
		CarryPreviewMesh->SetStaticMesh(SourceMesh);
		bAssignMaterial = true;
	}

	if (bAssignMaterial)
	{
		for (int32 Index = 0; Index < CarryPreviewMesh->GetNumMaterials(); ++Index)
		{
			CarryPreviewMesh->SetMaterial(Index, CarryPreviewMID.Get());
		}
	}

	const bool bBlocked = RepState.bCarryPreviewBlocked;
	if (bAssignMaterial || !CarryPreviewMesh->IsVisible() || bLastPreviewBlocked != bBlocked)
	{
		static const FName TintParameter(TEXT("PreviewTint"));
		const FLinearColor Tint = bBlocked ? FLinearColor(1.f, 0.28f, 0.025f) : FLinearColor(0.05f, 0.85f, 0.75f);

		CarryPreviewMID->SetVectorParameterValue(TintParameter, Tint);
		bLastPreviewBlocked = bBlocked;
	}

	CarryPreviewMesh->SetWorldTransform(FTransform(
		RepState.CarryPreviewRotation,
		RepState.CarryPreviewLocation,
		GetActorScale3D()));

	UpdateCarryPreviewVisibility();
}

void ASOMaterial::UpdateCarryPreviewVisibility()
{
	if (GetNetMode() == NM_DedicatedServer ||
		GetState() != EMaterialState::Carried ||
		!CarryPreviewMID || !CarryPreviewMesh->GetStaticMesh())
	{
		return;
	}

	FVector LocalEnd0;
	FVector LocalEnd1;

	if (MeshComponent->DoesSocketExist(EndSocketNames[0]) &&
		MeshComponent->DoesSocketExist(EndSocketNames[1]))
	{
		LocalEnd0 = MeshComponent->GetSocketTransform(
			EndSocketNames[0], RTS_Component).GetLocation();
		LocalEnd1 = MeshComponent->GetSocketTransform(
			EndSocketNames[1], RTS_Component).GetLocation();
	}
	else
	{
		// 끝 소켓이 없는 메시에서는 가장 긴 축의 양끝을 사용한다.
		const FBoxSphereBounds Bounds =
			CarryPreviewMesh->GetStaticMesh()->GetBounds();
		const FVector Extent = Bounds.BoxExtent;
		int32 LongAxis = Extent.X >= Extent.Y ? 0 : 1;
		if (Extent.Z > Extent[LongAxis])
		{
			LongAxis = 2;
		}

		FVector EndOffset = FVector::ZeroVector;
		EndOffset[LongAxis] = Extent[LongAxis];
		LocalEnd0 = Bounds.Origin - EndOffset;
		LocalEnd1 = Bounds.Origin + EndOffset;
	}

	const FTransform ActualPose = MeshComponent->GetComponentTransform();
	const FTransform PreviewPose = CarryPreviewMesh->GetComponentTransform();

	const double End0DistanceSquared = FVector::DistSquared(
		ActualPose.TransformPosition(LocalEnd0),
		PreviewPose.TransformPosition(LocalEnd0));
	const double End1DistanceSquared = FVector::DistSquared(
		ActualPose.TransformPosition(LocalEnd1),
		PreviewPose.TransformPosition(LocalEnd1));

	constexpr double HideDistance = 6.0;
	constexpr double ShowDistance = 10.0;
	const bool bWasVisible = CarryPreviewMesh->IsVisible();
	const double Threshold = bWasVisible ? HideDistance : ShowDistance;
	const bool bShouldShow =
		FMath::Max(End0DistanceSquared, End1DistanceSquared) >
		FMath::Square(Threshold);

	if (bShouldShow != bWasVisible)
	{
		CarryPreviewMesh->SetVisibility(bShouldShow);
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

	RefreshCarryPreview();
}

void ASOMaterial::UpdateClientPose(float DeltaSeconds)
{
	if (!bHasClientSample)
	{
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
	if (!HasAuthority() || GetState() != EMaterialState::Free || !MeshComponent->IsSimulatingPhysics())
	{
		return;
	}

	UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(OtherComponent);
	
	const ACharacter* Character = Cast<ACharacter>(OtherActor);

	if (!Capsule || !Character || Capsule != Character->GetCapsuleComponent())
	{
		return;
	}

	LastPawnContact = Capsule;
	bWatchPawnContact = true;

	const double UpperBodyZ = Capsule->GetComponentLocation().Z + Capsule->GetScaledCapsuleHalfHeight() * 0.5;

	if (!NormalImpulse.IsNearlyZero() && Hit.ImpactPoint.Z >= UpperBodyZ)
	{
		SlideOffPawn(*Capsule);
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
			const double UpperBodyZ = Capsule->GetComponentLocation().Z + Capsule->GetScaledCapsuleHalfHeight() * 0.5;

			if (MeshComponent->GetCenterOfMass().Z >= UpperBodyZ)
			{
				SlideOffPawn(*Capsule);
			}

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
		UpdateCarryPreviewVisibility();
		return;
	}

	FTransform TargetPose = GetActorTransform();
	bool bPreviewBlocked = false;

	if (GetState() == EMaterialState::Carried)
	{
		bPreviewBlocked = true;

		if (GetCarryTransform(GetLeader(), TargetPose))
		{
			const FVector LocalGrabPoint = RepState.GrabLocalPoint;
			const FVector CurrentGrabPoint = GetActorTransform().TransformPosition(LocalGrabPoint);
			const FVector TargetGrabPoint = TargetPose.TransformPosition(LocalGrabPoint);

			FHitResult MoveHit;

			SetActorLocation(GetActorLocation() + TargetGrabPoint - CurrentGrabPoint,true, &MoveHit, ETeleportType::TeleportPhysics);
			bPreviewBlocked = MoveHit.bBlockingHit;

			const FQuat CurrentRotation = GetActorQuat();
			const FQuat TargetRotation = TargetPose.GetRotation();
			const double RemainingAngle = CurrentRotation.AngularDistance(TargetRotation);
			const double StepAngle = FMath::DegreesToRadians(FMath::Min(180.0 * static_cast<double>(DeltaSeconds), 3.0));

			if (RemainingAngle > UE_SMALL_NUMBER && StepAngle > 0.0)
			{
				const FQuat NextRotation = FQuat::Slerp(
					CurrentRotation, TargetRotation,
					FMath::Min(StepAngle / RemainingAngle, 1.0)).GetNormalized();

				const FVector Pivot =
					GetActorTransform().TransformPosition(LocalGrabPoint);
				const FVector Scale = GetActorScale3D();
				const FVector NextLocation =
					Pivot - NextRotation.RotateVector(LocalGrabPoint * Scale);
				const FTransform NextPose(NextRotation, NextLocation, Scale);

				bool bPathBlocked = false;
				if (!NextLocation.Equals(GetActorLocation(), 0.01))
				{
					TArray<FHitResult> Hits;
					const FComponentQueryParams Params(
						SCENE_QUERY_STAT(MaterialCarryRotation), this);
					bPathBlocked = GetWorld()->ComponentSweepMulti(
						Hits, MeshComponent, GetActorLocation(), NextLocation,
						CurrentRotation, Params);
				}

				bool bNonPawnBlocker = false;
				if (!bPathBlocked && !HasReleaseBlocker(NextPose, bNonPawnBlocker))
				{
					SetMaterialPose(NextPose);
				}
				else
				{
					bPreviewBlocked = true;
				}
			}
		}
	}

	UpdateCarryPreviewVisibility();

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

		bool bPreviewNonPawnBlocker = false;

		bPreviewBlocked = bPreviewBlocked || HasReleaseBlocker(TargetPose, bPreviewNonPawnBlocker);

		const bool bActualPoseChanged =
			!RepState.Location.Equals(CarryPose.GetLocation(), 0.1) ||
			!RepState.Rotation.Equals(CarryPose.GetRotation(), 0.001);

		const bool bPreviewChanged =
			!RepState.CarryPreviewLocation.Equals(TargetPose.GetLocation(), 0.5) ||
			!RepState.CarryPreviewRotation.Equals(TargetPose.GetRotation(), 0.001) ||
			RepState.bCarryPreviewBlocked != bPreviewBlocked;

		if (bActualPoseChanged || bPreviewChanged)
		{
			RepState.CarryPreviewLocation = TargetPose.GetLocation();
			RepState.CarryPreviewRotation = TargetPose.GetRotation();
			RepState.bCarryPreviewBlocked = bPreviewBlocked;
			PublishPose(false);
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
