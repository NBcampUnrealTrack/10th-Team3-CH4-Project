// SOParkourComponent.cpp


#include "Player/Component/SOParkourComponent.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/Character/SOPlayerCharacter.h"
#include "Components/ArrowComponent.h"
#include "Kismet/KismetMathLibrary.h"
#include "Components/CapsuleComponent.h"
//#include "Global.h"

USOParkourComponent::USOParkourComponent()
{
	PrimaryComponentTick.bCanEverTick = true;

	LedgeData.MinDistance = 0.0f;
	LedgeData.MaxDistance = 120.0f;
	LedgeData.MinHeight = 60.0f;
	LedgeData.MaxHeight = 185.0f;

	ClimbData.MinDistance = 0.0f;
	ClimbData.MaxDistance = 120.0f;
	ClimbData.MinHeight = 185.0f;
	ClimbData.MaxHeight = 400.0f;
}

void USOParkourComponent::BeginPlay()
{
	Super::BeginPlay();

	OwnerCharacter = Cast<ASOPlayerCharacter>(GetOwner());
	if (OwnerCharacter == nullptr) { return; }

	Arrows.SetNum((int32)EParkourArrowType::Max);

	TArray<UArrowComponent*> FoundArrows;
	OwnerCharacter->GetComponents<UArrowComponent>(FoundArrows);

	// enum 의 이름 문자열("Center" 등)을 얻기 위한 리플렉션 정보
	const UEnum* ArrowEnum = StaticEnum<EParkourArrowType>();
	// enum 순서대로 하나씩
	for (int32 i = 0; i < (int32)EParkourArrowType::Max; i++)
	{
		// 찾을 이름 만들기. 예: i=1 → "Arrow_Ceil". 캐릭터 생성자에서 같은 규칙으로 이름을 붙였음
		const FName WantName(*FString::Printf(TEXT("Arrow_%s"), *ArrowEnum->GetNameStringByIndex(i)));

		// 가져온 화살표 중 이름이 같은 것을 찾아 i 번 칸에 넣음
		for (UArrowComponent* Arrow : FoundArrows)
		{
			if (Arrow->GetFName() == WantName)
			{
				Arrows[i] = Arrow;
				break;   // 찾았으면 더 볼 필요 없음
			}
		}

		// 못 찾았으면 로그로 알림. 이름 오타 등을 빨리 발견하기 위함
		if (Arrows[i] == nullptr)
			UE_LOG(LogTemp, Warning, TEXT("[Parkour] %s 를 찾지 못함"), *WantName.ToString());
	}
}

void USOParkourComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// 파쿠르 중에는 새로 판정할 필요가 없고, 결과가 바뀌면 오히려 위험하므로 건너뜀
	if (IsExecuting())
		return;

	// 지난 프레임 결과 지우기
	ResetObstacle();
	// 정면 트레이스. 맞으면 HitObstacle 이 채워짐
	CheckTrace_Center();

	// 정면에 장애물이 없으면 나머지 트레이스는 쓸모없으므로 건너뜀 (트레이스 비용 절약)
	if (HitObstacle == nullptr)
		return;

	CheckTrace_Ceil();       // 머리 위
	CheckTrace_Floor();      // 발 근처
	CheckTrace_LeftRight();  // 좌우
}

void USOParkourComponent::LineTrace(EParkourArrowType InType)
{
	const int32 Index = (int32)InType;
	HitResults[Index] = FHitResult();

	if (OwnerCharacter == nullptr || !Arrows.IsValidIndex(Index) || Arrows[Index] == nullptr)
	{
		return;
	}

	const UArrowComponent* Arrow = Arrows[Index];

	const FVector Start = Arrow->GetComponentLocation();
	const FVector End = Start + Arrow->GetForwardVector() * TraceDistance;

	TArray<AActor*> Ignores;
	Ignores.Add(OwnerCharacter);

	UKismetSystemLibrary::LineTraceSingle(this, Start, End, TraceTypeQuery3, false, Ignores, DebugType, HitResults[Index], true, FLinearColor(Arrow->ArrowColor), FLinearColor::White);
}

