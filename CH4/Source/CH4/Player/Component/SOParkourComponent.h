// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Kismet/KismetSystemLibrary.h"

#include "SOParkourComponent.generated.h"

class ACharacter;
class UArrowComponent;
class UAnimMontage;

// ============================================================
// 트레이스를 쏘는 기준 화살표 종류 (블로그와 동일하게 6개 모두 사용)
// ============================================================
// UENUM: 리플렉션에 등록 → 에디터/블루프린트에서 이 enum 을 볼 수 있게 함
UENUM(BlueprintType)
// enum class: 이름 충돌 방지 + int 자동 변환 금지(실수 방지). uint8: 블루프린트용 enum 은 1바이트여야 함
enum class EParkourArrowType : uint8
{
	Center = 0,     // 0번. 정면 장애물을 감지하고 크기/거리/방향을 계산하는 기준 트레이스
	Ceil,           // 1번. 머리 위 높이 트레이스. 막혀 있으면 높은 벽, 비어 있으면 낮은 난간으로 구분하기 위함
	Floor,          // 2번. 발 근처 트레이스. 장애물이 바닥까지 이어져 있는지(공중에 떠 있지 않은지) 확인하기 위함
	Left,           // 3번. 왼쪽 트레이스. Center 와 같은 면인지 비교해서 모서리가 아닌지 확인하기 위함
	Right,          // 4번. 오른쪽 트레이스. Left 와 같은 이유
	Land,           // 5번. 앞쪽 위에서 아래로 쏘는 트레이스. 난간 위에 올라설 자리가 있는지 확인하기 위함
	Max UMETA(Hidden)   // 6 = 항목 개수. 배열 크기/반복문 끝으로 씀. Hidden 으로 에디터 드롭다운에서는 숨김
};

// ============================================================
// 파쿠르 동작 종류 (난간 오르기 / 벽 오르기만)
// ============================================================
UENUM(BlueprintType)
enum class EParkourType : uint8
{
	Climb = 0,      // 벽 오르기: 머리보다 높은 벽
	Ledge,          // 난간 오르기: 머리보다 낮은 장애물 위로 올라서기
	Max UMETA(Hidden)   // "파쿠르 안 하는 중"을 뜻하는 값. 별도 bool 없이 상태를 표현하기 위함
};

// ============================================================
// 파쿠르 동작 하나의 설정값 묶음
// 블로그의 FParkourData 에서 DataTable 전용 부분(FTableRowBase 상속, Type 필드)만 뺌
// ============================================================
// USTRUCT: 리플렉션에 등록 → UPROPERTY 로 선언하고 Details 패널에서 편집할 수 있게 함
USTRUCT(BlueprintType)
struct FParkourData
{
	// UHT 가 생성한 리플렉션 코드를 여기에 넣어 줌. USTRUCT 에 필수
	GENERATED_BODY()

	// 재생할 애니메이션 몽타주. 비어 있으면 코드로 임시 이동 (애니메이션이 준비되기 전 테스트용)
	// EditAnywhere: 에디터에서 편집 가능 / BlueprintReadOnly: 블루프린트에서 읽기만 가능
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TObjectPtr<UAnimMontage> Montage = nullptr;   // TObjectPtr: UE5 권장 UObject 포인터. nullptr 로 초기화해 쓰레기값 방지

	// 몽타주 재생 속도. 1 = 원래 속도. 애니메이션을 다시 만들지 않고 빠르기만 조절하기 위함
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float PlayRatio = 1.0f;

	// 몽타주의 시작 섹션 이름. None 이면 처음부터 재생. 몽타주 하나에 여러 동작을 섹션으로 나눴을 때 쓰기 위함
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName SectionName = NAME_None;

	// 캡슐 중심 ~ 벽 면까지 거리의 최솟값. 너무 가까울 때 실행을 막기 위함
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float MinDistance = 0.0f;

