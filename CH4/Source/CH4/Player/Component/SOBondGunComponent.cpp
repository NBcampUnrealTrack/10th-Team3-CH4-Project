// SOBondGunComponent.cpp

#include "Player/Component/SOBondGunComponent.h"

#include "CollisionQueryParams.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "Net/UnrealNetwork.h"
#include "SOInventory/SOInventoryComponent.h"
#include "SOMaterial/SOMaterial.h"
#include "SOMaterial/SOMaterialInteractionComponent.h"
#include "UObject/ConstructorHelpers.h"

USOBondGunComponent::USOBondGunComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(true);

	// 본드건 모델이 정해지기 전까지 쓸 임시 모양
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (Cylinder.Succeeded())
	{
		GunMesh = Cylinder.Object;
	}
}

void USOBondGunComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, bEquipped);
	DOREPLIFETIME(ThisClass, Magazine);
	DOREPLIFETIME(ThisClass, bSpraying);
	DOREPLIFETIME(ThisClass, Deposits);
	DOREPLIFETIME_CONDITION(ThisClass, SprayProgress, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, bHasSprayTarget, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, DebugJoinStatus, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, DebugTargetEnd, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, DebugPlankCount, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(ThisClass, DebugSurfaceCount, COND_OwnerOnly);
}

void USOBondGunComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		Magazine = FMath::Clamp(StartingMagazine, 0, MagazineCapacity);
	}
	RefreshGunVisual();
}

void USOBondGunComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (GunMeshComponent)
	{
		GunMeshComponent->DestroyComponent();
		GunMeshComponent = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

ACharacter* USOBondGunComponent::GetOwnerCharacter() const
{
	return Cast<ACharacter>(GetOwner());
}

USOInventoryComponent* USOBondGunComponent::GetOwnerInventory() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<USOInventoryComponent>() : nullptr;
}

#pragma region Equip
void USOBondGunComponent::RequestSetEquipped(bool bNewEquipped)
{
	const ACharacter* Me = GetOwnerCharacter();
	if (Me && Me->IsLocallyControlled())
	{
		Server_SetEquipped(bNewEquipped);
	}
}

void USOBondGunComponent::Server_SetEquipped_Implementation(bool bNewEquipped)
{
	if (!bNewEquipped)
	{
		ForceUnequip();
		return;
	}

	// 판자를 들고 있는 동안은 장착할 수 없다 (손이 하나).
	// 캐릭터는 키 2를 누르면 판자를 먼저 놓으라고 요청하고 이 RPC를 보낸다 (같은 액터 채널의 Reliable RPC라 순서대로 처리됨)
	const USOMaterialInteractionComponent* Interaction =
		GetOwner()->FindComponentByClass<USOMaterialInteractionComponent>();
	if (Interaction && Interaction->GetCarriedMaterial())
	{
		return;
	}

	bEquipped = true;
	bSpraying = false;
	ResetSprayState();
	RefreshGunVisual();
}

void USOBondGunComponent::RequestRefillFromSlot(int32 SlotIndex)
{
	const ACharacter* Me = GetOwnerCharacter();
	if (Me && Me->IsLocallyControlled())
	{
		Server_RefillFromSlot(SlotIndex);
	}
}

