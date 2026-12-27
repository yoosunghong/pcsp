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

    static constexpr float Margin = 23, Top = 98, Rail = 434, ActivityHeight = 240;
    float CardHeight() const { return FMath::Min(775.f, Height - Top - 110); }
    float Right() const { return Width - Margin - Rail; }
    float ActivityY() const { return Height - 110 - ActivityHeight; }
    float PinnedHeight() const { return FMath::Min(CardHeight(), ActivityY() - Top - 16); }
    static constexpr float DockWidth = 954, DockHeight = 56;
    FVector2D Dock() const { return {(Width - DockWidth) * .5, Height - 85}; }
    FVector2D DockButtonSize() const { return {(DockWidth - 44)/5, DockHeight - 10}; }
    FVector2D DockButton(int32 Index) const { return Dock() + FVector2D(22 + Index*DockButtonSize().X, 5); }

    static constexpr float ReportWidth = 1220;
    float ReportX() const { return (Width - ReportWidth) * .5f; }
    float ReportHeight() const { return Height - Top - 110; }
    static int32 VariantCells(int32 Axis) { return Axis == 1 ? 2 : 3; } // Inference also has replay.
    FVector2D CellSize(int32 Count) const { return {CellWidth(Count), Count == 5 ? 42. : 40.}; }
    float CellWidth(int32 Count) const { return (ReportWidth - 52 - (Count-1)*12) / Count; }
    FVector2D Cell(int32 Index, int32 Count) const
    {
        return {ReportX() + 26 + Index*(CellWidth(Count)+12), Top + (Count == 5 ? 18 : 72)};
    }
};
