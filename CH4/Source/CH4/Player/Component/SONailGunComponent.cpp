// SONailGunComponent.cpp

#include "Player/Component/SONailGunComponent.h"

#include "CollisionQueryParams.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "Net/UnrealNetwork.h"
#include "SOInventory/SOInventoryComponent.h"
#include "SOInventory/SOInventoryTypes.h"
#include "SOMaterial/SOMaterial.h"
#include "UObject/ConstructorHelpers.h"

USONailGunComponent::USONailGunComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);

	// 네일건 모델 (팀원이 올린 Tool_body.fbx를 임포트한 것. 없으면 엔진 상자로 대신)
	static ConstructorHelpers::FObjectFinder<UStaticMesh> NailGunMesh(TEXT("/Game/Stick_On/Tools/NailGun/SM_NailGun.SM_NailGun"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	GunMesh = NailGunMesh.Succeeded() ? NailGunMesh.Object : (Cube.Succeeded() ? Cube.Object : nullptr);

}

void USONailGunComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		Magazine = FMath::Clamp(StartingMagazine, 0, MagazineCapacity);
	}
	RefreshGunVisual();
}

void USONailGunComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, bEquipped);
	DOREPLIFETIME(ThisClass, Magazine);
}

ACharacter* USONailGunComponent::GetOwnerCharacter() const
{
	return Cast<ACharacter>(GetOwner());
}

USOInventoryComponent* USONailGunComponent::GetOwnerInventory() const
{
	return GetOwner() ? GetOwner()->FindComponentByClass<USOInventoryComponent>() : nullptr;
}

bool USONailGunComponent::IsNailItem(const FSOItemData* ItemData)
{
	// 개수로 쓰는 접합 아이템 = 못. (남은 양을 쓰는 접합 아이템은 본드)
	return ItemData && ItemData->bIsJointItem && !ItemData->bConsumeRemaining;
}

#pragma region Equip
void USONailGunComponent::RequestSetEquipped(bool bNewEquipped)
{
	const ACharacter* Me = GetOwnerCharacter();
	if (Me && Me->IsLocallyControlled())
	{
		Server_SetEquipped(bNewEquipped);
	}
}

void USONailGunComponent::Server_SetEquipped_Implementation(bool bNewEquipped)
{
	if (!bNewEquipped)
	{
		ForceUnequip();
		return;
	}

	// 판자를 놓는 요청이 먼저 처리되므로(같은 액터 채널의 Reliable RPC) 여기서는 그대로 든다
	bEquipped = true;
	RefreshGunVisual();
}

void USONailGunComponent::ForceUnequip()
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	bEquipped = false;
	RefreshGunVisual();
}

void USONailGunComponent::OnRep_Equipped()
{
	RefreshGunVisual();
}

void USONailGunComponent::RefreshGunVisual()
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
		GunMeshComponent = NewObject<UStaticMeshComponent>(Me, TEXT("NailGunMesh"));
		GunMeshComponent->SetStaticMesh(GunMesh);
		GunMeshComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		GunMeshComponent->SetGenerateOverlapEvents(false);
		GunMeshComponent->SetCanEverAffectNavigation(false);

		// 손 소켓 → GrabPoint(가슴 앞) → 루트 순으로 붙인다 (본드건과 같은 자리)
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

#pragma region Refill
void USONailGunComponent::RequestRefillFromSlot(int32 SlotIndex)
{
	const ACharacter* Me = GetOwnerCharacter();
	if (Me && Me->IsLocallyControlled())
	{
		Server_RefillFromSlot(SlotIndex);
	}
}

