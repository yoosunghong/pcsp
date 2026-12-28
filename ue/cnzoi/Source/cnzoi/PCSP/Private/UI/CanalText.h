#pragma once

#include "CoreMinimal.h"
#include "PCSPTypes.h"

/** Interface language. Both versions of a string sit side by side where it is drawn. */
namespace CanalText
{
bool Korean();
void SetKorean(bool bKorean);
FString Action(EPCSPActionType Action);
FString Policy(EPCSPPolicyMode Mode);
FString Variant(int32 Axis, int32 Index);
}

#define TR(En, Ko) FString(CanalText::Korean() ? TEXT(Ko) : TEXT(En))
#define TRF(En, Ko, ...) (CanalText::Korean() ? FString::Printf(TEXT(Ko), __VA_ARGS__) : FString::Printf(TEXT(En), __VA_ARGS__))