	// 거리의 최댓값. 멀리 있는 벽에 순간이동하듯 붙지 않게 하기 위함
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float MaxDistance = 0.0f;

	// 발바닥 기준 장애물 꼭대기 높이의 최솟값. 너무 낮은 턱에서 오르기가 나가지 않게 하기 위함
	// (블로그는 Extent 한 값과 ±10 비교 → 장애물 높이를 딱 맞춰야 해서 범위로 바꿈)
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float MinHeight = 0.0f;

	// 높이의 최댓값. 애니메이션으로 닿을 수 없는 높이에서 실행되지 않게 하기 위함
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float MaxHeight = 0.0f;

	// 시작 위치를 벽에서 (캡슐 반지름 + 이 값)만큼 띄움. 몽타주 시작 포즈의 손 위치와 벽을 맞추기 위함
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	float WallOffset = 0.0f;
};

// 파쿠르 시작/종료를 외부(캐릭터)에 알리는 이벤트 타입 선언
// DYNAMIC_MULTICAST: 여러 함수 연결 가능 + 블루프린트에서도 바인딩 가능. 캐릭터 상태 enum 등과 연동하기 위함
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FParkourSignature, EParkourType, InType);

// ============================================================
// 파쿠르 컴포넌트
// ============================================================
// UCLASS: 리플렉션 등록. BlueprintSpawnableComponent: 블루프린트의 Add Component 목록에도 나오게 함
// YOURPROJECT_API → 프로젝트 이름으로 변경 (다른 헤더에 적힌 ○○_API 복사). 다른 모듈에서 이 클래스를 쓸 수 있게 내보내는 매크로
UCLASS(ClassGroup = (Custom), meta = (BlueprintSpawnableComponent))
class CH4_API USOParkourComponent : public UActorComponent   // 액터에 붙는 기능 단위 → 캐릭터 코드와 분리하기 위함
{
	// 리플렉션 코드 + Super 별칭을 만들어 줌. 없으면 Super::BeginPlay() 등이 에러
	GENERATED_BODY()

public:
	// 생성자: 기본값 설정 (Tick 켜기, 데이터 기본값)
	USOParkourComponent();

protected:
	// 게임 시작 시 1번 호출. 캐릭터/화살표 참조를 얻기 위함. 부모 함수를 덮어쓰므로 virtual + override
	virtual void BeginPlay() override;

public:
	// 매 프레임 호출. 블로그처럼 매 프레임 장애물 정보를 갱신하기 위함 (+ 임시 이동 처리)
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

public:
	// 입력(키)에서 호출해 파쿠르를 시도. 시작하면 true → 실패 시 점프 등 다른 동작으로 넘기기 위함
	// UFUNCTION(BlueprintCallable): 블루프린트에서도 호출 가능
	UFUNCTION(BlueprintCallable, Category = "Parkour")
	bool DoParkour();

	// 파쿠르 종료 처리. AnimNotify 에서 호출하므로 public
	void End_DoParkour();

	// 지금 파쿠르 중인지. Type 이 Max 가 아니면 실행 중. 다른 행동(공격 등)을 막을 때 확인용
	// BlueprintPure: 실행 핀 없는 값 반환 노드
	UFUNCTION(BlueprintPure, Category = "Parkour")
	bool IsExecuting() const { return Type != EParkourType::Max; }

	// 현재 실행 중인 파쿠르 종류. 애님 블루프린트 등에서 분기할 때 쓰기 위함
	UFUNCTION(BlueprintPure, Category = "Parkour")
	EParkourType GetType() const { return Type; }

	// 파쿠르 시작 이벤트. 캐릭터가 여기에 함수를 연결해 상태를 바꿈
	// BlueprintAssignable: 블루프린트에서도 이벤트 바인딩 가능
	UPROPERTY(BlueprintAssignable, Category = "Parkour")
	FParkourSignature OnParkourStarted;

