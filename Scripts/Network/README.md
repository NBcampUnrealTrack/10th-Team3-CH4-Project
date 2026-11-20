# 2인 네트워크 테스트 — P0-01 / P0-02·03 Mock

게임 규칙과 분리된 리슨 서버 연결 시험이다. 기본 맵/입력/온라인 설정을 변경하지 않는다. 시험 맵만 `ANetworkTestGameMode`를 사용한다.

## 포함 범위

- 최대 2명: PreLogin 검사 + 실제 Login 생성 직전 재검사. 아직 PostLogin 전인 Controller도 인원에 포함.
- 시험용 GameState·Character(CMC)·Controller·HUD, 엔진 기본 PlayerState.
- 소유 클라이언트 및 호스트 로그에 참가자 ID, PlayerState↔Pawn 연결과 로컬 Controller 소유 관계 표시.
- 두 PlayerStart와 바닥/조명이 있는 `/Game/Project/Tests/Network/L_NetworkTest`.

이 네트워크 테스트의 `Players=2 Pawns=2 OwnerChain=1`은 연결 관측 결과다. 게임 시작 준비 완료를 뜻하지 않는다. 시작 본드·스태미나·등반·공동 운반·승패·재접속 정책은 포함하지 않는다. Character의 직접 키 입력은 시험용이며 실제 캐릭터 입력 설계를 대체하지 않는다.

## 초기화 준비 시험 (P0-02의 독립 검증 부분)

`NetworkTestGameState`의 RoundId·초기화 세대·Ready 수·시작 횟수·서버 시작 시각을 복제한다. 소유 Controller가 두 PlayerState/Pawn 연결과 자기 소유 관계를 확인한 뒤 `ServerConfirmInitialData`를 한 번 전송한다. 서버는 요청자의 현재 소유 Pawn과 초기화 세대를 재검사한다. 플레이어 ID는 클라이언트에서 받지 않는다.

테스트 맵에서는 두 참가자의 기술적 준비가 확인되면 **Mock 시작**으로 자동 전환한다. 이는 실제 게임의 자동 시작/준비 버튼 정책을 정한 것이 아니다. 테스트 캐릭터의 CMC 이동·점프·회전은 그 전까지 잠긴다. 한 명만 실행하면 계속 대기한다. HUD의 `MOCK readiness`가 `Started`, `Starts=1`이 되면 조작할 수 있다.

준비 전 입장/퇴장은 초기화 세대를 바꾸고 모든 기존 확인을 무효화한다. 중복 확인은 추가 시작을 만들지 않는다. Mock 시작 후에는 동일 맵에서 새 참가자를 받지 않으므로 다시 시험하려면 PIE/프로세스를 재시작한다. 실제 재접속·호스트 이탈 정책은 미구현이다.

```powershell
./Scripts/Network/Test-NetworkConnection.ps1 -Readiness
```

위 명령은 참가자 지연, 호스트 지연, 준비 전 퇴장 후 새 참가자 입장의 3개 시나리오를 실행한다. 두 소유자 각각 10회 준비 요청, 틀린 RoundId·이전 세대·null Pawn 거절, 준비 중 시작/이동 해제 0회, 최종 시작 1회 및 같은 snapshot 복제를 확인한다. 원격 퇴장은 실제 연결의 `disconnect` 명령으로 재현한다. 실제 재접속 신원 복원 시험은 아니다.

수동 시험용 프로세스 인자: `-NetworkTestReadyDelay=12`, `-NetworkTestHoldReady`, `-NetworkTestReadyBurst=10`, `-NetworkTestInvalidReady`, `-NetworkTestDisconnectBeforeReady`. 지연은 0~60초, 반복은 1~10회로 제한된다. 해당 옵션은 테스트 Controller에서만 읽으며 실게임 클래스에는 적용하지 않는다.

**미연동:** 실제 캐릭터/인벤토리 초기화, 시작 본드 1개 지급, 1층 외부 스폰, 준비 UI, 실제 라운드 재시작. Mock 시작 성공은 P0-02 전체 완료가 아니다. RoundId는 시험 월드마다 새로 만들며 이전 판 거절 시험은 다른 GUID를 주입한다. 실제 재도전 후 오래된 콜백 검증은 후속 통합 대상이다.

