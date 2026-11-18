// 바닥에 놓인(Free) 판자를 캐릭터가 밟고 지나갈 때 판자가 튕겨 날아가지 않는지 확인하는 자동화 테스트.
// 실행 (에디터를 닫고):
//   UnrealEditor-Cmd.exe CH4.uproject -ExecCmds="Automation RunTests CH4.Plank.StepOn;Quit"
//     -unattended -nullrhi -nosplash -nop4 -testexit="Automation Test Queue Empty"
// 빈 게임 월드에 바닥, BP_Plank, BP_SOPlayerCharacter(컨트롤러 없이 입력만)를 두고 직접 틱한다.
// 걷기/달리기, 60fps/30fps 조합으로 돌리고 판자의 최고 속도·상승·회전을 기록한다.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/WorldSettings.h"

namespace SOPlankStepOn
{
	struct FOptions
	{
		float SpeedScale = 1.0f;
		float Step = 1.0f / 60.0f;
		bool bPhysicsInteraction = true;
		// 원인 비교용: 0이면 그 힘을 끈다 (음수면 캐릭터 기본값 유지)
		float PushScale = -1.0f;
		float StandingDownScale = -1.0f;
		float TouchScale = -1.0f;
		float PlankMassKg = -1.0f;
	};

	struct FResult
	{
		bool bValid = false;
		bool bPhysicsBody = false;
		double PlankMass = 0.0;
		double MaxSpeed = 0.0;
		double MaxRise = 0.0;
		double MaxAngular = 0.0;
		double Moved = 0.0;
		double CharacterTravel = 0.0;
	};

	void StepWorld(UWorld* World, float DeltaSeconds)
	{
		// 같은 프레임 번호로는 틱 함수가 다시 돌지 않으므로 엔진 루프처럼 올려 준다
		++GFrameCounter;
		World->Tick(LEVELTICK_All, DeltaSeconds);
	}

	FResult Run(const FVector& CharacterStart, const FVector& WalkDirection, float WalkSeconds, const FOptions& Options)
	{
		FResult Result;

		UClass* PlankClass = LoadClass<AActor>(nullptr, TEXT("/Game/BuildMaterial/BP_Plank.BP_Plank_C"));
		UClass* CharacterClass = LoadClass<ACharacter>(nullptr,
			TEXT("/Game/Stick_On/Blueprints/Character/BP_SOPlayerCharacter.BP_SOPlayerCharacter_C"));
		UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
		if (!PlankClass || !CharacterClass || !Cube)
		{
			return Result;
		}

		// CreateWorld 기본값은 물리 시뮬레이션이 꺼져 있다
		const UWorld::InitializationValues IVS = UWorld::InitializationValues()
			.CreatePhysicsScene(true).ShouldSimulatePhysics(true).EnableTraceCollision(true);
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("PlankStepOnTest"), nullptr, true,
			ERHIFeatureLevel::Num, &IVS);
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		// 바닥: 큐브(100cm)를 넓게 펴서 윗면이 Z=0
		AStaticMeshActor* Floor = World->SpawnActor<AStaticMeshActor>(FVector(0.0, 0.0, -50.0), FRotator::ZeroRotator, Params);
		UStaticMeshComponent* FloorMesh = Floor->GetStaticMeshComponent();
		FloorMesh->SetMobility(EComponentMobility::Movable);
		FloorMesh->SetStaticMesh(Cube);
		FloorMesh->SetCollisionProfileName(TEXT("BlockAll"));
		Floor->SetActorScale3D(FVector(40.0, 40.0, 1.0));