void USONailGunComponent::Server_RefillFromSlot_Implementation(int32 SlotIndex)
{
	USOInventoryComponent* Inventory = GetOwnerInventory();
	const FInventorySlot* Slot = Inventory ? Inventory->GetSlot(SlotIndex) : nullptr;
	const FSOItemData* ItemData = (Slot && !Slot->IsEmpty()) ? Inventory->FindItemData(Slot->ItemID) : nullptr;

	// 못 아이템만, 그리고 누가 끌고 있거나 작업 중인 슬롯은 쓰지 않는다
	if (!IsNailItem(ItemData) || Slot->LockType != EInventoryLockType::None)
	{
		return;
	}

	// 탄창이 찰 때까지만 뺀다. 남은 개수는 아이템에 그대로 남는다
	const int32 Take = FMath::Min(MagazineCapacity - Magazine, Slot->Quantity);
	if (Take <= 0)
	{
		return;
	}

	const FName ItemID = Slot->ItemID;
	Inventory->RemoveFromSlot(SlotIndex, Take);
	Magazine += Take;
	LoadedItemID = ItemID;
}
#pragma endregion

#pragma region Fire
void USONailGunComponent::RequestFire()
{
	const ACharacter* Me = GetOwnerCharacter();
	if (Me && Me->IsLocallyControlled() && IsEquipped())
	{
		Server_Fire();
	}
}

