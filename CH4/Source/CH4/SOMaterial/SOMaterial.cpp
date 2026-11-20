#include "SOMaterial.h"

#include "Camera/CameraComponent.h"
#include "Environment/SOEnvironmentLibrary.h"
#include "Components/BoxComponent.h"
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
#include "SOMaterialInteractionComponent.h"
#include "Player/Component/SOBondGunComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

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

// 운반 목표 = 손(GrabPoint) 위치 + 조준 방향 * 손 앞 거리(Distance, 휠로 조절)
FVector GetCarryTargetLocation(const ACharacter& Character, const USceneComponent& Hand, double Distance)
{
	const FVector Forward = Character.GetBaseAimRotation().Vector();
	return Hand.GetComponentLocation() + Forward * Distance;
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

	// 박힌 못 머리 (못 머리 에셋이 생기면 BP에서 교체)
	static ConstructorHelpers::FObjectFinder<UStaticMesh> NailCylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (NailCylinder.Succeeded())
	{
		NailHeadMesh = NailCylinder.Object;
	}
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> NailMetal(TEXT("/Game/Stick_On/Tools/NailGun/M_NailMetal.M_NailMetal"));
	if (NailMetal.Succeeded())
	{
		NailHeadMaterial = NailMetal.Object;
	}
}

void ASOMaterial::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, RepState);
	DOREPLIFETIME(ThisClass, Assistant);
	DOREPLIFETIME(ThisClass, Joints);
	DOREPLIFETIME(ThisClass, DismantleCount);
	DOREPLIFETIME(ThisClass, PieceScale);
	DOREPLIFETIME(ThisClass, NailMarks);
	DOREPLIFETIME_CONDITION(ThisClass, MeshVariant, COND_InitialOnly);
}

void ASOMaterial::BeginPlay()
{
	Super::BeginPlay();
	SetReplicateMovement(false);

	// 판자 종류는 물리·충돌 설정 전에 정한다 (충돌 모양이 메시를 따른다)
	if (HasAuthority() && MeshVariant == INDEX_NONE && MeshVariants.Num() > 0)
	{
		MeshVariant = static_cast<int8>(FMath::RandRange(0, FMath::Min(MeshVariants.Num(), 127) - 1));
	}
	ApplyMeshVariant();
	ApplyPhysicsMass();

	if (HasAuthority())
	{
		MeshComponent->SetNotifyRigidBodyCollision(true);
		MeshComponent->OnComponentHit.AddDynamic(this, &ThisClass::OnMaterialHit);
		MeshComponent->TransformUpdated.AddUObject(this, &ThisClass::OnMeshTransformUpdated);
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

	// 물리 끌기 중에는 캐릭터(Pawn)와 충돌하지 않게 한다.
	// 막으면 끌리는 판자 끝이 들고 있는 플레이어를 밀거나, 클라이언트 이동이 판자에 걸려 떨린다.
	const bool bIgnorePawn = bPending || (bUsePhysicsDrag && State == EMaterialState::Carried);

	MeshComponent->SetCollisionEnabled(bUsePhysicsCollision
		? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::QueryOnly);
	MeshComponent->SetCollisionResponseToChannel(ECC_Pawn, bIgnorePawn ? ECR_Ignore : ECR_Block);

	if (HasAuthority())
	{
		// 끌리는 동안에도 빠르게 움직일 수 있으므로 벽 관통 방지(CCD)를 켠다
		MeshComponent->SetUseCCD(State == EMaterialState::Free ||
			(bUsePhysicsDrag && State == EMaterialState::Carried));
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
	const FVector Target = GetCarryTargetLocation(Character, Hand, CarryDistance);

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

	if (IsPhysicsCarry())
	{
		// 단단히 쥐기: 좌우(Q/E)는 판자-카메라 yaw 차이를 바꿔서, 놓을 때까지 그 방향을 유지한다
		if (bRigidCarry && bHasCarryYawOffset && !FMath::IsNearlyZero(Yaw))
		{
			CarryYawOffset = FRotator::NormalizeAxis(CarryYawOffset + static_cast<float>(Yaw));
		}

		// 물리 끌기: 위아래 기울기(Pitch)를 조절한다.
		// 마우스를 위로 올리면 캐릭터 기준 "반대쪽 끝"이 올라간다.
		// PitchDegrees는 Look 입력 Y값 그대로라 마우스 위 = 음수이므로 부호를 뒤집어 "올림량"으로 쓴다.
		// (방향이 반대로 느껴지면 SOPlayerCharacter의 bInvertCarryPitch를 켠다)
		const double Lift = -Pitch;
		if (FMath::IsNearlyZero(Lift))
		{
			return;
		}

		// 처음 기울일 때는 지금 각도에서 시작하고, 이후로는 목표 각도를 계속 누적한다.
		// 목표 각도는 놓을 때까지 TickPhysicsDrag가 유지한다(마우스를 멈춰도 처지지 않음).
		if (!bHasHeldElevation)
		{
			FVector AwayAxis;
			const bool bHasAxis = GetCarryAwayAxis(Requester, AwayAxis);
			HeldElevationDegrees = bHasAxis
				? FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(AwayAxis.Z, -1.0, 1.0)))
				: 0.f;

			// 지금 정한 "반대쪽 끝" 부호를 기억해 두고 놓을 때까지 쓴다
			const FVector Extent = MeshComponent->GetStaticMesh()
				? MeshComponent->GetStaticMesh()->GetBounds().BoxExtent * GetActorScale3D().GetAbs()
				: FVector::OneVector;
			FVector LocalAxis = FVector::XAxisVector;
			if (Extent.Y > Extent.X && Extent.Y >= Extent.Z)
			{
				LocalAxis = FVector::YAxisVector;
			}
			else if (Extent.Z > Extent.X && Extent.Z > Extent.Y)
			{
				LocalAxis = FVector::ZAxisVector;
			}
			const FVector RawAxis = GetActorQuat().RotateVector(LocalAxis);
			HeldAxisSign = (bHasAxis && FVector::DotProduct(RawAxis, AwayAxis) < 0.0) ? -1.f : 1.f;

			ElevationErrorIntegral = 0.f;
			bHasHeldElevation = true;
		}

		HeldElevationDegrees = FMath::Clamp(HeldElevationDegrees + static_cast<float>(Lift),
			-MaxHoldElevation, MaxHoldElevation);
		return;
	}

	CarryTargetRotation = (PitchDelta * YawDelta * CarryTargetRotation).GetNormalized();
}

