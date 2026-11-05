// SOParkourComponent.cpp


#include "Player/Component/SOParkourComponent.h"

#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/Character/SOPlayerCharacter.h"
#include "Components/ArrowComponent.h"
#include "Kismet/KismetMathLibrary.h"
#include "Components/CapsuleComponent.h"
//#include "Global.h"

#include "GameFramework/Character.h"
// 이동 모드(Flying/Walking) 변경에 필요
#include "GameFramework/CharacterMovementComponent.h"
// 캡슐 반지름/높이를 얻는 데 필요
#include "Components/CapsuleComponent.h"
// 화살표 위치/방향/색을 읽는 데 필요
#include "Components/ArrowComponent.h"
// GetMesh() 로 얻은 메시에서 AnimInstance 를 꺼내는 데 필요
#include "Components/SkeletalMeshComponent.h"
// 몽타주 종료 델리게이트 등록에 필요
#include "Animation/AnimInstance.h"
// UAnimMontage 타입의 전체 선언
#include "Animation/AnimMontage.h"
// MakeRotFromX (방향 벡터 → 회전) 에 필요
#include "Kismet/KismetMathLibrary.h"

// ============================================================
// 생성자
// ============================================================
USOParkourComponent::USOParkourComponent()
{
	// 이 컴포넌트가 TickComponent 를 받도록 켬. 블로그처럼 매 프레임 장애물 정보를 갱신하기 위함
	PrimaryComponentTick.bCanEverTick = true;

	// 아래는 기본값. 블루프린트 Details 에서 바꾸면 그 값이 우선함. 몽타주는 에셋이라 블루프린트에서 지정
	// Ceil 화살표가 발바닥에서 약 188 높이(캡슐 하프하이트 88 + 100) → 185 를 경계로 아래는 난간, 위는 벽
	LedgeData.MinDistance = 0.0f;      // 벽에 붙어 있어도 실행 가능
	LedgeData.MaxDistance = 120.0f;    // 1.2m 이내일 때만 실행
	LedgeData.MinHeight = 60.0f;     // 60 미만 턱은 그냥 걸어서 넘도록
	LedgeData.MaxHeight = 185.0f;    // Ceil 높이 바로 아래까지

	ClimbData.MinDistance = 0.0f;
	ClimbData.MaxDistance = 120.0f;
	ClimbData.MinHeight = 185.0f;    // 난간 범위 바로 위부터
	ClimbData.MaxHeight = 400.0f;    // 애니메이션으로 오를 수 있는 최대 높이에 맞춰 조정
}

// ============================================================
// BeginPlay: 참조 준비
// ============================================================
void USOParkourComponent::BeginPlay()
{
	// 부모(UActorComponent)의 BeginPlay 처리를 먼저 실행. 빼먹으면 엔진 내부 초기화가 안 됨
	Super::BeginPlay();

	// 소유 액터를 캐릭터로 변환해 저장. 캐릭터 전용 기능(캡슐, 이동, 몽타주)을 쓰기 위함
	OwnerCharacter = Cast<ACharacter>(GetOwner());
	// 캐릭터가 아닌 액터에 붙었으면 아무것도 못 하므로 종료
	if (OwnerCharacter == nullptr)
		return;

	// 블로그는 ArrowGroup->GetChildrenComponents() 순서에 의존 → 순서가 보장되지 않아 화살표가 뒤바뀔 수 있음.
	// 여기서는 "Arrow_" + enum 이름으로 찾아서 순서를 고정함

	// 배열 칸을 enum 개수(6)만큼 미리 만들어 둠 → 인덱스로 바로 넣을 수 있게
	Arrows.SetNum((int32)EParkourArrowType::Max);

	// 캐릭터에 붙은 화살표 컴포넌트를 전부 가져옴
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

// ============================================================
// Tick: 매 프레임 장애물 정보 갱신 (블로그 흐름) + 임시 이동
// ============================================================
void USOParkourComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	// 부모 Tick 처리. 빼먹으면 안 됨
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// 임시 이동 중이면 이동만 처리하고 판정은 건너뜀 (몽타주 대신 Tick 에서 위치를 움직이기 때문)
	if (bMoveWithoutMontage)
	{
		Tick_MoveWithoutMontage(DeltaTime);
		return;
	}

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
	CheckTrace_Land();       // 착지 지점
}

// ============================================================
// 트레이스
// ============================================================