## 서버 권한 시험 (P0-03의 독립 검증 부분)

NetworkTestGameMode가 실행 중에 시험 큐브 3개를 생성한다. 저장된 맵/임포트 에셋은 바꾸지 않는다. 가까운 큐브는 (150, 0, 120), 먼 큐브는 (2000, 0, 120), 제거 시험용 큐브는 (150, 100, 120)이다. 위치와 상호작용 거리 350cm는 L_NetworkTest 전용 시험값이다.

콘솔에서 `NetworkTestActivate`를 입력하면 가까운 큐브 활성화를 요청한다. 테스트 준비 후 범위 안이면 서버에서 1회 활성화되고 양쪽 큐브 크기가 커진다. HUD와 로그에 Accepted/AlreadyActivated/OutOfRange 등의 결과가 표시된다. 큐브는 공유 Actor로 Owner를 지정하거나 교체하지 않는다. 소유 PlayerController의 구체 Server RPC를 통해 요청하고 서버가 현재 연결·Pawn·라운드·초기화 세대·준비 상태·대상 등록·거리를 검사한다.

```powershell
./Scripts/Network/Test-NetworkConnection.ps1 -Authority
```

- Host/Client/Race 3개 시나리오: 호스트 정상 요청, 원격 정상 요청, 양쪽 정상 요청 경합. 정상 요청자는 10번씩 전송하며 활성화는 합계 1회여야 한다.
- 각 소유자에게 준비 전/다른 RoundId/이전 세대/상대 Pawn 주장/null 대상/Pawn을 대상으로 지정/거리 밖 대상/제거된 대상 요청을 주입한다. 서버 로그에서 모든 거절·중복의 Before와 After가 같은지 확인한다.
- 서버가 Mock 시작 15초 뒤 제거용 큐브를 실제 Destroy한다. 각 클라이언트가 먼저 대상을 관측하고 제거 후 무효 참조로 요청했는지 확인한다. 네트워크 전송 중 객체가 소멸하는 모든 순서를 강제한 시험은 아니다.
- 각 요청자에게 Client RPC로 거절 이유를 알린다. 이 응답은 진단용이며 영속 상태는 Target의 RepNotify snapshot(대상 번호/활성화 횟수/서버가 정한 활성화 플레이어 ID)에 있다. 양쪽 snapshot과 서버가 결정한 요청자 ID를 비교한다.
- RequestIndex는 시험 로그 식별자일 뿐 인증이나 일반 거래의 중복 방지 키가 아니다. 반복 요청은 대상의 활성화 완료 상태로 막는다. 아이템 소비/지급 멱등성을 구현한 것은 아니다.

프로세스 옵션 `-NetworkTestAuthority -NetworkTestReadyDelay=3 -NetworkTestAuthorityWinner=Host|Client|Race`는 자동 시험에서만 사용한다. 일반 PIE에서는 자동 요청/자동 제거를 실행하지 않는다. -Readiness와 -Authority는 한 번에 하나만 사용한다.

**미연동:** 실제 잡기·운반·건설·인벤토리 규칙. 상대 Pawn 주장 거절은 소유 PC로 들어온 인자의 서버 검증이며, 비소유 Actor에서 RPC를 호출했을 때 엔진이 버리는 경로를 직접 검증한 것은 아니다. 실제 한 판 재시작·인터넷·지연/손실 시험도 별도다.
## 빌드 및 수동 실행

루트 PowerShell, 엔진 설치 위치에 맞게 경로 조정:

```powershell
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Build/BatchFiles/Build.bat' CH4Editor Win64 Development "-Project=$PWD/CH4/CH4.uproject" -WaitMutex -NoHotReloadFromIDE
```

