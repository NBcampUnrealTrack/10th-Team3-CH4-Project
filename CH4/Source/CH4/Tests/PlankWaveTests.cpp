// 파도가 판자에 닿았을 때 본드 접합만 풀리고 못 접합은 남는지, 연쇄 붕괴와 날림이 맞게 되는지 확인하는 자동화 테스트.
// 실행 (에디터를 닫고):
//   UnrealEditor-Cmd.exe CH4.uproject -ExecCmds="Automation RunTests CH4.Plank.Wave;Quit"
//     -unattended -nullrhi -nosplash -nop4 -testexit="Automation Test Queue Empty"
// 빈 게임 월드에 벽(정적)과 BP_Plank 여러 개를 두고, 본드건·네일건과 같은 함수(TryCommitFoamJoint)로 고정한 뒤
// ASOMaterial::ApplyWaveHit 를 직접 부른다. (들고 있던 판자를 놓치는 경우는 캐릭터·손 구성이 필요해 여기서 다루지 않는다)

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "SOMaterial/SOMaterial.h"
#include "Tests/SOTestWorld.h"

namespace SOPlankWave
{
	void StepWorld(UWorld* World, float DeltaSeconds)
	{
		SOTestWorld::Step(World, DeltaSeconds);
	}

	// 정적(Static) 큐브. 정적 메시는 실행 중 메시를 못 바꾸므로 잠깐 Movable 로 넣고 되돌린다
	UStaticMeshComponent* SpawnStaticBox(UWorld* World, UStaticMesh* Cube, const FTransform& Transform)
	{
		AStaticMeshActor* Actor = World->SpawnActorDeferred<AStaticMeshActor>(AStaticMeshActor::StaticClass(), Transform);
		UStaticMeshComponent* Mesh = Actor->GetStaticMeshComponent();
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetStaticMesh(Cube);
		Mesh->SetMobility(EComponentMobility::Static);
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));
		Actor->FinishSpawning(Transform);
		return Mesh;
	}

	ASOMaterial* SpawnPlank(UWorld* World, UClass* PlankClass, const FVector& Location)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASOMaterial* Plank = World->SpawnActor<ASOMaterial>(PlankClass, Location, FRotator::ZeroRotator, Params);
		if (!Plank)
		{
			return nullptr;
		}
		if (!Plank->HasActorBegunPlay())
		{
			Plank->DispatchBeginPlay();
		}
		UStaticMeshComponent* Body = Plank->GetMeshComponent();
		// 빈 월드에서는 물리 바디가 안 만들어질 때가 있어 직접 만든다 (실제 맵에서는 자동)
		if (Body && !Body->IsPhysicsStateCreated())
		{
			Body->GetBodySetup();
			Body->RecreatePhysicsState();
		}
		return Plank;
	}

	bool Fix(ASOMaterial* Plank, UPrimitiveComponent* Surface, ESOJointMethod Method, double EndSign)
	{
		const UStaticMeshComponent* Body = Plank->GetMeshComponent();
		const FVector Point = Body->Bounds.Origin + FVector(EndSign * Body->Bounds.BoxExtent.X * 0.9, 0.0, 0.0);
		return Plank->TryCommitFoamJoint(Surface, Point, FVector(-EndSign, 0.0, 0.0),
			Method == ESOJointMethod::Nail ? FName(TEXT("Nail")) : FName(TEXT("Bond")), 60.f, Method == ESOJointMethod::Nail,
			[]() { return true; }, Method);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSOPlankWaveTest, "CH4.Plank.Wave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSOPlankWaveTest::RunTest(const FString& Parameters)
{
	using namespace SOPlankWave;

	UClass* PlankClass = LoadClass<ASOMaterial>(nullptr, TEXT("/Game/BuildMaterial/BP_Plank.BP_Plank_C"));
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!TestNotNull(TEXT("BP_Plank"), PlankClass) || !TestNotNull(TEXT("큐브 메시"), Cube))
	{
		return false;
	}

	UWorld* World = SOTestWorld::Create(TEXT("PlankWaveTest"));

	// 벽: 정적(Static)이어야 접합 대상이 된다. 등록 전에 메시를 넣으려고 지연 스폰
	UPrimitiveComponent* WallBody = SpawnStaticBox(World, Cube,
		FTransform(FRotator::ZeroRotator, FVector(400.0, 0.0, 300.0), FVector(1.0, 60.0, 8.0)));

	// 판자들 (Y로 떨어뜨려 서로 닿지 않게). 마루 높이 200: 아래쪽 판자(Z=100)는 맞고 위쪽(Z=500)은 안 맞는다
	ASOMaterial* BondOnly = SpawnPlank(World, PlankClass, FVector(0.0, -1200.0, 100.0));
	ASOMaterial* BondAndNail = SpawnPlank(World, PlankClass, FVector(0.0, -800.0, 100.0));
	ASOMaterial* NailOnly = SpawnPlank(World, PlankClass, FVector(0.0, -400.0, 100.0));
	ASOMaterial* AboveCrest = SpawnPlank(World, PlankClass, FVector(0.0, 0.0, 500.0));
	ASOMaterial* ChainBase = SpawnPlank(World, PlankClass, FVector(0.0, 400.0, 100.0));
	ASOMaterial* ChainTop = SpawnPlank(World, PlankClass, FVector(0.0, 800.0, 500.0));
	if (!BondOnly || !BondAndNail || !NailOnly || !AboveCrest || !ChainBase || !ChainTop)
	{
		AddError(TEXT("판자 스폰 실패"));
		SOTestWorld::Destroy(World);
		return false;
	}

	StepWorld(World, 1.f / 60.f);

	TestTrue(TEXT("고정: 본드만"), Fix(BondOnly, WallBody, ESOJointMethod::Bond, 1.0));
	TestTrue(TEXT("고정: 본드+못 (본드)"), Fix(BondAndNail, WallBody, ESOJointMethod::Bond, 1.0));
	TestTrue(TEXT("고정: 본드+못 (못)"), Fix(BondAndNail, WallBody, ESOJointMethod::Nail, -1.0));
	TestTrue(TEXT("고정: 못만"), Fix(NailOnly, WallBody, ESOJointMethod::Nail, 1.0));
	TestTrue(TEXT("고정: 마루 위 판자 (본드)"), Fix(AboveCrest, WallBody, ESOJointMethod::Bond, 1.0));
	TestTrue(TEXT("고정: 연쇄 받침 (본드)"), Fix(ChainBase, WallBody, ESOJointMethod::Bond, 1.0));
	TestTrue(TEXT("고정: 연쇄 위 판자 → 받침 판자에 못"), Fix(ChainTop, ChainBase->GetMeshComponent(), ESOJointMethod::Nail, -1.0));

	TestTrue(TEXT("본드+못 판자는 Joined"), BondAndNail->GetState() == EMaterialState::Joined);

	// 파도: +X 방향, 마루 Z=200, 영역 제한 없음
	ASOMaterial::ApplyWaveHit(World, nullptr, FVector::ForwardVector, 200.f);

	// 처리 직후 상태
	TestEqual(TEXT("본드만 → 접합 0개"), BondOnly->GetJointCount(), 0);
	TestTrue(TEXT("본드만 → Free"), BondOnly->GetState() == EMaterialState::Free);
	TestTrue(TEXT("본드만 → 물리 켜짐"), BondOnly->GetMeshComponent()->IsSimulatingPhysics());

	TestEqual(TEXT("본드+못 → 못 1개 남음"), BondAndNail->GetJointCount(), 1);
	TestTrue(TEXT("본드+못 → 남은 접합은 못"), BondAndNail->GetJointCount() == 1 && BondAndNail->GetJoints()[0].Method == ESOJointMethod::Nail);
	TestTrue(TEXT("본드+못 → Cantilever"), BondAndNail->GetState() == EMaterialState::Cantilever);
	TestFalse(TEXT("본드+못 → 물리 꺼진 채 고정"), BondAndNail->GetMeshComponent()->IsSimulatingPhysics());

	TestEqual(TEXT("못만 → 그대로 1개"), NailOnly->GetJointCount(), 1);
	TestTrue(TEXT("못만 → Cantilever"), NailOnly->GetState() == EMaterialState::Cantilever);

	TestEqual(TEXT("마루 위 → 본드 그대로"), AboveCrest->GetJointCount(), 1);
	TestTrue(TEXT("마루 위 → Cantilever"), AboveCrest->GetState() == EMaterialState::Cantilever);

	TestTrue(TEXT("연쇄 받침 → Free"), ChainBase->GetState() == EMaterialState::Free);
	TestTrue(TEXT("연쇄 위 판자 → 받침이 풀려 같이 떨어짐 (Free)"), ChainTop->GetState() == EMaterialState::Free);

	// 몇 프레임 뒤: 맞은 판자는 파도 방향으로 날아가고, 마루 위에서 연쇄로 떨어진 판자는 날리지 않는다
	for (int32 Frame = 0; Frame < 3; ++Frame)
	{
		StepWorld(World, 1.f / 60.f);
	}
	const FVector BondVel = BondOnly->GetMeshComponent()->GetPhysicsLinearVelocity();
	const FVector ChainTopVel = ChainTop->GetMeshComponent()->GetPhysicsLinearVelocity();
	AddInfo(FString::Printf(TEXT("본드만 판자 속도 (%.0f, %.0f, %.0f), 연쇄 위 판자 속도 (%.0f, %.0f, %.0f)"),
		BondVel.X, BondVel.Y, BondVel.Z, ChainTopVel.X, ChainTopVel.Y, ChainTopVel.Z));
	TestTrue(TEXT("본드만 → 파도 방향(+X)으로 날아감"), BondVel.X > 250.0);
	TestTrue(TEXT("연쇄 위 판자 → 파도에 맞지 않았으니 수평으로 날리지 않음"), FMath::Abs(ChainTopVel.X) < 50.0);

	SOTestWorld::Destroy(World);
	return true;
}

