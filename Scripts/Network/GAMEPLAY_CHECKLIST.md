# 인벤토리·자재 네트워크 검증

> 2026-11-11 병합 전의 배치·접합 동작 기록이다. 현재 전체 플레이 테스트는 [COOP_SHOWCASE.md](COOP_SHOWCASE.md)를 따른다. 숫자 진단 슬롯 키는 NumPad로 이동했고 접합은 서버 자동 완료 및 본드건 분사가 추가됐다. 아래 이전 자동 시험의 통과 기록은 병합 이후 검증을 뜻하지 않는다.

이 문서는 `L_NetworkGameplay` 전용이다. 기존 `L_TestPlayer`, `L_NetworkTest`, 팀원 캐릭터·인벤토리·자재·HUD 원본은 유지한다. 실제 수량 지급, 자재 상태, 잠금 상태를 확인하며 요청 로그만으로 성공을 판정하지 않는다.

## 확인한 원래 상태

- 2026-11-10 확인 시 로컬 HEAD는 `5babbe0`, 브랜치는 `feat/멀티플레이-검증`, upstream은 `origin/feat/플레이어-상호작용`이다. PR #7은 **2026-11-10 10:24:34 KST에 병합**됐고 원격 dev는 `090bc8b`다. 로컬 브랜치를 변경하거나 원격에 푸시하지 않았다.
- 기존 수정 `CH4/CH4.slnx`, `CH4/Automation_CH4.slnx`는 보존했다.
- 실제 `L_TestPlayer` GameMode는 `BP_NetworkMatchTestGameMode`. Pawn=`BP_SOPlayerCharacter`, Controller=`NetworkTestPlayerController`, HUD=`NetworkTestHUD`, State=`SOGameState`/`SOMatchPlayerState`, readiness=true다.
- 원래 캐릭터 BP에는 Inventory/MaterialInteraction/GrabPoint가 없다. BP 이벤트 그래프의 BeginPlay 등 기본 이벤트는 비활성 상태이며 HUD 생성 연결이 없다. C++ `HandlePickupInput`은 로그만 출력한다.
- 원래 입력: WASD 이동, Mouse XY 시점, Space 점프, Left Shift 달리기, 좌클릭 Action, F Pickup. V/B/Esc는 기존 네트워크 컨트롤러 입력이다.
- `WBP_SOHUD`의 SetSlot → `WBP_SOItemSlot.ApplySlot` 표시 그래프는 존재한다. 이번 테스트 컨트롤러가 위젯을 생성하고 `BindPawn`을 호출한다. 슬롯 이동은 아래 테스트 키로 수행한다. 기존 UI의 마우스 드래그 완성 여부를 검증한 것은 아니다.
- `BP_Backpack`은 DT_Item과 4칸 인벤토리가 설정돼 있다. 배낭 자체를 벗거나 떨어뜨리는 요청 API는 없다. 아래 ‘버리기’는 **슬롯 아이템**을 뜻한다.
- 원래 `BP_Plank`는 스케일 `(2, 0.3, 0.05)`의 엔진 Cube이며 Grip_A/End_0/End_1 소켓이 없다. 원래 L_TestPlayer에는 대상 아이템·배낭·판자가 배치돼 있지 않다.

## 추가 연결

- `Content/Project/Tests/Network/BP_NetworkGameplayCharacter`: 팀원의 `BP_SOPlayerCharacter`를 상속. 복제되는 기존 SOInventoryComponent(2칸, DT_Item), SOMaterialInteractionComponent, `(150,0,25)`의 GrabPoint 태그 SceneComponent만 추가한다.
- `BP_NetworkGameplayGameMode`: 기존 `BP_NetworkMatchTestGameMode`를 상속. 위 캐릭터와 테스트 전용 NetworkGameplayPlayerController/HUD를 지정한다. 기존 준비 확인·게임 규칙·시작 아이템 알림을 상속한다.
- `SM_NetworkPlank`: 엔진 Cube의 테스트 전용 복사본. 소켓의 메시 로컬 위치는 Grip_A=(-30,0,0), End_0=(-50,0,0), End_1=(50,0,0)이다. 맵에 놓인 기존 BP_Plank 인스턴스의 메시만 이 사본으로 지정한다.
- `L_NetworkGameplay`: 2개 PlayerStart, 본드 6개(각 Q=1/R=100), 못 1묶음(Q=2), 배낭 2개, 판자 3개, 고정 바닥·벽. 접합 대상 벽은 X=500, 두께 20, Y 길이 2200이다. 물리 시뮬레이션과 NoJoint 태그가 없는 BlockAll 고정 메시다.
- Steam 메뉴에 **인벤토리·접합 테스트 방 만들기 (2인)** 버튼을 추가했다. 기존 방 만들기는 계속 L_TestPlayer로 간다. 새 맵의 Cook 항목과 테스트 폴더의 기존 AlwaysCook 설정을 사용한다.