void USOParkourComponent::LineTrace(EParkourArrowType InType)
{
	// enum 을 배열 인덱스로 변환. enum class 는 자동 변환이 안 돼서 명시적 캐스팅 필요
	const int32 Index = (int32)InType;
	// 이전 결과 지우기. 이번에 못 쏘고 return 해도 옛 값이 남지 않게
	HitResults[Index] = FHitResult();

	// 캐릭터나 화살표가 없으면 쏠 수 없음 → 크래시 방지
	if (OwnerCharacter == nullptr || !Arrows.IsValidIndex(Index) || Arrows[Index] == nullptr)
		return;

	// 사용할 화살표
	const UArrowComponent* Arrow = Arrows[Index];

	// 블로그는 캐릭터 Forward 로 쏨. 여기서는 화살표가 가리키는 방향으로 쏨
	// → Land 화살표(Pitch -90)는 아래로, 나머지(회전 없음)는 캐릭터 정면으로 나감
	const FVector Start = Arrow->GetComponentLocation();                          // 시작점: 화살표의 월드 위치
	const FVector End = Start + Arrow->GetForwardVector() * TraceDistance;      // 끝점: 화살표 방향으로 TraceDistance 만큼

	// 무시할 액터 목록. 캐릭터 자신을 넣어서 자기 몸에 맞지 않게 함
	TArray<AActor*> Ignores;
	Ignores.Add(OwnerCharacter);

	// 실제 라인트레이스. 결과는 HitResults[Index] 에 저장됨
	UKismetSystemLibrary::LineTraceSingle(
		this,                              // 월드를 얻기 위한 컨텍스트 오브젝트
		Start, End,                        // 시작/끝
		TraceChannel,                      // Parkour 채널만 감지
		false,                             // 복합 콜리전(폴리곤) 말고 단순 콜리전 사용 → 빠름
		Ignores,                           // 자기 자신 무시
		DebugType,                         // 디버그 선 그리기 여부
		HitResults[Index],                 // 결과 저장 위치
		true,                              // 자기 자신(this 의 소유자) 무시
		FLinearColor(Arrow->ArrowColor),   // 안 맞았을 때 선 색 = 화살표 색 → 어떤 트레이스인지 구분
		FLinearColor::White);              // 맞았을 때 색
}

void USOParkourComponent::ResetObstacle()
{
	// 모든 트레이스 결과 초기화. Center 가 빗나가면 나머지는 안 쏘므로 옛 값이 남지 않게
	for (FHitResult& Hit : HitResults)
		Hit = FHitResult();

	// 장애물 정보 초기화
	HitObstacle = nullptr;
	HitObstacleExtent = FVector::ZeroVector;
	HitDistance = 0.0f;
	ToFrontYaw = 0.0f;
	HitObstacleTop = 0.0f;
	HitObstacleTopZ = 0.0f;
}

void USOParkourComponent::CheckTrace_Center()
{
	// 정면 트레이스
	LineTrace(EParkourArrowType::Center);

	// 결과 참조 (복사하지 않으려고 const 참조)
	const FHitResult& Hit = HitResults[(int32)EParkourArrowType::Center];
	// 안 맞았으면 장애물 없음 → 종료 (lucodev 글은 이 조건이 반대로 되어 있었음)
	if (Hit.bBlockingHit == false)
		return;

	// 맞은 컴포넌트(메시/콜리전). 크기를 구하는 데 필요
	UPrimitiveComponent* HitComponent = Hit.GetComponent();
	if (HitComponent == nullptr)
		return;

	// 장애물 액터 저장. Tick 에서 나머지 트레이스를 쏠지 판단하고, Land 가 같은 장애물인지 비교하는 데 사용
	HitObstacle = Hit.GetActor();

	// 블로그는 StaticMesh 의 GetLocalBounds → 스케일이 반영 안 됨.
	// 월드 바운드(Bounds)를 쓰면 스케일/배치 높이까지 반영되고, StaticMesh 가 아닌 콜리전에도 동작함
	const FBox Box = HitComponent->Bounds.GetBox();
	// 장애물 크기(가로/세로/높이)
	HitObstacleExtent = Box.GetSize();

	// 캐릭터 발바닥 높이 = 캡슐 중심 Z - 캡슐 절반 높이. 높이를 "내 발에서부터" 재기 위함
	const float FeetZ = OwnerCharacter->GetActorLocation().Z
		- OwnerCharacter->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	// 장애물 꼭대기가 발바닥보다 얼마나 높은지. 장애물이 단 위에 있어도 정확히 계산됨
	HitObstacleTop = Box.Max.Z - FeetZ;
	// 꼭대기의 월드 Z. 임시 이동에서 "어디까지 올라갈지" 계산하는 데 사용
	HitObstacleTopZ = Box.Max.Z;

	// 화살표 위치(캡슐 중심)부터 맞은 지점까지 거리
	HitDistance = Hit.Distance;

	// 벽 노멀은 벽 바깥(나를 향하는 쪽)을 가리킴 → 뒤집어야 "벽을 바라보는 방향"
	// MakeRotFromX: 방향 벡터를 회전으로 바꿈. 그중 Yaw(좌우 회전)만 사용
	ToFrontYaw = UKismetMathLibrary::MakeRotFromX(-Hit.ImpactNormal).Yaw;
}

