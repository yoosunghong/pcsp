# 다음 작업 인계 (2026-12-25 기준)

개선 계획 P0를 이어서 진행할 사람(또는 에이전트)을 위한 문서다. 완료 내역의
근거는 `DONE.md`의 2026-12-20·2026-12-24 항목에, 체크리스트는 `PLAN.md`의 "Improvement plan
P0" 블록에 있다. 이 문서는 그 둘에 없는 것, 즉 **남은 일을 시작하는 데 필요한
조건과 순서**만 적는다.

## 다음 세션은 여기서 시작

- **저장소 상태.** P0 작업과 도시 관측 결정까지 PR yoosunghong/pcsp#9–#11로 `main`에
  병합됐다. 병합된 브랜치는 2026-12-25에 모두 삭제했다. 새 작업은 `main`에서 새
  브랜치를 만들어 한다.
- **도시 관측 채택 결정은 끝났다 (2026-12-24).** 후보는 `v3_city_2`로 바뀌었고
  (슬롯 19 재정의), 기본값으로 **채택하지 않고 opt-in으로 남긴다**. 1–5번은 기록으로만 남겨 둔다.
- **남은 일은 두 갈래다.** (a) research 쪽: 도시형 장면(군중, 많은 구역)으로
  재학습할지. 슬롯별 값 범위만 맞고 결합 분포는 v3(4명·오브젝트 8개)와 다르다.
  (b) 아래 "UE 5.9 전환 후 미검증 항목". 성능 측정 출처 항목은
  5.9에서 새로 재서 닫았다(2026-12-25, 상한 없는 프레임 시간으로 2026-12-27 재측정).
- **읽을 순서.** 이 문서 → `docs/contracts/observation-contract.md`의
  "Mode switch"(슬롯 표, 결정 목록) → `DONE.md`의 2026-12-24 항목(비용·행동 표,
  결정 이유).
- **측정 환경 주의.** 오래된 `unity mcp` 프로세스가 쌓이면 WMI(WmiPrvSE)가
  코어 4–5개를 써서 렌더링 수치가 망가진다(2026-12-21 실측 무효). 성능 실행 전
  `Get-Process unity`로 확인한다.
- **작업 방식.** 커밋, 푸시, PR 본문 갱신은 요청받았을 때만 한다.

## 현재 상태

| 항목 | 상태 |
| --- | --- |
| 엔진 | UE 5.9.0 (CL 61469031), `E:\UE\UE_5.9`. Build Settings V8, include order 5.9 |
| 에디터 빌드 | `cnzoiEditor Win64 Development` 경고 0 |
| 자동화 테스트 | `PCSP.*` 17/17 통과 (`-nullrhi`) |
| v3 기준 인코더 | Python `_make_obs`와 오차 0 (76행) |
| 레거시 인코더 차이 | Actor 23/33 슬롯, Mass 19/33 슬롯. UE 실측으로 확정 |
| UE NNE 로짓 | 저장된 ONNX 로짓과 오차 0 (동기, 페르소나 0, 배치 정순·역순) |
| 레거시 인코더 불변 | 리팩터 전 인라인 식과 비트 차이 0 (Mass 267,680건, Actor 202,362건) |
| 관측 기록 | 궤적 로그에 `obs`·`obs_mode` 기록됨. 헤드리스 세션 10개로 검증 |
| 원시 모델 인덱스 | Mass 의도·히스토리·HUD 스냅샷에 저장됨. 도시 인코더만 읽는다(레거시 인코더는 읽지 않음) |
| 도시 관측 모드 | 후보 `v3_city_2` (`pcsp.ObservationMode 1`). **기본값으로 채택 안 함, opt-in 유지** (2026-12-24) |
| 런타임 관측 | **기본값 변경 없음.** 두 경로 모두 레거시 벡터를 보낸다 |

모델 런타임은 계약과 일치하고, 남은 불일치는 전부 UE 인코더 쪽이라는 것이
지금까지의 결론이다.