## 실행 준비

1. 에디터를 종료하고 CH4Editor Development를 빌드한다. 아래 생성 스크립트는 에셋이 없는 환경에서만 필요하다. 이미 생성된 맵을 덮어쓰지 않는다.
2. 로컬 에디터에서는 `Content/Project/Tests/Network/L_NetworkGameplay`를 연다. Play As Listen Server, 플레이어 2명, 별도 창으로 실행한다. NULL OSS 로컬 검증에는 아래 runner 또는 Steam을 비활성화한 별도 게임 프로세스를 사용한다.
3. Steam 두 PC에서는 **한 번 만든 동일한 새 Development 패키지 전체**를 양쪽에 복사한다. 서로 다른 Steam 계정으로 로그인하고 `CH4.exe /Game/Project/Tests/Network/L_NetworkMenu`로 실행한다. DLL만 교체한 혼합 패키지를 사용하지 않는다.
4. 호스트는 새 인벤토리·접합 방 버튼, 참가자는 방 검색 → 참가. 두 화면 모두 `Phase=InProgress`, `Ready=2/2`, 서로 다른 LocalId인지 확인한다.
5. 기존 시작 본드 알림은 실제 지급 구현이 아니므로 두 기본 슬롯이 비어 있는 상태에서 시작한다. 스폰 앞 본드 1개로 첫 획득/경합을 검증한다.

화면·키 입력을 로컬에서 확인하려면 저장소 루트의 서로 다른 PowerShell 창에서 다음 호스트/참가자를 실행할 수 있다. 이 실행에는 자동 시험 플래그가 없으므로 직접 조작한다.

```powershell
# 호스트 창
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe' "$PWD/CH4/CH4.uproject" '/Game/Project/Tests/Network/L_NetworkGameplay?listen' -game -nosteam '-ini:Engine:[OnlineSubsystem]:DefaultPlatformService=NULL' -port=24777 -windowed -ResX=1280 -ResY=900 -log
# 참가자 창
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe' "$PWD/CH4/CH4.uproject" '127.0.0.1:24777' -game -nosteam '-ini:Engine:[OnlineSubsystem]:DefaultPlatformService=NULL' -windowed -ResX=1280 -ResY=900 -log
```

## 키와 표시

| 키 | 동작 |
|---|---|
| P | 가장 가까운 아이템 줍기(300cm 이내) |
| K | 가장 가까운 미착용 배낭 착용(300cm 이내) |
| G | 판자 잡기 / 들고 있는 판자 내려놓기(잡기 250cm) |
| H | 운반 중 판자를 지지 / 지지 해제 |
| J 누르기 유지 | 접합 시작 → 복제된 진행률 100%에서 완료 요청 1회 |
| J 일찍 놓기 / X | 접합 취소 요청. X는 이동할 슬롯 선택도 취소 |
| 1, 2 | 기본 슬롯 선택 |
| 3~6 | 착용한 배낭 슬롯 선택 |
| M | 선택한 출발 슬롯 기억 → 목적지 슬롯 선택 후 M으로 이동 요청 |
| Delete | 선택 슬롯의 아이템 전체 버리기 |
| F9 | 현재 인벤토리·전체 본드 합계·판자 양 끝/접합면/상태를 로그로 기록 |
| Esc / V / B | 기존 게임 메뉴 / 눌러 말하기 / 음성 감지 전환 |

슬롯 표시는 `Q=개수`, `R=잔량`, `Lock=None/Drag/Work`, `Owner=잠근 PlayerId`다. `Requested`는 요청했다는 뜻이다. 변경된 슬롯과 상대 화면의 실제 판자 상태를 성공 근거로 삼는다. 아래쪽 기존 HUD와 진단 수량을 함께 본다. DT_Item의 Icon은 현재 None이므로 그림이 비어 있어도 수량을 확인한다.

HUD의 `Nearby ... State / Joints / Surface0 / Surface1`과 F9 로그를 이용한다. 같은 판자는 양쪽 로그에서 동일한 Actor 이름으로 비교한다. 거리·접합면은 각 화면의 관측이며 최종 판정은 서버가 한다.

## 두 PC 조작과 성공 기준