void USOBondGunComponent::Server_RefillFromSlot_Implementation(int32 SlotIndex)
{
	USOInventoryComponent* Inventory = GetOwnerInventory();
	const FInventorySlot* Slot = Inventory ? Inventory->GetSlot(SlotIndex) : nullptr;
	const FSOItemData* ItemData = (Slot && !Slot->IsEmpty()) ? Inventory->FindItemData(Slot->ItemID) : nullptr;

	// 남은 양을 쓰는 접합 아이템(본드)만 충전에 쓸 수 있다. 누가 끌고 있거나 작업 중인 슬롯은 쓰지 않는다
	if (!ItemData || !ItemData->bIsJointItem || !ItemData->bConsumeRemaining || ItemData->MaxRemainingAmount <= 0 ||
		Slot->LockType != EInventoryLockType::None)
	{
		return;
	}

	const int32 Need = MagazineCapacity - Magazine;
	if (Need <= 0)
	{
		return;
	}

	// 아이템에 남은 전체 양 = 지금 남은 양 + 같은 슬롯에 쌓인 나머지 개수의 양
	const int64 Available = static_cast<int64>(Slot->RemainingAmount) +
		static_cast<int64>(FMath::Max(Slot->Quantity - 1, 0)) * ItemData->MaxRemainingAmount;

	// 탄창이 찰 때까지만 뺀다. 남은 양은 아이템에 그대로 남는다
	const int32 Take = static_cast<int32>(FMath::Min<int64>(Need, Available));
	const FName ItemID = Slot->ItemID;
	if (Take <= 0 || !Inventory->ConsumeRemainingAmount(SlotIndex, Take))
	{
		return;
	}

	Magazine += Take;
	LoadedItemID = ItemID;
}

void USOBondGunComponent::ForceUnequip()
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	bEquipped = false;
	bSpraying = false;
	ResetSprayState();
	RefreshGunVisual();
}

void USOBondGunComponent::RemoveDepositsOn(UWorld* World, const UPrimitiveComponent* Component)
{
	if (!World || !Component)
	{
		return;
	}

	for (TActorIterator<APawn> It(World); It; ++It)
	{
		USOBondGunComponent* Gun = It->FindComponentByClass<USOBondGunComponent>();
		if (Gun && Gun->GetOwner() && Gun->GetOwner()->HasAuthority())
		{
			Gun->Deposits.RemoveAll([Component](const FSOBondDeposit& Deposit)
			{
				return Deposit.AttachedTo == Component;
			});
		}
	}
}

void USOBondGunComponent::OnRep_Equipped()
{
	RefreshGunVisual();
}

void USOBondGunComponent::RefreshGunVisual()
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	ACharacter* Me = GetOwnerCharacter();
	if (!Me)
	{
		return;
	}

	if (!GunMeshComponent && IsEquipped())
	{
		GunMeshComponent = NewObject<UStaticMeshComponent>(Me, TEXT("BondGunMesh"));
		GunMeshComponent->SetStaticMesh(GunMesh);
		GunMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		GunMeshComponent->SetGenerateOverlapEvents(false);
		GunMeshComponent->SetCanEverAffectNavigation(false);

		// 손 소켓이 있으면 손에, 없으면 GrabPoint(가슴 앞)에, 그것도 없으면 루트에 붙인다
		USkeletalMeshComponent* CharacterMesh = Me->GetMesh();
		if (CharacterMesh && CharacterMesh->DoesSocketExist(HandSocketName))
		{
			GunMeshComponent->SetupAttachment(CharacterMesh, HandSocketName);
		}
		else if (USceneComponent* GrabPoint = Me->FindComponentByTag<USceneComponent>(TEXT("GrabPoint")))
		{
			GunMeshComponent->SetupAttachment(GrabPoint);
		}
		else
		{
			GunMeshComponent->SetupAttachment(Me->GetRootComponent());
		}

		GunMeshComponent->SetRelativeTransform(GunRelativeTransform);
		GunMeshComponent->RegisterComponent();
	}

	if (GunMeshComponent)
	{
		GunMeshComponent->SetVisibility(IsEquipped());
	}
}
#pragma endregion

#pragma region Spray
void USOBondGunComponent::RequestSpray(bool bPressed)
{
	const ACharacter* Me = GetOwnerCharacter();
	if (!Me || !Me->IsLocallyControlled())
	{
		return;
	}
	if (bPressed && !IsEquipped())
	{
		return;
	}
	Server_SetSpraying(bPressed);
}

void USOBondGunComponent::Server_SetSpraying_Implementation(bool bNewSpraying)
{
	bSpraying = bNewSpraying && IsEquipped();
	if (!bSpraying)
	{
		ResetSprayState();
	}
}