void USOParkourComponent::CheckTrace_Ceil()
{
	// 머리 위 트레이스. 결과는 Check_ClimbMode / Check_LedgeMode 에서 판정
	LineTrace(EParkourArrowType::Ceil);
}

void USOParkourComponent::CheckTrace_Floor()
{
	// 발 근처 트레이스. 결과는 Check_Common 에서 판정
	LineTrace(EParkourArrowType::Floor);
}

void USOParkourComponent::CheckTrace_LeftRight()
{
	// 좌우 트레이스. 결과는 Check_Obstacle 에서 판정
	LineTrace(EParkourArrowType::Left);
	LineTrace(EParkourArrowType::Right);
}

void USOParkourComponent::CheckTrace_Land()
{
	// 아래 방향 트레이스. 결과는 Check_LedgeMode 에서 판정
	LineTrace(EParkourArrowType::Land);
}

// ============================================================
// 판정
// ============================================================

bool USOParkourComponent::Check_Obstacle() const
{
	// 정면에 장애물이 없으면 불가
	if (HitObstacle == nullptr)
		return false;

	// 판정에 쓸 세 트레이스 결과
	const FHitResult& Center = HitResults[(int32)EParkourArrowType::Center];
	const FHitResult& Left = HitResults[(int32)EParkourArrowType::Left];
	const FHitResult& Right = HitResults[(int32)EParkourArrowType::Right];

	// 블로그: b &= bBlockingHit. 셋 다 맞아야 캐릭터 폭만큼 벽이 있다는 뜻 (가는 기둥 등 제외)
	if (!Center.bBlockingHit || !Left.bBlockingHit || !Right.bBlockingHit)
		return false;

	// 노멀의 Z 가 크면 경사면/바닥 쪽. 거의 수직인 면에서만 오르도록 하기 위함
	if (FMath::Abs(Center.ImpactNormal.Z) > 0.2f)
		return false;

	// 블로그: 세 노멀이 같으면 같은 평면 → 모서리(코너)에서 어색하게 실행되는 것을 막기 위함
	if (!Center.ImpactNormal.Equals(Left.ImpactNormal, NormalTolerance))
		return false;
	if (!Center.ImpactNormal.Equals(Right.ImpactNormal, NormalTolerance))
		return false;

	// 블로그: 캐릭터가 바라보는 방향과 벽 정면 방향의 각도 차이
	// FindDeltaAngleDegrees: -180~180 범위로 차이를 구해 줌 (350도와 10도의 차이를 20도로 계산)
	const float DeltaYaw = FMath::FindDeltaAngleDegrees(OwnerCharacter->GetActorRotation().Yaw, ToFrontYaw);
	// 허용 각도 안이면 통과
	return FMath::Abs(DeltaYaw) <= AvailableFrontAngle;
}

bool USOParkourComponent::Check_Common(const FParkourData& InData) const
{
	// 몽타주 검사는 하지 않음 → 몽타주가 없으면 Begin_DoParkour 에서 임시 이동으로 대신함

	// 발 근처도 막혀 있어야 장애물이 바닥까지 이어진 것 → 공중에 떠 있는 물체에서 실행되지 않게
	if (HitResults[(int32)EParkourArrowType::Floor].bBlockingHit == false)
		return false;

	// 거리 범위 확인
	if (HitDistance < InData.MinDistance || HitDistance > InData.MaxDistance)
		return false;

	// 높이 범위 확인
	if (HitObstacleTop < InData.MinHeight || HitObstacleTop > InData.MaxHeight)
		return false;

	// 모두 통과
	return true;
}