## 먼저 필요한 것

1. **`improvement-plan.ko.md` 원본.** 저장소에 없다. 코드 주석은
   `docs/improvement/design.json`과 "§2.3 step 4"를 참조하지만 둘 다 저장소에
   없다. 도시 관측 모드의 설계 결정은 원본 없이 3번에서 정했다. 원본이 나오면
   `docs/contracts/observation-contract.md`의 결정 목록과 대조해야 한다.
2. **렌더링 창이 있는 실행 환경.** 남은 일(5번)은 헤드리스로는 판단할 수 없다.

## 남은 작업 (권장 순서)

### 1. 레거시 벡터 불변 확인 — 완료 (2026-12-20)

`PCSP.ObservationContract.LegacyEncodersMatchPreRefactor`가
`98d26bc^`의 인라인 인코더 식을 원래 피연산자 타입 그대로 담아 두고 현재
`BuildLegacyMassObservation` / `BuildLegacyActorObservation`과 비트 단위로
비교한다. 차이 0. `PLAN.md`의 세션 재생 항목은 이 방법으로 대체해 닫았다.

남은 한계: 호출부가 월드 상태를 모으는 부분(구역 겹침 루프, 이웃 정렬,
`ToUnit`)은 테스트 대상이 아니다. diff를 읽어 확인했을 뿐이다. 실제 세션으로
확인하려면 아래 2번의 관측 기록이 먼저 필요하다.

### 2. 관측 기록 추가 — 완료 (2026-12-20)

- Actor 결정 행 전부와 샘플링된 Mass 결정 행에 `"obs"`(33개), `"obs_mode"`
  (`legacy_actor` / `legacy_mass`)가 들어간다. Mass 행에는 관측을 만든 시각
  `"obs_t"`도 있다. 비동기 추론에서는 `t - obs_t`가 관측의 나이다.
- `pcsp.TrajectoryLogObservations 0`이면 이전 형식 그대로 쓴다. Actor 성능 수치를
  이전 측정과 비교할 때는 0으로 둔다(추가 비용은 측정하지 않았다).
- 세션 검증: `research`에서
  `python scripts/check_ue_logged_observations.py <세션 폴더>`. Actor는 기록된
  관측을 ONNX에 다시 넣어 로그의 로짓과 비교한다.
- 기존 분석 스크립트(`analyze_ue_session.py`,
  `evaluate_ue_behavior_tiers.py`)는 새 로그를 그대로 읽는다.
- 도시 맵 Actor 세션에서 본 것: 위치 슬롯 0이 148건 전부 0 또는 1로 포화,
  구역 원-핫이 148건 전부 0. 3번 설계 때 참고할 실측이다.
- 남은 것: 실패한 배치(`policy_action_index -1` 행)는 아직 만들어 보지 못했다.

### 3. 도시 관측 모드 — 후보 구현 완료 (2026-12-20)

- `pcsp.ObservationMode 1`이면 Mass·Actor 두 경로가 후보 벡터 `v3_city_1`을
  보낸다. 기본값 0은 레거시 그대로다.
- 원칙: 도시 상태를 "나 + 최근접 3명"의 v3 장면으로 만들고, 모든 슬롯을 v3
  학습에서 나올 수 있는 값으로 양자화한다. 슬롯 표와 결정 목록(구역 대응표,
  이웃 선택·패딩, 원시 행동이 없을 때, 시간, 비동기)은
  `docs/contracts/observation-contract.md`의 "Mode switch"에 있다.
- 테스트 2개 추가: v3 장면 76행에서 기준 인코더와 비트 단위로 같고, 무작위
  도시 상태 20만 건이 전부 v3 값 범위 안에 든다.

### 4. 레거시 대 후보 비교 — 완료 (2026-12-20)