void USOBondGunComponent::ResetSprayState()
{
	SprayProgress = 0.f;
	bHasSprayTarget = false;
	SprayAccumulator = 0.f;
}

void USOBondGunComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (GetOwner() && GetOwner()->HasAuthority())
	{
		ServerTickSpray(DeltaTime);
	}

	DrawBondDebug();
}

bool USOBondGunComponent::GetSprayView(FVector& OutLocation, FRotator& OutRotation) const
{
	const ACharacter* Me = GetOwnerCharacter();
	if (!Me)
	{
		return false;
	}

	// 화면 중앙(카메라) 기준. 서버도 원격 클라이언트의 카메라 위치를 받아 두므로(ServerUpdateCamera)
	// 컨트롤러 시점을 쓰면 서버와 클라이언트가 거의 같은 선을 쏜다. 컨트롤러가 없으면(다른 플레이어 화면) 눈 높이로 대신한다.
	if (const AController* Controller = Me->GetController())
	{
		Controller->GetPlayerViewPoint(OutLocation, OutRotation);
	}
	else
	{
		Me->GetActorEyesViewPoint(OutLocation, OutRotation);
	}
	return true;
}

void USOBondGunComponent::ServerTickSpray(float DeltaTime)
{
	if (!IsEquipped() || !bSpraying)
	{
		return;
	}

	// 분사 간격마다 방울을 하나씩 쏜다
	SprayAccumulator += DeltaTime;
	while (bSpraying && SprayAccumulator >= SprayInterval)
	{
		SprayAccumulator -= SprayInterval;

		FVector HitPoint;
		if (EmitDeposit(HitPoint))
		{
			LastSprayPoint = HitPoint;
			EvaluateJoins(&HitPoint);
		}
	}
}

bool USOBondGunComponent::EmitDeposit(FVector& OutHitPoint)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	// 방울마다 탄창을 쓴다. 모자라면 분사를 멈춘다 (본드 아이템으로 충전해야 함)
	if (Magazine < BondPerDeposit)
	{
		bSpraying = false;
		ResetSprayState();
		return false;
	}
	Magazine -= BondPerDeposit;

	FVector ViewLocation;
	FRotator ViewRotation;
	if (!GetSprayView(ViewLocation, ViewRotation))
	{
		return false;
	}

	// 살짝 퍼지게 뿌린다
	const FVector Direction = FMath::VRandCone(ViewRotation.Vector(), FMath::DegreesToRadians(SpraySpreadDegrees));

	FCollisionQueryParams Params(SCENE_QUERY_STAT(BondGunSpray), false, GetOwner());
	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, ViewLocation, ViewLocation + Direction * SprayRange, ECC_Visibility, Params))
	{
		return false;
	}

	UPrimitiveComponent* HitComponent = Hit.GetComponent();
	// 사람(Pawn)에는 묻히지 않는다
	if (!IsValid(HitComponent) || (Hit.GetActor() && Hit.GetActor()->IsA<APawn>()))
	{
		return false;
	}

	FSOBondDeposit& Deposit = Deposits.AddDefaulted_GetRef();
	Deposit.AttachedTo = HitComponent;
	Deposit.LocalPosition = HitComponent->GetComponentTransform().InverseTransformPosition(Hit.ImpactPoint);

	if (Deposits.Num() > MaxDeposits)
	{
		Deposits.RemoveAt(0, Deposits.Num() - MaxDeposits);
	}

	OutHitPoint = Hit.ImpactPoint;
	return true;
}

void USOBondGunComponent::RemoveInvalidDeposits()
{
	Deposits.RemoveAll([](const FSOBondDeposit& Deposit)
	{
		return !IsValid(Deposit.AttachedTo);
	});
}

