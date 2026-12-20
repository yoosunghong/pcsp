# 다음 작업 인계 (2026-12-20 기준)

개선 계획 P0를 이어서 진행할 사람(또는 에이전트)을 위한 문서다. 완료 내역의
근거는 `DONE.md`의 2026-12-20 항목에, 체크리스트는 `PLAN.md`의 "Improvement plan
P0" 블록에 있다. 이 문서는 그 둘에 없는 것, 즉 **남은 일을 시작하는 데 필요한
조건과 순서**만 적는다.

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
| 관측 기록 | 궤적 로그에 `obs`·`obs_mode` 기록됨. 헤드리스 세션 4개로 검증 |
| 원시 모델 인덱스 | Mass 의도·히스토리·HUD 스냅샷에 저장됨. 아직 읽는 코드 없음 |
| 도시 관측 모드 | 후보 `v3_city_1` 구현됨 (`pcsp.ObservationMode 1`). **채택 전**: 로짓 비교만 했다 |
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

### 5. 후보 채택 여부 결정 — **남은 일**

- 모드별 렌더링 행동 실행(구역 이용, 니즈 결과, 실패율)을 비교한다. 지금까지는
  로짓 비교와 20초 헤드리스 실행 완료뿐이다.
- 슬롯 19 정의를 바꿀지(예: 반경 기준 인원), 재학습할지 결정한다. 슬롯별 값
  범위만 맞고 결합 분포는 v3와 다르다(v3는 4명·오브젝트 8개).
- 모드 1에서 Mass 결정마다 전체 인구를 선형 탐색한다. 비용을 측정하지 않았다.
- 채택한다면 `research/PLAN.md`의 계약 상태와 관측 버전 문구를 고친다.
- 모드 1 세션은 행에 `"obs_mode":"v3_city_1"`이 찍힌다. 레거시 세션과 합치지 않는다.

## UE 5.9 전환 후 미검증 항목

5.9에서 확인한 것(2026-12-20, 모두 헤드리스):

- 블루프린트 전체 컴파일: 660개, 오류 0, 경고 0, 로드 실패 0.
- `cnzoi Win64 Shipping` 컴파일·링크, `BuildCookRun` 쿡·스테이징 성공
  (1,694 패키지, 오류 0). 스테이징된 실행 파일은 `-nullrhi`로 60초간 크래시 없이
  기동했다. Shipping은 로그를 남기지 않으므로 시뮬레이션이 돌았는지는 모른다.

아직 5.9에서 한 번도 실행하지 않은 것:

- `Map_PCSPDistrict_Portfolio` 16-에이전트 Simulate PIE 스모크
- 1,024 Mass 가시 실행과 HUD, 패키지 실행 파일의 렌더링 실행
- 콘텐츠는 5.9로 다시 저장하지 않았다. 쿡 경고 976건이 전부 DieselPunk 에셋의
  "엔진 버전 없이 저장됨"이며, 다시 저장하면 사라진다.

기존 성능 수치(2026-09-02, 2026-09-06)는 5.8 빌드의 것이다. 5.9 수치로 인용하려면
다시 측정해야 한다.

## 명령

헤드리스 기능 스모크로 관측이 담긴 세션 만들기 (`ue/cnzoi`에서, 성능 근거로는 쓰지 않는다):

```powershell
conda run -n pcsp python tools/run_evaluation.py --axis execution --counts 64 --seeds 17 --seconds 20 --null-rhi --timeout 500
```

두 인코딩을 함께 기록하는 세션 (도시 모드로 구동하려면 `--cvar pcsp.ObservationMode=1` 추가):

```powershell
conda run -n pcsp python tools/run_evaluation.py --axis execution --counts 64 --seeds 17 --seconds 20 --null-rhi --timeout 500 --cvar pcsp.TrajectoryLogObservations=2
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