	// 파쿠르 종료 이벤트
	UPROPERTY(BlueprintAssignable, Category = "Parkour")
	FParkourSignature OnParkourEnded;

private:
	// 지정한 화살표 위치에서 라인트레이스를 쏘고 결과를 HitResults 에 저장. 모든 트레이스가 이 함수 하나를 공유하기 위함
	void LineTrace(EParkourArrowType InType);

	// 매 프레임 이전 결과를 지움. 지난 프레임 값이 남아 잘못 판정되는 걸 막기 위함
	void ResetObstacle();
	// 정면 트레이스 + 장애물 크기/거리/방향 계산 (블로그와 같은 이름)
	void CheckTrace_Center();
	// 머리 위 트레이스
	void CheckTrace_Ceil();
	// 발 근처 트레이스
	void CheckTrace_Floor();
	// 좌우 트레이스 (블로그처럼 한 함수에서 둘 다)
	void CheckTrace_LeftRight();
	// 아래 방향 착지 지점 트레이스
	void CheckTrace_Land();

	// 공통 조건: 평평한 면이고 정면을 보고 있는지 (블로그와 같은 이름)
	bool Check_Obstacle() const;
	// 벽 오르기 조건 (블로그와 같은 이름)
	bool Check_ClimbMode() const;
	// 난간 오르기 조건
	bool Check_LedgeMode() const;
	// 두 동작이 공통으로 쓰는 바닥/거리/높이 검사. 같은 코드를 두 번 쓰지 않기 위함
	bool Check_Common(const FParkourData& InData) const;

	// 벽 오르기 시작 (블로그와 같은 이름)
	void DoParkour_Climb();
	// 난간 오르기 시작
	void DoParkour_Ledge();
	// 두 동작이 공통으로 쓰는 시작 처리(위치 맞추기, 몽타주 재생 또는 임시 이동). 중복 제거용
	bool Begin_DoParkour(EParkourType InType, const FParkourData& InData);

	// 벽 오르기 종료 처리 (블로그와 같은 이름)
	void End_DoParkour_Climb();
	// 난간 오르기 종료 처리
	void End_DoParkour_Ledge();

	// 몽타주가 끝나거나 끊겼을 때 호출되는 보험용 함수. Notify 를 빼먹어도 상태가 꼬이지 않게 하기 위함
	void OnMontageEnded(UAnimMontage* InMontage, bool bInterrupted);

	// ---------- 몽타주가 없을 때 임시 이동 (애니메이션 준비 전 테스트용) ----------
	// 도착 위치(장애물 윗면)를 계산하고 이동을 시작
	void Begin_MoveWithoutMontage();
	// 매 프레임 위치를 보간해서 "위로 → 앞으로" 이동시킴
	void Tick_MoveWithoutMontage(float DeltaTime);

protected:
	// ---------- 데이터 (캐릭터 블루프린트 → Parkour 컴포넌트 → Details 에서 편집) ----------
	// 벽 오르기 설정값. DataTable 대신 변수로 둠
	UPROPERTY(EditAnywhere, Category = "Parkour|Data")
	FParkourData ClimbData;

	// 난간 오르기 설정값
	UPROPERTY(EditAnywhere, Category = "Parkour|Data")
	FParkourData LedgeData;

	// ---------- 트레이스 설정 ----------
	// 트레이스가 감지할 채널. Parkour 채널을 Block 하는 액터만 맞도록 해서 일반 벽/바닥을 무시하기 위함
	// TEnumAsByte: 옛 스타일 enum 을 UPROPERTY 로 쓰기 위한 래퍼. 번호는 프로젝트마다 다르니 에디터에서 확인
	UPROPERTY(EditAnywhere, Category = "Parkour|Trace")
	TEnumAsByte<ETraceTypeQuery> TraceChannel = ETraceTypeQuery::TraceTypeQuery3;

	// 트레이스 길이. 블로그 기본값 600
	UPROPERTY(EditAnywhere, Category = "Parkour|Trace")
	float TraceDistance = 600.0f;