bool USONailGunComponent::GetFireView(FVector& OutLocation, FRotator& OutRotation) const
{
	const ACharacter* Me = GetOwnerCharacter();
	if (!Me)
	{
		return false;
	}

	// 화면 중앙 기준. 서버도 원격 클라이언트의 카메라 위치를 알고 있다 (본드건과 같은 방식)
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

void USONailGunComponent::Server_Fire_Implementation()
{
	UWorld* World = GetWorld();
	if (!World || !IsEquipped() || Magazine <= 0)
	{
		return;
	}

	// 연사 제한. 네트워크 지연으로 요청이 몰려 올 수 있어 약간 여유를 둔다
	const double Now = World->GetTimeSeconds();
	if (Now - LastFireTime < FireInterval * 0.8)
	{
		return;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	if (!GetFireView(ViewLocation, ViewRotation))
	{
		return;
	}

	// 쏠 때마다 못 1개 (빗나가도 소모)
	LastFireTime = Now;
	--Magazine;

	FVector End;
	const ESONailShotResult Result = FireOnce(ViewLocation, ViewRotation.Vector(), End);
	Client_ShotResult(Result, ViewLocation, End);
}

ESONailShotResult USONailGunComponent::FireOnce(const FVector& Start, const FVector& Direction, FVector& OutEnd)
{
	UWorld* World = GetWorld();
	OutEnd = Start + Direction * FireRange;

	// 1) 화면 중앙으로 쏴서 처음 맞은 것이 판자인지
	FCollisionQueryParams Params(SCENE_QUERY_STAT(NailGunFire), false, GetOwner());
	FHitResult PlankHit;
	if (!World->LineTraceSingleByChannel(PlankHit, Start, OutEnd, ECC_Visibility, Params))
	{
		return ESONailShotResult::NoPlank;
	}
	OutEnd = PlankHit.ImpactPoint;

	ASOMaterial* Material = Cast<ASOMaterial>(PlankHit.GetActor());
	if (!Material)
	{
		return ESONailShotResult::NoPlank;
	}

	// 2) 못이 맞은 판자를 뚫고 NailLength 안에서 무엇에 박히는지 (맞은 판자와 그 판자를 든 사람은 무시)
	FCollisionQueryParams ThroughParams(SCENE_QUERY_STAT(NailGunThrough), false, GetOwner());
	ThroughParams.AddIgnoredActor(Material);
	if (ACharacter* Holder = Material->GetLeader())
	{
		ThroughParams.AddIgnoredActor(Holder);
	}

	FHitResult SurfaceHit;
	const FVector NailEnd = PlankHit.ImpactPoint + Direction * NailLength;
	const bool bHitBehind = World->LineTraceSingleByChannel(SurfaceHit, PlankHit.ImpactPoint, NailEnd, ECC_Visibility, ThroughParams);
	if (bHitBehind)
	{
		OutEnd = SurfaceHit.ImpactPoint;
	}
	UPrimitiveComponent* Behind = bHitBehind ? SurfaceHit.GetComponent() : nullptr;
	ASOMaterial* BehindPlank = bHitBehind ? Cast<ASOMaterial>(SurfaceHit.GetActor()) : nullptr;

	// 3) 무엇을 무엇에 고정할지
	ASOMaterial* Target = nullptr;      // 고정될 판자 (접합 기록·못 머리가 남는 쪽)
	UPrimitiveComponent* Anchor = nullptr;
	FVector FaceNormal = FVector::UpVector; // 받침 표면에서 고정될 판자 쪽을 향하는 방향

	if (Material->IsFixedAnchor() && BehindPlank && !BehindPlank->IsFixedAnchor() &&
		BehindPlank->CanAcceptJoint() && BehindPlank->CanJoinToSurface(Material->GetMeshComponent()))
	{
		// A) 앞의 고정된 판자를 관통해서, 뒤에 대고 있는 판자를 앞 판자에 고정
		Target = BehindPlank;
		Anchor = Material->GetMeshComponent();
		FaceNormal = Direction;
	}
	else if (Material->CanAcceptJoint())
	{
		// B) 맞힌 판자를 뒤의 벽·바닥 또는 이미 고정된 판자에 고정
		if (!bHitBehind)
		{
			return ESONailShotResult::NoSurface;
		}
		if (!Material->CanJoinToSurface(Behind))
		{
			return ESONailShotResult::BadSurface;
		}
		Target = Material;
		Anchor = Behind;
		FaceNormal = SurfaceHit.ImpactNormal;
	}
	else
	{
		return ESONailShotResult::PlankFixed;
	}

	// 4) 고정. 못은 내구도 없이 부서지지 않는다 (해체로만 떨어짐)
	const FName ItemID = LoadedItemID.IsNone() ? DefaultNailItemID : LoadedItemID;
	const bool bCommitted = Target->TryCommitFoamJoint(
		Anchor, (PlankHit.ImpactPoint + SurfaceHit.ImpactPoint) * 0.5, FaceNormal,
		ItemID, 1.f, true,
		[]()
		{
			// 비용은 발사할 때 탄창에서 이미 냈다
			return true;
		},
		ESOJointMethod::Nail);

	if (!bCommitted)
	{
		return ESONailShotResult::PlankFixed;
	}

	// 못이 들어간 자리에 못 머리를 남긴다. 고정된 판자(Target)의 접합에 속하므로 그 접합이 사라지면 같이 지워진다
	Target->AddNailMark(PlankHit.ImpactPoint, PlankHit.ImpactNormal);
	return ESONailShotResult::Nailed;
}

void USONailGunComponent::Client_ShotResult_Implementation(ESONailShotResult Result, FVector_NetQuantize Start, FVector_NetQuantize End)
{
	LastShotResult = Result;
	LastShotClientTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	if (!bDrawDebugNail || !GetWorld())
	{
		return;
	}

	// 발사선: 총구(Muzzle 소켓)에서 맞은 곳까지. 성공은 초록, 실패는 빨강 (박힌 못은 판자에 못 머리로 남는다)
	const FVector LineStart = (GunMeshComponent && GunMeshComponent->DoesSocketExist(TEXT("Muzzle")))
		? GunMeshComponent->GetSocketLocation(TEXT("Muzzle")) : FVector(Start);
	const FColor Color = Result == ESONailShotResult::Nailed ? FColor::Green : FColor::Red;
	DrawDebugLine(GetWorld(), LineStart, End, Color, false, 0.25f, 0, 0.3f);
	if (Result != ESONailShotResult::Nailed)
	{
		DrawDebugPoint(GetWorld(), End, 8.f, Color, false, 1.f);
	}
}
#pragma endregion