- `pcsp.TrajectoryLogObservations 2`로 같은 상태의 두 인코딩을 한 행에 기록하고
  `research/scripts/compare_ue_observation_modes.py`로 비교한다.
- 헤드리스 세션 6개(20초, seed 17), 622행: 후보는 전 행이 v3 값 범위 안,
  레거시는 전 행이 범위 밖. 같은 상태·페르소나에서 인코딩만 바꾸면 top-1이
  28–56% 바뀐다. 표는 `DONE.md`.
- 드러난 약점: 후보의 슬롯 19가 622행 전부 0.75다. 군중 속에서는 최근접
  3명이 항상 한 셀 안에 있어서 이 슬롯은 정보를 담지 못한다.

### 5. 후보 채택 여부 결정 — 완료 (2026-12-24)

- 5-1 슬롯 19: "최근접 3명 중 체비쇼프 월드 거리 800 uu 이내 인원 / 4"로 바꾸고
  이름을 `v3_city_2`로 올렸다. 800 uu는 `PerceptionRadius` 기본값이자 HUD 이웃
  반경이다. v3 장면 76행 테스트는 셀당 800 uu로 넘겨 비트 단위 일치를 유지한다.
  600초 실행에서 네 값이 모두 나온다.
- 5-2 비용(렌더링, Mass 1,024명, 60초): 모드 1이 프레임당 약 40 µs 더 쓴다
  (17 ms 프레임의 0.2%). 선형 탐색을 그대로 둔다.
- 5-3 행동(렌더링, 64명, 600초, seed 17): 도시 행 4,949개 전부 v3 범위 안. 니즈는
  거의 같고, Actor 이동 실패율 27.9%→25.1%, Actor 보상 −8%, Rest 감소·Social
  증가, 페르소나 복원 정확도는 낮아지지 않았다. seed 하나라 개선이라고 말할 수
  없다.
- 5-4 결정: 기본값 유지(0 = 레거시), 후보 코드는 opt-in으로 남긴다. 이유와 표,
  세션 ID는 `DONE.md` 2026-12-24 항목, 결과 파일은
  `research/results/obs_contract/`(`obs_cost_mass1024_rendered.json`,
  `obs_mode_behavior_600s_rendered.json`, `obs_mode_comparison_600s_rendered.json`,
  `logged_obs_check_ue_600s_rendered.json`, `behavior_tiers_600s/`).

P0의 성능 측정 출처 항목은 2026-12-25에 닫았다. 5.8 원시 세션은 끝내 찾지
못했고, 대신 5.9에서 24회를 새로 재서 요약 CSV, 하드웨어, 빌드, 명령, 해시를
`research/results/ue_sessions/scaling_ue59_20261225/`에 남겼다. 인용할 값은
2026-12-27 재측정(`scaling_ue59_uncapped_20261227/`)이다.

2026-12-27 재측정과 Insights 기록에서 나온 다음 작업:

- Actor 1,024명에서 가장 큰 비용은 `RefreshSummary`의 전체 액터 순회다.
  `pcsp.AsyncSpatialQueries 1`이면 평균 370.66ms가 172.89ms로 줄고 Mass 대비
  24.4배가 11.4배가 된다. 다만 이웃을 빠뜨리던 수정 전 코드의 값이다.
  `f817169`에서 고쳐 행동 차이가 128명은 19.2%에서 0.4%로, 1,024명은 3.6%에서
  0.9%로 줄었고, 이는 기존 방식 자체의 지연 영향과 같은 수준이다. 수정 후 평균은
  164.07ms(Mass 대비 10.8배)다. 2026-12-27부터 기본값이 1이며, 이전 방식은
  `pcsp.AsyncSpatialQueries 0`으로 쓴다.
- NPC당 메모리는 아직 재지 않았다.

참고로 아직 만들어 보지 못한 것: 실패한 추론 배치의 행(`policy_action_index
-1`)은 두 모드 모두에서 한 번도 나오지 않았다.

