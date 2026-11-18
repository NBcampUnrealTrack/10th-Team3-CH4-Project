// SOBondGunComponent.cpp

#include "Player/Component/SOBondGunComponent.h"

#include "CollisionQueryParams.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/OverlapResult.h"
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

	// 본드건 모델 (없으면 엔진 원통으로 대신)
	static ConstructorHelpers::FObjectFinder<UStaticMesh> BondGunMesh(TEXT("/Game/Stick_On/Tools/BondGun/SM_BondGun.SM_BondGun"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	GunMesh = BondGunMesh.Succeeded() ? BondGunMesh.Object : (Cylinder.Succeeded() ? Cylinder.Object : nullptr);

	// 폼 방울: 엔진 구를 납작하게 + 크림색 머티리얼
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (Sphere.Succeeded())
	{
		FoamMesh = Sphere.Object;
	}
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FoamMat(TEXT("/Game/Stick_On/Tools/BondGun/M_BondFoam.M_BondFoam"));
	if (FoamMat.Succeeded())
	{
		FoamMaterial = FoamMat.Object;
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

	UpdateFoamVisuals();
	UpdateSprayBlobs(DeltaTime);
	DrawBondDebug();
}

void USOBondGunComponent::UpdateSprayBlobs(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || GetNetMode() == NM_DedicatedServer || !FoamMesh || !GetOwner())
	{
		return;
	}

	// 1) 뿌리는 중이면 노즐에서 조준 지점 쪽으로 덩어리를 쏜다 (모든 화면에서 같은 모양으로 보이도록 각자 만든다)
	if (bSpraying && IsEquipped() && Magazine > 0)
	{
		FVector ViewLocation;
		FRotator ViewRotation;
		if (GetSprayView(ViewLocation, ViewRotation))
		{
			FCollisionQueryParams Params(SCENE_QUERY_STAT(BondGunSprayVisual), false, GetOwner());
			FHitResult AimHit;
			const FVector AimEnd = ViewLocation + ViewRotation.Vector() * SprayRange;
			const FVector AimPoint = World->LineTraceSingleByChannel(AimHit, ViewLocation, AimEnd, ECC_Visibility, Params)
				? AimHit.ImpactPoint : AimEnd;
			const FVector Muzzle = !GunMeshComponent ? ViewLocation
				: GunMeshComponent->DoesSocketExist(TEXT("Muzzle")) ? GunMeshComponent->GetSocketLocation(TEXT("Muzzle"))
				: GunMeshComponent->GetComponentLocation();
			const FVector AimDir = (AimPoint - Muzzle).GetSafeNormal();

			SprayBlobAccumulator += DeltaTime * SprayBlobsPerSecond;
			while (SprayBlobAccumulator >= 1.f && !AimDir.IsNearlyZero())
			{
				SprayBlobAccumulator -= 1.f;
				FSprayBlob& Blob = SprayBlobs.AddDefaulted_GetRef();
				Blob.Location = Muzzle;
				Blob.Velocity = FMath::VRandCone(AimDir, FMath::DegreesToRadians(SprayBlobSpreadDegrees)) *
					SprayBlobSpeed * FMath::FRandRange(0.85f, 1.1f);
				Blob.Size = FMath::FRandRange(SprayBlobSize.X, SprayBlobSize.Y);
				// 이번 프레임 안에서 조금씩 앞서 나가게 (덩어리가 한 점에 뭉치지 않게)
				const float Lead = SprayBlobAccumulator / FMath::Max(SprayBlobsPerSecond, 1.f);
				Blob.Location += Blob.Velocity * Lead;
			}
		}
	}
	else
	{
		SprayBlobAccumulator = 0.f;
	}

	if (SprayBlobs.Num() == 0)
	{
		if (SprayBlobInstances && SprayBlobInstances->GetInstanceCount() > 0)
		{
			SprayBlobInstances->ClearInstances();
		}
		return;
	}

	// 2) 날아가기: 중력을 받으며 이동, 닿으면 그 자리에서 퍼지며 사라진다
	FCollisionQueryParams Params(SCENE_QUERY_STAT(BondGunSprayBlob), false, GetOwner());
	const float Gravity = World->GetGravityZ() * SprayBlobGravityScale;
	for (int32 Index = SprayBlobs.Num() - 1; Index >= 0; --Index)
	{
		FSprayBlob& Blob = SprayBlobs[Index];
		Blob.Age += DeltaTime;

		if (Blob.SplatAge >= 0.f)
		{
			Blob.SplatAge += DeltaTime;
			if (Blob.SplatAge >= SprayBlobSplatTime)
			{
				SprayBlobs.RemoveAtSwap(Index);
			}
			continue;
		}

		if (Blob.Age >= SprayBlobLifeTime)
		{
			SprayBlobs.RemoveAtSwap(Index);
			continue;
		}

		const FVector Next = Blob.Location + Blob.Velocity * DeltaTime;
		Blob.Velocity.Z += Gravity * DeltaTime;
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, Blob.Location, Next, ECC_Visibility, Params))
		{
			Blob.Location = Hit.ImpactPoint;
			Blob.SplatNormal = Hit.ImpactNormal;
			Blob.SplatAge = 0.f;
		}
		else
		{
			Blob.Location = Next;
		}
	}

	// 3) 그리기 (월드 좌표 인스턴스)
	if (!SprayBlobInstances)
	{
		SprayBlobInstances = NewObject<UInstancedStaticMeshComponent>(GetOwner(), TEXT("BondSprayBlobInstances"));
		SprayBlobInstances->SetStaticMesh(FoamMesh);
		if (FoamMaterial)
		{
			SprayBlobInstances->SetMaterial(0, FoamMaterial);
		}
		SprayBlobInstances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		SprayBlobInstances->SetGenerateOverlapEvents(false);
		SprayBlobInstances->SetCanEverAffectNavigation(false);
		SprayBlobInstances->SetCastShadow(false);
		SprayBlobInstances->SetupAttachment(GetOwner()->GetRootComponent());
		SprayBlobInstances->SetAbsolute(true, true, true);
		SprayBlobInstances->RegisterComponent();
		SprayBlobInstances->SetWorldTransform(FTransform::Identity);
	}

	TArray<FTransform> Transforms;
	Transforms.Reserve(SprayBlobs.Num());
	for (const FSprayBlob& Blob : SprayBlobs)
	{
		float Diameter = Blob.Size;
		FQuat Rotation = FQuat::Identity;
		FVector Stretch(1.f);
		if (Blob.SplatAge >= 0.f)
		{
			// 닿은 면을 따라 납작하게 퍼졌다가 줄어든다
			const float T = FMath::Clamp(Blob.SplatAge / SprayBlobSplatTime, 0.f, 1.f);
			Diameter *= FMath::Lerp(1.6f, 0.f, T * T);
			Rotation = FRotationMatrix::MakeFromZ(Blob.SplatNormal).ToQuat();
			Stretch = FVector(1.f, 1.f, 0.45f);
		}
		else
		{
			// 노즐에서 막 나올 때 작게 시작해 날아가는 방향으로 살짝 길쭉하게
			Diameter *= FMath::Clamp(Blob.Age / 0.06f, 0.35f, 1.f);
			Rotation = FRotationMatrix::MakeFromX(Blob.Velocity.GetSafeNormal()).ToQuat();
			Stretch = FVector(1.35f, 1.f, 1.f);
		}
		Transforms.Emplace(Rotation, Blob.Location, Stretch * (Diameter / 100.f));
	}
	SprayBlobInstances->ClearInstances();
	SprayBlobInstances->AddInstances(Transforms, false, true);
}

