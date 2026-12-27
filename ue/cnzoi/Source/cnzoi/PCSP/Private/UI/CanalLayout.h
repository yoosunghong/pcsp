#pragma once

#include "CoreMinimal.h"

// Reference artboard in pixels. Keep Slate graphics and the UMG hit regions identical.
struct FCanalLayout
{
    explicit FCanalLayout(FVector2D Pixels)
        : Scale(FMath::Max(.01, FMath::Min(Pixels.X / 1585., Pixels.Y / 875.))),
          Width(Pixels.X / Scale), Height(Pixels.Y / Scale) {}
    float Scale, Width, Height;

    FVector2D ButtonOrigin(int32 I) const
    {
        return {Width - (I == 0 ? 533 : I == 1 ? 345 : 165), 19};
    }
    FVector2D ButtonSize(int32 I) const { return {I == 0 ? 174. : I == 1 ? 167. : 143., 49}; }
};