bool USOParkourComponent::Check_ClimbMode() const
{
	// 블로그 Check_ClimbMode 와 같은 기준: 머리 위까지 막혀 있어야 높은 벽
	if (HitResults[(int32)EParkourArrowType::Ceil].bBlockingHit == false)
		return false;

	// 공통 조건은 ClimbData 값으로 검사
	return Check_Common(ClimbData);
}

bool USOParkourComponent::Check_LedgeMode() const
{
	// 머리 위가 막혀 있으면 난간이 아니라 벽 → 불가
	if (HitResults[(int32)EParkourArrowType::Ceil].bBlockingHit)
		return false;

	// 앞쪽 위에서 아래로 쏜 Land 가 "같은 장애물"의 윗면에 맞아야 올라설 자리가 있음
	// 다른 물체에 맞았거나 안 맞았으면 윗면이 좁거나(얇은 담장 등) 없는 것 → 올라서면 떨어지므로 불가
	const FHitResult& Land = HitResults[(int32)EParkourArrowType::Land];
	if (Land.bBlockingHit == false || Land.GetActor() != HitObstacle)
		return false;

	// 공통 조건은 LedgeData 값으로 검사
	return Check_Common(LedgeData);
}

// ============================================================
// 실행
// ============================================================

bool USOParkourComponent::DoParkour()
{
	// 블로그: Type == Max 일 때만. 이미 파쿠르 중이면 중복 실행 방지
	if (IsExecuting())
		return false;

	// 공통 조건(평평한 면 + 정면) 실패 시 불가
	if (Check_Obstacle() == false)
		return false;

	// 난간 조건 → 난간 오르기. Ceil 결과로 벽과 겹치지 않아서 검사 순서는 상관없음
	if (Check_LedgeMode())
	{
		DoParkour_Ledge();
		return IsExecuting();   // 실제로 시작됐는지 반환
	}

	// 벽 조건 → 벽 오르기
	if (Check_ClimbMode())
	{
		DoParkour_Climb();
		return IsExecuting();
	}

	// 어느 쪽도 아니면 실패 → 캐릭터가 점프 등 다른 동작을 할 수 있게 false
	return false;
}

void USOParkourComponent::DoParkour_Climb()
{
	// 공통 시작 처리에 벽 오르기 데이터를 넘김
	Begin_DoParkour(EParkourType::Climb, ClimbData);
}

void USOParkourComponent::DoParkour_Ledge()
{
	// 공통 시작 처리에 난간 오르기 데이터를 넘김
	Begin_DoParkour(EParkourType::Ledge, LedgeData);
}

