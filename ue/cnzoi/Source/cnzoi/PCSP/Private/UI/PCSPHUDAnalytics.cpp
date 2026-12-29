#include "UI/PCSPDemoHUDWidgetBase.h"
#include "CanalLayout.h"
#include "CanalPainter.h"
#include "CanalText.h"
#include "PCSPDemoPlayerController.h"
#include "Sim/PCSPPerfSamplerSubsystem.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"

namespace CanalHUD
{
void Resident(const FPainter& Art, V Origin, const FPCSPHudAgentSnapshot& Snapshot,
	const FString& Status, bool Details)
{
	const FString Title = Snapshot.PersonaId > 0 ? TRF("Resident #%04d", "주민 #%04d",Snapshot.StableIndex)
		: TR("Resident details", "주민 정보");
	Art.Heading(Origin,FCanalLayout::Rail,Title,Status);
	if (!Details || Snapshot.PersonaId <= 0) { return; }
	const FString Labels[] = {TR("Hunger","배고픔"), TR("Sleep","수면"), TR("Social","교류"), TR("Leisure","여가"),
		TR("Hygiene","위생"), TR("Fitness","체력"), TR("Work","업무"), TR("Learning","배움")};
	Art.Label(Origin+V(23,78),TR("Needs", "욕구 충족도"),14,Highlight,0);
	Art.Label(Origin+V(411,78),TR("Lower means more urgent", "낮을수록 급함"),12,Muted,1);
	for (int32 I=0; I<FMath::Min(8,Snapshot.Needs.Num()); ++I)
	{
		const V P = Origin+V(23+205*(I%2),107+31*(I/2));
		const float Value = Snapshot.Needs[I];
		const Color Tint = Value < .25f ? Color(1,.49f,.46f) : Highlight;
		Art.Label(P,Labels[I],12,Ivory,0);
		Art.Meter(P+V(77,-3),59,Value,Tint);
		Art.Label(P+V(181,0),FString::Printf(TEXT("%.0f%%"),Value*100),12,Tint,1);
	}
	Art.Label(Origin+V(23,239),TRF("Target slots   %d / %d", "목적지 자리   %d / %d",Snapshot.ZoneOccupancy,Snapshot.ZoneCapacity),13,Muted,0);
	Art.Label(Origin+V(411,239),TRF("Nearby   %d", "주변   %d명",Snapshot.NearbyCount),13,Muted,1);
	Art.Line({Origin+V(22,261),Origin+V(412,261)},Rule,1);
}

void Activity(const FPainter& Art, const FCanalLayout& L, const FPCSPHudRunSnapshot& Run, bool Details)
{
	const V Origin(L.Right(),Details ? L.Top : L.ActivityY());
	const float H = Details ? L.CardHeight() : L.ActivityHeight;
	Art.Panel(Origin,{L.Rail,H},18,Surface,Rim,1.1f);
	Art.Heading(Origin,L.Rail,TR("District activity", "도시 전체 활동"),Details ? TR("All actions", "모든 행동") : TR("Live", "실시간"));
	const int32 Count = Run.CurrentActionDistribution.Num();
	const int32 Visible = Details ? Count : FMath::Min(5,Count);
	const float RowHeight = Details ? FMath::Min(34.f,(H-105)/FMath::Max(1,Count)) : 26.f;
	auto Row = [&](int32 I, const FString& Label, int32 N, float Fraction, Color Tint)
	{
		const V P = Origin+V(23,65+(I+.5f)*RowHeight);
		Art.Label(P,Label,13,Ivory,0,Details ? 155 : 177);
		if (Details) { Art.Label(P+V(210,0),FString::FromInt(N),12,Muted,1); }
		const float Start = Details ? 225 : 189;
		Art.Meter(P+V(Start,-3),330-Start,Fraction,Tint);
		Art.Label(P+V(388,0),FString::Printf(TEXT("%.0f%%"),Fraction*100.f),13,Tint,1);
	};
	int32 Shown = 0;
	for (int32 I=0; I<Visible; ++I)
	{
		const auto& Entry = Run.CurrentActionDistribution[I];
		Row(I,CanalText::Action(Entry.Action),Entry.Count,Entry.Fraction,
			FMath::Lerp(Entry.Color,Ivory,.18f));
		Shown += Entry.Count;
	}
	if (Count > Visible)
	{
		const int32 Others = Run.AgentCount - Shown;
		Row(Visible,TR("Other actions", "그 밖의 행동"),Others,float(Others)/FMath::Max(1,Run.AgentCount),Muted);
	}
	if (!Count) { Art.Label(Origin+V(23,89),TR("Waiting for residents...", "주민을 기다리는 중..."),13,Muted,0); }
	if (Details)
	{
		Art.Label(Origin+V(23,H-25),TRF("%d residents   /   %d zones", "주민 %d명   /   구역 %d곳",Run.AgentCount,Run.ZoneCount),13,Muted,0);
	}
}
}

