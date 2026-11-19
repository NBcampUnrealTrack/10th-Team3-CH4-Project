#include "Level/SOClimbPipe.h"

#include "Components/ArrowComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

const FName ASOClimbPipe::PipeTag(TEXT("Pipe"));

namespace SOClimbPipeShape
{
	// 엔진 기본 도형은 100cm 크기, 피벗이 가운데
	constexpr float BasicShapeSize = 100.f;
	constexpr float BracketThickness = 6.f;
	constexpr float BracketCollar = 3.f; // 배관 둘레보다 이만큼 두껍게 감싼다
}

ASOClimbPipe::ASOClimbPipe()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = false;
	SetCanBeDamaged(false);
	Tags.AddUnique(PipeTag);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> MetalMaterial(TEXT("/Game/Stick_On/Materials/City/MI_SO_LP_Metal.MI_SO_LP_Metal"));
	if (MetalMaterial.Succeeded())
	{
		PipeMaterial = MetalMaterial.Object;
		BracketMaterial = MetalMaterial.Object;
	}

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Root->SetMobility(EComponentMobility::Static);

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Root);
	Body->SetMobility(EComponentMobility::Static);
	if (CylinderMesh.Succeeded())
	{
		Body->SetStaticMesh(CylinderMesh.Object);
	}
	// 잡기·등반 판정이 Visibility 선으로 배관을 찾는다
	Body->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Body->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Body->SetCanEverAffectNavigation(false);

	Brackets = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Brackets"));
	Brackets->SetupAttachment(Root);
	Brackets->SetMobility(EComponentMobility::Static);
	if (CubeMesh.Succeeded())
	{
		Brackets->SetStaticMesh(CubeMesh.Object);
	}
	Brackets->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Brackets->SetCanEverAffectNavigation(false);

#if WITH_EDITORONLY_DATA
	FacingArrow = CreateEditorOnlyDefaultSubobject<UArrowComponent>(TEXT("FacingArrow"));
	if (FacingArrow)
	{
		FacingArrow->SetupAttachment(Root);
		FacingArrow->SetRelativeLocation(FVector(0.f, 0.f, 100.f));
		FacingArrow->ArrowSize = 1.f;
		FacingArrow->SetHiddenInGame(true);
	}
#endif
}

void ASOClimbPipe::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	using namespace SOClimbPipeShape;

	// 레벨에 놓은 뒤 태그를 지워도 등반이 되도록 다시 단다
	Tags.AddUnique(PipeTag);

	const float Diameter = Radius * 2.f;
	Body->SetRelativeLocation(FVector(0.f, 0.f, Height * 0.5f));
	Body->SetRelativeScale3D(FVector(Diameter, Diameter, Height) / BasicShapeSize);
	Body->SetMaterial(0, PipeMaterial);

	// 받침대: 배관을 감싼 띠에서 벽(-X)까지 뻗는 납작한 판
	Brackets->ClearInstances();
	Brackets->SetMaterial(0, BracketMaterial);
	if (BracketSpacing <= 0.f)
	{
		return;
	}

	const float Front = Radius + BracketCollar;
	const float Back = Radius + WallGap;
	const FVector BracketScale(Front + Back, Diameter + BracketCollar * 2.f, BracketThickness);
	const float CenterX = (Front - Back) * 0.5f;

	// 아래·위 끝에서 조금 안쪽부터 같은 간격으로
	const float Margin = FMath::Min(40.f, Height * 0.25f);
	const float Span = Height - Margin * 2.f;
	const int32 Count = FMath::Max(2, FMath::FloorToInt(Span / BracketSpacing) + 1);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float Z = Margin + Span * Index / (Count - 1);
		Brackets->AddInstance(FTransform(FRotator::ZeroRotator, FVector(CenterX, 0.f, Z), BracketScale / BasicShapeSize));
	}
}