void USOBondGunComponent::UpdateFoamVisuals()
{
	if (GetNetMode() == NM_DedicatedServer || !FoamMesh || !GetOwner())
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	const double FullGrowTime = static_cast<double>(FoamBubbleStagger + FoamGrowTime);

	// 처음 그릴 때 이미 있던 방울(늦게 들어온 플레이어 등)은 다 자란 상태로 보여 준다
	const bool bFirstUpdate = LastFoamCount == INDEX_NONE;

	// 방울을 처음 본 시각 기록 + 사라진 방울 정리.
	// 부푸는 중이거나, 방울이 묻은 물체가 실제로 움직였으면 다시 그린다 (고정된 판자·정적 표면은 움직이지 않음)
	uint32 MoveHash = 0;
	bool bGrowing = false;
	TSet<uint32> AliveKeys;
	AliveKeys.Reserve(Deposits.Num());
	for (const FSOBondDeposit& Deposit : Deposits)
	{
		if (!IsValid(Deposit.AttachedTo))
		{
			continue;
		}
		const uint32 Key = GetDepositKey(Deposit);
		AliveKeys.Add(Key);
		const double Birth = FoamBirthTimes.FindOrAdd(Key, bFirstUpdate ? Now - FullGrowTime : Now);
		bGrowing |= (Now - Birth) < FullGrowTime;

		const ASOMaterial* Plank = Cast<ASOMaterial>(Deposit.AttachedTo->GetOwner());
		const bool bCanMove = Deposit.AttachedTo->Mobility != EComponentMobility::Static && !(Plank && Plank->IsDismantleTarget());
		if (bCanMove)
		{
			// 위치·회전을 1mm·작은 각도 단위로 묶어 해시 (미세한 떨림에는 다시 그리지 않음)
			const FTransform& T = Deposit.AttachedTo->GetComponentTransform();
			const FIntVector L(FMath::RoundToInt(T.GetLocation().X * 10.0), FMath::RoundToInt(T.GetLocation().Y * 10.0), FMath::RoundToInt(T.GetLocation().Z * 10.0));
			const FQuat Q = T.GetRotation();
			const FIntVector4 R(FMath::RoundToInt(Q.X * 1000.0), FMath::RoundToInt(Q.Y * 1000.0), FMath::RoundToInt(Q.Z * 1000.0), FMath::RoundToInt(Q.W * 1000.0));
			MoveHash = HashCombine(MoveHash, HashCombine(GetTypeHash(L), GetTypeHash(R)));
		}
	}
	for (auto It = FoamBirthTimes.CreateIterator(); It; ++It)
	{
		if (!AliveKeys.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}

	// 다 자란 뒤 한 번 더 그려서 마지막 크기로 맞춘다 (bFoamWasGrowing)
	if (MoveHash == LastFoamMoveHash && !bGrowing && !bFoamWasGrowing && LastFoamCount == Deposits.Num())
	{
		return;
	}
	LastFoamCount = Deposits.Num();
	LastFoamMoveHash = MoveHash;
	bFoamWasGrowing = bGrowing;

	if (!FoamInstances)
	{
		FoamInstances = NewObject<UInstancedStaticMeshComponent>(GetOwner(), TEXT("BondFoamInstances"));
		FoamInstances->SetStaticMesh(FoamMesh);
		if (FoamMaterial)
		{
			FoamInstances->SetMaterial(0, FoamMaterial);
		}
		FoamInstances->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		FoamInstances->SetGenerateOverlapEvents(false);
		FoamInstances->SetCanEverAffectNavigation(false);
		FoamInstances->SetCastShadow(false);
		// 인스턴스는 월드 좌표로 넣는다 (캐릭터를 따라 움직이지 않게)
		FoamInstances->SetupAttachment(GetOwner()->GetRootComponent());
		FoamInstances->SetAbsolute(true, true, true);
		FoamInstances->RegisterComponent();
		FoamInstances->SetWorldTransform(FTransform::Identity);
	}

	// 살짝 넘쳤다가 자리 잡는 곡선 (0→1, 중간에 1을 조금 넘음)
	auto EaseOutBack = [](float T)
	{
		constexpr float C1 = 1.70158f;
		constexpr float C3 = C1 + 1.f;
		const float U = T - 1.f;
		return 1.f + C3 * U * U * U + C1 * U * U;
	};

	const int32 BubbleCount = FMath::Max(FoamBubblesPerDeposit, 1);
	TArray<FTransform> Transforms;
	Transforms.Reserve(Deposits.Num() * BubbleCount);
	for (const FSOBondDeposit& Deposit : Deposits)
	{
		if (!IsValid(Deposit.AttachedTo))
		{
			continue;
		}

		const FTransform& Surface = Deposit.AttachedTo->GetComponentTransform();
		const FVector Center = Surface.TransformPosition(Deposit.LocalPosition);
		FVector Normal = Surface.TransformVectorNoScale(Deposit.LocalNormal);
		if (Normal.IsNearlyZero())
		{
			Normal = FVector::UpVector;
		}

		const uint32 Key = GetDepositKey(Deposit);
		const double* Birth = FoamBirthTimes.Find(Key);
		const float Age = Birth ? static_cast<float>(Now - *Birth) : static_cast<float>(FullGrowTime);

		// 방울마다 정해진 모양 (키로 시드를 정해 매 틱 같은 배치)
		FRandomStream Stream(static_cast<int32>(Key));
		const FQuat SurfaceRotation = FRotationMatrix::MakeFromZ(Normal).ToQuat() *
			FQuat(FVector::UpVector, Stream.FRandRange(0.f, UE_TWO_PI));

		for (int32 Index = 0; Index < BubbleCount; ++Index)
		{
			// 거품마다 올라오는 순서·자리·크기
			const float Delay = BubbleCount > 1
				? FoamBubbleStagger * (static_cast<float>(Index) / (BubbleCount - 1)) * Stream.FRandRange(0.7f, 1.f)
				: 0.f;
			const float Angle = Stream.FRandRange(0.f, UE_TWO_PI);
			// 첫 거품은 가운데, 나머지는 바깥쪽으로
			const float Radius = Index == 0 ? 0.f : FoamBubbleSpread * FMath::Sqrt(Stream.FRandRange(0.15f, 1.f));
			const float Size = Index == 0 ? FoamBubbleSize.Y : Stream.FRandRange(FoamBubbleSize.X, FoamBubbleSize.Y);
			const float Phase = Stream.FRandRange(0.f, UE_TWO_PI);

			const float T = FMath::Clamp((Age - Delay) / FMath::Max(FoamGrowTime, 0.01f), 0.f, 1.f);
			if (T <= 0.f)
			{
				continue; // 아직 안 올라온 거품
			}

			// 가운데(뿌린 곳)에서 시작해 바깥 자리로 밀려나며 부푼다
			const float Grow = EaseOutBack(T);
			const float Spread = FMath::SmoothStep(0.f, 1.f, T);
			// 부푸는 동안 보글보글 떨림 (다 자라면 멈춤)
			const float Fizz = 1.f + FoamFizz * (1.f - T) * FMath::Sin(Age * 45.f + Phase);

			const float Diameter = Size * Grow * Fizz;
			const FVector LocalOffset(FMath::Cos(Angle) * Radius * Spread, FMath::Sin(Angle) * Radius * Spread,
				// 표면 위로 반쯤 솟아오른 거품 (아래 절반은 표면에 묻힘)
				Diameter * FoamBubbleSquash * 0.2f);

			const FVector Location = Center + SurfaceRotation.RotateVector(LocalOffset);
			const FVector Scale = FVector(Diameter, Diameter, Diameter * FoamBubbleSquash) / 100.f;
			Transforms.Emplace(SurfaceRotation, Location, Scale);
		}
	}

	FoamInstances->ClearInstances();
	FoamInstances->AddInstances(Transforms, false, true);
}

uint32 USOBondGunComponent::GetDepositKey(const FSOBondDeposit& Deposit)
{
	// 같은 방울이면 항상 같은 키 (붙은 컴포넌트 + 그 기준 위치)
	return HashCombine(GetTypeHash(Deposit.AttachedTo.Get()), GetTypeHash(FVector(Deposit.LocalPosition)));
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
	Deposit.LocalNormal = HitComponent->GetComponentTransform().InverseTransformVectorNoScale(Hit.ImpactNormal);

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

	// 1) 중심 근처에 있는, 접합을 더 받을 수 있는 판자 중 가장 가까운 것.
	//    판자끼리 고정: 근처에 아직 고정 안 된 판자가 있으면 그 판자를 붙일 대상으로 먼저 고르고,
	//    이미 고정된 판자는 받침(벽 쪽)으로 쓴다
	//    맵의 판자 전부에 GetClosestPointOnCollision(비쌈)을 부르지 않도록, 반경 안에 걸친 판자만 겹침 검사로 먼저 추린다.
	//    (판자 충돌은 상태와 상관없이 항상 Query가 켜져 있다 → ASOMaterial::ApplyCollision)
	TArray<ASOMaterial*, TInlineAllocator<8>> NearbyPlanks;
	{
		TArray<FOverlapResult> Overlaps;
		FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(BondJoinCandidates), false, GetOwner());
		World->OverlapMultiByObjectType(Overlaps, Center, FQuat::Identity,
			FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects),
			FCollisionShape::MakeSphere(JoinBondRadius + 1.f), OverlapParams);
		for (const FOverlapResult& Overlap : Overlaps)
		{
			ASOMaterial* Candidate = Cast<ASOMaterial>(Overlap.GetActor());
			if (Candidate && Overlap.GetComponent() == Candidate->GetMeshComponent())
			{
				NearbyPlanks.AddUnique(Candidate);
			}
		}
	}

	ASOMaterial* Material = nullptr;
	FVector PlankPoint = FVector::ZeroVector;
	for (int32 Pass = 0; Pass < 2 && !Material; ++Pass)
	{
		const bool bUnfixedOnly = Pass == 0;
		double BestPlankDistance = RadiusSquared;
		for (ASOMaterial* Candidate : NearbyPlanks)
		{
			UStaticMeshComponent* Mesh = Candidate->GetMeshComponent();
			if (!Candidate->CanAcceptJoint() || !Mesh || (bUnfixedOnly && Candidate->IsFixedAnchor()))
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
				else if (DepositOwner && !DepositOwner->IsA<APawn>())
				{
					// 벽·바닥, 또는 이미 고정된 다른 판자(받침)에 묻은 폼은 "표면 쪽"으로 센다
					const ASOMaterial* OtherPlank = Cast<ASOMaterial>(DepositOwner);
					if (!OtherPlank || OtherPlank->IsFixedAnchor())
					{
						++SurfaceCounts.FindOrAdd(Deposit.AttachedTo.Get());
					}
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

	// 폼 방울: 메시(FoamInstances)로 그리고 있으면 생략. 폼 메시가 없을 때만 디버그 점으로 대신한다
	const FColor DepositColor(245, 232, 200);
	for (const FSOBondDeposit& Deposit : Deposits)
	{
		if (!FoamInstances && IsValid(Deposit.AttachedTo))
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
			// 본드건 노즐(Muzzle 소켓)에서 시작. 소켓이 없으면 본드건 위치, 본드건이 없으면 눈 높이
			const FVector Start = !GunMeshComponent ? ViewLocation
				: GunMeshComponent->DoesSocketExist(TEXT("Muzzle")) ? GunMeshComponent->GetSocketLocation(TEXT("Muzzle"))
				: GunMeshComponent->GetComponentLocation();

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