에디터에서 `L_NetworkTest`를 열고 플레이 인원 2, Play As Listen Server, New Editor Window로 실행한다. WASD 이동, 마우스 좌우 회전, Space 점프. 각 창 HUD와 Output Log의 `NET_TEST Snapshot`에서 `Players=2 Pawns=2 OwnerChain=1` 및 같은 Roster/서로 다른 LocalId를 확인한다. 한 프로세스 PIE와 Run Under One Process를 끈 모드를 각각 확인한다.

서로 다른 터미널에서 별도 프로세스로 실행할 수도 있다:

```powershell
# 호스트
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe' "$PWD/CH4/CH4.uproject" '/Game/Project/Tests/Network/L_NetworkTest?listen' -game -port=7777 -log -windowed
# 참가자 (다른 터미널/PC, 다른 PC는 실제 호스트 LAN IP 사용)
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe' "$PWD/CH4/CH4.uproject" '127.0.0.1:7777' -game -log -windowed
```

세 번째 접속은 `NetworkTestServerFull`로 거절되어야 한다. 관전자 접속은 이 네트워크 테스트에서 지원하지 않는다. 실제 LAN 방화벽/인터넷 세션 공급자 동작은 로컬 접속 성공으로 보장되지 않는다.

## 자동 프로세스 시험

```powershell
./Scripts/Network/Test-NetworkConnection.ps1
# 필요 시 -EngineRoot 'D:/Epic/UE_5.8' -Port 17777 -TimeoutSeconds 90
```

숨김 NullRHI 프로세스에서 다음을 검사한다:

1. 호스트+참가자의 같은 참가 목록, 서로 다른 로컬 ID, 두 Pawn과 소유 관계.
2. 세 번째 참가자의 서버 거절과 클라이언트 오류 수신.
3. 프로세스 역할을 바꾸어 반복.
4. 남은 한 자리에 두 클라이언트를 함께 실행하여 정확히 한 명만 입장. 실제 도착 순서는 OS/엔진이 결정하며 두 PreLogin의 동시 실행을 강제하는 시험은 아니다.

빌드/맵이 있어야 실행 가능하다. 종료 시 runner가 생성한 프로세스만 정리한다. 결과와 개별 로그는 `CH4/Saved/Automation/NetworkConnection/<run>/`에 남고 Git에서 제외된다. 시간 초과나 엔진 assert/ensure도 실패다. 역할 교체는 한 PC의 별도 프로세스 기준이며 실제 두 PC/렌더링/키 입력/지연·손실 품질은 별도 수동 검증한다.

runner는 `-NetworkTestPeer=PeerA/PeerB/Overflow`로 시험 참가자를 지정한다. 소유 Controller가 엔진의 `SetName`/`ServerChangeName` 경로로 이름을 설정하고, 서버와 참가자가 같은 이름 및 소유 ID를 관측해야 통과한다. 초기화 확인은 별도의 구체 RPC `ServerConfirmInitialData`를 사용한다.

## 맵 생성 스크립트

맵은 저장소에 포함하므로 정상 사용 시 다시 생성할 필요가 없다. 없는 환경에서 생성하려면 먼저 Editor 빌드 후:

```powershell
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' "$PWD/CH4/CH4.uproject" -run=pythonscript "-script=$PWD/Scripts/Network/CreateNetworkTestMap.py" -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi
```

기존 맵은 덮어쓰지 않는다. PythonScriptPlugin은 이 명령 실행에만 활성화하며 `.uproject`에는 추가하지 않는다. 네트워크 테스트 클래스는 현재 CH4 Runtime 모듈에 들어 있으므로 shipping에서 코드 자체가 제외되는 구조는 아니다. 현재 Steam Development 패키지 시험을 위해 Tests/Network 폴더를 Always Cook 대상으로 지정했다. 실제 출시 전 해당 설정과 시험 코드의 배포 제외를 별도 처리해야 한다.

## Steam 테스트 메뉴