| 순서 | 조작 | 성공 기준 |
|---|---|---|
| 1 | 참가자가 스폰 앞 본드에 접근해 P | 참가자 기본 슬롯에 Bond Q=1/R=100/Lock=None, 월드 아이템 소멸. 호스트 자기 슬롯은 변화 없음 |
| 2 | 새 방에서 양쪽이 스폰 앞 같은 본드 가까이 서서 동시에 P | 두 플레이어 인벤토리 합계 획득량 1. 같은 아이템으로 양쪽이 각각 1개씩 얻으면 실패. 다른 본드는 범위 밖에 둔다 |
| 3 | 획득자가 뒤쪽 배낭 근처에서 K. `1 → M → 3 → M`, `3 → M → 2 → M` 반복 | 기본 2칸+배낭 4칸 표시. 아이템 수량·잔량 보존, 최종 Lock=None |
| 4 | 들어 있는 슬롯 선택 → Delete → 바닥 아이템 근처에서 P | 인벤토리+월드 합계 보존, R=100 유지. 배낭 자체를 버리는 시험은 아님 |
| 5 | 두 사람이 판자와 벽으로 이동. 호스트가 G, 이동·회전, G로 내려놓기 | 상대 화면에서도 같은 판자가 Carried→Free 또는 해제 대기 후 Free로 전환. 겹친 곳에서 해제가 거절되면 열린 위치에서 재시도 |
| 6 | 호스트가 판자를 들고 벽에 한 끝을 가까이 댄 뒤 H. 참가자는 본드를 가진 채 그 끝 가까이서 J 유지 | Supported 상태와 Surface0/1 중 하나가 1. 참가자 슬롯 Work 잠금→2초 후 R=75/Lock=None. Joints=1이 양쪽에 반영 |
| 7 | 호스트 H로 지지 해제 | 한쪽 끝만 접합했으면 **Cantilever**, 양 끝 접합이면 Joined. 첫 접합 직후 Joined를 요구하지 않음 |
| 8 | 새 판자로 역할 교체: 참가자 지지, 호스트 접합 | 같은 서버 판정·소비·상대 화면 반영 |
| 9 | 새 판자를 지지하고 접합자가 J를 2초 전에 놓기 또는 X | 접합 수 증가 없음, R 감소 없음, Work 해제. 슬롯 이동이 다시 가능 |
| 10 | J 유지 중 접합자가 판자 끝에서 250cm 밖으로 이동 | 완료 시 거절, 소비 없음, Lock=None. 거리 이탈 직후 자동 취소를 보장하는 구현은 아님 |
| 11 | J 유지 중 지지자가 H 또는 시작점에서 100cm 넘게 이동 | 지지 해제 후 완료 요청은 Interrupted 등으로 거절, 소비 없음, 잠금 정리. 지지 이동 검사는 0.25초 간격 |
| 12 | 선택 시험: 참가자가 운반/접합 중 Esc→방 나가기, 다음은 프로세스 비정상 종료 | 남은 호스트에서 판자 Leader/지원 상태 정리, 남은 배낭 슬롯 잠금 여부 기록. 호스트 이탈은 참가자 메뉴 복귀 시험이며 호스트 이전은 지원하지 않음 |

접합 위치를 쉽게 맞추려면 중앙 판자 주변에서 **지지자 Pawn 중심 (180,-100), +X 방향**, **접합자 (340,0)**를 기준으로 선다. 이 배치에서 지지자 앞 판자의 End_1이 벽 앞면 X=490에 온다. **판자 위에 올라서서 잡지 말고 옆에 선다.** 판자를 발판으로 삼은 상태에서 잡으면 이동 베이스를 따라 캐릭터 위치가 달라질 수 있다. 실제 이동으로 위치를 잡고 Surface1=1을 확인한다. 나머지 판자는 Y=-650/+650에 놓여 있다. 본드 보급은 X=-300 줄에 있으며 못은 Y=-1050에 있다. Auto 접합은 기본 슬롯부터 첫 사용 가능한 재료를 선택하므로 본드 시험 중에는 못을 먼저 줍지 않는다.

못은 Q=2, 1.5초 홀드, 개수 1 소비다. 본드는 Q=1, R=100에서 접합마다 R을 25 소비한다. Q가 그대로여도 R=75로 감소한 것은 정상이다. 네 번째 소비 시 마지막 본드가 제거된다.

## 진단과 재현

콘솔 명령은 테스트 컨트롤러에서만 제공한다. 인덱스는 콘솔에서 **0부터**, 화면 키에서는 **1부터**다.

```text
NetGameplaySnapshot
NetGameplayAction Pickup
NetGameplayAction Equip
NetGameplayAction GrabRelease
NetGameplayAction Support
NetGameplayAction Begin
NetGameplayAction Complete
NetGameplayAction Cancel
NetInventoryMove 0 2
NetInventoryDrop 2
```