	// 캐릭터 정면과 벽 정면의 각도 차이 허용치(도). 비스듬히 서 있을 때 어색하게 실행되지 않게 하기 위함
	UPROPERTY(EditAnywhere, Category = "Parkour|Trace")
	float AvailableFrontAngle = 15.0f;

	// 세 트레이스의 노멀을 "같다"고 볼 오차. 부동소수점 오차 때문에 완전히 같을 수 없어서 필요
	UPROPERTY(EditAnywhere, Category = "Parkour|Trace")
	float NormalTolerance = 0.05f;

	// 트레이스를 화면에 그릴지. 테스트할 때 ForOneFrame 으로 바꿔서 눈으로 확인하기 위함
	UPROPERTY(EditAnywhere, Category = "Parkour|Debug")
	TEnumAsByte<EDrawDebugTrace::Type> DebugType = EDrawDebugTrace::None;

	// ---------- 임시 이동 설정 ----------
	// 몽타주가 없을 때 올라가는 데 걸리는 시간(초). 앞 절반은 위로, 뒤 절반은 앞으로
	UPROPERTY(EditAnywhere, Category = "Parkour|NoMontage")
	float NoMontageDuration = 0.6f;

private:
	// 이 컴포넌트를 가진 캐릭터. 매번 GetOwner()+Cast 하지 않으려고 저장
	// UPROPERTY(): GC(가비지 컬렉션)가 이 참조를 추적하게 해서 댕글링 포인터를 막기 위함
	UPROPERTY()
	TObjectPtr<ACharacter> OwnerCharacter;

	// 화살표들. EParkourArrowType 순서대로 저장 → Arrows[(int32)EParkourArrowType::Ceil] 처럼 이름으로 접근하기 위함
	UPROPERTY()
	TArray<TObjectPtr<UArrowComponent>> Arrows;

	// 화살표별 트레이스 결과. enum 개수(Max)만큼의 고정 배열. 판정 함수들이 이 결과를 읽음
	FHitResult HitResults[(int32)EParkourArrowType::Max];

	// 현재 실행 중인 파쿠르 종류. Max = 실행 안 함
	EParkourType Type = EParkourType::Max;

	// 재생 중인 몽타주. 종료 델리게이트가 들어왔을 때 "우리가 튼 몽타주인지" 확인하기 위함
	UPROPERTY()
	TObjectPtr<UAnimMontage> PlayingMontage;

	// ---------- CheckTrace_Center 결과 (블로그와 같은 이름) ----------
	// 정면에서 감지한 장애물 액터. nullptr 이면 장애물 없음 → 나머지 트레이스를 건너뛰는 기준
	UPROPERTY()
	TObjectPtr<AActor> HitObstacle;

	FVector HitObstacleExtent = FVector::ZeroVector;   // 장애물 크기(가로/세로/높이). 블로그와 동일하게 보관 (확장/디버그용)
	float HitDistance = 0.0f;                          // 벽까지 거리. Min/MaxDistance 판정에 사용
	float ToFrontYaw = 0.0f;                           // 벽을 정면으로 바라보는 Yaw. 시작 시 캐릭터를 돌리는 데 사용
	float HitObstacleTop = 0.0f;                       // 발바닥 기준 장애물 꼭대기 높이 (추가). Min/MaxHeight 판정에 사용
	float HitObstacleTopZ = 0.0f;                      // 장애물 꼭대기의 월드 Z. 임시 이동의 도착 높이 계산에 사용

	// ---------- 임시 이동 상태 ----------
	bool bMoveWithoutMontage = false;                  // 임시 이동 중인지. Tick 에서 판정 대신 이동을 처리하기 위함
	FVector MoveStart = FVector::ZeroVector;           // 출발 위치 (벽 앞)
	FVector MoveTarget = FVector::ZeroVector;          // 도착 위치 (장애물 윗면)
	float MoveElapsed = 0.0f;                          // 이동 시작 후 경과 시간. 진행도(0~1) 계산용
};