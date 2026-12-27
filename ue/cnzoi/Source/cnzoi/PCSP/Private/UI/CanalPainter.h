#pragma once

#include "CoreMinimal.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

namespace CanalHUD
{
using V = FVector2D;
using Color = FLinearColor;
const Color Ink(.011f,.008f,.025f,.82f);
const Color Ivory(.98f,.94f,1.f);
const Color Lilac(.76f,.48f,1.f,.86f);
const Color Rim(.76f,.65f,.87f,.68f);

const Color Surface(.016f,.011f,.036f,.91f);
const Color Muted(.68f,.62f,.79f);
const Color Rule(.71f,.56f,.99f,.27f);
const Color Highlight(.83f,.62f,1.f);
const Color Selected(.105f,.053f,.205f,.95f);
const Color Hovered(.15f,.085f,.24f,.96f);

struct FPainter
{
    const FGeometry& Geometry;
    FSlateWindowElementList& Elements;
    int32 Base;
    float Unit;

    FPaintGeometry Rect(V Pos, V Size) const
    {
        return Geometry.ToPaintGeometry(Size * Unit, FSlateLayoutTransform(Pos * Unit));
    }

    void Panel(V Pos, V Size, float Radius, Color Fill, Color Edge, float Border=1, int32 Z=2) const
    {
        const FSlateRoundedBoxBrush Brush(Fill, Radius*Unit, Edge, Border*Unit);
        FSlateDrawElement::MakeBox(Elements, Base+Z, Rect(Pos, Size), &Brush, ESlateDrawEffect::None, Fill);
    }

    void Glow(V Pos, V Size, float Strength=1) const
    {
        for (int32 I=5; I>0; --I)
        {
            const float Offset = I*2.f;
            Panel(Pos-V(Offset,Offset), Size+V(2*Offset,2*Offset), Size.Y*.5+Offset,
                Color(.44f,.15f,1.f,Strength*.015f), Color(.51f,.2f,1.f,Strength*.055f), Offset, 1);
        }
    }

    void Line(TArray<V> Path, Color Tint=Ivory, float Weight=1.4f, int32 Z=5) const
    {
        for (V& Point : Path) { Point *= Unit; }
        FSlateDrawElement::MakeLines(Elements, Base+Z, Geometry.ToPaintGeometry(),
            Path, ESlateDrawEffect::None, Tint, true, Weight*Unit);
    }

    void Arc(V Centre, float Radius, Color Tint, float Weight=1.2f, float Start=0, float Span=360) const
    {
        TArray<V> Path;
        const int32 Steps = FMath::Max(12, FMath::CeilToInt(Radius*Span/200.f));
        for (int32 I=0; I<=Steps; ++I)
        {
            const float A = FMath::DegreesToRadians(Start+Span*I/Steps);
            Path.Add(Centre+V(FMath::Cos(A), FMath::Sin(A))*Radius);
        }
        Line(MoveTemp(Path), Tint, Weight);
    }

    void Label(V Centre, const FString& Text, float Size=14.6f, Color Tint=Ivory, float Align=.5f, float MaxWidth=0) const
    {
        auto Font = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), FMath::Max(1,FMath::RoundToInt(Size*Unit)));
        const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
        V Extent(Measure->Measure(Text, Font));
        if (MaxWidth > 0 && Extent.X > MaxWidth*Unit)
        {
            Font.Size = FMath::Max(1, FMath::FloorToInt(Font.Size*MaxWidth*Unit/Extent.X));
            Extent = V(Measure->Measure(Text, Font));
        }
        FSlateDrawElement::MakeText(Elements, Base+6,
            Geometry.ToPaintGeometry(Extent, FSlateLayoutTransform(Centre*Unit - V(Extent.X*Align,Extent.Y*.5))),
            Text, Font, ESlateDrawEffect::None, Tint);
    }

    void Star(V C, float R, float Degrees, Color Tint) const
    {
        TArray<V> Points;
        for (int I=0; I<=8; ++I)
        {
            const float A = FMath::DegreesToRadians(Degrees + I*45.f);
            Points.Add(C + V(FMath::Cos(A), FMath::Sin(A)) * (I%2 ? .30f*R : R));
        }
        Line(MoveTemp(Points), Tint, 1.4f);
    }

    void Heading(V Origin, float Width, const FString& Title, const FString& Detail) const
    {
        Star(Origin+V(29,29), 9, 0, Highlight);
        Label(Origin+V(49,29), Title, 16, Ivory, 0);
        Label(Origin+V(Width-23,29), Detail, 12.5f, Highlight, 1);
        Line({Origin+V(22,55), Origin+V(Width-22,55)}, Rule, 1);
    }

    void Meter(V Origin, float Width, float Fraction, Color Tint) const
    {
        Panel(Origin,{Width,7},3.5f,Rule,Color::Transparent,0,3);
        if (Fraction <= 0) { return; }
        const float Fill = Width*FMath::Min(Fraction,1.f);
        Panel(Origin,{Fill,7},FMath::Min(3.5f,Fill*.5f),Tint,Color::Transparent,0,4);
    }

    void Ribbon(V Origin, float Width, float Height) const
    {
        Glow(Origin,{Width,Height},.92f);
        Panel(Origin,{Width,Height},Height*.5f,Ink,Lilac,1.35f);
        for (float X : {0.f, Width})
        {
            const V Edge = Origin+V(X,Height*.5f);
            Glow(Edge-V(5,5),{10,10},1.55f);
            Star(Edge,7,0,Lilac);
            Line({Edge-V(14,0),Edge+V(14,0)},Lilac,1);
        }
    }
};
}
