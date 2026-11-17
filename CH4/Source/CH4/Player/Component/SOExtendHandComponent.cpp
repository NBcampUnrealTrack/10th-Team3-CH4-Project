// SOExtendHandComponent.cpp


#include "Player/Component/SOExtendHandComponent.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"

USOExtendHandComponent::USOExtendHandComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	SetIsReplicatedByDefault(true);
}


void USOExtendHandComponent::BeginPlay()
{
	Super::BeginPlay();

	OwnerActor = Cast<ACharacter>(GetOwner());
}

void USOExtendHandComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(USOExtendHandComponent, bPullHeld);
}

void USOExtendHandComponent::SetPullHeld(bool bHeld)
{
	if (!OwnerActor || bPullHeld == bHeld)
	{
		return;
	}

	if (OwnerActor->HasAuthority())
	{
		ApplyPullHeld(bHeld);
	}
	else
	{
		bPullHeld = bHeld; // 예측 (서버 값이 복제되면 덮어쓴다)
		Server_SetPullHeld(bHeld);
	}
}

void USOExtendHandComponent::Server_SetPullHeld_Implementation(bool bHeld)
{
	ApplyPullHeld(bHeld);
}

void USOExtendHandComponent::ApplyPullHeld(bool bHeld)
{
	bPullHeld = bHeld;
	SetComponentTickEnabled(bHeld);
}

void USOExtendHandComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!OwnerActor || !OwnerActor->HasAuthority() || !bPullHeld)
	{
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastPullTime < PullCooldown)
	{
		return;
	}

	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		ACharacter* Other = *It;
		if (!IsValid(Other) || Other == OwnerActor)
		{
			continue;
		}

		USOExtendHandComponent* OtherHand = Other->FindComponentByClass<USOExtendHandComponent>();
		if (!OtherHand || !OtherHand->bPullHeld || Now - OtherHand->LastPullTime < PullCooldown)
		{
			continue;
		}

		// 위에 있는 플레이어 쪽에서만 판정한다 (같은 쌍을 두 번 끌지 않도록). 높이가 같으면 이름 순
		const float MyZ = OwnerActor->GetActorLocation().Z;
		const float OtherZ = Other->GetActorLocation().Z;
		const bool bIAmUpper = !FMath::IsNearlyEqual(MyZ, OtherZ, 1.f)
			? MyZ > OtherZ
			: OwnerActor->GetFName().LexicalLess(Other->GetFName());
		if (!bIAmUpper)
		{
			continue;
		}

		if (!IsFacing(Other) || !OtherHand->IsFacing(OwnerActor))
		{
			continue;
		}

		PullUp(Other, OwnerActor);

		// 한 번 끌면 둘 다 다시 눌러야 한다
		LastPullTime = Now;
		OtherHand->LastPullTime = Now;
		OtherHand->ApplyPullHeld(false);
		ApplyPullHeld(false);
		return;
	}
}

bool USOExtendHandComponent::IsFacing(const ACharacter* Other) const
{
	if (!OwnerActor || !Other)
	{
		return false;
	}

	const FVector ViewLoc = OwnerActor->GetPawnViewLocation();
	const FVector AimDir = OwnerActor->GetBaseAimRotation().Vector();

	// 상대 캡슐에서 내 시점과 가장 가까운 높이를 본다 (발밑·머리 위 상대도 바라본 것으로 인정)
	const FVector OtherLoc = Other->GetActorLocation();
	const float HalfHeight = Other->GetCapsuleComponent() ? Other->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 88.f;
	const FVector OnAim = ViewLoc + AimDir * FMath::Max(0.f, FVector::DotProduct(OtherLoc - ViewLoc, AimDir));
	const FVector OtherPoint(OtherLoc.X, OtherLoc.Y, FMath::Clamp(OnAim.Z, OtherLoc.Z - HalfHeight, OtherLoc.Z + HalfHeight));

	const FVector ToOther = OtherPoint - ViewLoc;
	const float Dist = ToOther.Size();
	if (Dist > PullRange || Dist < KINDA_SMALL_NUMBER)
	{
		return false;
	}

	const float CosLimit = FMath::Cos(FMath::DegreesToRadians(FacingHalfAngle));
	if (FVector::DotProduct(AimDir, ToOther / Dist) < CosLimit)
	{
		return false;
	}

	// 벽 너머로는 안 된다
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ExtendHandFacing), false);
	Params.AddIgnoredActor(OwnerActor);
	Params.AddIgnoredActor(Other);
	FHitResult Hit;
	return !GetWorld()->LineTraceSingleByChannel(Hit, ViewLoc, OtherPoint, ECC_Visibility, Params);
}

void USOExtendHandComponent::PullUp(ACharacter* Lower, const ACharacter* Upper) const
{
	UCharacterMovementComponent* CMC = Lower ? Lower->GetCharacterMovement() : nullptr;
	if (!CMC || !Upper)
	{
		return;
	}

	const FVector From = Lower->GetActorLocation();
	const FVector To = Upper->GetActorLocation();

	// 위 플레이어 높이 + 여유까지 올라갈 수직 속도
	const float Gravity = FMath::Max(1.f, FMath::Abs(CMC->GetGravityZ()));
	const float Rise = FMath::Max(To.Z - From.Z, 0.f) + PullExtraHeight;
	const float Vz = FMath::Sqrt(2.f * Gravity * Rise);
	const float TimeToApex = Vz / Gravity;

	// 꼭대기에 닿을 때 위 플레이어 바로 앞에 오도록 수평 속도를 맞춘다
	FVector Horizontal = FVector(To.X - From.X, To.Y - From.Y, 0.f);
	const float StopShort = 60.f;
	const float HorizontalDist = FMath::Max(Horizontal.Size() - StopShort, 0.f);
	Horizontal = Horizontal.GetSafeNormal() * FMath::Min(HorizontalDist / TimeToApex, PullMaxHorizontalSpeed);

	Lower->LaunchCharacter(Horizontal + FVector(0.f, 0.f, Vz), true, true);
}