/**
 * [역할]   방금 폼이 떨어진 지점 주변을 검사해서, 조건이 맞으면 판자를 그 자리에 고정한다.
 *
 * [호출]   ServerTickSpray() → EmitDeposit() 성공 시마다 (서버, 분사 간격마다)
 * [호출함] ASOMaterial::CanAcceptJoint / CanJoinToSurface / TryCommitFoamJoint
 *          (들고 있던 사람의 손 정리는 TryCommitFoamJoint 안에서 한다)
 *
 * [판정 순서]
 *   1) 폼 지점에서 JoinBondRadius 안에 있는 "접합 가능한 판자"를 찾는다
 *   2) 모든 플레이어의 폼 중 반경 안의 것을 판자 쪽 / 표면별로 센다
 *   3) 양쪽 MinDepositsPerSide 이상 + 합계 RequiredDepositsForJoin 이상
 *      + 판자-표면 틈이 MaxFoamGap 이하 → 고정
 *
 * [결과]   bHasSprayTarget, SprayProgress, Debug* 값을 갱신 (HUD·디버그 표시용)
 * [주의]   판자끼리 고정은 아직 지원하지 않음 (판자에 묻은 폼은 "판자 쪽"으로만 셈)
 */
void USOBondGunComponent::EvaluateJoins(const FVector* SprayPoint)
{
	UWorld* World = GetWorld();
	if (!World || !SprayPoint)
	{
		return;
	}

	RemoveInvalidDeposits();

	// 판정 중심 = 방금 폼이 떨어진 지점. 이 주변에 판자 쪽·벽 쪽 폼이 함께 뭉쳐 있으면 고정한다 (판자 끝일 필요 없음)
	const FVector Center = *SprayPoint;
	const double RadiusSquared = FMath::Square(static_cast<double>(JoinBondRadius));

	// 1) 중심 근처에 있는, 접합을 더 받을 수 있는 판자 중 가장 가까운 것
	ASOMaterial* Material = nullptr;
	FVector PlankPoint = FVector::ZeroVector;
	double BestPlankDistance = RadiusSquared;
	for (TActorIterator<ASOMaterial> It(World); It; ++It)
	{
		ASOMaterial* Candidate = *It;
		UStaticMeshComponent* Mesh = Candidate->GetMeshComponent();
		if (!Candidate->CanAcceptJoint() || !Mesh)
		{
			continue;
		}

		FVector Closest;
		const float Distance = Mesh->GetClosestPointOnCollision(Center, Closest);
		if (Distance >= 0.f && FMath::Square(static_cast<double>(Distance)) <= BestPlankDistance)
		{
			BestPlankDistance = FMath::Square(static_cast<double>(Distance));
			Material = Candidate;
			PlankPoint = Closest;
		}
	}

	// 2) 모든 플레이어가 뿌린 폼 중 중심 근처의 것을 판자 쪽 / 표면별로 센다
	int32 PlankCount = 0;
	TMap<UPrimitiveComponent*, int32> SurfaceCounts;
	if (Material)
	{
		for (TActorIterator<APawn> It(World); It; ++It)
		{
			const USOBondGunComponent* Gun = It->FindComponentByClass<USOBondGunComponent>();
			if (!Gun)
			{
				continue;
			}
			for (const FSOBondDeposit& Deposit : Gun->Deposits)
			{
				if (!IsValid(Deposit.AttachedTo))
				{
					continue;
				}

				const FVector Location = Deposit.AttachedTo->GetComponentTransform().TransformPosition(Deposit.LocalPosition);
				if (FVector::DistSquared(Location, Center) > RadiusSquared)
				{
					continue;
				}

				const AActor* DepositOwner = Deposit.AttachedTo->GetOwner();
				if (DepositOwner == Material)
				{
					++PlankCount;
				}
				else if (DepositOwner && !DepositOwner->IsA<ASOMaterial>() && !DepositOwner->IsA<APawn>())
				{
					++SurfaceCounts.FindOrAdd(Deposit.AttachedTo.Get());
				}
			}
		}
	}

	// 폼이 가장 많이 묻은 표면을 붙일 대상으로 본다
	UPrimitiveComponent* Surface = nullptr;
	int32 SurfaceCount = 0;
	for (const TPair<UPrimitiveComponent*, int32>& Pair : SurfaceCounts)
	{
		if (Pair.Value > SurfaceCount)
		{
			SurfaceCount = Pair.Value;
			Surface = Pair.Key;
		}
	}

	const int32 Total = PlankCount + SurfaceCount;
	const bool bBothSides = PlankCount >= MinDepositsPerSide && SurfaceCount >= MinDepositsPerSide;
	float Progress = FMath::Clamp(static_cast<float>(Total) / FMath::Max(RequiredDepositsForJoin, 1), 0.f, 1.f);
	if (!bBothSides)
	{
		// 한쪽에만 묻었으면 게이지가 다 차지 않게 한다
		Progress = FMath::Min(Progress, 0.9f);
	}

	// 상태: 0 판자 없음 / 1 판자 쪽 부족 / 2 표면 쪽 부족 / 3 더 필요 / 4 Static 아님 / 5 틈이 넓음 / 6 고정됨
	uint8 Status = !Material ? 0
		: PlankCount < MinDepositsPerSide ? 1
		: SurfaceCount < MinDepositsPerSide ? 2
		: Total < RequiredDepositsForJoin ? 3
		: 0;

	if (Material && bBothSides && Total >= RequiredDepositsForJoin && Surface)
	{
		// 3) 실제로 판자와 표면이 폼으로 메울 만큼 가까운지 (중심 근처 기준)
		FVector SurfacePoint;
		const bool bHasSurfacePoint = Surface->GetClosestPointOnCollision(Center, SurfacePoint) >= 0.f;
		if (!bHasSurfacePoint)
		{
			SurfacePoint = Center;
		}

		FVector PlankToSurface;
		Material->GetMeshComponent()->GetClosestPointOnCollision(SurfacePoint, PlankToSurface);
		const double Gap = FVector::Dist(PlankToSurface, SurfacePoint);

		if (!Material->CanJoinToSurface(Surface))
		{
			Status = 4;
		}
		else if (Gap > MaxFoamGap)
		{
			Status = 5;
		}
		else
		{
			FVector FaceNormal = (PlankToSurface - SurfacePoint).GetSafeNormal();
			if (FaceNormal.IsNearlyZero())
			{
				FaceNormal = FVector::UpVector;
			}

			// 비용은 방울마다 탄창에서 이미 냈으므로 추가 비용 없음.
			// 접합 내구도는 마지막으로 충전한 본드 아이템의 DT_Item 값을 쓴다
			USOInventoryComponent* Inventory = GetOwnerInventory();
			const FSOItemData* ItemData = (Inventory && !LoadedItemID.IsNone()) ? Inventory->FindItemData(LoadedItemID) : nullptr;

			// 판자를 들고 있거나 지지하던 사람의 손은 TryCommitFoamJoint가 정리한다
			const bool bCommitted = Material->TryCommitFoamJoint(
				Surface, (PlankToSurface + SurfacePoint) * 0.5, FaceNormal,
				LoadedItemID,
				ItemData ? ItemData->JointMaxDurability : DefaultJointMaxDurability,
				ItemData ? ItemData->bUnbreakable : false,
				[]()
				{
					return true;
				});

			if (bCommitted)
			{
				Status = 6;
				Progress = 1.f;
			}
		}
	}

	bHasSprayTarget = Material != nullptr;
	SprayProgress = Material ? Progress : 0.f;
	DebugJoinStatus = Status;
	DebugTargetEnd = Center;
	DebugPlankCount = static_cast<uint8>(FMath::Clamp(PlankCount, 0, 255));
	DebugSurfaceCount = static_cast<uint8>(FMath::Clamp(SurfaceCount, 0, 255));
}