void ASOMaterial::AdjustCarryDistance(const ACharacter& Requester, float DeltaCm)
{
	if (!HasAuthority() || GetState() != EMaterialState::Carried || GetLeader() != &Requester ||
		!FMath::IsFinite(DeltaCm))
	{
		return;
	}

	// 한 번에 너무 크게 바뀌지 않게 요청당 변화량도 제한한다
	constexpr float MaxDeltaPerRequest = 50.f;
	const float Delta = FMath::Clamp(DeltaCm, -MaxDeltaPerRequest, MaxDeltaPerRequest);
	CarryDistance = FMath::Clamp(CarryDistance + Delta,
		FMath::Min(MinCarryDistance, MaxCarryDistance), FMath::Max(MinCarryDistance, MaxCarryDistance));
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

			// 물리 끌기에서는 판자가 손 앞으로 순간 이동하지 않으므로 목표 자세의 겹침 검사가 필요 없다
			bool bNonPawnBlocker = false;
			if (!bUsePhysicsDrag && HasReleaseBlocker(CarryPose, bNonPawnBlocker))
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

	// 바닥에서 새로 집을 때만 손 앞 거리를 기본값으로 되돌린다 (지지 해제 후 다시 들 때는 유지)
	if (NewState == EMaterialState::Carried && GetState() != EMaterialState::Supported)
	{
		CarryDistance = DefaultCarryDistance;
	}

	// 물리 끌기 운반이면 시뮬레이션을 유지하고, 그 외(지지 등)는 고정한다
	const bool bPhysicsCarryNext = bUsePhysicsDrag && NewState == EMaterialState::Carried;
	MeshComponent->SetSimulatePhysics(bPhysicsCarryNext);
	bWatchPawnContact = false;
	LastPawnContact.Reset();
	// Supporting freezes the same board in place. Retain its verified release fallback.
	if (NewState != EMaterialState::Supported)
	{
		LastClearCarryPose.Reset();
	}

	WakeTick();
	RepState.State = NewState;
	RepState.Leader = NewLeader;
	RepState.GrabLocalPoint = bNeedsLeader ? NextGrabPoint : FVector::ZeroVector;
	CarryTargetRotation = NextTargetRotation;
	++RepState.StateRevision;

	ApplyCarryPhysicsSettings(bPhysicsCarryNext);
	RotateActiveUntil = 0.0;
	DragOverstretchTime = 0.f;
	// 잡을 때마다 판자-카메라 yaw 차이를 다시 잰다 (첫 Tick에서 계산)
	bHasCarryYawOffset = false;
	// 우클릭 기울기 유지도 새로 잡을 때마다 초기화 (기울이기 전에는 반대쪽 끝이 자연스럽게 끌린다)
	bHasHeldElevation = false;
	ElevationErrorIntegral = 0.f;
	// 단단히 쥐기: 잡은 순간의 자세(롤)를 첫 Tick에서 다시 잰다
	bHasRigidFrame = false;
	LastRigidTarget = FVector::ZeroVector;
	CarrySwayCurrent = 0.f;
	if (bPhysicsCarryNext)
	{
		MeshComponent->WakeAllRigidBodies();
	}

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

bool ASOMaterial::FindDepenetratedReleasePose(
	const FTransform& Desired, float MaxDistance, FTransform& OutTransform) const
{
	// Physics contact can leave a small penetration when support freezes a dragged board.
	// Use the actual collision shapes and their minimum separation normals, not a guessed
	// offset that might put the board on the other side of a thin wall.
	constexpr int32 MaxIterations = 8;
	constexpr double ContactPadding = 0.5;
	FTransform Candidate = Desired;
	FComponentQueryParams Params(SCENE_QUERY_STAT(MaterialReleaseDepenetration), this);
	Params.bFindInitialOverlaps = true;

	for (int32 Iteration = 0; Iteration < MaxIterations; ++Iteration)
	{
		TArray<FHitResult> Contacts;
		const FVector Start = Candidate.GetLocation();
		GetWorld()->ComponentSweepMulti(Contacts, MeshComponent, Start, Start, Candidate.GetRotation(), Params);
		FVector Adjustment = FVector::ZeroVector;
		for (const FHitResult& Hit : Contacts)
		{
			if (Hit.bBlockingHit && Hit.bStartPenetrating && !Hit.Normal.IsNearlyZero())
			{
				const double Separation = FMath::Max(0.0f, Hit.PenetrationDepth) + ContactPadding;
				Adjustment += Hit.Normal * FMath::Max(0.0, Separation - FVector::DotProduct(Adjustment, Hit.Normal));
			}
		}
		const FVector End = Start + Adjustment;
		if (Adjustment.IsNearlyZero() || Adjustment.ContainsNaN()
			|| FVector::DistSquared(End, Desired.GetLocation()) > FMath::Square(MaxDistance))
		{
			return false;
		}

		// Initial contacts may be exited, but must not hide a second obstacle along the move.
		TArray<FHitResult> PathHits;
		GetWorld()->ComponentSweepMulti(PathHits, MeshComponent, Start, End, Candidate.GetRotation(), Params);
		for (const FHitResult& Hit : PathHits)
		{
			if (Hit.bBlockingHit && (!Hit.bStartPenetrating || FVector::DotProduct(Adjustment, Hit.Normal) < -UE_KINDA_SMALL_NUMBER))
			{
				return false;
			}
		}
		Candidate.SetLocation(End);
		bool bNonPawnBlocker = false;
		if (!HasReleaseBlocker(Candidate, bNonPawnBlocker))
		{
			OutTransform = Candidate;
			return true;
		}
	}
	return false;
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
	if (bNonPawnBlocker && FindDepenetratedReleasePose(Desired, MaxDistance, OutTransform))
	{
		return true;
	}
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

	// 물리 끌기 중에는 판자가 이미 물리적으로 유효한 자리에 있으므로 그대로 손만 놓는다
	if (IsPhysicsCarry())
	{
		ReleaseFromPhysicsCarry();
		return true;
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

	// 물리 끌기 중에는 바닥·벽에 닿은 채로도 지지할 수 있어야 하므로 겹침 검사를 생략한다
	bool bNonPawnBlocker = false;
	if (!bUsePhysicsDrag && HasReleaseBlocker(GetActorTransform(), bNonPawnBlocker))
	{
		return false;
	}

	// 들고 있는 판자는 사람을 통과하므로, 사람과 겹친 채로 굳히면 그 사람이 판자에 끼인다
	if (bUsePhysicsDrag)
	{
		TArray<FOverlapResult> PawnOverlaps;
		const FComponentQueryParams Params(SCENE_QUERY_STAT(MaterialSupportPawnOverlap), this);
		GetWorld()->ComponentOverlapMulti(PawnOverlaps, MeshComponent, GetActorLocation(), GetActorQuat(), Params,
			FCollisionObjectQueryParams(ECC_Pawn));
		if (PawnOverlaps.Num() > 0)
		{
			return false;
		}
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

	// 물리 끌기는 판자가 늘 손(시점) 앞에 있으므로 손이 닿는지 따로 재지 않는다 (멀어지면 DragBreakDistance로 놓친다)
	if (bUsePhysicsDrag)
	{
		OutRatio = 0.f;
		return true;
	}

	const USceneComponent* Hand =Requester->FindComponentByTag<USceneComponent>(GrabPointTag);

	if (!Hand)
	{
		return false;
	}

	const FVector CarryTarget = GetCarryTargetLocation(*Requester, *Hand, CarryDistance);

	OutRatio = static_cast<float>(FVector::Dist(CarryTarget, GrabWorldPoint) / MaxDistance);

	return true;
}

bool ASOMaterial::HasRider() const
{
	// 이 판자를 밟고 서 있는 캐릭터가 있는지 (캐릭터의 이동 기반이 판자 메시인지)
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		if (It->GetMovementBaseObject() == MeshComponent.Get())
		{
			return true;
		}
	}
	return false;
}

bool ASOMaterial::GetEndLocation(int32 EndIndex, FVector& OutLocation) const
{
	if (EndIndex < 0 || EndIndex > 1)
	{
		return false;
	}

	// 메시에 End_0/End_1 소켓이 있으면 그 위치를 쓴다
	if (MeshComponent->DoesSocketExist(EndSocketNames[EndIndex]))
	{
		OutLocation = MeshComponent->GetSocketLocation(EndSocketNames[EndIndex]);
		return true;
	}

	// 소켓이 없는 메시(SM_PlankTest 등)는 가장 긴 축의 양 끝 면 중심을 판자 끝으로 본다.
	// (예전에는 소켓이 없으면 끝을 못 찾아서 접합이 아예 불가능했다)
	const UStaticMesh* Mesh = MeshComponent->GetStaticMesh();
	if (!Mesh)
	{
		return false;
	}

	const FBoxSphereBounds Bounds = Mesh->GetBounds();
	const FVector Extent = Bounds.BoxExtent;
	int32 LongAxis = Extent.X >= Extent.Y ? 0 : 1;
	if (Extent.Z > Extent[LongAxis])
	{
		LongAxis = 2;
	}

	FVector EndOffset = FVector::ZeroVector;
	EndOffset[LongAxis] = Extent[LongAxis];
	const FVector LocalEnd = EndIndex == 0 ? Bounds.Origin - EndOffset : Bounds.Origin + EndOffset;
	OutLocation = MeshComponent->GetComponentTransform().TransformPosition(LocalEnd);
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

	// 관대한 접촉 판정: 끝면의 3점(가운데, 양 모서리) 중 JoinMinContactSamples개 이상이
	// 표면에서 JoinContactDistance 안에 있으면 닿은 것으로 본다. 모서리 하나만 걸쳐도 통과한다.
	const double ContactDistance = FMath::Max(static_cast<double>(JoinContactDistance), MaxGap);

	for (int32 SampleIndex = -1; SampleIndex <= 1; ++SampleIndex)
	{
		const FVector Sample = EndWorld + WidthOffset * SampleIndex;

		// 1) 표면 충돌체까지의 최단 거리. 평면이 아니거나 비스듬히 닿아도 잡힌다
		FVector ClosestOnSurface;
		const float ClosestDistance = Surface->GetClosestPointOnCollision(Sample, ClosestOnSurface);
		if (ClosestDistance >= 0.f && ClosestDistance <= ContactDistance)
		{
			++ContactCount;
			continue;
		}

		// 2) 최단 거리를 못 구하는 충돌체(복합 충돌만 있는 메시 등)는 조준한 면 기준으로 검사
		const double Gap = FVector::DotProduct(Sample - FacePoint, Normal);
		if (Gap < -ContactDistance || Gap > ContactDistance)
		{
			continue;
		}

		const FVector OnPlane = Sample - Normal * Gap;
		const double TraceHalf = ContactDistance + 4.0;
		FHitResult Hit;
		if (Surface->LineTraceComponent(
			Hit, OnPlane + Normal * TraceHalf, OnPlane - Normal * TraceHalf, Params) &&
			FVector::DotProduct(Hit.ImpactNormal, Normal) >= JoinNormalDotMin &&
			FVector::Dist(Hit.ImpactPoint, Sample) <= ContactDistance)
		{
			++ContactCount;
		}
	}

	return ContactCount >= JoinMinContactSamples;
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
	const FVector& FaceNormal, TFunctionRef<bool()> ConsumeMaterial, ESOJointMethod Method)
{
	// 첫 접합: Free/Supported 상태에서 한쪽 끝을 붙인다 → Cantilever
	// 두 번째 접합: 이미 한쪽이 붙은(Cantilever) 판자의 반대쪽 끝을 붙인다 → Joined
	const bool bFirstJoint = Joints.Num() == 0 &&
		(GetState() == EMaterialState::Free || GetState() == EMaterialState::Supported);
	const bool bSecondJoint = Joints.Num() == 1 && GetState() == EMaterialState::Cantilever;

	if (!HasAuthority() || (!bFirstJoint && !bSecondJoint) || HasJoinAtEnd(EndIndex) ||
		!IsStaticJointFaceInContact(EndIndex, Surface, FacePoint, FaceNormal, 7.0))
	{
		return false;
	}

	FSOJointRecord Record;
	Record.EndIndex = EndIndex;
	Record.ItemID = ItemID;
	Record.Method = Method;
	Record.MaxDurability = MaxDurability;
	Record.Durability = MaxDurability;
	Record.bUnbreakable = bUnbreakable;
	Record.AttachedTo = Surface;
	Record.FacePoint = FacePoint;
	Record.FaceNormal = FaceNormal;
	Record.JointId = NextJointId++;

	// 차감이 성공하기 전에는 접합 완료 알림을 보내지 않는다.
	Joints.Add(Record);
	if (!ConsumeMaterial())
	{
		Joints.Pop();
		return false;
	}

	SetState(Joints.Num() >= 2 ? EMaterialState::Joined : EMaterialState::Cantilever, nullptr);
	NotifyJointsChanged();
	return true;
}

bool ASOMaterial::CanAcceptJoint() const
{
	// 팀원이 들고(Carried) 대고 있는 판자도 고정할 수 있다 (한 명이 대고 다른 한 명이 본드·못으로 고정하는 협동).
	// 고정되는 순간 들고 있던 사람의 손에서 빠진다 (TryCommitFoamJoint → NotifyMaterialJoined)
	const EMaterialState State = GetState();
	return (Joints.Num() == 0 && (State == EMaterialState::Free || State == EMaterialState::Supported ||
			State == EMaterialState::Carried)) ||
		(Joints.Num() == 1 && State == EMaterialState::Cantilever);
}

bool ASOMaterial::CanJoinToSurface(const UPrimitiveComponent* Surface) const
{
	if (!IsValid(Surface) ||
		Surface->GetCollisionResponseToChannel(MeshComponent->GetCollisionObjectType()) != ECR_Block)
	{
		return false;
	}

	const AActor* SurfaceActor = Surface->GetOwner();
	if (!IsValid(SurfaceActor) || SurfaceActor->ActorHasTag(NoJointTag) || Surface->ComponentHasTag(NoJointTag))
	{
		return false;
	}

	// 판자끼리 고정: 이미 벽·바닥(또는 다른 판자)에 고정된 판자는 받침이 된다. 떠 있는 판자끼리는 붙지 않는다
	if (const ASOMaterial* OtherPlank = Cast<ASOMaterial>(SurfaceActor))
	{
		return OtherPlank != this && Surface == OtherPlank->GetMeshComponent() && OtherPlank->IsFixedAnchor();
	}

	// 그 외: 움직이지 않는 벽·바닥
	return Surface->Mobility == EComponentMobility::Static && !Surface->IsSimulatingPhysics();
}

bool ASOMaterial::TryCommitFoamJoint(UPrimitiveComponent* Surface, const FVector& FoamPoint, const FVector& FaceNormal,
	FName ItemID, float MaxDurability, bool bUnbreakable, TFunctionRef<bool()> ConsumeMaterial, ESOJointMethod Method)
{
	if (!HasAuthority() || !CanAcceptJoint() || !CanJoinToSurface(Surface) || FoamPoint.ContainsNaN())
	{
		return false;
	}

	// 기록용 끝 번호: 폼 지점에서 가까운, 아직 안 붙은 끝
	int32 EndIndex = INDEX_NONE;
	double BestDistance = TNumericLimits<double>::Max();
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FVector EndLocation;
		if (!HasJoinAtEnd(Index) && GetEndLocation(Index, EndLocation))
		{
			const double Distance = FVector::DistSquared(EndLocation, FoamPoint);
			if (Distance < BestDistance)
			{
				BestDistance = Distance;
				EndIndex = Index;
			}
		}
	}

	if (EndIndex == INDEX_NONE)
	{
		return false;
	}

	FSOJointRecord Record;
	Record.EndIndex = EndIndex;
	Record.ItemID = ItemID;
	Record.Method = Method;
	Record.MaxDurability = MaxDurability;
	Record.Durability = MaxDurability;
	Record.bUnbreakable = bUnbreakable;
	Record.AttachedTo = const_cast<UPrimitiveComponent*>(Surface);
	Record.FacePoint = FoamPoint;
	Record.FaceNormal = FaceNormal;
	Record.JointId = NextJointId++;

	// 차감이 성공하기 전에는 접합 완료 알림을 보내지 않는다.
	Joints.Add(Record);
	if (!ConsumeMaterial())
	{
		Joints.Pop();
		return false;
	}

	// 들고 있거나 지지하던 사람. 상태가 바뀌면 Leader가 지워지므로 미리 기억해 둔다
	ACharacter* PreviousLeader = GetLeader();

	// 접합되면 판자는 그 자리에 고정된다 (Cantilever/Joined는 물리 시뮬레이션을 끈 상태)
	SetState(Joints.Num() >= 2 ? EMaterialState::Joined : EMaterialState::Cantilever, nullptr);

	// 그 사람의 손(운반·지지 상태)을 정리한다
	if (IsValid(PreviousLeader))
	{
		if (USOMaterialInteractionComponent* LeaderInteraction =
			PreviousLeader->FindComponentByClass<USOMaterialInteractionComponent>())
		{
			LeaderInteraction->NotifyMaterialJoined(this);
		}
	}

	NotifyJointsChanged();
	return true;
}

void ASOMaterial::EnterPendingRelease(const FTransform& Desired)
{
	ApplyCarryPhysicsSettings(false);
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
	ApplyCarryPhysicsSettings(false);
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
	WakeTick();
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
	// 물리 끌기에서는 "목표 자세" 미리보기가 의미가 없어서 표시하지 않는다
	if (GetState() != EMaterialState::Carried || bUsePhysicsDrag || !CarryPreviewMaterial || !SourceMesh)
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
		GetState() != EMaterialState::Carried || bUsePhysicsDrag ||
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

#pragma region Dismantle
bool ASOMaterial::IsDismantleTarget() const
{
	const EMaterialState State = GetState();
	return State == EMaterialState::Cantilever || State == EMaterialState::Joined;
}

void ASOMaterial::Dismantle()
{
	if (!HasAuthority() || !IsDismantleTarget())
	{
		return;
	}

	// 이 판자에 묻은 본드 방울은 지운다 (남겨 두면 다시 뿌릴 때 곧바로 붙어 버린다)
	USOBondGunComponent::RemoveDepositsOn(GetWorld(), MeshComponent);

	// 이미 최대 횟수만큼 짧아진 판자는 부서진다. 이 판자에 매달려 있던 판자들도 다시 검사한다
	if (DismantleCount >= MaxShortenCount)
	{
		UWorld* World = GetWorld();
		Destroy();
		RevalidateStructures(World, this);
		return;
	}

	// 붙어 있던 면들의 바깥 방향 (FaceNormal은 표면에서 판자 쪽을 향한다). 겹침을 피해 밀어낼 때 쓴다
	FVector PushDirection = FVector::ZeroVector;
	for (const FSOJointRecord& Joint : Joints)
	{
		PushDirection += Joint.FaceNormal;
	}
	PushDirection = PushDirection.GetSafeNormal();

	++DismantleCount;
	Joints.Empty();
	NailMarks.Empty();
	RefreshNailHeads();
	ShortenAlongLongAxis();

	// 고정이 풀린 판자는 물리로 떨어진다
	ReleaseAfterDismantle(PushDirection);
	NotifyJointsChanged();

	// 이 판자를 받침으로 쓰던 판자들: 접합을 지우고, 벽·바닥까지 이어지지 않으면 같이 떨어진다
	RevalidateStructures(GetWorld(), this);
}

void ASOMaterial::ShortenAlongLongAxis()
{
	const UStaticMesh* Mesh = MeshComponent->GetStaticMesh();
	if (!Mesh)
	{
		return;
	}

	// 스케일까지 반영한 가장 긴 축 = 판자 길이 방향
	const FBoxSphereBounds Bounds = Mesh->GetBounds();
	FVector Scale = GetActorScale3D();
	const FVector ScaledExtent = Bounds.BoxExtent * Scale.GetAbs();
	int32 LongAxis = ScaledExtent.X >= ScaledExtent.Y ? 0 : 1;
	if (ScaledExtent.Z > ScaledExtent[LongAxis])
	{
		LongAxis = 2;
	}

	// 피벗이 판자 가운데가 아닐 수 있으므로, 줄인 뒤 가운데가 같은 자리에 오도록 위치를 맞춘다
	const FVector CenterBefore = GetActorTransform().TransformPosition(Bounds.Origin);
	Scale[LongAxis] *= ShortenRatio;
	SetActorScale3D(Scale);
	const FVector CenterAfter = GetActorTransform().TransformPosition(Bounds.Origin);
	SetActorLocation(GetActorLocation() + (CenterBefore - CenterAfter), false, nullptr, ETeleportType::TeleportPhysics);

	PieceScale = Scale;
}

void ASOMaterial::ReleaseAfterDismantle(const FVector& PushDirection)
{
	// 고정돼 있던 판자는 벽·바닥에 붙어 있어서 일반 놓기(SetState(Free))로는 겹침 검사에 걸려
	// PendingRelease(놓기 대기)에 머물고, 그 상태에서는 다시 잡을 수 없다. 해체는 반드시 Free로 끝낸다
	const FTransform Current = GetActorTransform();
	FTransform ReleasePose;

	// 1) 지금 자리 또는 기존 놓기 규칙(사람만 겹치면 위로 올리기)으로 빈 자리가 있으면 거기
	bool bFound = FindReleasePose(Current, true, ReleasePose);

	// 2) 붙어 있던 면 바깥쪽으로 조금씩 밀어서 빈 자리 찾기
	if (!bFound && !PushDirection.IsNearlyZero())
	{
		constexpr float MaxPush = 40.f;
		for (float Offset = 2.f; Offset <= MaxPush && !bFound; Offset += 2.f)
		{
			FTransform Candidate = Current;
			Candidate.AddToTranslation(PushDirection * Offset);
			bool bNonPawnBlocker = false;
			if (!HasReleaseBlocker(Candidate, bNonPawnBlocker))
			{
				ReleasePose = Candidate;
				bFound = true;
			}
		}
	}

	// 3) 그래도 겹치면 그 자리에서 물리를 켠다. 겹친 부분은 물리 엔진이 밀어낸다
	ReleaseFromPose(bFound ? ReleasePose : Current);
}

void ASOMaterial::AddNailMark(const FVector& WorldPoint, const FVector& WorldNormal)
{
	if (!HasAuthority())
	{
		return;
	}

	FSONailMark& Mark = NailMarks.AddDefaulted_GetRef();
	Mark.LocalPosition = GetActorTransform().InverseTransformPosition(WorldPoint);
	Mark.LocalNormal = GetActorTransform().InverseTransformVectorNoScale(WorldNormal);
	// 바로 전에 만든 접합에 속한다 (네일건이 TryCommitFoamJoint 직후 호출)
	Mark.JointId = Joints.Num() > 0 ? Joints.Last().JointId : 0;
	RefreshNailHeads();
}

void ASOMaterial::PruneNailMarks()
{
	const int32 Removed = NailMarks.RemoveAll([this](const FSONailMark& Mark)
	{
		return !Joints.ContainsByPredicate([&Mark](const FSOJointRecord& Joint)
		{
			return Joint.JointId == Mark.JointId;
		});
	});
	if (Removed > 0)
	{
		RefreshNailHeads();
	}
}

#pragma region Structure
TArray<ASOMaterial*> ASOMaterial::ComputeCollapse(UWorld* World, const ASOMaterial* Removed)
{
	TArray<ASOMaterial*> Collapse;
	if (!World)
	{
		return Collapse;
	}

	// 고정된 판자들 (Removed는 이미 없는 것으로 본다)
	TArray<ASOMaterial*> Fixed;
	for (TActorIterator<ASOMaterial> It(World); It; ++It)
	{
		ASOMaterial* Plank = *It;
		if (IsValid(Plank) && Plank != Removed && Plank->IsFixedAnchor())
		{
			Fixed.Add(Plank);
		}
	}

	// 벽·바닥(판자가 아닌 정적 표면)에 직접 붙은 판자부터 시작해서, 받침이 이어진 판자를 모두 찾는다
	TSet<const ASOMaterial*> Grounded;
	for (ASOMaterial* Plank : Fixed)
	{
		for (const FSOJointRecord& Joint : Plank->Joints)
		{
			const UPrimitiveComponent* Surface = Joint.AttachedTo.Get();
			if (IsValid(Surface) && IsValid(Surface->GetOwner()) && !Surface->GetOwner()->IsA<ASOMaterial>())
			{
				Grounded.Add(Plank);
				break;
			}
		}
	}

	bool bChanged = true;
	while (bChanged)
	{
		bChanged = false;
		for (ASOMaterial* Plank : Fixed)
		{
			if (Grounded.Contains(Plank))
			{
				continue;
			}
			for (const FSOJointRecord& Joint : Plank->Joints)
			{
				const UPrimitiveComponent* Surface = Joint.AttachedTo.Get();
				const ASOMaterial* Anchor = IsValid(Surface) ? Cast<ASOMaterial>(Surface->GetOwner()) : nullptr;
				if (Anchor && Grounded.Contains(Anchor))
				{
					Grounded.Add(Plank);
					bChanged = true;
					break;
				}
			}
		}
	}

	for (ASOMaterial* Plank : Fixed)
	{
		if (!Grounded.Contains(Plank))
		{
			Collapse.Add(Plank);
		}
	}
	return Collapse;
}

void ASOMaterial::RevalidateStructures(UWorld* World, const ASOMaterial* Removed)
{
	if (!World || World->GetNetMode() == NM_Client)
	{
		return;
	}

	const TArray<ASOMaterial*> Collapse = ComputeCollapse(World, Removed);
	const TSet<ASOMaterial*> CollapseSet(Collapse);

	for (TActorIterator<ASOMaterial> It(World); It; ++It)
	{
		ASOMaterial* Plank = *It;
		if (!IsValid(Plank) || Plank == Removed || !Plank->IsFixedAnchor() || CollapseSet.Contains(Plank))
		{
			continue;
		}

		// 남는 판자: 사라졌거나 떨어지는 판자에 붙어 있던 접합만 지운다 (벽까지 이어진 접합이 하나는 남아 있다)
		const int32 RemovedCount = Plank->Joints.RemoveAll([Removed, &CollapseSet](const FSOJointRecord& Joint)
		{
			const UPrimitiveComponent* Surface = Joint.AttachedTo.Get();
			if (!IsValid(Surface))
			{
				return true;
			}
			const ASOMaterial* Anchor = Cast<ASOMaterial>(Surface->GetOwner());
			return Anchor && (Anchor == Removed || CollapseSet.Contains(const_cast<ASOMaterial*>(Anchor)) || !Anchor->IsFixedAnchor());
		});

		if (RemovedCount > 0 && Plank->Joints.Num() > 0)
		{
			Plank->SetState(Plank->Joints.Num() >= 2 ? EMaterialState::Joined : EMaterialState::Cantilever, nullptr);
			Plank->PruneNailMarks();
			Plank->NotifyJointsChanged();
		}
	}

	for (ASOMaterial* Plank : Collapse)
	{
		Plank->CollapseFromStructure();
	}
}

void ASOMaterial::CollapseFromStructure()
{
	if (!HasAuthority())
	{
		return;
	}

	// 떨어지는 판자에 묻은 폼도 지운다 (남겨 두면 근처에서 조금만 뿌려도 다시 붙는다)
	USOBondGunComponent::RemoveDepositsOn(GetWorld(), MeshComponent);

	Joints.Empty();
	NailMarks.Empty();
	RefreshNailHeads();

	// 같이 떨어지는 판자들은 서로 맞닿아 있어서, 겹침 검사 없이 그 자리에서 물리를 켜고
	// 잠깐 판자끼리(같은 오브젝트 채널) 충돌을 꺼서 서로 밀어내며 튕기지 않게 한다
	const ECollisionChannel PlankChannel = MeshComponent->GetCollisionObjectType();
	MeshComponent->SetCollisionResponseToChannel(PlankChannel, ECR_Ignore);
	ReleaseFromPose(GetActorTransform());
	NotifyJointsChanged();

	GetWorldTimerManager().SetTimer(CollapseCollisionTimer, this, &ASOMaterial::RestorePlankCollision,
		FMath::Max(CollapseNoCollideTime, 0.01f), false);
}

void ASOMaterial::RestorePlankCollision()
{
	MeshComponent->SetCollisionResponseToChannel(MeshComponent->GetCollisionObjectType(), ECR_Block);
}
#pragma endregion

#pragma region Wave
bool ASOMaterial::RemoveBondJoints()
{
	const int32 Removed = Joints.RemoveAll([](const FSOJointRecord& Joint)
	{
		return Joint.Method == ESOJointMethod::Bond;
	});
	return Removed > 0;
}

void ASOMaterial::ApplyWaveHit(UWorld* World, const UBoxComponent* Area, const FVector& WaveDirection, float CrestZ, float LaunchRange)
{
	if (!World || World->GetNetMode() == NM_Client)
	{
		return;
	}

	const FTransform AreaTransform = Area ? Area->GetComponentTransform() : FTransform::Identity;
	const FVector AreaExtent = Area ? Area->GetUnscaledBoxExtent() : FVector::ZeroVector;
	const FVector Direction = WaveDirection.GetSafeNormal2D();

	// 1) 맞은 판자: 파도 영역에 닿고(경계 구 기준), 아래쪽이 마루 높이 이하
	TArray<ASOMaterial*> HitPlanks;
	for (TActorIterator<ASOMaterial> It(World); It; ++It)
	{
		ASOMaterial* Plank = *It;
		if (!IsValid(Plank) || !Plank->HasAuthority())
		{
			continue;
		}
		const FBoxSphereBounds& Bounds = Plank->MeshComponent->Bounds;
		if (Bounds.GetBox().Min.Z > CrestZ)
		{
			continue;
		}
		if (Area)
		{
			const FVector Local = AreaTransform.InverseTransformPosition(Bounds.Origin);
			const FVector Reach = AreaExtent + FVector(Bounds.SphereRadius) / AreaTransform.GetScale3D().GetAbs().ComponentMax(FVector(KINDA_SMALL_NUMBER));
			if (FMath::Abs(Local.X) > Reach.X || FMath::Abs(Local.Y) > Reach.Y || FMath::Abs(Local.Z) > Reach.Z)
			{
				continue;
			}
		}
		HitPlanks.Add(Plank);
	}

	TArray<ASOMaterial*> Launch;
	TArray<ASOMaterial*> Released;
	for (ASOMaterial* Plank : HitPlanks)
	{
		// 이미 물리로 움직이던 판자(바닥의 판자, 물리로 끌던 판자)는 파도 디렉터가 이미 밀었다
		const bool bWasSimulating = Plank->MeshComponent->IsSimulatingPhysics();

		// 2) 손에서 놓친다 (들고 있던 것·받치고 있던 것)
		const EMaterialState State = Plank->GetState();
		if (State == EMaterialState::Carried || State == EMaterialState::Supported)
		{
			if (ACharacter* Leader = Plank->GetLeader())
			{
				if (USOMaterialInteractionComponent* Interaction = Leader->FindComponentByClass<USOMaterialInteractionComponent>())
				{
					Interaction->DropForWave(Plank);
				}
			}
		}

		// 3) 고정된 판자: 본드만 풀린다
		if (Plank->IsDismantleTarget() && Plank->RemoveBondJoints())
		{
			if (Plank->Joints.Num() == 0)
			{
				Released.Add(Plank);
			}
			else
			{
				// 못 접합이 남아 있으면 그 수대로 고정 상태 유지. 본드 폼 자국은 지운다
				USOBondGunComponent::RemoveDepositsOn(World, Plank->MeshComponent);
				Plank->SetState(Plank->Joints.Num() >= 2 ? EMaterialState::Joined : EMaterialState::Cantilever, nullptr);
				Plank->PruneNailMarks();
				Plank->NotifyJointsChanged();
			}
		}

		if (!bWasSimulating)
		{
			Launch.Add(Plank);
		}
	}

	// 접합이 다 풀린 판자는 그 자리에서 물리를 켠다 (서로 맞닿아 있으므로 잠깐 판자끼리 충돌을 끈다)
	for (ASOMaterial* Plank : Released)
	{
		Plank->CollapseFromStructure();
	}

	// 4) 풀린 판자에 기대던 판자: 끊긴 접합 정리, 벽·바닥까지 이어지지 않으면 연쇄로 떨어진다
	if (Released.Num() > 0)
	{
		RevalidateStructures(World, nullptr);
	}

	// 5) 새로 물리가 켜진 판자는 파도 방향으로 날아간다
	int32 Launched = 0;
	for (ASOMaterial* Plank : Launch)
	{
		// 멀리 있는 판자는 날리지 않는다 (풀린 판자는 제자리에서 떨어지기만 한다)
		if (IsValid(Plank) && Plank->MeshComponent->IsSimulatingPhysics()
			&& USOEnvironmentLibrary::IsNearAlivePlayer(World, Plank->MeshComponent->Bounds.GetBox(), LaunchRange))
		{
			Plank->MeshComponent->AddImpulse(
				Direction * Plank->WaveLaunchSpeed + FVector::UpVector * Plank->WaveLaunchUpSpeed, NAME_None, true);
			++Launched;
		}
	}

	UE_LOG(LogTemp, Log, TEXT("[PlankWave] crest %.0f: hit %d planks, released %d, launched %d"),
		CrestZ, HitPlanks.Num(), Released.Num(), Launched);
}
#pragma endregion

void ASOMaterial::OnRep_NailMarks()
{
	RefreshNailHeads();
}

void ASOMaterial::RefreshNailHeads()
{
	if (GetNetMode() == NM_DedicatedServer || !NailHeadMesh)
	{
		return;
	}

	if (!NailHeadInstances)
	{
		if (NailMarks.Num() == 0)
		{
			return;
		}

		NailHeadInstances = NewObject<UInstancedStaticMeshComponent>(this, TEXT("NailHeadInstances"));
		NailHeadInstances->SetStaticMesh(NailHeadMesh);
		if (NailHeadMaterial)
		{
			NailHeadInstances->SetMaterial(0, NailHeadMaterial);
		}
		NailHeadInstances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		NailHeadInstances->SetGenerateOverlapEvents(false);
		NailHeadInstances->SetCanEverAffectNavigation(false);
		NailHeadInstances->SetCastShadow(false);
		// 판자 위치·회전은 따라가고 스케일은 따라가지 않는다
		NailHeadInstances->SetupAttachment(MeshComponent);
		NailHeadInstances->SetAbsolute(false, false, true);
		NailHeadInstances->RegisterComponent();
		NailHeadInstances->SetWorldScale3D(FVector::OneVector);
	}

	// 인스턴스 좌표 = 판자 위치·회전 기준(스케일 없음). 판자 기준 좌표에 판자 스케일을 곱해 옮긴다
	const FVector PlankScale = GetActorScale3D();
	TArray<FTransform> Transforms;
	Transforms.Reserve(NailMarks.Num());
	for (const FSONailMark& Mark : NailMarks)
	{
		FVector Normal = FVector(Mark.LocalNormal).GetSafeNormal();
		if (Normal.IsNearlyZero())
		{
			Normal = FVector::UpVector;
		}

		// 원통은 가운데가 피벗이라 두께의 절반만큼 표면 밖으로 빼서 머리가 표면 위에 앉게 한다
		const double HalfThickness = NailHeadScale.Z * 50.0;
		const FVector Location = FVector(Mark.LocalPosition) * PlankScale + Normal * HalfThickness;
		Transforms.Emplace(FRotationMatrix::MakeFromZ(Normal).ToQuat(), Location, NailHeadScale);
	}

	NailHeadInstances->ClearInstances();
	NailHeadInstances->AddInstances(Transforms, false, false);
}

void ASOMaterial::OnRep_MeshVariant()
{
	ApplyMeshVariant();
}

void ASOMaterial::ApplyMeshVariant()
{
	if (!MeshVariants.IsValidIndex(MeshVariant))
	{
		return;
	}
	UStaticMesh* Mesh = MeshVariants[MeshVariant];
	if (Mesh && MeshComponent->GetStaticMesh() != Mesh)
	{
		MeshComponent->SetStaticMesh(Mesh);
	}
}

void ASOMaterial::ApplyPhysicsMass()
{
	// 물리는 서버에서만 돈다. 메시를 바꾼 뒤에 넣어야 새 바디에 적용된다
	if (HasAuthority() && PhysicsMassKg > 0.0f)
	{
		MeshComponent->SetMassOverrideInKg(NAME_None, PhysicsMassKg, true);
	}
}

void ASOMaterial::OnRep_PieceScale()
{
	if (!PieceScale.IsZero())
	{
		SetActorScale3D(PieceScale);
	}
}
#pragma endregion

void ASOMaterial::NotifyJointsChanged()
{
	OnJointsChanged.Broadcast();
}

void ASOMaterial::OnRep_Material()
{
	WakeTick();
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
	bClientBlendDone = false;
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
	// 보간이 끝난 판자(고정된 판자, 잠든 판자)는 다음 샘플이 올 때까지 매 프레임 위치를 다시 넣지 않는다.
	// 클라이언트는 물리를 돌리지 않아서 그사이 판자가 스스로 움직이지 않는다
	if (!bHasClientSample || bClientBlendDone)
	{
		return;
	}

	ClientBlendElapsed += DeltaSeconds;
	const float Alpha = ClientBlendDuration > 0.0f
		? FMath::Clamp(ClientBlendElapsed / ClientBlendDuration, 0.0f, 1.0f) : 1.0f;
	const FQuat Rotation = FQuat::Slerp(ClientBlendFrom.GetRotation(), ClientBlendTo.GetRotation(), Alpha);
	const FVector Location = FMath::Lerp(ClientBlendFrom.GetLocation(), ClientBlendTo.GetLocation(), Alpha);
	SetMaterialPose(FTransform(Rotation, Location, GetActorScale3D()));
	bClientBlendDone = Alpha >= 1.0f;
}

void ASOMaterial::OnMaterialHit(
	UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
	FVector NormalImpulse, const FHitResult& Hit)
{
	WakeTick();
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
	TickPose(DeltaSeconds);

	if (!ShouldKeepTicking())
	{
		SetActorTickEnabled(false);
	}
}

bool ASOMaterial::ShouldKeepTicking() const
{
	if (!HasAuthority())
	{
		// 클라이언트: 들고 있는 판자는 미리보기 표시를 매 프레임 갱신, 그 외에는 보간이 남아 있을 때만
		return GetState() == EMaterialState::Carried || (bHasClientSample && !bClientBlendDone);
	}

	const bool bPosePublished =
		RepState.Location.Equals(GetActorLocation(), 0.1) &&
		RepState.Rotation.Equals(GetActorQuat(), 0.001);

	switch (GetState())
	{
	case EMaterialState::Free:
		// 잠들었고, 잠든 상태를 이미 보냈고, 올라탄 사람을 지켜볼 필요도 없을 때만 쉰다
		return !bPosePublished || bWatchPawnContact || bWasAwake || MeshComponent->IsAnyRigidBodyAwake();
	case EMaterialState::Joined:
	case EMaterialState::Cantilever:
		return !bPosePublished;
	default:
		// 운반, 지지, 놓기 대기는 매 프레임 처리가 필요하다
		return true;
	}
}

void ASOMaterial::WakeTick()
{
	if (!IsActorTickEnabled())
	{
		SetActorTickEnabled(true);
	}
}

void ASOMaterial::OnMeshTransformUpdated(USceneComponent* UpdatedComponent, EUpdateTransformFlags UpdateTransformFlags, ETeleportType Teleport)
{
	// 물리로 밀리거나 코드가 옮기면 위치를 다시 보내야 하므로 깨운다 (서버만 바인딩)
	WakeTick();
}

void ASOMaterial::TickPose(float DeltaSeconds)
{
	if (!HasAuthority())
	{
		UpdateClientPose(DeltaSeconds);
		UpdateCarryPreviewVisibility();
		return;
	}

	FTransform TargetPose = GetActorTransform();
	bool bPreviewBlocked = false;

	if (IsPhysicsCarry())
	{
		TickPhysicsDrag(DeltaSeconds);
	}
	else if (GetState() == EMaterialState::Carried)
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

			// 회전은 초당 180도. 한 번에 3도까지만 돌리고 그때마다 막힘을 검사한다 (벽을 뚫고 돌지 않게).
			// 프레임이 길면 여러 번 나눠 돌아서, 방장 프레임레이트와 상관없이 같은 속도가 된다
			constexpr double RotateDegreesPerSecond = 180.0;
			constexpr double MaxStepDegrees = 3.0;
			constexpr int32 MaxRotateSubsteps = 4;
			const FQuat TargetRotation = TargetPose.GetRotation();
			double RotateBudget = FMath::DegreesToRadians(RotateDegreesPerSecond * static_cast<double>(DeltaSeconds));

			for (int32 Substep = 0; Substep < MaxRotateSubsteps && RotateBudget > UE_SMALL_NUMBER; ++Substep)
			{
				const FQuat CurrentRotation = GetActorQuat();
				const double RemainingAngle = CurrentRotation.AngularDistance(TargetRotation);
				if (RemainingAngle <= UE_SMALL_NUMBER)
				{
					break;
				}
				const double StepAngle = FMath::Min(RotateBudget, FMath::DegreesToRadians(MaxStepDegrees));
				RotateBudget -= StepAngle;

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
					break;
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

	if (IsPhysicsCarry())
	{
		// 물리 끌기: 실제 위치만 보내면 된다 (목표 자세 미리보기 없음)
		if (!RepState.Location.Equals(GetActorLocation(), 0.1) ||
			!RepState.Rotation.Equals(GetActorQuat(), 0.001))
		{
			RepState.bCarryPreviewBlocked = false;
			PublishPose(false);
		}
	}
	else if (GetState() == EMaterialState::Carried)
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

#pragma region PhysicsDrag
FVector ASOMaterial::GetLongLocalAxis() const
{
	// 스케일까지 반영한 가장 긴 로컬 축 = 판자 길이 방향 (GetCarryAwayAxis와 같은 기준)
	const UStaticMesh* Mesh = MeshComponent->GetStaticMesh();
	const FVector Extent = Mesh ? Mesh->GetBounds().BoxExtent * GetActorScale3D().GetAbs() : FVector::OneVector;
	if (Extent.Y > Extent.X && Extent.Y >= Extent.Z)
	{
		return FVector::YAxisVector;
	}
	if (Extent.Z > Extent.X && Extent.Z > Extent.Y)
	{
		return FVector::ZAxisVector;
	}
	return FVector::XAxisVector;
}

namespace
{
	// 판자 긴 축(X)과 월드 위쪽으로 만든 기준 자세. 긴 축이 거의 수직이면 Fallback을 위쪽 대신 쓴다
	FQuat MakeCarryFrame(const FVector& LongAxis, const FVector& Fallback)
	{
		const FVector UpHint = FMath::Abs(LongAxis.Z) > 0.95 ? Fallback : FVector::UpVector;
		return FRotationMatrix::MakeFromXZ(LongAxis, UpHint).ToQuat();
	}
}

void ASOMaterial::TickRigidCarry(float DeltaSeconds, ACharacter& Leader, const USceneComponent& Hand)
{
	UWorld* World = GetWorld();
	const FRotator Aim = Leader.GetBaseAimRotation();
	const FVector AimFlat = FRotator(0.0, Aim.Yaw, 0.0).Vector();
	const FQuat Current = GetActorQuat();
	const FVector LocalAxis = GetLongLocalAxis();

	// 1) 잡은 순간: 긴 축 방향(앞쪽)·카메라 대비 좌우 각도·롤(눕힘/세움)을 기억한다
	if (!bHasRigidFrame)
	{
		FVector Long = Current.RotateVector(LocalAxis);
		FVector LongFlat(Long.X, Long.Y, 0.0);
		RigidAxisSign = FVector::DotProduct(LongFlat, AimFlat) < 0.0 ? -1.f : 1.f;
		Long *= RigidAxisSign;
		LongFlat *= RigidAxisSign;

		// 거의 서 있는 판자는 수평 방향이 없으므로 카메라 정면으로 눕힌다
		CarryYawOffset = LongFlat.SizeSquared() > FMath::Square(0.2)
			? FMath::FindDeltaAngleDegrees(Aim.Yaw, LongFlat.Rotation().Yaw) : 0.f;
		bHasCarryYawOffset = true;

		// 긴 축 기준 자세 대비 실제 자세 = 롤(판자를 눕혔는지 세웠는지). 놓을 때까지 유지한다
		RigidRollOffset = MakeCarryFrame(Long, -AimFlat).Inverse() * Current;

		if (!bHasHeldElevation)
		{
			// 기본은 수평으로 든다. 끄면 잡은 순간의 기울기를 유지
			HeldElevationDegrees = bLevelOnGrab ? 0.f
				: FMath::Clamp(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Long.Z, -1.0, 1.0))), -MaxHoldElevation, MaxHoldElevation);
			bHasHeldElevation = true;
		}
		bHasRigidFrame = true;
	}

	// 좌우로 움직이면 관성처럼 살짝 돌아간다 (오른쪽으로 가면 판자가 왼쪽으로 뒤처지듯)
	const FVector AimRight = FVector::CrossProduct(FVector::UpVector, AimFlat);
	const double LateralSpeed = FVector::DotProduct(Leader.GetVelocity(), AimRight);
	const float SwayTarget = -CarrySwayYaw * static_cast<float>(FMath::Clamp(LateralSpeed / CarrySwaySpeedForMax, -1.0, 1.0));
	CarrySwayCurrent = bHasRigidFrame && CarrySwayYaw > 0.f
		? FMath::FInterpTo(CarrySwayCurrent, SwayTarget, DeltaSeconds, CarrySwayResponse) : 0.f;

	// 2) 목표 자세: 좌우는 카메라를 따라가고(+흔들림), 위아래는 우클릭으로 정한 기울기, 롤은 잡은 그대로
	const FVector TargetLong = FRotator(HeldElevationDegrees, Aim.Yaw + CarryYawOffset + CarrySwayCurrent, 0.0).Vector();
	const FQuat TargetQuat = (MakeCarryFrame(TargetLong, -AimFlat) * RigidRollOffset).GetNormalized();

	// 3) 목표 위치 (무게중심 기준). 무게중심을 직접 당겨서 한 점에 매달려 흔들리지 않는다
	//    시점 기준이면 카메라에서 바라보는 방향으로 → 늘 화면 가운데, 돌면 플레이어를 축으로 돈다
	const FVector CenterOfMass = MeshComponent->GetCenterOfMass();
	FVector HandTarget;
	if (bHoldAtViewCenter)
	{
		const UCameraComponent* Camera = Leader.FindComponentByClass<UCameraComponent>();
		const FVector ViewOrigin = Camera ? Camera->GetComponentLocation() : Leader.GetPawnViewLocation();
		HandTarget = ViewOrigin + Aim.Vector() * CarryDistance;
	}
	else
	{
		HandTarget = GetCarryTargetLocation(Leader, Hand, CarryDistance);
	}
	FVector DesiredCenter;
	if (bHoldAtCenter)
	{
		// 판자 가운데를 손 앞에 둔다. 판자가 앞으로 뻗어 있으면 가까운 끝이 손 앞 거리에 오도록 그만큼 더 민다
		const UStaticMesh* Mesh = MeshComponent->GetStaticMesh();
		const FVector Extent = Mesh ? Mesh->GetBounds().BoxExtent * GetActorScale3D().GetAbs() : FVector::ZeroVector;
		const double HalfLength = FMath::Max3(Extent.X, Extent.Y, Extent.Z);
		const FVector AimDir = Aim.Vector();
		DesiredCenter = HandTarget + AimDir * (HalfLength * FMath::Abs(FVector::DotProduct(TargetLong, AimDir)));
	}
	else
	{
		// 잡은 지점을 손 앞에 두고, 판자는 그 지점에서 목표 자세로 단단히 뻗는다
		const FVector GrabWorld = GetActorTransform().TransformPosition(RepState.GrabLocalPoint);
		DesiredCenter = HandTarget + TargetQuat.RotateVector(Current.UnrotateVector(CenterOfMass - GrabWorld));
	}

	// 목표가 움직이는 속도 (플레이어가 걷거나 돌 때 판자가 뒤처지지 않게 미리 따라간다)
	const bool bHasHistory = bHasRigidFrame && DeltaSeconds > KINDA_SMALL_NUMBER && LastRigidTarget != FVector::ZeroVector;
	const FVector TargetVelocity = bHasHistory
		? ((DesiredCenter - LastRigidTarget) / DeltaSeconds).GetClampedToMaxSize(1500.0) : Leader.GetVelocity();
	const double AimYawRate = bHasHistory
		? FMath::Clamp(FMath::DegreesToRadians(FMath::FindDeltaAngleDegrees(LastRigidAimYaw, Aim.Yaw)) / DeltaSeconds, -12.0, 12.0) : 0.0;
	LastRigidTarget = DesiredCenter;
	LastRigidAimYaw = Aim.Yaw;

	const FVector Error = DesiredCenter - CenterOfMass;
	const FVector Velocity = MeshComponent->GetPhysicsLinearVelocity();
	const float Damping = 2.f * DragDampingRatio * FMath::Sqrt(DragStiffness);
	FVector Acceleration = (Error * DragStiffness + (TargetVelocity - Velocity) * Damping)
		.GetClampedToMaxSize(MaxDragAcceleration);
	// 무게중심에 중력만큼 위로 힘을 줘서 처지지 않게 한다 (손으로 받치고 있는 느낌)
	Acceleration.Z -= World ? World->GetGravityZ() : -980.f;
	MeshComponent->AddForce(Acceleration * MeshComponent->GetMass());

	// 4) 회전: 목표 자세와의 차이만큼 세 축 모두 각가속도로 돌린다 (PD)
	FQuat Delta = TargetQuat * Current.Inverse();
	if (Delta.W < 0.0)
	{
		Delta = Delta * -1.0;
	}
	FVector Axis;
	double Angle = 0.0;
	Delta.ToAxisAndAngle(Axis, Angle);
	const FVector AngularVelocity = MeshComponent->GetPhysicsAngularVelocityInRadians();
	const FVector AngularAcceleration =
		(Axis * (Angle * RigidRotStiffness) +
			(FVector(0.0, 0.0, AimYawRate) - AngularVelocity) * (2.0 * RigidRotDampingRatio * FMath::Sqrt(RigidRotStiffness)))
		.GetClampedToMaxSize(MaxRigidAngularAcceleration);
	MeshComponent->AddTorqueInRadians(AngularAcceleration, NAME_None, true);

	if (!MeshComponent->IsAnyRigidBodyAwake())
	{
		MeshComponent->WakeAllRigidBodies();
	}

	// 5) 어딘가에 걸려 손에서 너무 멀어진 채로 버티면 놓친다 (예전 방식과 같은 기준)
	if (Error.SizeSquared() > FMath::Square(static_cast<double>(DragBreakDistance)))
	{
		DragOverstretchTime += DeltaSeconds;
		if (DragOverstretchTime >= DragBreakTime)
		{
			if (USOMaterialInteractionComponent* Interaction = Leader.FindComponentByClass<USOMaterialInteractionComponent>())
			{
				Interaction->ForceRelease();
			}
			else
			{
				ReleaseFromPhysicsCarry();
			}
		}
	}
	else
	{
		DragOverstretchTime = 0.f;
	}
}

bool ASOMaterial::IsPhysicsCarry() const
{
	return bUsePhysicsDrag && GetState() == EMaterialState::Carried;
}

bool ASOMaterial::GetCarryAwayAxis(const ACharacter& Character, FVector& OutAxis) const
{
	const UStaticMesh* Mesh = MeshComponent->GetStaticMesh();
	if (!Mesh)
	{
		return false;
	}

	// 가장 긴 로컬 축 = 판자 길이 방향
	const FVector Extent = Mesh->GetBounds().BoxExtent * GetActorScale3D().GetAbs();
	FVector LocalAxis = FVector::XAxisVector;
	if (Extent.Y > Extent.X && Extent.Y >= Extent.Z)
	{
		LocalAxis = FVector::YAxisVector;
	}
	else if (Extent.Z > Extent.X && Extent.Z > Extent.Y)
	{
		LocalAxis = FVector::ZAxisVector;
	}

	FVector Axis = GetActorQuat().RotateVector(LocalAxis).GetSafeNormal();

	// 기울기를 유지하는 중에는 처음 정한 "반대쪽 끝" 부호를 그대로 쓴다.
	// (판자를 옆으로 들었을 때 매 프레임 부호가 뒤집혀 덜컹이는 것 방지)
	if (bHasHeldElevation)
	{
		OutAxis = Axis * HeldAxisSign;
		return !Axis.IsNearlyZero();
	}

	// 캐릭터에서 판자 중심 쪽을 향하도록 부호를 맞춘다 (= "반대쪽 끝" 방향)
	FVector Away = MeshComponent->Bounds.Origin - Character.GetActorLocation();
	Away.Z = 0.0;
	if (FVector::DotProduct(Axis, Away) < 0.0)
	{
		Axis = -Axis;
	}

	OutAxis = Axis;
	return !Axis.IsNearlyZero();
}

bool ASOMaterial::GetCarryHeadingYaw(float& OutYawDegrees) const
{
	const UStaticMesh* Mesh = MeshComponent->GetStaticMesh();
	if (!Mesh)
	{
		return false;
	}

	// 메시의 가장 긴 로컬 축을 판자 "길이 방향"으로 본다 (끝 소켓 유무와 무관)
	const FVector Extent = Mesh->GetBounds().BoxExtent * GetActorScale3D().GetAbs();
	FVector LocalAxis = FVector::XAxisVector;
	if (Extent.Y > Extent.X && Extent.Y >= Extent.Z)
	{
		LocalAxis = FVector::YAxisVector;
	}
	else if (Extent.Z > Extent.X && Extent.Z > Extent.Y)
	{
		LocalAxis = FVector::ZAxisVector;
	}

	FVector Heading = GetActorQuat().RotateVector(LocalAxis);
	Heading.Z = 0.0;

	// 판자가 거의 수직으로 서 있으면 수평 방향이 정해지지 않으므로 yaw 조절을 쉰다
	if (Heading.SizeSquared() < FMath::Square(0.2))
	{
		return false;
	}

	// 긴 축은 앞뒤 구분이 없으므로(180도 차이는 같은 방향) 오차 계산 쪽에서 ±90도로 접어서 쓴다
	OutYawDegrees = static_cast<float>(Heading.Rotation().Yaw);
	return true;
}

void ASOMaterial::ApplyCarryPhysicsSettings(bool bCarrying)
{
	// 서버에서만 물리를 계산하므로 감쇠 조정도 서버에서만 한다
	if (!HasAuthority() || bCarrying == bCarryPhysicsApplied)
	{
		return;
	}

	if (bCarrying)
	{
		SavedLinearDamping = MeshComponent->GetLinearDamping();
		SavedAngularDamping = MeshComponent->GetAngularDamping();
		MeshComponent->SetLinearDamping(CarryLinearDamping);
		MeshComponent->SetAngularDamping(CarryAngularDamping);
	}
	else
	{
		MeshComponent->SetLinearDamping(SavedLinearDamping);
		MeshComponent->SetAngularDamping(SavedAngularDamping);
	}

	bCarryPhysicsApplied = bCarrying;
}

/**
 * [역할]   물리 끌기 운반의 매 프레임 처리. 판자는 물리 시뮬레이션 중이고, 여기서 힘·토크만 더한다.
 *
 * [호출]   ASOMaterial::Tick (서버, 상태가 Carried이고 bUsePhysicsDrag일 때)
 * [읽는 값] 들고 있는 캐릭터의 "GrabPoint" 컴포넌트 위치, 조준 방향, CarryDistance(휠),
 *          HeldElevationDegrees(우클릭 기울기), CarryYawOffset(잡을 때 판자-카메라 각도 차)
 *
 * [처리 순서]
 *   1) 잡은 지점을 손 앞 목표로 당기는 스프링-댐퍼 (Drag* 값)
 *   2) 우클릭으로 기울였으면 그 각도를 유지 (HoldElevation*, 무게로 처지는 만큼 적분 보정)
 *   3) 카메라 yaw를 따라 판자를 수평으로 돌림 (YawFollow*)
 *   4) 잡은 지점이 DragBreakDistance 이상 벌어진 채 DragBreakTime이 지나면 놓침
 *      → 캐릭터의 USOMaterialInteractionComponent::ForceRelease 호출
 */
void ASOMaterial::TickPhysicsDrag(float DeltaSeconds)
{
	ACharacter* Leader = GetLeader();
	const USceneComponent* Hand = IsValid(Leader)
		? Leader->FindComponentByTag<USceneComponent>(GrabPointTag)
		: nullptr;

	if (!Hand || !MeshComponent->IsSimulatingPhysics())
	{
		return;
	}

	// 단단히 쥐기 (기본): 판자 전체 자세를 잡는다. 아래는 예전 "잡은 한 점에 매달기" 방식
	if (bRigidCarry)
	{
		TickRigidCarry(DeltaSeconds, *Leader, *Hand);
		return;
	}

	// 1) 잡은 지점을 손 앞 목표로 당기는 스프링-댐퍼.
	//    잡은 한 점에만 힘을 주므로 판자는 그 점을 축으로 매달리고, 반대쪽 끝은 중력으로 바닥에 끌린다.
	const FVector Target = GetCarryTargetLocation(*Leader, *Hand, CarryDistance);
	const FVector GrabWorld = GetActorTransform().TransformPosition(RepState.GrabLocalPoint);
	const FVector Error = Target - GrabWorld;

	const FVector PointVelocity = MeshComponent->GetPhysicsLinearVelocityAtPoint(GrabWorld);
	const FVector TargetVelocity = Leader->GetVelocity();
	const float Damping = 2.f * DragDampingRatio * FMath::Sqrt(DragStiffness);

	const FVector Acceleration =
		(Error * DragStiffness + (TargetVelocity - PointVelocity) * Damping)
		.GetClampedToMaxSize(MaxDragAcceleration);

	MeshComponent->AddForceAtLocation(Acceleration * MeshComponent->GetMass(), GrabWorld);

	// 2) 우클릭 기울기 유지: 한 번 기울이면 "반대쪽 끝의 높이 각도(elevation)"를 놓을 때까지 유지한다.
	//    회전축 = (판자 수평 방향 × 위쪽). 이 축으로 + 회전하면 반대쪽 끝이 올라간다.
	//    P(비례) + I(적분, 무게로 처지는 만큼 보정) + D(감쇠) 제어. pitch 성분에만 토크를 준다.
	FVector AwayAxis;
	if (bHasHeldElevation && HoldElevationStiffness > 0.f && GetCarryAwayAxis(*Leader, AwayAxis))
	{
		FVector Horizontal = AwayAxis;
		Horizontal.Z = 0.0;
		const FVector LiftAxis = FVector::CrossProduct(Horizontal.GetSafeNormal(), FVector::UpVector).GetSafeNormal();

		if (!LiftAxis.IsNearlyZero())
		{
			const float CurrentElevation = FMath::Asin(static_cast<float>(FMath::Clamp(AwayAxis.Z, -1.0, 1.0)));
			const float ElevationError = FMath::DegreesToRadians(HeldElevationDegrees) - CurrentElevation;

			// 적분 항은 너무 커지지 않게 제한 (판자가 벽에 걸려 못 올라갈 때 폭주 방지)
			ElevationErrorIntegral = FMath::Clamp(ElevationErrorIntegral + ElevationError * DeltaSeconds, -0.5f, 0.5f);

			const float LiftRate = static_cast<float>(
				FVector::DotProduct(MeshComponent->GetPhysicsAngularVelocityInRadians(), LiftAxis));

			constexpr float MaxElevationAcceleration = 80.f;
			const float LiftAcceleration = FMath::Clamp(
				ElevationError * HoldElevationStiffness
				+ ElevationErrorIntegral * HoldElevationIntegral
				- LiftRate * (2.f * FMath::Sqrt(HoldElevationStiffness)),
				-MaxElevationAcceleration, MaxElevationAcceleration);

			// bAccelChange=true: 관성과 무관하게 각가속도로 적용
			MeshComponent->AddTorqueInRadians(LiftAxis * LiftAcceleration, NAME_None, true);
		}
	}

	// 3) 카메라 yaw 따라가기: 잡은 순간의 "판자 방향 - 카메라 방향" 차이를 유지하도록 월드 Z축으로만 돌린다.
	//    pitch·roll에는 토크를 주지 않는다. 우클릭을 누르는 동안은 카메라가 멈추므로 판자 yaw도 그대로다.
	float HeadingYaw = 0.f;
	if (bYawFollowsCamera && YawFollowStiffness > 0.f && GetCarryHeadingYaw(HeadingYaw))
	{
		const float AimYaw = static_cast<float>(Leader->GetBaseAimRotation().Yaw);
		if (!bHasCarryYawOffset)
		{
			CarryYawOffset = FMath::FindDeltaAngleDegrees(AimYaw, HeadingYaw);
			bHasCarryYawOffset = true;
		}

		const float DesiredYaw = AimYaw + CarryYawOffset;
		// 판자 긴 축은 앞뒤가 같으므로 오차를 ±90도로 접는다 (180도 뒤집힘으로 빙글 도는 것 방지)
		float YawErrorDegrees = FMath::FindDeltaAngleDegrees(HeadingYaw, DesiredYaw);
		if (YawErrorDegrees > 90.f)
		{
			YawErrorDegrees -= 180.f;
		}
		else if (YawErrorDegrees < -90.f)
		{
			YawErrorDegrees += 180.f;
		}
		const float YawError = FMath::DegreesToRadians(YawErrorDegrees);
		const float YawRate = static_cast<float>(MeshComponent->GetPhysicsAngularVelocityInRadians().Z);

		constexpr float MaxYawAcceleration = 40.f;
		const float YawAcceleration = FMath::Clamp(
			YawError * YawFollowStiffness - YawRate * (2.f * YawFollowDampingRatio * FMath::Sqrt(YawFollowStiffness)),
			-MaxYawAcceleration, MaxYawAcceleration);

		MeshComponent->AddTorqueInRadians(FVector(0.0, 0.0, YawAcceleration), NAME_None, true);
	}

	if (!MeshComponent->IsAnyRigidBodyAwake())
	{
		MeshComponent->WakeAllRigidBodies();
	}

	// 4) 판자가 어딘가에 걸려 손에서 너무 멀어진 채로 버티면 놓친다.
	if (Error.SizeSquared() > FMath::Square(static_cast<double>(DragBreakDistance)))
	{
		DragOverstretchTime += DeltaSeconds;
		if (DragOverstretchTime >= DragBreakTime)
		{
			// 캐릭터 쪽 CarriedMaterial도 함께 비우도록 상호작용 컴포넌트를 통해 놓는다
			if (USOMaterialInteractionComponent* Interaction =
				Leader->FindComponentByClass<USOMaterialInteractionComponent>())
			{
				Interaction->ForceRelease();
			}
			else
			{
				ReleaseFromPhysicsCarry();
			}
		}
	}
	else
	{
		DragOverstretchTime = 0.f;
	}
}

void ASOMaterial::ReleaseFromPhysicsCarry()
{
	ApplyCarryPhysicsSettings(false);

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
	DragOverstretchTime = 0.f;
	RotateActiveUntil = 0.0;

	// 물리를 끄지 않고 그대로 이어서, 놓는 순간의 움직임이 자연스럽게 남게 한다 (너무 세게 날아가지는 않게 제한)
	constexpr float MaxReleaseSpeed = 600.f;
	MeshComponent->SetSimulatePhysics(true);
	MeshComponent->SetPhysicsLinearVelocity(
		MeshComponent->GetPhysicsLinearVelocity().GetClampedToMaxSize(MaxReleaseSpeed));
	MeshComponent->WakeAllRigidBodies();
	bWasAwake = true;
	PublishPose(true);
}
#pragma endregion