bool USOParkourComponent::Begin_DoParkour(EParkourType InType, const FParkourData& InData)
{
	// 이동 모드를 바꾸기 위한 이동 컴포넌트
	UCharacterMovementComponent* Movement = OwnerCharacter->GetCharacterMovement();
	if (Movement == nullptr)
		return false;

	// ---------- 벽 앞으로 위치/방향 맞추기 ----------
	// 블로그는 ImpactPoint 로 바로 이동 → 캡슐 중심이 벽 표면에 놓여 반쯤 박힐 수 있어서 반지름만큼 띄움
	const FHitResult& Center = HitResults[(int32)EParkourArrowType::Center];
	// 캡슐 반지름 (스케일 반영)
	const float Radius = OwnerCharacter->GetCapsuleComponent()->GetScaledCapsuleRadius();

	// 벽 노멀에서 위아래 성분을 없앰 → 수평 방향으로만 띄우기 위함
	FVector Normal2D = Center.ImpactNormal;
	Normal2D.Z = 0.0f;
	Normal2D.Normalize();   // Z 를 지워서 길이가 1 이 아니게 됐으므로 다시 1 로

	// 벽 표면에서 (반지름 + WallOffset)만큼 바깥쪽 지점
	FVector Location = Center.ImpactPoint + Normal2D * (Radius + InData.WallOffset);
	// 높이는 현재 그대로. 바닥에 선 채로 시작해야 하므로
	Location.Z = OwnerCharacter->GetActorLocation().Z;

	// 위치 이동 + 벽을 정면으로 보도록 회전. 애니메이션이 항상 같은 기준에서 시작되게 하기 위함
	OwnerCharacter->SetActorLocationAndRotation(Location, FRotator(0.0f, ToFrontYaw, 0.0f));

	// ---------- 블로그: Flying 으로 중력 끄기 ----------
	// 남아 있던 이동 속도를 0 으로. 달리던 속도가 오르기 동작에 섞이지 않게
	Movement->StopMovementImmediately();
	// Flying: 중력이 없는 이동 모드. 위로 올라가는 중에 중력에 끌려 내려오지 않게 하기 위함
	Movement->SetMovementMode(MOVE_Flying);

	// ---------- 몽타주가 없으면: 코드로 임시 이동 ----------
	if (InData.Montage == nullptr)
	{
		Type = InType;                      // 실행 중 상태로 → 중복 실행/Tick 판정 차단
		Begin_MoveWithoutMontage();         // 도착 위치 계산 + 이동 시작 (이후 Tick 에서 이동)
		OnParkourStarted.Broadcast(InType); // 시작 이벤트 발송
		return true;
	}

	// ---------- 몽타주가 있으면: 블로그 방식대로 몽타주 재생 ----------
	// 몽타주 종료 델리게이트를 걸기 위한 애님 인스턴스 (메시가 없으면 nullptr)
	UAnimInstance* AnimInstance = OwnerCharacter->GetMesh() ? OwnerCharacter->GetMesh()->GetAnimInstance() : nullptr;
	if (AnimInstance == nullptr)
	{
		Movement->SetMovementMode(MOVE_Walking);   // 진행 불가 → 이동 모드 원래대로
		return false;
	}

	// 몽타주 재생. 반환값은 재생 길이(초), 실패하면 0
	const float Length = OwnerCharacter->PlayAnimMontage(InData.Montage, InData.PlayRatio, InData.SectionName);
	// 재생 실패 시 이동 모드를 되돌리고 종료 → 공중에 멈춰 버리는 것 방지
	if (Length <= 0.0f)
	{
		Movement->SetMovementMode(MOVE_Walking);
		return false;
	}

	// 실행 중 상태로 전환. 이때부터 IsExecuting() 이 true → 중복 실행/Tick 판정 차단
	Type = InType;
	// 종료 델리게이트에서 비교하기 위해 저장
	PlayingMontage = InData.Montage;

	// 보험: Notify 를 빼먹거나 몽타주가 중간에 끊겨도(피격 등) Flying 에 갇히지 않게 종료 함수 연결
	FOnMontageEnded EndDelegate;
	EndDelegate.BindUObject(this, &USOParkourComponent::OnMontageEnded);   // 이 컴포넌트의 OnMontageEnded 를 연결
	AnimInstance->Montage_SetEndDelegate(EndDelegate, InData.Montage);    // 이 몽타주가 끝날 때 호출되도록 등록 (재생 후에 등록해야 함)

	// 시작 이벤트 발송 → 캐릭터가 상태 enum 등을 바꿀 수 있게
	OnParkourStarted.Broadcast(InType);
	return true;
}

void USOParkourComponent::End_DoParkour()
{
	// Notify 와 몽타주 종료가 둘 다 들어와도 한 번만 처리하기 위함
	if (IsExecuting() == false)
		return;

	// 블로그: switch 로 타입별 종료 함수 호출. 나중에 동작별로 종료 처리가 달라질 때 여기만 고치면 됨
	switch (Type)
	{
	case EParkourType::Climb: End_DoParkour_Climb(); break;
	case EParkourType::Ledge: End_DoParkour_Ledge(); break;
	default: break;
	}

	// 이벤트로 넘겨줄 종류를 먼저 보관 (아래에서 Type 을 Max 로 바꾸므로)
	const EParkourType EndedType = Type;
	// 실행 안 함 상태로 복귀 → 다시 파쿠르 가능
	Type = EParkourType::Max;
	// 몽타주 참조 해제
	PlayingMontage = nullptr;
	// 임시 이동 상태도 확실히 끔 (외부에서 End_DoParkour 가 먼저 불린 경우 대비)
	bMoveWithoutMontage = false;

	// 종료 이벤트 발송 → 캐릭터가 상태를 Idle 등으로 되돌릴 수 있게
	OnParkourEnded.Broadcast(EndedType);
}

void USOParkourComponent::End_DoParkour_Climb()
{
	// 중력이 있는 걷기 모드로 복귀. 발밑에 바닥이 없으면 CharacterMovement 가 알아서 Falling 으로 바꿈
	OwnerCharacter->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
}