Begin 명령은 자동 완료하지 않는다. DT의 홀드 시간이 지난 뒤 Complete를 별도로 호출한다. TooEarly/NoSurface/InvalidItem/NotEnough/Interrupted 등을 진단 HUD와 `NET_GAMEPLAY` 로그에서 확인한다. 보통 입력 시험은 J를 사용한다.

로그: `Saved/Logs/`. `NET_GAMEPLAY Bound`, `Request`, `Snapshot`, `Material`, `Totals`를 검색한다. `Totals View=Server`는 본드 월드+모든 인벤토리의 합계다. 새 방은 Q=6/R=600, 본드 접합 1회 후 Q=6/R=575다. 클라이언트 합계는 액터별 복제 도착 순서에 따라 순간적으로 달라질 수 있으므로 안정화 후 비교한다. 현재 본드는 MaxStackSize=1이므로 잔량 합계가 유효하다.

```powershell
./Scripts/Network/Test-GameplayNetwork.ps1
./Scripts/Network/Test-MatchReadiness.ps1
```

Gameplay runner는 HostInventory / ClientInventory / PickupRace / HostSupport / ClientSupport를 실행한다. 인벤토리는 RPC와 실제 복제 상태·수량을 검사한다. 접합 시험은 서버가 시험용 위치에 Pawn을 배치한 뒤 정상 요청으로 운반·지지·취소·재시작·완료·지지 해제를 검사한다. `-NetworkGameplaySmoke`와 `-NetworkGameplayJoinSmoke`는 자동 시험에서만 사용하며 일반 플레이에는 자동 조작하지 않는다. 동시에 같은 프레임에 도착하는 모든 RPC 순서를 강제한 시험은 아니다.

에셋 읽기 진단은 `InspectGameplayNetwork.py`, 최초 생성은 `SetupGameplayNetworkTest.py`다. 에디터 종료 후 다음 형식으로 실행한다.

```powershell
& 'C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe' "$PWD/CH4/CH4.uproject" -run=pythonscript "-script=$PWD/Scripts/Network/InspectGameplayNetwork.py" -EnablePlugins=PythonScriptPlugin -unattended -nop4 -nosplash -nullrhi
```

정적 읽기 결과는 `Saved/Automation/GameplayNetwork/asset-audit.json`, BP 그래프 덤프는 같은 폴더의 `.t3d`, 프로세스 시험 결과는 날짜별 하위 폴더에 기록한다. Saved 결과는 Git에서 제외된다.

## 검증 범위와 남은 확인

2026-11-10 실행 결과:

| 검증 | 결과 | Saved 아래 결과 경로 |
|---|---|---|
| CH4Editor Win64 Development | 성공 | 엔진 Build.bat 실행 |
| 저장 에셋 재로드·컴포넌트·소켓·입력 검사 | 성공 | Automation/GameplayNetwork/asset-audit.json |
| HostInventory / ClientInventory / PickupRace | 3개 PASS, 본드 Q=6/R=600 보존 | Automation/GameplayNetwork/20261110-162552/results.json |
| HostSupport / ClientSupport | 2개 PASS, 취소 소비 0, 완료 R=575/잠금 0/접합 1 | Automation/GameplayNetwork/20261110-163737/results.json |
| A-host / B-host / DisconnectBeforeReady | 3개 PASS | Automation/MatchReadiness/20261110-162946/results.json |

접합 자동 시험의 앞선 실패는 판자 위에 Pawn을 놓았던 시험 배치에서 발생했다. 최종 시험은 판자 옆으로 위치를 수정한 결과다. 이전 실패 로그도 Saved에 남아 있으므로 위 최종 결과 경로를 기준으로 본다.

Editor 컴파일·에셋 로드·NULL OSS 별도 프로세스 통과는 Steam 인터넷 접속, 마이크, 실제 렌더링/키 입력, 패키징 성공을 의미하지 않는다. 새 패키지는 이번 작업에서 생성하지 않았다. 실제 두 PC에서 위 표를 실행하고 두 로그를 보관한다.

팀원 게임플레이 코드는 변경하지 않았다. 거리 이탈/지지 해제는 완료 요청 시 재검사하는 현 구조를 유지했다. 배낭 벗기기 API, 드래그 도중 강제 이탈에 대한 일반 잠금 정리, 착용 배낭의 이탈 후 보존 정책은 별도 협의·검증 대상이다. `SOMaterialInteractionComponent::EndPlay`에는 서버 취소·지지 해제·강제 내려놓기가 있으나 실제 접속 종료의 모든 순서가 검증된 것은 아니다. 이 부분에서 재현되는 문제를 발견하면 로그와 최소 수정 지점을 공유한 뒤 처리한다.