### 이번 비교에 쓴 세션 (로컬에만 있음)

`Saved/PCSP/Evaluation/<세션 ID>` 아래에 있다. `Saved/`는 커밋하지 않으므로 이
PC에만 있고, 지워졌으면 아래 "명령"으로 다시 만든다. 요약 JSON은
`research/results/obs_contract/`에 커밋돼 있다.

| 구동 모드 | 대상 | 세션 ID |
| --- | --- | --- |
| 레거시 | Actor 64 | `96499561af8945e9b0e3c37dd75b942e` |
| 레거시 | Mass 64 | `a659360a670d4e03bc80a1dbc4dd7c3d` |
| `v3_city_1` | Actor 64 | `2215f93663e44c32b58b443a8835006c` |
| `v3_city_1` | Mass 64 | `f7fbf59d4c2f4dc681b623d543d3f6d2` |
| `v3_city_1` | Mass 1,024 동기 | `d796582b97d9405493a0b4d603b2b9ba` |
| `v3_city_1` | Mass 1,024 비동기 | `62282fc4e02140b1a9bc6b39fe1685c4` |
| 레거시 (렌더링 600초) | Actor 64 | `696fdc3f49e2435d9069ab8f725e69de` |
| 레거시 (렌더링 600초) | Mass 64 | `0cd1e40572f44d33a65b3f446041e70f` |
| `v3_city_2` (렌더링 600초) | Actor 64 | `ad6c1c1d20ae4a0dac264c15cd0e986d` |
| `v3_city_2` (렌더링 600초) | Mass 64 | `a32503a57de84418a71763f866e2a605` |
| 레거시 (렌더링 60초) | Mass 1,024 동기 / 비동기 | `4a8853fd78e642e28cfa3232750897c3` / `2c8718f2673b4367826b9f5b0e0f7c57` |
| `v3_city_2` (렌더링 60초) | Mass 1,024 동기 / 비동기 | `00ca5169cd124a0186f090ceae79cf6b` / `6f01ca938aac4ac88e0d27286dc515a4` |

## UE 5.9 전환 후 미검증 항목

5.9에서 확인한 것(2026-12-20, 모두 헤드리스):

- 블루프린트 전체 컴파일: 660개, 오류 0, 경고 0, 로드 실패 0.
- `cnzoi Win64 Shipping` 컴파일·링크, `BuildCookRun` 쿡·스테이징 성공
  (1,694 패키지, 오류 0). 스테이징된 실행 파일은 `-nullrhi`로 60초간 크래시 없이
  기동했다. Shipping은 로그를 남기지 않으므로 시뮬레이션이 돌았는지는 모른다.

아직 5.9에서 한 번도 실행하지 않은 것:

- `Map_PCSPDistrict_Portfolio` 16-에이전트 Simulate PIE 스모크
- 패키지 실행 파일의 렌더링 실행 (1,024 Mass 가시 실행과 HUD는 2026-12-25에
  에디터 바이너리 `-game`으로 확인했다)
- 콘텐츠는 5.9로 다시 저장하지 않았다. 쿡 경고 976건이 전부 DieselPunk 에셋의
  "엔진 버전 없이 저장됨"이며, 다시 저장하면 사라진다.

기존 성능 수치(2026-09-02, 2026-09-06)는 5.8 빌드의 것이다. 5.9 수치는 2026-12-27
측정을 인용한다. 표현 방식과 코드가 바뀌었고 하드웨어도 달랐을 가능성이 커서 둘을
전후 비교로 쓰면 안 된다. 조건과 한계는 `docs/validation/measurement-provenance.md`에
있다.

## 명령

5.9 성능 측정 (`ue/cnzoi`에서, 한가한 PC에서 약 35분. 다른 무거운 작업은 끈다.
중단되면 같은 `--out`에 `--resume`을 붙인다):

```powershell
conda run --no-capture-output -n pcsp python -u tools/run_scaling_benchmark.py --wait 600 --out ../../research/results/ue_sessions/<이름>
```

