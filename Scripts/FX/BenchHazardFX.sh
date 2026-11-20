#!/usr/bin/env bash
# 돌풍·파도 연출 프레임 비용 측정 (에디터를 닫고 Git Bash 에서 실행)
#
# 한 번 실행하는 동안 300프레임마다 세 조건을 번갈아 켜고(so.FX.BenchCycle 300) CSV 프로파일러로 기록한다.
#   0) 연출 없음
#   1) 수정 전 방식 (매 프레임 렌더 프록시 재생성)
#   2) 수정 후 방식
# 프레임마다 조건 번호가 CSV 열 SOHazardFX/BenchMode 로 남는다.
# (엔진 -csvABTest 는 게임 모듈보다 먼저 변수를 찾아 so.FX.* 를 못 써서 직접 순환한다)
# 같은 실행·같은 카메라에서 번갈아 재므로 장면 차이가 섞이지 않는다.
# 부하: 바람 배율 2 + 돌풍 계속 유지 (조각이 가장 많은 상황)
#
# 사용: bash Scripts/FX/BenchHazardFX.sh [프레임 수, 기본 9000]
# 결과: CH4/Saved/Profiling/CSV/*.csv  → 엔진 파이썬으로 Scripts/FX/AnalyzeBench.py 실행해 정리
#   ("/c/Program Files/Epic Games/UE_5.8/Engine/Binaries/ThirdParty/Python3/Win64/python.exe" -I Scripts/FX/AnalyzeBench.py)
set -euo pipefail

FRAMES="${1:-9000}"
# 에디터에는 C:/... 형식으로 넘겨야 한다 (/c/... 로 넘기면 인자를 통째로 무시하고 일반 에디터로 열린다)
ROOT="$(cygpath -m "$(cd "$(dirname "$0")/../.." && pwd)")"
EDITOR="/c/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor.exe"

MSYS_NO_PATHCONV=1 timeout 900 "$EDITOR" "$ROOT/CH4/CH4.uproject" L_StickOnCity -game \
  -RenderOffscreen -ResX=1920 -ResY=1080 -nosound -unattended -nosplash -nop4 \
  -csvGpuStats \
  "-ExecCmds=t.MaxFPS 0,r.VSync 0,so.FX.ForceWind 2,so.FX.HoldGust 1,so.FX.BenchCycle 300,csvprofile exitoncompletion,csvprofile frames=$FRAMES"
