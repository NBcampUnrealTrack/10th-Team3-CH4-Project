// 판자 자동화 테스트용 빈 게임 월드 (물리 시뮬레이션 켬).
// 엔진 FTestWorldWrapper::DestroyTestWorld 처럼 루트에서 빼고 GC 까지 해야, 월드를 여러 번 만들 때
// 정리 안 된 월드가 쌓여 GC 중 Water 서브시스템 등에서 크래시가 나지 않는다.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "UObject/UObjectGlobals.h"

namespace SOTestWorld
{
	inline UWorld* Create(const TCHAR* Name)
	{
		// CreateWorld 기본값은 물리 시뮬레이션이 꺼져 있다
		const UWorld::InitializationValues IVS = UWorld::InitializationValues()
			.CreatePhysicsScene(true).ShouldSimulatePhysics(true).EnableTraceCollision(true);
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, Name, nullptr, true, ERHIFeatureLevel::Num, &IVS);
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->GetWorldSettings()->NotifyBeginPlay();
		return World;
	}

	inline void Step(UWorld* World, float DeltaSeconds)
	{
		// 같은 프레임 번호로는 틱 함수가 다시 돌지 않으므로 엔진 루프처럼 올려 준다
		++GFrameCounter;
		World->Tick(LEVELTICK_All, DeltaSeconds);
	}

	inline void Destroy(UWorld* World)
	{
		if (!World)
		{
			return;
		}
		// 시작한 월드는 EndPlay 를 거쳐야 서브시스템(Water 등)이 정리된다. 빠뜨리면 GC 중에 크래시
		if (World->HasBegunPlay())
		{
			World->BeginTearingDown();
			World->EndPlay(EEndPlayReason::Quit);
		}
		World->RemoveFromRoot();
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}
}

#endif