헤드리스 기능 스모크로 관측이 담긴 세션 만들기 (`ue/cnzoi`에서, 성능 근거로는 쓰지 않는다):

```powershell
conda run -n pcsp python tools/run_evaluation.py --axis execution --counts 64 --seeds 17 --seconds 20 --null-rhi --timeout 500
```

두 인코딩을 함께 기록하는 세션 (도시 모드로 구동하려면 `--cvar pcsp.ObservationMode=1` 추가):

```powershell
conda run -n pcsp python tools/run_evaluation.py --axis execution --counts 64 --seeds 17 --seconds 20 --null-rhi --timeout 500 --cvar pcsp.TrajectoryLogObservations=2
```

세션 검사와 두 인코딩 비교 (`research`에서, 세션 폴더는 여러 개 줄 수 있다):

```powershell
conda run -n pcsp python scripts/check_ue_logged_observations.py ../ue/cnzoi/Saved/PCSP/Evaluation/<세션 ID>
```

```powershell
conda run -n pcsp python scripts/compare_ue_observation_modes.py ../ue/cnzoi/Saved/PCSP/Evaluation/<세션 ID> --out results/obs_contract/<이름>.json
```

빌드:

```powershell
& "E:\UE\UE_5.9\Engine\Build\BatchFiles\Build.bat" cnzoiEditor Win64 Development -Project="$PWD\cnzoi.uproject" -WaitMutex -NoHotReload
```

테스트 (`ue/cnzoi`에서):

```powershell
& "E:\UE\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "$PWD\cnzoi.uproject" -nullrhi -unattended -nosplash -nosound -ExecCmds="Automation RunTests PCSP; Quit" -testexit="Automation Test Queue Empty" -log
```

UE 덤프 대조 (`research`에서, conda 환경 이름은 `pcsp`):

```powershell
conda run -n pcsp python scripts/compare_obs_contract_ue.py --transcription --dump ../ue/cnzoi/Saved/PCSP/ObsContract/ue_observations.json
```

## 주의

- 레거시 인코더 차이를 고정해 둔 테스트
  (`PCSP.ObservationContract.LegacyPathsDifferenceIsRecorded`)는 차이가 **줄어들면
  실패한다.** 차이를 닫는 변경은 같은 커밋에서 기대값과 research 문서의 표를
  고쳐야 한다.
- `AGENTS.md`는 `conda activate paper`와 `D:\Github\pcsp`를 적고 있으나 이 PC의
  환경은 `pcsp`, 경로는 `E:\Github\pcsp`다.
- `tools/run_scaling_sweep.ps1`은 엔진을 `HKLM` 레지스트리와
  `C:\Program Files\Epic Games`에서만 찾는다. 이 PC의 5.9는 `HKCU`의 `Builds`에
  등록돼 있어 찾지 못하므로 `-EnginePath "E:\UE\UE_5.9"`를 넘겨야 한다.
- `ue/cnzoi/CLAUDE.md`는 NarshaMCP 도구(`mcp__narshamcp__*`)를 우선 쓰라고 하지만
  지난 세션들에는 그 도구가 연결돼 있지 않았다. 없으면 기본 도구로 작업한다.
- 이 PC의 `%TEMP%`에 `re.py`라는 파일이 있어, 거기서 Python을 실행하면 표준
  라이브러리 `re`가 가려진다. 임시 스크립트는 다른 폴더에 두고 실행한다.
  `conda run`은 표준 입력(heredoc)을 넘기지 않으므로 스크립트는 파일로 만든다.
- 테스트 결과는 `Saved/Logs/cnzoi.log`에서 확인한다.
- `compare_ue_observation_modes.py`는 Mass 행을 정책 모드 HybridPCSP로 가정하고
  재생한다. 다른 정책 모드로 돌린 세션에는 그대로 쓰면 안 된다.