void USOParkourComponent::End_DoParkour_Ledge()
{
	// 벽 오르기와 같음. 함수를 나눠 둔 건 나중에 난간 전용 처리를 넣기 쉽게 하기 위함
	OwnerCharacter->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
}

void USOParkourComponent::OnMontageEnded(UAnimMontage* InMontage, bool bInterrupted)
{
	// 우리가 튼 파쿠르 몽타주가 아니면 무시 (다른 몽타주의 종료에 반응하지 않게)
	if (InMontage != PlayingMontage)
		return;

	// 정상 종료든 중간에 끊긴 것이든 종료 처리. 이미 Notify 로 끝났다면 내부에서 바로 return 됨
	End_DoParkour();
}

// ============================================================
// 몽타주가 없을 때 임시 이동 (애니메이션 준비 전 테스트용)
// 몽타주를 넣으면 자동으로 쓰이지 않음 → 지우지 않고 남겨 둬도 됨
// ============================================================

void USOParkourComponent::Begin_MoveWithoutMontage()
{
	// 벽 정보 (Begin_DoParkour 직전 Tick 의 트레이스 결과)
	const FHitResult& Center = HitResults[(int32)EParkourArrowType::Center];
	// 캡슐 크기. 도착 위치에서 캡슐이 장애물에 박히지 않게 계산하기 위함
	const float Radius = OwnerCharacter->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float HalfHeight = OwnerCharacter->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();

	// 벽 노멀의 수평 방향 (벽 바깥쪽). 반대로 쓰면 벽 안쪽(장애물 윗면 방향)
	FVector Normal2D = Center.ImpactNormal;
	Normal2D.Z = 0.0f;
	Normal2D.Normalize();

	// 출발 위치 = 벽 앞으로 위치를 맞춘 현재 위치
	MoveStart = OwnerCharacter->GetActorLocation();

	// 도착 위치: 벽 면에서 안쪽으로 (반지름 + 10) 들어간 곳 → 캡슐 전체가 윗면 위에 올라가도록
	MoveTarget = Center.ImpactPoint - Normal2D * (Radius + 10.0f);
	// 높이: 꼭대기 + 캡슐 절반 높이 (캡슐 중심 기준이라) + 2 (바닥에 살짝 띄워서 끼임 방지)
	MoveTarget.Z = HitObstacleTopZ + HalfHeight + 2.0f;

	// 경과 시간 초기화 후 이동 시작 → 다음 Tick 부터 Tick_MoveWithoutMontage 가 호출됨
	MoveElapsed = 0.0f;
	bMoveWithoutMontage = true;
}

void USOParkourComponent::Tick_MoveWithoutMontage(float DeltaTime)
{
	// 경과 시간 누적
	MoveElapsed += DeltaTime;
	// 진행도 0 → 1. Max(…, 0.01) 은 Duration 을 0 으로 넣었을 때 0 으로 나누는 것을 막기 위함
	const float Alpha = FMath::Clamp(MoveElapsed / FMath::Max(NoMontageDuration, 0.01f), 0.0f, 1.0f);

	// 이번 프레임 위치
	FVector Location;
	if (Alpha < 0.5f)
	{
		// 앞 절반: 제자리에서 위로만 (벽을 타고 올라가는 느낌, 모서리에 안 걸리게)
		Location = MoveStart;
		Location.Z = FMath::Lerp(MoveStart.Z, MoveTarget.Z, Alpha / 0.5f);   // 0~0.5 를 0~1 로 늘려서 보간
	}
	else
	{
		// 뒤 절반: 꼭대기 높이에서 앞으로 (윗면에 올라서기)
		const FVector Top(MoveStart.X, MoveStart.Y, MoveTarget.Z);          // 위로 다 올라간 지점
		Location = FMath::Lerp(Top, MoveTarget, (Alpha - 0.5f) / 0.5f);    // 0.5~1 을 0~1 로 늘려서 보간
	}

	// 충돌 검사 없이 이동 (false = Sweep 안 함). 벽 모서리에 걸려 멈추지 않게 하기 위함
	OwnerCharacter->SetActorLocation(Location, false);

	// 다 왔으면 이동 종료 + 파쿠르 종료 처리 (Walking 복귀, 상태 초기화)
	if (Alpha >= 1.0f)
	{
		bMoveWithoutMontage = false;
		End_DoParkour();
	}
}