		AActor* Plank = World->SpawnActor<AActor>(PlankClass, FVector(0.0, 0.0, 4.0), FRotator::ZeroRotator, Params);
		ACharacter* Character = World->SpawnActor<ACharacter>(CharacterClass, CharacterStart, WalkDirection.Rotation(), Params);
		if (!Plank || !Character)
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
			return Result;
		}
		// 바닥은 BeginPlay 전에 메시를 바꿨으므로 BeginPlay가 아직이면 직접 돌린다
		for (AActor* Actor : { (AActor*)Floor, Plank, (AActor*)Character })
		{
			if (!Actor->HasActorBegunPlay())
			{
				Actor->DispatchBeginPlay();
			}
		}
		UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		// 컨트롤러 없이 입력만으로 걷게 하고, 보통 빙의할 때 정해지는 기본 이동 모드를 직접 넣는다
		Movement->bRunPhysicsWithNoController = true;
		Movement->SetDefaultMovementMode();
		Movement->MaxWalkSpeed *= Options.SpeedScale;
		Movement->bEnablePhysicsInteraction = Options.bPhysicsInteraction;
		if (Options.PushScale >= 0.0f)
		{
			Movement->PushForceFactor *= Options.PushScale;
			Movement->InitialPushForceFactor *= Options.PushScale;
		}
		if (Options.StandingDownScale >= 0.0f)
		{
			Movement->StandingDownwardForceScale *= Options.StandingDownScale;
		}
		if (Options.TouchScale >= 0.0f)
		{
			Movement->TouchForceFactor *= Options.TouchScale;
			Movement->RepulsionForce *= Options.TouchScale;
		}

		UPrimitiveComponent* PlankBody = Cast<UPrimitiveComponent>(Plank->GetRootComponent());
		// 이 빈 월드에서는 판자 물리 바디가 만들어지지 않을 때가 있어 직접 만든다 (실제 맵에서는 자동으로 만들어짐)
		if (PlankBody && !PlankBody->IsPhysicsStateCreated())
		{
			PlankBody->GetBodySetup();
			PlankBody->RecreatePhysicsState();
			PlankBody->SetSimulatePhysics(true);
		}
		Result.bPhysicsBody = PlankBody && PlankBody->IsPhysicsStateCreated() && PlankBody->IsSimulatingPhysics();
		if (PlankBody)
		{
			Result.PlankMass = PlankBody->GetMass();
			if (Options.PlankMassKg > 0.0f)
			{
				PlankBody->SetMassOverrideInKg(NAME_None, Options.PlankMassKg, true);
			}
		}

		// 판자와 캐릭터가 바닥에 자리 잡을 때까지 1초
		const int32 SettleFrames = FMath::RoundToInt(1.0f / Options.Step);
		for (int32 Frame = 0; Frame < SettleFrames; ++Frame)
		{
			StepWorld(World, Options.Step);
		}

		const FVector PlankStart = Plank->GetActorLocation();
		const FVector CharacterBegin = Character->GetActorLocation();
		const int32 WalkFrames = FMath::RoundToInt(WalkSeconds / Options.Step);
		for (int32 Frame = 0; Frame < WalkFrames + SettleFrames; ++Frame)
		{
			if (Frame < WalkFrames)
			{
				Character->AddMovementInput(WalkDirection, 1.0f, true);
			}
			StepWorld(World, Options.Step);

			if (PlankBody)
			{
				Result.MaxSpeed = FMath::Max(Result.MaxSpeed, PlankBody->GetPhysicsLinearVelocity().Size());
				Result.MaxAngular = FMath::Max(Result.MaxAngular, PlankBody->GetPhysicsAngularVelocityInRadians().Size());
			}
			Result.MaxRise = FMath::Max(Result.MaxRise, Plank->GetActorLocation().Z - PlankStart.Z);
		}
		Result.Moved = FVector::Dist(Plank->GetActorLocation(), PlankStart);
		Result.CharacterTravel = FVector::Dist2D(Character->GetActorLocation(), CharacterBegin);
		Result.bValid = true;

		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSOPlankStepOnTest, "CH4.Plank.StepOn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSOPlankStepOnTest::RunTest(const FString& Parameters)
{
	struct FCase
	{
		const TCHAR* Name;
		FVector Start;
		FVector Direction;
	};
	// 판자는 X축이 길이(240cm), Y축이 폭(30cm)
	const FCase Cases[] = {
		{ TEXT("폭 방향으로 가로질러 밟기"), FVector(0.0, -250.0, 100.0), FVector(0.0, 1.0, 0.0) },
		{ TEXT("끝에서 길이 방향으로 올라타기"), FVector(-350.0, 0.0, 100.0), FVector(1.0, 0.0, 0.0) },
		{ TEXT("끝 부분을 비스듬히 밟기"), FVector(-250.0, -200.0, 100.0), FVector(1.0, 1.0, 0.0).GetSafeNormal() },
		{ TEXT("끝 모서리만 밟고 지나가기"), FVector(105.0, -250.0, 100.0), FVector(0.0, 1.0, 0.0) },
		{ TEXT("위에서 떨어져 착지"), FVector(60.0, 0.0, 250.0), FVector(1.0, 0.0, 0.0) },
	};

	struct FVariant
	{
		const TCHAR* Name;
		SOPlankStepOn::FOptions Options;
		bool bCheck;
	};
	const FVariant Variants[] = {
		{ TEXT("걷기 60fps"), { 1.0f, 1.0f / 60.0f, true }, true },
		{ TEXT("달리기 60fps"), { 1.7f, 1.0f / 60.0f, true }, true },
		{ TEXT("걷기 30fps"), { 1.0f, 1.0f / 30.0f, true }, true },
		{ TEXT("달리기 30fps"), { 1.7f, 1.0f / 30.0f, true }, true },
		{ TEXT("걷기 20fps"), { 1.0f, 1.0f / 20.0f, true }, true },
		// 원인 비교용: 캐릭터가 물체를 미는 힘(CMC 물리 상호작용)을 끈 경우. 판정하지 않고 기록만
		{ TEXT("참고-서 있을 때 누르는 힘만 끔 30fps"), { 1.0f, 1.0f / 30.0f, true, -1.0f, 0.0f, -1.0f }, false },
	};

	for (const FVariant& Variant : Variants)
	{
		for (const FCase& Case : Cases)
		{
			const SOPlankStepOn::FResult R = SOPlankStepOn::Run(Case.Start, Case.Direction, 3.0f, Variant.Options);
			const FString Label = FString::Printf(TEXT("[%s] %s"), Variant.Name, Case.Name);
			if (!TestTrue(Label + TEXT(": 테스트 월드 준비"), R.bValid) || !TestTrue(Label + TEXT(": 판자 물리 바디"), R.bPhysicsBody))
			{
				continue;
			}
			AddInfo(FString::Printf(TEXT("%s: 질량 %.1fkg, 판자 최고 속도 %.0f cm/s, 최고 상승 %.1f cm, 최고 회전 %.1f rad/s, 이동 %.0f cm (캐릭터 이동 %.0f cm)"),
				*Label, R.PlankMass, R.MaxSpeed, R.MaxRise, R.MaxAngular, R.Moved, R.CharacterTravel));
			if (!Variant.bCheck)
			{
				continue;
			}
			TestTrue(Label + TEXT(": 캐릭터가 실제로 걸어감"), R.CharacterTravel > 200.0);
			TestTrue(FString::Printf(TEXT("%s: 판자가 튀어 오르지 않음 (상승 %.1f cm)"), *Label, R.MaxRise), R.MaxRise < 5.0);
			TestTrue(FString::Printf(TEXT("%s: 판자가 날아가지 않음 (속도 %.0f cm/s)"), *Label, R.MaxSpeed), R.MaxSpeed < 200.0);
			TestTrue(FString::Printf(TEXT("%s: 판자가 마구 돌지 않음 (회전 %.1f rad/s)"), *Label, R.MaxAngular), R.MaxAngular < 10.0);
		}
	}
	return true;
}

#endif
