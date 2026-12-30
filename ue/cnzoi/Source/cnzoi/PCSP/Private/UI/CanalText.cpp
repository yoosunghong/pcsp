#include "CanalText.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "PCSPAgentDebugViewModel.h"
#include "Sim/PCSPEvaluationSubsystem.h"

namespace
{
const TCHAR* const ConfigSection = TEXT("PCSPDemo");
const TCHAR* const ConfigKey = TEXT("Korean");

bool FirstLanguage()
{
    if (FParse::Param(FCommandLine::Get(), TEXT("DemoEnglish"))) { return false; }
    if (FParse::Param(FCommandLine::Get(), TEXT("DemoKorean"))) { return true; }
    bool bSaved = false;
    if (GConfig && GConfig->GetBool(ConfigSection, ConfigKey, bSaved, GGameUserSettingsIni)) { return bSaved; }
    // Development runs stay in English unless someone switched.
    return PCSP_PORTABLE_DEMO && FPlatformMisc::GetDefaultLocale().StartsWith(TEXT("ko"));
}

bool& Current()
{
    static bool bKorean = FirstLanguage();
    return bKorean;
}
}

bool CanalText::Korean() { return Current(); }

void CanalText::SetKorean(bool bKorean)
{
    Current() = bKorean;
    if (GConfig)
    {
        GConfig->SetBool(ConfigSection, ConfigKey, bKorean, GGameUserSettingsIni);
        GConfig->Flush(false, GGameUserSettingsIni);
    }
}

FString CanalText::Action(EPCSPActionType Action)
{
    static const TCHAR* const Names[] = {
        TEXT("간단히 먹기"), TEXT("천천히 식사"), TEXT("혼자 쉬기"), TEXT("함께 쉬기"),
        TEXT("집중 업무"), TEXT("업무 계획"), TEXT("깊이 공부"), TEXT("가볍게 배우기"),
        TEXT("혼자 운동"), TEXT("함께 운동"), TEXT("간단히 씻기"), TEXT("꼼꼼히 씻기"),
        TEXT("먼저 말 걸기"), TEXT("대화에 응하기"), TEXT("실내 여가"), TEXT("야외 여가"),
        TEXT("필수품 사기"), TEXT("거리 둘러보기"), TEXT("사람 구경"), TEXT("생각에 잠기기") };
    static_assert(UE_ARRAY_COUNT(Names) == static_cast<int32>(EPCSPActionType::None));
    const int32 Index = static_cast<int32>(Action);
    if (Korean() && Index < UE_ARRAY_COUNT(Names)) { return Names[Index]; }
    return FName::NameToDisplayString(UPCSPAgentDebugViewModel::ActionDisplayName(Action), false);
}

FString CanalText::Policy(EPCSPPolicyMode Mode)
{
    return Mode == EPCSPPolicyMode::BTOnly ? TR("Needs rules", "욕구 규칙")
        : Mode == EPCSPPolicyMode::HybridNoPersona ? TR("Persona off", "페르소나 끔")
        : TR("Persona on", "페르소나 켬");
}

FString CanalText::Variant(int32 Axis, int32 Index)
{
    if (!Korean()) { return UPCSPEvaluationSubsystem::VariantName(Axis, Index); }
    if (Axis == 0) { return Index == 0 ? TEXT("PCSP / 페르소나") : Index == 1 ? TEXT("욕구 규칙") : TEXT("페르소나 없음"); }
    if (Axis == 1) { return UPCSPEvaluationSubsystem::VariantName(Axis, Index); }
    return Index == 0 ? TEXT("개별 동기") : TEXT("일괄 / 비동기");
}