// 판자 N개가 한꺼번에 풀릴 때 파도 처리와 직후 프레임 비용 (판정 없이 기록만)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSOPlankWaveCostTest, "CH4.Plank.WaveCost",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSOPlankWaveCostTest::RunTest(const FString& Parameters)
{
	using namespace SOPlankWave;

	UClass* PlankClass = LoadClass<ASOMaterial>(nullptr, TEXT("/Game/BuildMaterial/BP_Plank.BP_Plank_C"));
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!PlankClass || !Cube)
	{
		return false;
	}

	for (const int32 Count : { 20, 50, 100 })
	{
		UWorld* World = SOTestWorld::Create(TEXT("PlankWaveCostTest"));

		// 바닥과 벽 (판자가 떨어져 쌓이는 상황까지 포함)
		SpawnStaticBox(World, Cube, FTransform(FRotator::ZeroRotator, FVector(0.0, 0.0, -50.0), FVector(80.0, 80.0, 1.0)));
		UStaticMeshComponent* Wall = SpawnStaticBox(World, Cube,
			FTransform(FRotator::ZeroRotator, FVector(400.0, 0.0, 300.0), FVector(1.0, 80.0, 8.0)));

		// 판자를 벽 앞에 층층이 쌓아 본드로 고정 (10개씩 한 층)
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FVector Location(0.0, -3500.0 + (Index % 10) * 700.0, 60.0 + (Index / 10) * 40.0);
			if (ASOMaterial* Plank = SpawnPlank(World, PlankClass, Location))
			{
				Fix(Plank, Wall, ESOJointMethod::Bond, 1.0);
			}
		}
		StepWorld(World, 1.f / 60.f);

		const double Start = FPlatformTime::Seconds();
		ASOMaterial::ApplyWaveHit(World, nullptr, FVector::ForwardVector, 10000.f);
		const double ApplyMs = (FPlatformTime::Seconds() - Start) * 1000.0;

		// 직후 30프레임 (판자들이 날아가 바닥에 부딪히는 구간)
		double MaxFrameMs = 0.0;
		double TotalFrameMs = 0.0;
		for (int32 Frame = 0; Frame < 30; ++Frame)
		{
			const double FrameStart = FPlatformTime::Seconds();
			StepWorld(World, 1.f / 60.f);
			const double FrameMs = (FPlatformTime::Seconds() - FrameStart) * 1000.0;
			MaxFrameMs = FMath::Max(MaxFrameMs, FrameMs);
			TotalFrameMs += FrameMs;
		}
		AddInfo(FString::Printf(TEXT("판자 %d개: 파도 처리 %.2f ms, 직후 30프레임 월드 틱 평균 %.2f ms / 최대 %.2f ms"),
			Count, ApplyMs, TotalFrameMs / 30.0, MaxFrameMs));

		SOTestWorld::Destroy(World);
	}
	return true;
}

#endif