게임 중 Esc를 누르면 게임 메뉴가 열린다. 온라인 게임 전체는 일시 정지되지 않으며, 자신의 캐릭터 입력만 막는다. 메뉴에서 눌러 말하기/음성 감지를 전환하고 입력 감도(0~100%), 상대 음성 재생 볼륨(0~200%, 0은 음소거)을 조절한다. 감도는 마이크 증폭이 아니라 무음 감지·노이즈 게이트 임계값이며, 높을수록 작은 소리를 전달한다. 현재 설정은 해당 플레이 Controller의 수명 동안 유지하며 디스크 저장은 하지 않는다.

방 나가기는 음성 송신 중지와 talker/패킷 정리 후 Steam 세션 제거 완료를 기다려 메뉴로 복귀한다. 게임 종료와 창 X 버튼도 같은 정리 경로를 사용한다. 제거 실패 또는 15초 시간 초과 시 강제로 종료하지 않고 재시도 메시지를 표시한다. OS 작업 관리자에서 프로세스를 종료하는 경우에는 이 절차를 보장할 수 없다. 호스트가 나가면 참가자는 연결 실패 복구를 통해 메뉴로 돌아간다. 종료 중 새 음성 송신과 중복 종료 요청은 차단한다.

Steam 두 PC 확인 항목: 양방향 V키/음성 감지, 작은 목소리에서 감도 변화, 상대 음량 0/100/200%, 참가자 나가기→재입장, 호스트 나가기→참가자 메뉴 복귀, 게임 종료 버튼 및 X 버튼 종료. 이전 steamclient64 종료 크래시가 해결됐는지는 같은 환경에서 재검증해야 한다.

1. Steam 클라이언트에 로그인한다. 두 PC에서 서로 다른 계정과 동일한 게임 빌드를 사용한다.
2. `Content/Project/Tests/Network/L_NetworkMenu`를 열고 별도 게임 프로세스로 실행한다. PIE의 여러 창을 인터넷 Steam 검증으로 세지 않는다.
3. 호스트는 **방 만들기 (2인)**. 성공하면 `L_TestPlayer?listen`으로 이동한다.
4. 참가자는 **방 검색** 후 호스트 이름이 표시된 행의 **참가** 버튼을 누른다. 참가 결과의 접속 주소로 이동하며 별도 OpenLevel을 호출하지 않는다.
5. 기존 테스트의 두 플레이어 표시/준비/이동을 확인한다. 테스트 맵 콘솔에서 `NetworkTestLeaveSession`을 실행하면 세션을 종료하고 메뉴로 돌아간다. 호스트 실행 시 연결된 참가자도 영향을 받는다.
6. 메뉴에 기존 세션 오류가 표시되면 **세션 정리** 후 재시도한다. 검색/생성/참가 도중에는 버튼을 비활성화한다.

메뉴 구성:

- `WBP_NetworkTestMenu`: `UNetworkTestMenu` 파생 WBP. 화면과 버튼은 C++ WidgetTree에서 런타임 생성한다. Designer에 버튼 그래프를 생성한 방식이 아니다.
- `ANetworkTestMenuGameMode/PlayerController`: 메뉴 맵에만 지정. WBP 표시, 마우스/UI 입력 처리.
- `UNetworkTestSessionSubsystem`: 기존 `BP_NetworkTestGameInstance`에 자동으로 붙는 GameInstanceSubsystem. BlueprintCallable 함수와 OnChanged 디스패처 제공.
- 기존 AdvancedFriendsGameInstance 기반 BP는 그대로 유지한다. C++ 세션 처리는 플러그인 노드와 같은 OSS 인터페이스를 직접 사용한다. 플러그인 소스/노드 수정 없음.
- Steam lobby/presence true, LAN false, 정원 2. 공용 App ID 480 검색은 `STICK_ON_TEST=StickOn_NetworkTest_v1`로 서버측 검색 및 결과 검증을 수행한다. 이 표식은 인증 수단이 아니다.
- 기본 시작 맵은 기존 프로젝트 설정을 유지한다. 패키지 실행 시 `CH4.exe /Game/Project/Tests/Network/L_NetworkMenu`처럼 메뉴 경로를 지정한다. 메뉴/테스트 맵과 WBP는 테스트 폴더 Always Cook에 포함된다. 실제 cook/package 검증은 별도다.
- 진단은 `NET_TEST_SESSION` 로그를 사용한다. 초대 수락 자동 참가, 호스트 이전, 실게임 복구 정책은 이번 범위 밖이다.

