# PCSP 다운로드용 Windows 데모

언리얼 에디터와 Python 없이 실행되는 Shipping 빌드입니다. 결과물은 `Saved/Demo`에 생기며 git에 넣지 않습니다.
받는 사람에게 보이는 설명은 [PLAY.txt](PLAY.txt)이고, 압축 파일 안에는 `README.txt`로 들어갑니다.

## 만들기

```powershell
powershell -ExecutionPolicy Bypass -File tools\demo\package.ps1            # 빌드, 쿠킹, 스테이징, zip
powershell -ExecutionPolicy Bypass -File tools\demo\package.ps1 -SkipCook  # 코드만 바꿨을 때
```

`Saved/Demo/PCSP-Demo-Win64.zip`이 만들어집니다. 쿠킹에는 빈 공간이 12 GB 필요합니다. 동시 컴파일은 `-Jobs`(기본 4)로 정합니다.
헤더(`UPROPERTY`, `UCLASS`)를 바꿨다면 `-SkipCook`을 쓰지 마세요. 예전 레이아웃으로 쿠킹한 데이터는 시작할 때 충돌을 일으킵니다.

## 일반 빌드와 다른 점

`PCSPDemo` 타깃(`Source/PCSPDemo.Target.cs`)은 같은 게임에 `PCSP_PORTABLE_DEMO=1`만 더합니다.

- 시작하면 메뉴가 열리고, 언어는 Windows 언어를 따릅니다. 첫 실행 때 PC를 재서 그래픽을 고릅니다.
- 연구용 연속 기록(JSONL)을 남기지 않습니다. 사용자가 성능 비교에서 직접 시작한 CSV/JSON만 저장합니다.
- `-DemoTour=<폴더>`로 자가 점검을 할 수 있습니다.

메뉴, 보기 전환, 일시정지, 다시 시작, 언어 전환은 에디터와 일반 빌드에서도 동작합니다.
게임 타깃이 두 개가 되었으므로 RunUAT로 직접 패키징할 때는 `-target=cnzoi` 또는 `-target=PCSPDemo`를 지정해야 합니다.
Remote Control, MCP, 툴셋, AI Assistant 플러그인은 `cnzoi.uproject`에서 에디터 전용으로 묶어 두어 어느 패키지에도 들어가지 않습니다.
(AI Assistant는 5.9에서 기본으로 켜져 있고, 재배포할 수 없는 ToolsetRegistry를 함께 끌고 옵니다.)

## 점검

압축을 새 폴더에 풀고 그 안의 실행 파일로 돌립니다.

```powershell
PCSPDemo.exe -DemoTour=E:\tour -DemoEnglish -userdir=E:\tour-user -windowed -ResX=1920 -ResY=1080
```

실제 버튼과 키 입력을 Slate로 보내 모든 보기를 돌고, 화면마다 PNG를, `tour.txt`에 통과 개수, fps, 메모리를 남긴 뒤 메뉴의 종료 버튼으로 끝냅니다.
한국어는 `-DemoKorean`입니다. 숫자는 그 PC에서 잰 값이며 실험 결과가 아닙니다.