void USOBondGunComponent::DrawBondDebug() const
{
#if ENABLE_DRAW_DEBUG
	UWorld* World = GetWorld();
	if (!bDrawDebugBond || !World || GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	// 폼 방울: 붙은 물체를 따라 움직이는 크림색 점 (폼 에셋이 생기면 교체)
	const FColor DepositColor(245, 232, 200);
	for (const FSOBondDeposit& Deposit : Deposits)
	{
		if (IsValid(Deposit.AttachedTo))
		{
			DrawDebugPoint(World,
				Deposit.AttachedTo->GetComponentTransform().TransformPosition(Deposit.LocalPosition),
				DebugDepositSize, DepositColor, false, 0.f);
		}
	}

	// 소유자 화면: 본드건을 들고 있으면 탄창 잔량 표시 (0이면 분사가 안 됨 → 본드 아이템으로 충전)
	{
		const ACharacter* Owner = GetOwnerCharacter();
		if (bEquipped && Owner && Owner->IsLocallyControlled() && GEngine)
		{
			GEngine->AddOnScreenDebugMessage(
				static_cast<uint64>(GetUniqueID()) + 1, 0.f, Magazine > 0 ? FColor::White : FColor::Red,
				FString::Printf(TEXT("[본드건] 탄창 %d/%d%s"), Magazine, MagazineCapacity,
					Magazine > 0 ? TEXT("") : TEXT(" · 비었음: 본드 아이템을 4·5로 들고 좌클릭해 충전")));
		}
	}

	// 분사 줄기: 본드건(없으면 눈 높이)에서 조준 지점까지 선
	if (bSpraying)
	{
		FVector ViewLocation;
		FRotator ViewRotation;
		if (GetSprayView(ViewLocation, ViewRotation))
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(BondGunSprayDebug), false, GetOwner());
			FHitResult Hit;
			const FVector End = ViewLocation + ViewRotation.Vector() * SprayRange;
			const FVector Target = World->LineTraceSingleByChannel(Hit, ViewLocation, End, ECC_Visibility, Params)
				? Hit.ImpactPoint : End;
			const FVector Start = GunMeshComponent ? GunMeshComponent->GetComponentLocation() : ViewLocation;

			// 소유자 화면에서는 근처에 붙일 판자가 있으면 초록, 없으면 노랑
			const ACharacter* Me = GetOwnerCharacter();
			const bool bOwnerView = Me && Me->IsLocallyControlled();
			const FColor StreamColor = (bOwnerView && bHasSprayTarget) ? FColor::Green : FColor(255, 240, 150);
			DrawDebugLine(World, Start, Target, StreamColor, false, 0.f, 0, 1.5f);

			// 소유자 화면: 지금 폼이 뭉치는 영역(하늘색 구)과 판자·표면 폼 개수·상태를 표시
			if (bOwnerView && bHasSprayTarget)
			{
				DrawDebugSphere(World, DebugTargetEnd, JoinBondRadius, 12, FColor::Cyan, false, 0.f, 0, 0.5f);

				static const TCHAR* StatusText[] =
				{
					TEXT("근처에 판자가 없음"),
					TEXT("판자에 더 뿌리세요"),
					TEXT("벽·바닥에 더 뿌리세요"),
					TEXT("조금 더 뿌리세요"),
					TEXT("이 벽·바닥은 Static이 아니라 붙일 수 없음"),
					TEXT("판자와 벽 사이가 너무 멀어요"),
					TEXT("고정됨!"),
				};
				const int32 StatusIndex = FMath::Clamp(static_cast<int32>(DebugJoinStatus), 0, 6);

				if (GEngine)
				{
					GEngine->AddOnScreenDebugMessage(
						static_cast<uint64>(GetUniqueID()), 0.f, FColor::Cyan,
						FString::Printf(TEXT("[본드] 판자 %d/%d · 벽 %d/%d · 합계 %d/%d · %s"),
							DebugPlankCount, MinDepositsPerSide,
							DebugSurfaceCount, MinDepositsPerSide,
							DebugPlankCount + DebugSurfaceCount, RequiredDepositsForJoin,
							StatusText[StatusIndex]));
				}
			}
		}
	}
#endif
}
#pragma endregion