로컬 회귀 runner는 `-nosteam` 및 `DefaultPlatformService=NULL`을 강제한다. 프로젝트의 Steam 설정과 별도로 기존 직접 IP 연결/준비/권한 계약을 검증하며, Steam 연결 성공을 증명하지 않는다.

### 팀원 캐릭터 테스트

`L_TestPlayer`는 현재 `BP_SOGameMode`를 상속한 `BP_NetworkMatchTestGameMode`를 사용한다. Pawn은 팀원의 `BP_SOPlayerCharacter`, Controller는 `NetworkTestPlayerController`, 상태는 실제 `SOGameState`와 `SOMatchPlayerState`다. PlayerStart 두 곳을 사용한다. 기존 `L_NetworkTest`는 독립 회귀 테스트용으로 유지한다.

```powershell
./Scripts/Network/Test-NetworkConnection.ps1 -PlayerCharacter
```

이 옵션은 URL의 GameMode override로 기존 MOCK GameMode를 선택하여 팀원 캐릭터의 접속·소유 관계·정원·입력 매핑 등록을 회귀 검증한다. 실제 화면에서 걷기·회전·점프를 양쪽에서 확인하는 시험은 별도로 진행한다. 달리기 속도, 스태미너, 등반과 매달리기의 네트워크 처리는 이번 연결 범위에 포함하지 않는다.

실제 경기 연결 재설정은 Editor 빌드 후 에디터를 종료하고 `SetupMatchNetworkTest.py`를 `-run=pythonscript`로 실행한다. 이전 `SetupPlayerNetworkTest.py`는 MOCK 설정으로 되돌리는 스크립트다.

### 실제 경기 준비 확인

`SOGameMode.bRequireClientReadiness`는 기본적으로 꺼져 있으며 통합 테스트 BP에서만 활성화한다. 준비 확인을 사용할 맵에는 이를 지원하는 PlayerController가 필요하다. 서버는 대기 중 Pawn을 먼저 생성하고 이동을 잠근다. 클라이언트가 참가자 전체의 Pawn/PlayerState 연결을 확인한 후 소유 Controller의 RPC로 자신의 준비를 알린다. 서버는 판 번호·준비 세대·소유 관계를 검증하고 필요한 인원이 모두 준비되면 기존 `StartMatch()`를 한 번 호출한다.

시작 아이템은 기존 `HandleMatchHasStarted()`의 `OnStartingItemsGiven` 알림을 유지한다. 준비 확인은 초기 아이템 지급을 기다리지 않는다. 이 테스트의 지급 로그는 지급 알림 횟수만 검증하며 인벤토리의 실제 수량 지급까지 증명하지 않는다. 자원 배치 실패 시 시작을 막는 기존 TODO도 그대로다.

```powershell
./Scripts/Network/Test-MatchReadiness.ps1
```

한 명일 때 대기, 호스트 교체, 잘못된 판/세대/Pawn 거절, 중복 준비 요청, 같은 시작 시각 수신, 이동 해제, 시작 전 이탈과 대체 참가자 접속을 별도 프로세스로 확인한다. 로그와 결과는 `Saved/Automation/MatchReadiness/`에 기록한다. Steam·환경 연출·실제 아이템 지급은 별도 통합 검증 대상이다.

`SetupNetworkTestMenu.py`는 에디터 종료 후 실행한다. 기존 GameInstance BP와 메뉴 맵 액터를 보존하고 메뉴 맵의 GameMode override만 설정한다. 다른 부모를 가진 기존 동명 WBP는 덮어쓰지 않는다.

## Steam VoIP 최소 시험

음성 공급자는 Steam으로 선택했다. EOS 로비/로그인/별도 토큰 서버는 추가하지 않는다. Advanced Sessions의 Advanced Voice Library 노드는 OSS 음성 인터페이스를 사용한다. 현재 테스트 PC의 C++ StartTalking/StopTalking도 같은 StartNetworkedVoice/StopNetworkedVoice 경로를 호출한다.