int32 UPCSPDemoHUDWidgetBase::PaintAnalytics(const FGeometry& Geometry,
	FSlateWindowElementList& Elements, int32 Layer) const
{
	using namespace CanalHUD;
	if (!PortfolioCanvas || !GetWorld() || !DemoController) { return Layer; }
	if (DemoController->IsMenuOpen()) { return PaintMenu(Geometry, Elements, Layer); }
	Layer = PaintCanal(Geometry, Elements, Layer);
	if (DemoController->InStreet()) { return Layer; }
	const FCanalLayout L(UWidgetLayoutLibrary::GetViewportSize(this));
	const float DPI = FMath::Max(.1f,UWidgetLayoutLibrary::GetViewportScale(this));
	const FPainter Art{Geometry,Elements,Layer,L.Scale/DPI};
	if (!bShowPerformance)
	{
		if (bShowDetails || AgentSnapshot.PersonaId > 0)
		{
			Resident(Art,{L.Margin,L.Top},AgentSnapshot,bShowDetails ? TR("Details", "자세히") : TR("Live", "실시간"),bShowDetails);
		}
		if (!bShowDetails && HasPinnedComparison())
		{
			Resident(Art,{L.Right(),L.Top},PinnedSnapshot,TRF("Pinned   /   %.1fs", "고정됨   /   %.1f초",PinnedAtSeconds),false);
		}
		Activity(Art,L,RunSnapshot,bShowDetails);
		return Layer+6;
	}

	const auto* Perf = GetWorld()->GetSubsystem<UPCSPPerfSamplerSubsystem>();
	const auto* Eval = GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>();
	if (!Perf || !Eval) { return Layer; }
	const V Origin(L.ReportX(),L.Top);
	const float W = L.ReportWidth;
	const Color Colors[] = {Highlight,Color(.42f,.91f,.95f),Color(1,.62f,.42f)};
	auto Text = [&](float X, float Y, const FString& Value, Color Tint=Ivory, float Size=13, float Limit=1160)
	{
		Art.Label(Origin+V(X,Y),Value,Size,Tint,0,Limit);
	};
	const FString Purpose = Eval->Axis == 0 ? TR("Mass   /   Persona-conditioned decisions and cost", "Mass   /   페르소나에 따른 결정과 비용")
		: Eval->Axis == 1 ? TR("Sync PCSP   /   Actor + BT and Mass execution", "동기 PCSP   /   Actor + BT와 Mass 실행")
		: TR("Mass + PCSP   /   Sync and batched worker inference", "Mass + PCSP   /   동기 추론과 일괄 작업 스레드 추론");
	Art.Star(Origin+V(35,142),9,0,Highlight);
	Text(55,142,Purpose,Ivory,15,555);
	Art.Label(Origin+V(W-26,142),Eval->Status.IsEmpty() ? TR("Choose a variant to restart the world.", "방식을 고르면 세계를 다시 시작합니다.") : Eval->Status,
		13,Highlight,1,550);
	const float Col[] = {30,266,440,581,728,875,1043};
	const FString Headers[] = {TR("Variant","방식"),TR("Status","상태"),TR("Seconds","시간(초)"),TR("CPU avg","평균 CPU"),TR("FPS avg","평균 FPS"),TR("p95 frame ms","p95 프레임 ms"),TR("Policy us/dec","정책 us/결정")};
	Art.Panel(Origin+V(19,166),{W-38,34},12,Selected,Color::Transparent,0);
	for (int32 I=0; I<7; ++I) { Text(Col[I],183,Headers[I],Muted); }
	double MaxElapsed = 10.0;
	float MaxFPS = 60.f;
	for (int32 Index=0; Index<Eval->VariantCount(); ++Index)
	{
		const float Y = 220+Index*56;
		Art.Line({Origin+V(26,Y+37),Origin+V(W-26,Y+37)},Rule,1);
		Art.Panel(Origin+V(31,Y-5),{10,10},5,Colors[Index],Color::Transparent,0);
		Text(52,Y,CanalText::Variant(Eval->Axis,Index),Colors[Index],14);
		const FPCSPEvaluationResult* Run = Eval->Latest(Index);
		if (!Run || Run->Seconds <= 0.0)
		{
			Text(Col[1],Y,Run ? TR("Waiting", "대기 중") : TR("Not recorded", "기록 없음"),Muted);
			continue;
		}
		Text(Col[1],Y,Run->bComplete ? TR("Complete", "완료") : !Run->InvalidReason.IsEmpty() ? TR("Incomplete", "중단됨") : TR("Recording", "기록 중"));
		Text(Col[2],Y,FString::Printf(TEXT("%.1f"),Run->Seconds));
		Text(Col[3],Y,Run->CPU() >= 0.f ? FString::Printf(TEXT("%.1f%%"),Run->CPU()) : TEXT("N/A"));
		Text(Col[4],Y,FString::Printf(TEXT("%.1f"),Run->FPS()));
		Text(Col[5],Y,FString::Printf(TEXT("%.2f"),Run->P95()));
		Text(Col[6],Y,Run->Decisions > 0 ? FString::Printf(TEXT("%.1f"),Run->PolicyMicros/Run->Decisions) : TEXT("N/A"));
		Text(52,Y+22,Eval->Axis == 2
			? TRF("%.1f decisions/s   /   sync %lld   /   worker %lld   /   result latency %.2f ms   /   inference failures %lld", "초당 결정 %.1f   /   동기 %lld   /   작업 스레드 %lld   /   결과 지연 %.2f ms   /   추론 실패 %lld",
				Run->Decisions / Run->Seconds, Run->Decisions - Run->WorkerDecisions, Run->WorkerDecisions,
				Run->Decisions > 0 ? Run->LatencyMicros / Run->Decisions / 1000.0 : 0, Run->Failures)
			: TRF("%.1f decisions/s   /   action entropy %.2f bits   /   result latency %.2f ms   /   inference failures %lld", "초당 결정 %.1f   /   행동 엔트로피 %.2f비트   /   결과 지연 %.2f ms   /   추론 실패 %lld",
				Run->Decisions / Run->Seconds, Run->Entropy(), Run->Decisions > 0 ? Run->LatencyMicros / Run->Decisions / 1000.0 : 0, Run->Failures), Muted, 12);
		for (const FVector& Point : Run->Plot)
		{
			MaxElapsed = FMath::Max(MaxElapsed, Point.X);
			MaxFPS = FMath::Max(MaxFPS, static_cast<float>(Point.Z));
		}
	}
	if (Eval->Axis == 2 && !Eval->ReplayStatus.IsEmpty()) { Text(30,341,Eval->ReplayStatus,Highlight,12); }
	MaxElapsed = FMath::CeilToDouble(MaxElapsed / 10.0) * 10.0;
	MaxFPS = FMath::CeilToFloat(MaxFPS / 30.f) * 30.f;
	const float FooterY = L.ReportHeight()-65;
	auto Chart = [&](float X, bool CPU)
	{
		const float Left=X+48, Right=X+564, Top=430, Bottom=FooterY-57;
		const float Ceiling=CPU ? 100.f : MaxFPS;
		Text(X,398,CPU ? TR("Process CPU   /   all cores = 100%", "프로세스 CPU   /   모든 코어 = 100%") : TR("FPS   /   wall-clock frames per second", "FPS   /   실제 시간 기준 초당 프레임"),Ivory,14);
		Art.Panel(Origin+V(Left,Top),{Right-Left,Bottom-Top},8,Ink,Color::Transparent,0);
		for (int32 Grid=0; Grid<=2; ++Grid)
		{
			const float Y=FMath::Lerp(Bottom,Top,Grid*.5f);
			Art.Line({Origin+V(Left,Y),Origin+V(Right,Y)},Rule,1,3);
			Art.Label(Origin+V(Left-10,Y),FString::Printf(TEXT("%.0f"),Ceiling*Grid*.5f),12,Muted,1);
		}
		bool HasData=false;
		for (int32 I=0; I<Eval->VariantCount(); ++I)
		{
			const FPCSPEvaluationResult* Run = Eval->Latest(I);
			if (!Run) { continue; }
			TArray<V> Points;
			for (const FVector& Point : Run->Plot)
			{
				const float Value = CPU ? Point.Y : Point.Z;
				if (Value < 0.f) { continue; }
				Points.Add(Origin+V(FMath::Lerp(Left,Right,Point.X/MaxElapsed),
					FMath::Lerp(Bottom,Top,FMath::Clamp(Value/Ceiling,0.f,1.f))));
			}
			if (Points.IsEmpty()) { continue; }
			HasData=true;
			Art.Panel(Points.Last()-V(3,3),{6,6},3,Colors[I],Color::Transparent,0,5);
			if (Points.Num()>=2) { Art.Line(MoveTemp(Points),Colors[I],2,4); }
		}
		if (!HasData) { Art.Label(Origin+V((Left+Right)/2,(Top+Bottom)/2-15),TR("Waiting for samples", "측정값 대기 중"),13,Muted); }
		Text(Left,Bottom+20,TEXT("0s"),Muted,12);
		Art.Label(Origin+V((Left+Right)/2,Bottom+20),TR("Elapsed seconds after warm-up", "준비 운전 뒤 지난 시간(초)"),12,Muted);
		Art.Label(Origin+V(Right,Bottom+20),FString::Printf(TEXT("%.0fs"),MaxElapsed),12,Muted,1);
	};
	Chart(30,true);
	Chart(628,false);
	Text(30,FooterY,Eval->Axis == 0 ? TR("Entropy measures choice diversity. Inspect trajectories and exported counts for persona fidelity.", "엔트로피는 선택이 얼마나 다양한지를 나타냅니다. 페르소나에 충실한지는 따로 봐야 합니다.")
		: Eval->Axis == 1 ? TR("Spawn, rendering and movement also differ between stacks. This comparison cannot isolate BT overhead.", "배치, 렌더링, 이동 방식도 서로 다르므로 BT 비용만 떼어 비교한 값은 아닙니다.")
		: TR("Policy time covers a sync call or amortized worker batch. Latency includes result wait. Live inputs can diverge.", "정책 시간은 동기 호출 또는 일괄 처리를 나눈 값입니다. 지연에는 결과 대기가 들어가고, 입력은 실행마다 달라질 수 있습니다."),Muted,12);
	const IConsoleVariable* VSync = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"));
	const IConsoleVariable* Cap = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"));
	Text(30,FooterY+22,TRF("%s   /   VSync %s   /   FPS cap %.0f   /   %s", "%s   /   수직동기 %s   /   FPS 제한 %.0f   /   %s",
		*(GetWorld()->WorldType == EWorldType::PIE ? TR("CPU includes Editor", "CPU에 에디터 포함") : TR("Whole game process", "게임 프로세스 전체")),
		VSync && VSync->GetInt() != 0 ? *TR("on", "켬") : *TR("off", "끔"), Cap ? Cap->GetFloat() : 0.f,
		*(Perf->HasWriteError() ? TR("CSV WRITE FAILED", "CSV 저장 실패")
			: PCSP_PORTABLE_DEMO ? TR("CSV + JSON in %LOCALAPPDATA%/cnzoi/Saved/PCSP/Evaluation", "CSV와 JSON은 %LOCALAPPDATA%/cnzoi/Saved/PCSP/Evaluation에 저장")
			: TR("CSV + JSON in Saved/PCSP/Evaluation/<series>/", "CSV와 JSON은 Saved/PCSP/Evaluation/<series>/에 저장"))),
		Perf->HasWriteError() ? Colors[2] : Muted,12);
	Text(30,FooterY+44,TR("Each variant restarts with the same seed, population and camera. Repeat across seeds before drawing performance conclusions.", "방식마다 같은 시드, 인원, 시점으로 다시 시작합니다. 결론을 내리려면 여러 시드로 반복해야 합니다."),Muted,12);
	return Layer+6;
}