void USOParkourComponent::ResetObstacle()
{
	for (FHitResult& Hit : HitResults)
		Hit = FHitResult();

	HitObstacle = nullptr;
	HitObstacleExtent = FVector::ZeroVector;
	HitDistance = 0.0f;
	ToFrontYaw = 0.0f;
	HitObstacleTop = 0.0f;
}

void USOParkourComponent::CheckTrace_Center()
{
	LineTrace(EParkourArrowType::Center);

	const FHitResult& Hit = HitResults[(int32)EParkourArrowType::Center];

	if (Hit.bBlockingHit == false)
	{
		return;
	}

	UPrimitiveComponent* HitComponent = Hit.GetComponent();
	if (HitComponent == nullptr)
	{
		return;
	}

	HitObstacle = Hit.GetActor();

	const FBox Box = HitComponent->Bounds.GetBox();
	HitObstacleExtent = Box.GetSize();

	const float FeetZ = OwnerCharacter->GetActorLocation().Z - OwnerCharacter->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	HitObstacleTop = Box.Max.Z - FeetZ;

	HitDistance = Hit.Distance;

	ToFrontYaw = UKismetMathLibrary::MakeRotFromX(-Hit.ImpactNormal).Yaw;
}

void USOParkourComponent::CheckTrace_Ceil()
{
	LineTrace(EParkourArrowType::Ceil);
}

void USOParkourComponent::CheckTrace_Floor()
{
	LineTrace(EParkourArrowType::Floor);
}

void USOParkourComponent::CheckTrace_LeftRight()
{
	LineTrace(EParkourArrowType::Left);
	LineTrace(EParkourArrowType::Right);
}

bool USOParkourComponent::Check_Obstacle()
{
	if (HitObstacle == nullptr)
	{
		return false;
	}

	const FHitResult& Center = HitResults[(int32)EParkourArrowType::Center];
	const FHitResult& Left = HitResults[(int32)EParkourArrowType::Left];
	const FHitResult& Right = HitResults[(int32)EParkourArrowType::Right];

	if (FMath::Abs(Center.ImpactNormal.Z) > 0.2f)
	{
		return false;
	}

	if(!Center.ImpactNormal.Equals(Left.ImpactNormal, NormalTolerance))
	{
		return false;
	}
	if (!Center.ImpactNormal.Equals(Right.ImpactNormal, NormalTolerance))
	{
		return false;
	}

	const float DelatYaw = FMath::FindDeltaAngleDegrees(OwnerCharacter->GetActorRotation().Yaw, ToFrontYaw);

	return FMath::Abs(DelatYaw) <= AvailableFrontAngle;
}

bool USOParkourComponent::DoParkour()
{
	if (IsExecuting())
	{
		return false;
	}

	if (Check_Obstacle() == false)
	{
		return false;
	}

	if (Check_LedgMode())
	{
		DoParkour_Ledge();
		return IsExecuting();
	}

	if (Check_ClimbMode())
	{
		DoParkour_Climb();
		return IsExecuting();
	}

	return false;
}

bool USOParkourComponent::Check_ClimbMode() const
{
	if (HitResults[(int32)EParkourArrowType::Ceil].bBlockingHit == false)
	{
		return false;
	}

	return Check_Common(ClimbData);
}

bool USOParkourComponent::Check_LedgMode() const
{
	if (HitResults[(int32)EParkourArrowType::Ceil].bBlockingHit)
	{
		return false;
	}

	const FHitResult& Land = HitResults[(int32)EParkourArrowType::Land];
	if (Land.bBlockingHit == false || Land.GetActor() != HitObstacle)
	{
		return false;
	}

	return Check_Common(LedgeData);
}

bool USOParkourComponent::Check_Common(const FParkourData& InData) const
{
	if (HitResults[(int32)EParkourArrowType::Floor].bBlockingHit == false)
	{
		return false;
	}

	if (HitDistance<InData.MinDistance || HitDistance>InData.MaxDistance)
	{
		return false;
	}

	if (HitObstacleTop<InData.MinHeight || HitObstacleTop>InData.MaxHeight)
	{
		return false;
	}

	return true;
}

void USOParkourComponent::DoParkour_Climb()
{

}

void USOParkourComponent::DoParkour_Ledge()
{

}