- DefaultEngine.ini: [OnlineSubsystem] bHasVoiceEnabled=true, [Voice] bEnabled=true.
- DefaultGame.ini: [/Script/Engine.GameSession] bRequiresPushToTalk=true.
- 같은 Steam 세션의 L_NetworkTest에서 기본은 V를 누르는 동안 송신하는 모드다. B를 누르면 해당 플레이어만 음성 감지 모드로 전환되고, 다시 B를 누르면 송신을 중단하고 V 키 모드로 돌아간다. HUD에 선택한 모드를 표시한다.
- 음성 감지 모드에서는 마이크 캡처를 유지하고 Windows UE Voice의 입력 음량 임계값으로 무음을 걸러낸다. 큰 주변 소리도 전송될 수 있다. 새 컨트롤러에서는 기본 V 키 모드로 시작한다.
- 두 PC 시험 시 B로 전환하고 V 없이 말하기, 잠시 조용히 있기, V를 눌렀다 놓은 뒤 다시 말하기, B로 돌아간 뒤 V를 누르지 않고 말하기를 양방향으로 확인한다.
- 수동 진단 명령: NetworkTestStartVoice / NetworkTestStopVoice / NetworkTestToggleVoiceMode. Stop 명령은 음성 감지 모드에서도 송신을 중단하고 V 키 모드로 돌아간다.
- 방 나가기와 테스트 PC EndPlay에서 송신을 중단한다. 음성 입력은 Pawn이 아니라 PC에 있어 이동 준비 잠금과 독립적이다. 실제 생산 캐릭터/관전 컨트롤러 연동은 후속 작업이다.
- 로컬/원격 Talker 등록은 엔진 Steam 세션의 등록 경로를 사용한다. 매 프레임 등록하거나 음성 데이터를 게임 RPC로 전송하지 않는다.
- 두 PC에서 서로 다른 Steam 계정으로 같은 새 Development 패키지를 실행한다. Windows 마이크 접근 허용, 입력 장치와 헤드셋을 확인한다. Discord 등의 통화는 끄고 게임 음성만 들리는지 구분한다.
- A→B, B→A 각각 V 누름/해제 시 송수신과 중단 확인, 호스트 교체, 방 나가기/재참가, 창 포커스 전환 시 송신 중단 여부를 확인한다.
- 빌드 성공/키 입력 연결/HUD 안내는 실제 음성 송수신 성공을 뜻하지 않는다. -nosteam/-nosound/NullRHI 연결 runner는 Steam VoIP 검증이 아니다.
- 상대 음소거 및 발화 표시 UI는 후속 범위. BP에서는 Mute Remote Talker / Un Mute Remote Talker / Is Local Player Talking / Is Remote Player Talking 노드를 사용할 수 있다. 원격 대상은 실제 UniqueNetId를 사용한다.

## 인벤토리·자재 통합 시험 안내

2026-11-11 병합 이후 전체 플레이 시연은 **협동 전체 플레이 테스트 (2인)** → `L_CoopShowcase`를 사용한다. 기존 등반 맵을 기반으로 보급·자재·환경·옥상 클리어·실패·재도전을 연결했다. [전체 진행 안내](COOP_SHOWCASE.md), `Test-CoopShowcase.ps1`을 기준으로 검증한다. 아래 기존 접합 시험의 자동 완료·키·비용 가정은 병합 전 기준이므로 새 동작의 성공 근거로 사용하지 않는다.

기존 L_TestPlayer/Mock 시험과 별도로 `L_NetworkGameplay`를 추가했다. Steam 메뉴의 **인벤토리·접합 테스트 방 만들기 (2인)**로 진입한다. 키, 배치, 수량/잠금 판정, 두 PC 절차는 [GAMEPLAY_CHECKLIST.md](GAMEPLAY_CHECKLIST.md)를 따른다. 자동 진단은 `Test-GameplayNetwork.ps1`이며 Steam 실접속·렌더링·키 입력 시험과 구분한다.
