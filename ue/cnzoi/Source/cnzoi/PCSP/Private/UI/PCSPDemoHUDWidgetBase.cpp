#include "UI/PCSPDemoHUDWidgetBase.h"
#include "CanalWeather.h"
#include "CanalLayout.h"
#include "CanalPainter.h"
#include "CanalText.h"

#include "Agent/PCSPAgentCharacter.h"
#include "Agent/PCSPDemoPlayerController.h"
#include "Affordance/PCSPAffordanceZone.h"
#include "Components/PCSPTrajectoryLogComponent.h"
#include "Inference/PCSPPolicySubsystem.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/PanelWidget.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/ScrollBox.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "Rendering/DrawElements.h"
#include "AIController.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "TimerManager.h"
#include "Mass/PCSPMassSpawner.h"
#include "UObject/UnrealType.h"
#include "Sim/PCSPPerfSamplerSubsystem.h"
#include "Styling/CoreStyle.h"
#include "HAL/IConsoleManager.h"

namespace
{
	constexpr int32 ActionCount = static_cast<int32>(EPCSPActionType::None);

	FLinearColor ActionColor(const EPCSPActionType Action)
	{
		return PCSPVisualization::CategoryColor(UPCSPPolicySubsystem::ActionToCategory(Action));
	}

	/** `PCSP.Zone.Social.Hub03` reads as `Hub03` in a card this narrow. */
	FString ZoneTagLeaf(const FGameplayTag& Tag)
	{
		const FString Full = Tag.ToString();
		int32 LastDot = INDEX_NONE;
		return Full.FindLastChar(TEXT('.'), LastDot) ? Full.RightChop(LastDot + 1) : Full;
	}

	/** Trims to a word boundary so a wrapped paragraph cannot outgrow its card. */
	FString ElideAtWord(const FString& Text, const int32 MaxLength)
	{
		if (Text.Len() <= MaxLength) { return Text; }
		FString Clipped = Text.Left(MaxLength);
		int32 LastSpace = INDEX_NONE;
		if (Clipped.FindLastChar(TEXT(' '), LastSpace) && LastSpace > MaxLength / 2)
		{
			Clipped = Clipped.Left(LastSpace);
		}
		return Clipped.TrimEnd() + TEXT("...");
	}

	void SetTextIfPresent(const UPCSPDemoHUDWidgetBase* Hud, const FName Name, const FString& Value)
	{
		if (UTextBlock* Text = Cast<UTextBlock>(Hud->FindWidget(Name)))
		{
			Text->SetText(FText::FromString(Value));
		}
	}

	// One place for the HUD's visual language. The authored WBP assets keep their
	// structure and child names; the native view owns colour, type scale, chrome,
	// and placement so the eight cards read as a single system.
	namespace HudStyle
	{
		const FLinearColor PanelFill = CanalHUD::Surface;
		const FLinearColor PanelOutline = CanalHUD::Rim;
		const FLinearColor Accent = CanalHUD::Highlight;
		const FLinearColor TextPrimary = CanalHUD::Ivory;
		const FLinearColor TextSecondary = CanalHUD::Muted;
		const FLinearColor BarTrack = CanalHUD::Rule;

		constexpr float CornerRadius = 21.f;
		constexpr int32 TitleSize = 15;
		constexpr int32 LabelSize = 14;
		constexpr int32 ValueSize = 16;
		constexpr int32 RowSize = 15;
		constexpr float BarHeight = 10.f;
		constexpr int32 ButtonLabelSize = 12;

		FSlateBrush MakePanelBrush()
		{
			FSlateBrush Brush;
			Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
			Brush.TintColor = FSlateColor(PanelFill);
			Brush.OutlineSettings = FSlateBrushOutlineSettings(
				CornerRadius, FSlateColor(PanelOutline), 1.f);
			return Brush;
		}

		FSlateBrush MakeButtonBrush(const FLinearColor& Fill)
		{
			FSlateBrush Brush;
			Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
			Brush.TintColor = FSlateColor(Fill);
			Brush.OutlineSettings = FSlateBrushOutlineSettings(
				16.f, FSlateColor(PanelOutline), 1.f);
			return Brush;
		}

		FSlateBrush MakeBarBrush(const FLinearColor& Color)
		{
			FSlateBrush Brush;
			Brush.DrawAs = ESlateBrushDrawType::RoundedBox;
			Brush.TintColor = FSlateColor(Color);
			Brush.OutlineSettings = FSlateBrushOutlineSettings(BarHeight * 0.5f);
			return Brush;
		}

		/** Dark track plus a saturated fill; the stock style washed out at this size. */
		void StyleBar(UProgressBar& Bar, const FLinearColor& FillColor)
		{
			FProgressBarStyle Style = Bar.GetWidgetStyle();
			Style.BackgroundImage = MakeBarBrush(BarTrack);
			Style.FillImage = MakeBarBrush(FLinearColor::White);
			Bar.SetWidgetStyle(Style);
			Bar.SetFillColorAndOpacity(FillColor);
		}

		void SetFontSize(UTextBlock& Text, const int32 Size)
		{
			FSlateFontInfo Font = Text.GetFont();
			Font.Size = Size;
			Text.SetFont(Font);
		}

		/** Uppercase headings are the authored convention, so they identify titles. */
		bool LooksLikeTitle(const FString& Label)
		{
			return Label.Len() > 3 && Label == Label.ToUpper() && Label != Label.ToLower();
		}
	}

	void SetCompactFont(UTextBlock* Text, const int32 Size = HudStyle::LabelSize)
	{
		HudStyle::SetFontSize(*Text, Size);
	}

	/** Where each authored card sits. Designed against 1920x1080; anchors carry it. */
	struct FHudPanelPlacement
	{
		const TCHAR* ClassName;
		FVector2D Anchor;
		FVector2D Alignment;
		FVector2D Position;
		FVector2D Size;
	};

	const FHudPanelPlacement HudPanelPlacements[] = {
		// Left rail, top to bottom: the decision pipeline, then the two list-shaped
		// cards stacked underneath, then the selected NPC filling the bottom.
		{TEXT("WBP_PCSPDecisionStack_C"),   {0.f, 0.f}, {0.f, 0.f}, {20.f, 20.f},   {430.f, 210.f}},
		{TEXT("WBP_PCSPNeedsBars_C"),       {0.f, 0.f}, {0.f, 0.f}, {20.f, 242.f},  {430.f, 240.f}},
		{TEXT("WBP_PCSPTrajectoryStrip_C"), {0.f, 0.f}, {0.f, 0.f}, {20.f, 494.f},  {430.f, 240.f}},
		// Right rail: population-level readouts, never per-agent.
		{TEXT("WBP_PCSPZoneLegend_C"),      {1.f, 0.f}, {1.f, 0.f}, {-20.f, 20.f},  {470.f, 268.f}},
		{TEXT("WBP_PCSPAffordancePanel_C"), {1.f, 0.f}, {1.f, 0.f}, {-20.f, 300.f}, {470.f, 148.f}},
		{TEXT("WBP_PCSPSocialPanel_C"),     {1.f, 0.f}, {1.f, 0.f}, {-20.f, 460.f}, {470.f, 104.f}},
		// Persona card takes the bottom-left corner the retired run badge freed up,
		// flush with the rail above it. It keeps its width because the description is
		// a paragraph of prose: at rail width it would wrap to six lines.
		{TEXT("WBP_PCSPAgnetCard_C"),       {0.f, 1.f}, {0.f, 1.f}, {20.f, -20.f},  {940.f, 322.f}},
	};

	/**
	 * Cards the native view no longer places. The run badge repeated the population
	 * counts already on the zone legend and the pipeline caption already on the
	 * decision stack, and cost the left rail its top 76 px to do it.
	 */
	const TCHAR* RetiredHudPanels[] = { TEXT("WBP_PCSPSmallRunBadge_C") };

	/**
	 * Places the authored cards on a two-rail grid. The assets were laid out
	 * independently of one another, which left the screen scattered with no reading
	 * order; this rewrites only their canvas slots, never their contents.
	 */
	void ApplyHudLayout(UWidgetTree* Tree)
	{
		if (!Tree) { return; }
		TArray<UWidget*> Widgets;
		Tree->GetAllWidgets(Widgets);
		for (UWidget* Widget : Widgets)
		{
			UCanvasPanelSlot* CanvasSlot = Cast<UCanvasPanelSlot>(Widget->Slot);
			if (!CanvasSlot || !Widget->IsA<UUserWidget>()) { continue; }
			const FString ClassName = Widget->GetClass()->GetName();
			bool bRetired = false;
			for (const TCHAR* Retired : RetiredHudPanels)
			{
				bRetired |= ClassName == Retired;
			}
			if (bRetired)
			{
				Widget->SetVisibility(ESlateVisibility::Collapsed);
				continue;
			}
			for (const FHudPanelPlacement& Placement : HudPanelPlacements)
			{
				if (ClassName != Placement.ClassName) { continue; }
				CanvasSlot->SetAutoSize(false);
				CanvasSlot->SetAnchors(FAnchors(Placement.Anchor.X, Placement.Anchor.Y));
				CanvasSlot->SetAlignment(Placement.Alignment);
				CanvasSlot->SetOffsets(FMargin(Placement.Position.X, Placement.Position.Y,
					Placement.Size.X, Placement.Size.Y));
				break;
			}
		}
	}

	/**
	 * The authored persona card weights its rows by fill, so as soon as the
	 * description wraps to a second line it overruns its slot and paints across the
	 * zone row beneath it. Auto-sizing every row makes each one exactly as tall as
	 * its own content; only the decision list absorbs whatever height is left.
	 */
	void ApplyPersonaCardLayout(const UPCSPDemoHUDWidgetBase& Hud)
	{
		UWidget* PersonaText = Hud.FindWidget(TEXT("T_PersonaText"));
		UPanelWidget* Column = PersonaText ? PersonaText->GetParent() : nullptr;
		if (!Column) { return; }
		for (UWidget* Child : Column->GetAllChildren())
		{
			UVerticalBoxSlot* Slot = Child ? Cast<UVerticalBoxSlot>(Child->Slot) : nullptr;
			if (!Slot) { continue; }
			const bool bStretches = Child->GetName().StartsWith(TEXT("VB_"));
			Slot->SetSize(FSlateChildSize(bStretches
				? ESlateSizeRule::Fill : ESlateSizeRule::Automatic));
			// Left-align the button so it shrinks to its label instead of spanning
			// the card; everything else is text that should use the full width.
			Slot->SetHorizontalAlignment(Child->IsA<UButton>() ? HAlign_Left : HAlign_Fill);
			Slot->SetPadding(FMargin(0.f, 0.f, 0.f, 5.f));
		}
	}

	/**
	 * The authored follow toggle is a full-width stock button, which at card width
	 * reads as the card's primary content rather than one control on it. Black chip,
	 * content-width, smaller label.
	 */
	void StyleCameraButton(UButton& Button)
	{
		FButtonStyle Style = Button.GetStyle();
		Style.Normal = HudStyle::MakeButtonBrush(HudStyle::PanelFill);
		Style.Hovered = HudStyle::MakeButtonBrush(CanalHUD::Hovered);
		Style.Pressed = HudStyle::MakeButtonBrush(CanalHUD::Selected);
		Style.Disabled = HudStyle::MakeButtonBrush(FLinearColor(0.f, 0.f, 0.f, 0.45f));
		// The stock 8 px vertical padding is most of the button's height at this
		// label size, so it has to come down with the font.
		Style.NormalPadding = FMargin(12.f, 3.f);
		Style.PressedPadding = FMargin(12.f, 3.f);
		Button.SetStyle(Style);

		for (UWidget* Child : Button.GetAllChildren())
		{
			if (UTextBlock* Label = Cast<UTextBlock>(Child))
			{
				HudStyle::SetFontSize(*Label, HudStyle::ButtonLabelSize);
				Label->SetColorAndOpacity(FSlateColor(HudStyle::TextPrimary));
			}
		}
	}

	void StyleHudTree(UWidgetTree* Tree, const bool bMassPopulation)
	{
		if (!Tree) { return; }
		const UUserWidget* Owner = Cast<UUserWidget>(Tree->GetOuter());
		const bool bDecisionStack = Owner
			&& Owner->GetClass()->GetName() == TEXT("WBP_PCSPDecisionStack_C");
		TArray<UWidget*> Widgets;
		Tree->GetAllWidgets(Widgets);
		for (UWidget* Widget : Widgets)
		{
			if (UTextBlock* Text = Cast<UTextBlock>(Widget))
			{
				// The stock 24-point text overflows the authored cards even at 1080p.
				// Size by role rather than uniformly, so titles, labels, and values are
				// distinguishable instead of one undifferentiated block.
				const FString Label = Text->GetText().ToString();
				const bool bTitle = HudStyle::LooksLikeTitle(Label);
				const bool bNarrow = bDecisionStack && Text->GetName().EndsWith(TEXT("State"));
				HudStyle::SetFontSize(*Text, bTitle ? HudStyle::TitleSize
					: bNarrow ? HudStyle::LabelSize : HudStyle::ValueSize);
				Text->SetColorAndOpacity(FSlateColor(bTitle ? HudStyle::Accent
					: Text->GetName().EndsWith(TEXT("Label")) ? HudStyle::TextSecondary
					: HudStyle::TextPrimary));
				if (bDecisionStack && Label == TEXT("AffordanceTarget"))
				{
					Text->SetText(FText::FromString(TEXT("Target")));
				}
				// The crowd runs the policy directly rather than through a Behavior
				// Tree, and keeps a bounded decision ring rather than mirroring the
				// JSONL log. Both authored captions would otherwise be wrong - but
				// neither replacement names the backend, which the viewer cannot act
				// on and does not need.
				if (bMassPopulation && Label.Contains(TEXT("BEHAVIOR TREE")))
				{
					Text->SetText(FText::FromString(TEXT("PERSONA POLICY  >  DECISION  >  AFFORDANCE")));
				}
				if (bMassPopulation && Label.Contains(TEXT("LIVE JSONL MIRROR")))
				{
					Text->SetText(FText::FromString(TEXT("RECENT DECISIONS")));
				}
				if (Label.Contains(TEXT("AFFORDANCE TARGET")))
				{
					Text->SetText(FText::FromString(TEXT("WHERE THIS NPC IS HEADING")));
				}
				if (Label.Contains(TEXT("SOCIAL CONTEXT")))
				{
					Text->SetText(FText::FromString(TEXT("WHO IS AROUND THIS NPC")));
				}
			}
			if (UBorder* Border = Cast<UBorder>(Widget))
			{
				// Authored cards are flat, borderless, fully opaque fills. Give every
				// one the same translucent rounded box so they read as panels and the
				// district stays visible behind them.
				if (!Border->Background.GetResourceObject())
				{
					Border->SetBrush(HudStyle::MakePanelBrush());
				}
			}
			if (UImage* Image = Cast<UImage>(Widget))
			{
				if (Image->GetBrush().GetResourceObject()) { continue; }
				// Only a layered container stacks a background behind its content. In
				// a box, child 0 is the first item in the row - the decision stack's
				// unassigned step icons live there, and painting them turned them into
				// visible squares.
				const UPanelWidget* Parent = Image->GetParent();
				const bool bBackgroundLayer = Parent
					&& (Parent->IsA<UOverlay>() || Parent->IsA<UCanvasPanel>())
					&& Parent->GetChildrenCount() > 1
					&& Parent->GetChildIndex(Image) == 0;
				if (bBackgroundLayer)
				{
					Image->SetBrush(HudStyle::MakePanelBrush());
				}
				else
				{
					// Unassigned icons and the legacy flow card's diagram placeholder.
					// Do not draw their fallback rectangles.
					Image->SetVisibility(ESlateVisibility::Collapsed);
				}
			}
			if (UProgressBar* Bar = Cast<UProgressBar>(Widget))
			{
				HudStyle::StyleBar(*Bar, HudStyle::Accent);
			}
			if (UUserWidget* Child = Cast<UUserWidget>(Widget))
			{
				StyleHudTree(Child->WidgetTree, bMassPopulation);
			}
		}
	}
}

void UPCSPDemoHUDWidgetBase::NativeConstruct()
{
	// The authored WBP fills the viewport. If the UserWidget/root canvas remain
	// Visible, Slate registers that empty canvas as a hit-test target and packaged
	// GameAndUI input can consume world clicks before the PlayerController sees
	// LeftMouseButton. Keep real children (buttons/scroll boxes) interactive while
	// allowing clicks through every unoccupied HUD region to select NPCs.
	SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	if (UWidget* RootWidget = GetRootWidget())
	{
		RootWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}

	DemoController = Cast<APCSPDemoPlayerController>(GetOwningPlayer());
	if (!DemoController && GetWorld())
	{
		DemoController = Cast<APCSPDemoPlayerController>(GetWorld()->GetFirstPlayerController());
		if (DemoController) { SetOwningPlayer(DemoController); }
	}
	if (DemoController) { DemoController->DemoHud = this; }
	if (!FallbackViewModel) { FallbackViewModel = NewObject<UPCSPAgentDebugViewModel>(this); }
	UPCSPAgentDebugViewModel* BoundViewModel = DemoController
		? DemoController->GetViewModel() : FallbackViewModel.Get();
	// Legacy WBP_PCSPDemoHUD owns a Blueprint-local ViewModel variable and a
	// RefreshSnapshot timer. Bind it before Super invokes Blueprint Construct.
	FObjectPropertyBase* LegacyProperty = FindFProperty<FObjectPropertyBase>(GetClass(), TEXT("ViewModel"));
	if (LegacyProperty && BoundViewModel->IsA(LegacyProperty->PropertyClass))
	{
		LegacyProperty->SetObjectPropertyValue_InContainer(this, BoundViewModel);
	}
	Super::NativeConstruct();
	if (LegacyProperty && BoundViewModel->IsA(LegacyProperty->PropertyClass))
	{
		LegacyProperty->SetObjectPropertyValue_InContainer(this, BoundViewModel);
	}
	UE_LOG(LogTemp, Log, TEXT("PCSPDemoHUD: native construct controller=%s legacy_viewmodel=%s"),
		*GetNameSafe(DemoController), *GetNameSafe(BoundViewModel));
	if (DemoController)
	{
		DemoController->OnObservedAgentChanged.AddUObject(this, &UPCSPDemoHUDWidgetBase::HandleObservedAgentChanged);
		DemoController->OnHudToggle.AddUObject(this, &UPCSPDemoHUDWidgetBase::HandleHudToggle);
	}
	if (UButton* CameraButton = FindTypedWidget<UButton>(TEXT("Btn_ToggleCamera")))
	{
		CameraButton->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::HandleCameraButtonClicked);
		StyleCameraButton(*CameraButton);
	}
	const bool bMassPopulation = GetWorld() && TActorIterator<APCSPMassSpawner>(GetWorld());
	ApplyHudLayout(WidgetTree);
	StyleHudTree(WidgetTree, bMassPopulation);
	for (const FName Retired : { FName(TEXT("T_CameraMode")), FName(TEXT("T_SelectionHint")) })
	{
		if (UWidget* Widget = FindWidgetRecursive(Retired))
		{
			Widget->SetVisibility(ESlateVisibility::Collapsed);
		}
	}
	BuildPolicyBadge();
	BuildPortfolioView();
	if (const auto* Eval = GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>()) { bShowPerformance = Eval->bShowHUD; }
	// The persona description is authored prose, not a label; without wrapping it
	// runs past the card no matter how wide the card is.
	if (UTextBlock* PersonaText = FindTypedWidget<UTextBlock>(TEXT("T_PersonaText")))
	{
		PersonaText->SetAutoWrapText(true);
	}
	ApplyPersonaCardLayout(*this);

	RefreshHud();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(RefreshTimer, this,
			&UPCSPDemoHUDWidgetBase::RefreshHud, 1.f / FMath::Max(1.f, RefreshHz), true);
	}
}

void UPCSPDemoHUDWidgetBase::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		// Also clear Blueprint-owned SetTimerByFunctionName delegates. Clearing
		// only RefreshTimer left RefreshSnapshot running during PIE teardown.
		World->GetTimerManager().ClearAllTimersForObject(this);
	}
	if (DemoController)
	{
		DemoController->OnObservedAgentChanged.RemoveAll(this);
		DemoController->OnHudToggle.RemoveAll(this);
	}
	Super::NativeDestruct();
}

void UPCSPDemoHUDWidgetBase::RefreshHud()
{
	if (!DemoController)
	{
		DemoController = Cast<APCSPDemoPlayerController>(GetOwningPlayer());
	}
	if (DemoController && DemoController->GetViewModel())
	{
		AgentSnapshot = DemoController->GetViewModel()->BuildSnapshot(32);
	}
	GatherRunSnapshot();
	ApplyDefaultPresentation();
	ReceiveHudDataUpdated(AgentSnapshot, RunSnapshot);
	RefreshPortfolioView();
}

void UPCSPDemoHUDWidgetBase::PinComparison()
{
	if (AgentSnapshot.PersonaId <= 0) { return; }
	PinnedSnapshot = AgentSnapshot;
	if (PinnedEvidence.Scroll) { PinnedEvidence.Scroll->ScrollToStart(); }
	PinnedAtSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	RefreshPortfolioView();
}

void UPCSPDemoHUDWidgetBase::ClearComparison()
{
	PinnedSnapshot = FPCSPHudAgentSnapshot();
	RefreshPortfolioView();
}

void UPCSPDemoHUDWidgetBase::ToggleDetails()
{
	bShowPerformance = false;
	bShowDetails = !bShowDetails;
	RefreshHud();
}

void UPCSPDemoHUDWidgetBase::TogglePerformance()
{
	ShowPerformance(!bShowPerformance);
}

void UPCSPDemoHUDWidgetBase::ShowPerformance(bool bShow)
{
	if (bShowPerformance && !bShow && DemoController) { DemoController->LeaveEvaluationCamera(); }
	bShowPerformance = bShow;
	bShowDetails = false;
	RefreshHud();
}

// A clicked button keeps the keyboard, and Tab or Space would then act on it instead of the game.
void UPCSPDemoHUDWidgetBase::ReturnFocus()
{
	// Every real button reports here first.
	ACanalWeather::PlayInterface(this, TEXT("Click"), .4f);
	UWidgetBlueprintLibrary::SetFocusToGameViewport();
}
void UPCSPDemoHUDWidgetBase::MenuToggle() { DemoController->ToggleMenu(); }
void UPCSPDemoHUDWidgetBase::MenuObserve() { DemoController->ShowView(0); }
void UPCSPDemoHUDWidgetBase::MenuWalk() { DemoController->ShowView(1); }
void UPCSPDemoHUDWidgetBase::MenuCompare() { DemoController->ShowView(2); }
void UPCSPDemoHUDWidgetBase::MenuPerformance() { DemoController->ShowView(3); }
void UPCSPDemoHUDWidgetBase::MenuPolicy() { DemoController->HandleCyclePolicyMode(); }
void UPCSPDemoHUDWidgetBase::MenuQuality() { DemoController->CycleQuality(); }
void UPCSPDemoHUDWidgetBase::MenuLanguage() { DemoController->ToggleLanguage(); }
void UPCSPDemoHUDWidgetBase::MenuPause() { DemoController->TogglePause(); }
void UPCSPDemoHUDWidgetBase::MenuRestart() { DemoController->RestartDemo(); }
void UPCSPDemoHUDWidgetBase::MenuQuit() { DemoController->QuitDemo(); }

void UPCSPDemoHUDWidgetBase::EvaluatePersona()
{
	GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>()->SelectAxis(0); RefreshHud();
}
void UPCSPDemoHUDWidgetBase::EvaluateArchitecture()
{
	GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>()->SelectAxis(1); RefreshHud();
}
void UPCSPDemoHUDWidgetBase::EvaluateInference()
{
	GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>()->SelectAxis(2); RefreshHud();
}
void UPCSPDemoHUDWidgetBase::EvaluationCount()
{
	GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>()->CycleCount(); RefreshHud();
}
void UPCSPDemoHUDWidgetBase::EvaluationSeed()
{
	GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>()->CycleSeed(); RefreshHud();
}
void UPCSPDemoHUDWidgetBase::EvaluationVariant0() { GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>()->StartVariant(0); }
void UPCSPDemoHUDWidgetBase::EvaluationVariant1() { GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>()->StartVariant(1); }
void UPCSPDemoHUDWidgetBase::EvaluationVariant2()
{
	auto* Eval = GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>();
	if (Eval->Axis == 2)
	{
		GetWorld()->GetSubsystem<UPCSPPerfSamplerSubsystem>()->StopEvaluationForReplay();
		Eval->ReplayStatus = GetWorld()->GetSubsystem<UPCSPPolicySubsystem>()->RunFixedInputReplay();
		RefreshHud();
	}
	else { Eval->StartVariant(2); }
}

void UPCSPDemoHUDWidgetBase::RecordPCSP()
{
	if (auto* Perf = GetWorld()->GetSubsystem<UPCSPPerfSamplerSubsystem>()) { Perf->SelectMode(EPCSPPolicyMode::HybridPCSP); }
	bShowPerformance = true;
	RefreshHud();
}

void UPCSPDemoHUDWidgetBase::RecordBTOnly()
{
	if (auto* Perf = GetWorld()->GetSubsystem<UPCSPPerfSamplerSubsystem>()) { Perf->SelectMode(EPCSPPolicyMode::BTOnly); }
	bShowPerformance = true;
	RefreshHud();
}

void UPCSPDemoHUDWidgetBase::RecordNoPersona()
{
	if (auto* Perf = GetWorld()->GetSubsystem<UPCSPPerfSamplerSubsystem>()) { Perf->SelectMode(EPCSPPolicyMode::HybridNoPersona); }
	bShowPerformance = true;
	RefreshHud();
}

void UPCSPDemoHUDWidgetBase::BuildPortfolioView()
{
	UCanvasPanel* Root = Cast<UCanvasPanel>(GetRootWidget());
	if (!Root || PortfolioCanvas) { return; }
	PortfolioCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("PortfolioCanvas"));
	PortfolioCanvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	UCanvasPanelSlot* CanvasSlot = Root->AddChildToCanvas(PortfolioCanvas);
	CanvasSlot->SetZOrder(20);
	PortfolioCanvas->SetRenderTransformPivot(FVector2D::ZeroVector);

	// GameAndUI gives Slate the first chance to handle a mouse press. In a
	// packaged build the viewport-sized WBP still owns the pointer route even
	// when its empty canvas is self-hit-test-invisible, so the controller's
	// legacy LeftMouse binding is not guaranteed to fire. This transparent,
	// lowest-Z button deliberately handles empty HUD space and forwards the
	// current cursor position to the same world/Mass picking implementation.
	// Real HUD controls are added later at Z=0 and remain above this surface.
	UButton* WorldClickSurface = WidgetTree->ConstructWidget<UButton>(
		UButton::StaticClass(), TEXT("WorldClickSurface"));
	WorldClickSurface->SetBackgroundColor(FLinearColor::Transparent);
	WorldClickSurface->OnClicked.AddUniqueDynamic(
		this, &UPCSPDemoHUDWidgetBase::HandleWorldClickSurfaceClicked);
	if (UCanvasPanelSlot* ClickSlot = PortfolioCanvas->AddChildToCanvas(WorldClickSurface))
	{
		ClickSlot->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		ClickSlot->SetOffsets(FMargin(0.f));
		ClickSlot->SetZOrder(-100);
	}

	// Keep text in UMG for wrapping, fallback fonts and wheel scrolling. The
	// fixed header and need meters are painted outside the scroll region.
	auto AddCard = [this](FName Name, FPCSPResidentCard& Card)
	{
		Card.Frame = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), Name);
		Card.Frame->SetBrush(HudStyle::MakePanelBrush());
		Card.Scroll = WidgetTree->ConstructWidget<UScrollBox>();
		Card.Scroll->SetScrollbarThickness({4,4});
		Card.Scroll->SetScrollbarPadding(FMargin(6,0,0,0));
		auto* Column = WidgetTree->ConstructWidget<UVerticalBox>();
		auto Section = [&](FLinearColor Tint)
		{
			auto* Text = WidgetTree->ConstructWidget<UTextBlock>();
			Text->SetFont(FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 14));
			Text->SetAutoWrapText(true);
			Text->SetColorAndOpacity(FSlateColor(Tint));
			Column->AddChildToVerticalBox(Text)->SetPadding(FMargin(0,0,0,12));
			return Text;
		};
		Card.Action = Section(CanalHUD::Highlight);
		Card.Target = Section(CanalHUD::Ivory);
		Card.Portrait = Section(CanalHUD::Ivory);
		Card.History = Section(CanalHUD::Muted);
		Card.Note = Section(CanalHUD::Muted);
		Card.Scroll->AddChild(Column);
		Card.Frame->AddChild(Card.Scroll);
		PortfolioCanvas->AddChildToCanvas(Card.Frame);
	};
	AddCard(TEXT("SelectedEvidenceCard"), SelectedEvidence);
	AddCard(TEXT("PinnedEvidenceCard"), PinnedEvidence);
	PerformanceBackground = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PerformanceBackground"));
	PerformanceBackground->SetBrush(HudStyle::MakePanelBrush());
	PortfolioCanvas->AddChildToCanvas(PerformanceBackground);

	// Slate draws the complete control, including keyboard focus and disabled
	// states. Keep the real UMG buttons for input routing and accessible labels.
	auto AddButton = [this](TObjectPtr<UButton>& Control, FName Name, const TCHAR* Label)
	{
		Control = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
		auto* Caption = WidgetTree->ConstructWidget<UTextBlock>();
		Caption->SetText(FText::FromString(Label));
		Control->AddChild(Caption);
		Caption->SetRenderOpacity(0.f);
		Control->SetBackgroundColor(FLinearColor::Transparent);
		PortfolioCanvas->AddChildToCanvas(Control);
		Control->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::ReturnFocus);
		return Control.Get();
	};
	AddButton(CanalControls[0], TEXT("Clock"), TEXT("Time"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::CycleSky);
	AddButton(CanalControls[1], TEXT("Forecast"), TEXT("Sky"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::CycleRain);
	AddButton(CanalControls[2], TEXT("Street"), TEXT("Walk"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::ToggleStreetView);
	AddButton(CanalControls[3], TEXT("Menu"), TEXT("Menu"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::MenuToggle);
	AddButton(MenuButtons[0], TEXT("MenuObserve"), TEXT("Observe"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::MenuObserve);
	AddButton(MenuButtons[1], TEXT("MenuWalk"), TEXT("Walk"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::MenuWalk);
	AddButton(MenuButtons[2], TEXT("MenuCompare"), TEXT("Compare"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::MenuCompare);
	AddButton(MenuButtons[3], TEXT("MenuPerformance"), TEXT("Performance"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::MenuPerformance);
	AddButton(MenuButtons[4], TEXT("MenuPolicy"), TEXT("Decisions"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::MenuPolicy);
	AddButton(MenuButtons[5], TEXT("MenuQuality"), TEXT("Graphics"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::MenuQuality);
	AddButton(MenuButtons[6], TEXT("MenuLanguage"), TEXT("Language"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::MenuLanguage);
	AddButton(MenuButtons[7], TEXT("MenuPause"), TEXT("Pause"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::MenuPause);
	AddButton(MenuButtons[8], TEXT("MenuRestart"), TEXT("Restart"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::MenuRestart);
	AddButton(MenuButtons[9], TEXT("MenuQuit"), TEXT("Quit"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::MenuQuit);
	AddButton(MenuButtons[10], TEXT("MenuClose"), TEXT("Close"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::MenuToggle);
	AddButton(DockButtons[0], TEXT("PortfolioPin"), TEXT("Pin"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::PinComparison);
	AddButton(DockButtons[1], TEXT("PortfolioClear"), TEXT("Clear pin"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::ClearComparison);
	AddButton(DockButtons[2], TEXT("PortfolioCamera"), TEXT("Follow"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::ToggleThirdPersonCamera);
	AddButton(DockButtons[3], TEXT("PortfolioDetails"), TEXT("Details"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::ToggleDetails);
	AddButton(DockButtons[4], TEXT("PortfolioPerformance"), TEXT("Performance"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::TogglePerformance);
	AddButton(EvaluationButtons[0], TEXT("EvalPersona"), TEXT("1. Persona effect"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::EvaluatePersona);
	AddButton(EvaluationButtons[1], TEXT("EvalArchitecture"), TEXT("2. Execution"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::EvaluateArchitecture);
	AddButton(EvaluationButtons[2], TEXT("EvalInference"), TEXT("3. Inference"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::EvaluateInference);
	AddButton(EvaluationButtons[3], TEXT("EvalCount"), TEXT("NPCs"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::EvaluationCount);
	AddButton(EvaluationButtons[4], TEXT("EvalSeed"), TEXT("Seed"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::EvaluationSeed);
	AddButton(VariantButtons[0], TEXT("PerfPCSP"), TEXT("PCSP / Persona"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::EvaluationVariant0);
	AddButton(VariantButtons[1], TEXT("PerfBT"), TEXT("Needs heuristic"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::EvaluationVariant1);
	AddButton(VariantButtons[2], TEXT("PerfNoPersona"), TEXT("No Persona"))->OnClicked.AddUniqueDynamic(this, &UPCSPDemoHUDWidgetBase::EvaluationVariant2);
}

void UPCSPDemoHUDWidgetBase::CycleSky()
{
	if (DemoController)
	{
		DemoController->CycleTime();
		RefreshPortfolioView();
		if (DemoController->InStreet()) { UWidgetBlueprintLibrary::SetFocusToGameViewport(); }
	}
}

void UPCSPDemoHUDWidgetBase::CycleRain()
{
	if (DemoController)
	{
		DemoController->CycleWeather();
		RefreshPortfolioView();
		if (DemoController->InStreet()) { UWidgetBlueprintLibrary::SetFocusToGameViewport(); }
	}
}

void UPCSPDemoHUDWidgetBase::ToggleStreetView()
{
	if (DemoController)
	{
		DemoController->ToggleStreet();
		RefreshPortfolioView();
	}
}

void UPCSPDemoHUDWidgetBase::HandleWorldClickSurfaceClicked()
{
	if (DemoController && !DemoController->IsMenuOpen())
	{
		DemoController->SelectAgentUnderCursor();
	}
}

void UPCSPDemoHUDWidgetBase::RefreshPortfolioView()
{
	if (!PortfolioCanvas || !DemoController) { return; }
	const FVector2D Pixels = UWidgetLayoutLibrary::GetViewportSize(this);
	const FCanalLayout L(Pixels);
	const float DPI = FMath::Max(.1f, UWidgetLayoutLibrary::GetViewportScale(this));
	const float Unit = L.Scale / DPI;
	CastChecked<UCanvasPanelSlot>(PortfolioCanvas->Slot)->SetSize(Pixels / DPI);
	auto Place = [Unit](UWidget* Widget, FVector2D Position, FVector2D Size, bool Show = true)
	{
		Widget->SetVisibility(Show ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		if (!Show) { return; }
		auto* Slot = CastChecked<UCanvasPanelSlot>(Widget->Slot);
		Slot->SetPosition(Position * Unit);
		Slot->SetSize(Size * Unit);
	};
	auto Caption = [](UButton* Button, const FString& Value)
	{
		auto* Text = CastChecked<UTextBlock>(Button->GetContent());
		if (Text->GetText().ToString() != Value) { Text->SetText(FText::FromString(Value)); }
	};

	const bool Menu = DemoController->IsMenuOpen();
	const bool Street = DemoController->InStreet();
	const bool Performance = !Street && !Menu && bShowPerformance;
	const bool Details = !Street && !Performance && bShowDetails;
	const TCHAR* Times[] = {TEXT("Day"), TEXT("Morning"), TEXT("Sunset"), TEXT("Night")};
	const TCHAR* TimesKo[] = {TEXT("낮"), TEXT("아침"), TEXT("노을"), TEXT("밤")};
	const TCHAR* Skies[] = {TEXT("Auto"), TEXT("Clear"), TEXT("Rain"), TEXT("Snow")};
	const TCHAR* SkiesKo[] = {TEXT("자동"), TEXT("맑음"), TEXT("비"), TEXT("눈")};
	const bool Ko = CanalText::Korean();
	Caption(CanalControls[0], (Ko ? TimesKo : Times)[DemoController->TimePreset]);
	Caption(CanalControls[1], (Ko ? SkiesKo : Skies)[DemoController->WeatherPreset]);
	Caption(CanalControls[2], Street ? TR("Return", "나가기") : TR("Walk", "걷기"));
	Caption(CanalControls[3], TR("Menu", "메뉴"));
	for (int32 I=0; I<4; ++I) { Place(CanalControls[I], L.ButtonOrigin(I), L.ButtonSize(I), !Menu); }

	const auto* Eval = GetGameInstance()->GetSubsystem<UPCSPEvaluationSubsystem>();
	const bool Paused = DemoController->IsPaused();
	const FString Levels[] = {TR("Low", "낮음"), TR("Medium", "중간"), TR("High", "높음")};
	const FString MenuCaptions[] = {
		TR("Observe", "관찰하기"), TR("Walk", "걸어 보기"), TR("Compare", "두 주민 비교"), TR("Performance", "성능 비교"),
		TR("Decisions:  ", "판단 방식:  ") + CanalText::Policy(UPCSPPolicySubsystem::GetPolicyMode()),
		TR("Graphics:  ", "그래픽:  ") + Levels[APCSPDemoPlayerController::GetQuality()],
		TR("한국어로 보기", "Switch to English"),
		Paused ? TR("Resume time", "다시 진행") : TR("Pause time", "일시정지"),
		TR("Restart from the beginning", "처음부터 다시 시작"), TR("Quit", "종료"),
		Eval && !Eval->bMenuSeen ? TR("Start", "시작하기") : TR("Continue", "계속하기")};
	for (int32 I=0; I<L.MenuCount; ++I)
	{
		Caption(MenuButtons[I], MenuCaptions[I]);
		Place(MenuButtons[I], L.MenuButton(I), L.MenuButtonSize(I), Menu);
	}

	DockButtons[0]->SetIsEnabled(AgentSnapshot.PersonaId > 0);
	DockButtons[1]->SetIsEnabled(HasPinnedComparison());
	Caption(DockButtons[0], TR("Pin", "고정"));
	Caption(DockButtons[1], TR("Clear pin", "고정 해제"));
	Caption(DockButtons[2], DemoController->IsThirdPersonCameraActive() ? TR("Free view", "자유 시점") : TR("Follow", "따라가기"));
	Caption(DockButtons[3], bShowDetails ? TR("Overview", "요약") : TR("Details", "자세히"));
	Caption(DockButtons[4], Performance ? TR("Back", "돌아가기") : TR("Performance", "성능"));
	for (int32 I=0; I<5; ++I) { Place(DockButtons[I], L.DockButton(I), L.DockButtonSize(), !Street && !Menu); }

	Place(PerformanceBackground, {L.ReportX(), L.Top}, {L.ReportWidth, L.ReportHeight()}, Performance);
	const int32 Variants = Eval ? L.VariantCells(Eval->Axis) : 0;
	for (int32 I=0; I<5; ++I)
	{
		Place(EvaluationButtons[I], L.Cell(I,5), L.CellSize(5), Performance && Eval);
	}
	for (int32 I=0; I<3; ++I)
	{
		Place(VariantButtons[I], L.Cell(I,Variants), L.CellSize(Variants), Performance && Eval && I<Variants);
	}
	if (Performance && Eval)
	{
		Caption(EvaluationButtons[0], TR("1. Persona effect", "1. 페르소나 효과"));
		Caption(EvaluationButtons[1], TR("2. Execution", "2. 실행 구조"));
		Caption(EvaluationButtons[2], TR("3. Inference", "3. 추론 방식"));
		Caption(EvaluationButtons[3], TRF("NPCs   %d", "주민   %d명", Eval->Count));
		Caption(EvaluationButtons[4], TRF("Seed   %d", "시드   %d", Eval->Seed));
		for (int32 I=0; I<Variants; ++I)
		{
			Caption(VariantButtons[I], Eval->Axis == 2 && I == 2 ? TR("Stop & replay fixed inputs", "멈추고 같은 입력으로 재생")
				: TR("Restart   /   ", "다시 시작   /   ") + CanalText::Variant(Eval->Axis, I));
		}
	}

	// Keep Blueprint bindings alive without painting the old cards.
	for (UWidget* Widget : CastChecked<UCanvasPanel>(GetRootWidget())->GetAllChildren())
	{
		if (Widget != PortfolioCanvas) { Widget->SetVisibility(ESlateVisibility::Collapsed); }
	}

	auto UpdateCard = [&](FPCSPResidentCard& Card, const FPCSPHudAgentSnapshot& Snapshot, bool Pinned)
	{
		const bool Show = !Menu && !Street && !Performance && (Pinned ? !Details && HasPinnedComparison()
			: Details || Snapshot.PersonaId > 0);
		// Follow the wrapped content's desired height from the previous layout
		// pass. Long histories scroll before they reach the chart or dock.
		const float Limit = Pinned ? L.PinnedHeight() : L.CardHeight();
		const float Natural = Card.Frame->GetDesiredSize().Y / Unit;
		const float Height = Details && Snapshot.PersonaId > 0 ? Limit
			: FMath::Clamp(Natural, Snapshot.PersonaId > 0 ? 340.f : 238.f, Limit);
		Place(Card.Frame, {Pinned ? L.Right() : L.Margin, L.Top}, {L.Rail, Height}, Show);
		if (!Show) { return; }
		const bool HasNeeds = Details && Snapshot.PersonaId > 0;
		Card.Frame->SetPadding(FMargin(23*Unit,(HasNeeds ? 277 : 72)*Unit,19*Unit,16*Unit));
		if (Card.PreviousResident != Snapshot.StableIndex)
		{
			Card.Scroll->ScrollToStart();
			Card.PreviousResident = Snapshot.StableIndex;
		}
		auto Section = [Unit](UTextBlock* Text, const FString& Value, int32 Size)
		{
			Text->SetVisibility(Value.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
			if (Value.IsEmpty()) { return; }
			const int32 Points = FMath::Max(1,FMath::RoundToInt(Size*Unit));
			if (Text->GetFont().Size != Points) { HudStyle::SetFontSize(*Text,Points); }
			if (Text->GetText().ToString() != Value) { Text->SetText(FText::FromString(Value)); }
		};
		if (Snapshot.PersonaId <= 0)
		{
			Section(Card.Action, TR("Select a resident", "주민을 선택하세요"), 17);
			Section(Card.Target, TR("Click a resident or press Tab to see their needs, destination and recent decisions.", "주민을 클릭하거나 Tab을 누르면 욕구, 목적지, 최근 결정을 볼 수 있습니다."), 14);
			Section(Card.Portrait, TR("Pin saves a snapshot for comparison in Overview.", "고정을 누르면 지금 상태를 저장해 요약 화면에서 비교합니다."), 14);
			Section(Card.History, {}, 13);
			Section(Card.Note, {}, 12);
			return;
		}

		auto ActionName = [](EPCSPActionType Action) { return CanalText::Action(Action); };
		const FString Phase = Snapshot.bMassEntity
			? Snapshot.bMoving ? TR("Walking", "걷는 중") : Snapshot.bInteracting ? TR("Interacting", "행동 중") : TR("Choosing a target", "목적지 고르는 중")
			: Snapshot.bAffordanceReserved ? TR("Reserved / executing", "예약 / 행동 중") : TR("Choosing a target", "목적지 고르는 중");
		FString Target = Phase;
		if (Snapshot.DistanceToTarget >= 0.f) { Target += TRF("   /   %.1f m remaining", "   /   %.1f m 남음", Snapshot.DistanceToTarget / 100.f); }
		if (Snapshot.CurrentZoneTag.IsValid()) { Target += TR("\nTarget   ", "\n목적지   ") + ZoneTagLeaf(Snapshot.CurrentZoneTag); }
		Section(Card.Action, ActionName(Snapshot.DesiredAction), 18);
		Section(Card.Target, Target, 14);
		FString Description = Snapshot.PersonaText;
		if (Snapshot.bMassEntity)
		{
			// The legacy card combines action and biography in one string.
			Description.RemoveFromStart(UPCSPAgentDebugViewModel::ActionDisplayName(Snapshot.DesiredAction) + TEXT("  |  "));
		}
		Section(Card.Portrait, TRF("Persona #%03d   /   %s", "페르소나 #%03d   /   %s",Snapshot.PersonaId,*Description), 14);

		// Consecutive repeats share one row. Mass entries are decisions, not completions.
		TArray<FString> Rows;
		for (int32 First = 0; First < Snapshot.RecentEvents.Num();)
		{
			int32 Last = First;
			const FPCSPTrajectoryEntry& Entry = Snapshot.RecentEvents[First];
			while (Last + 1 < Snapshot.RecentEvents.Num()
				&& Snapshot.RecentEvents[Last + 1].Action == Entry.Action
				&& Snapshot.RecentEvents[Last + 1].EventType == Entry.EventType) { ++Last; }
			FString Row = TRF("%.1fs", "%.1f초", Entry.TimeSeconds);
			if (Last > First) { Row += TRF(" - %.1fs  (x%d)", " - %.1f초  (x%d)", Snapshot.RecentEvents[Last].TimeSeconds, Last - First + 1); }
			Row += TEXT("    ") + ActionName(Entry.Action);
			if (!Snapshot.bMassEntity) { Row += TEXT(" / ") + UPCSPAgentDebugViewModel::EventDisplayName(Entry.EventType); }
			Rows.Add(Row);
			First = Last + 1;
		}
		FString History = Snapshot.bMassEntity ? TR("Sampled decisions   /   oldest first\n", "기록된 결정   /   오래된 순\n") : TR("Recent history   /   oldest first\n", "최근 기록   /   오래된 순\n");
		if (Rows.IsEmpty()) { History += TR("\nWaiting for the first decision.", "\n첫 결정을 기다리는 중입니다."); }
		for (int32 I=FMath::Max(0,Rows.Num()-6); I<Rows.Num(); ++I) { History += TEXT("\n") + Rows[I]; }
		Section(Card.History, History, 13);
		Section(Card.Note, Snapshot.bMassEntity ? TR("A decision can still be in progress.", "마지막 결정은 아직 진행 중일 수 있습니다.")
			: TR("Recorded decisions and interactions.", "기록된 결정과 행동입니다."), 12);
	};
	UpdateCard(SelectedEvidence, AgentSnapshot, false);
	UpdateCard(PinnedEvidence, PinnedSnapshot, true);
}

void UPCSPDemoHUDWidgetBase::ToggleThirdPersonCamera()
{
	if (DemoController)
	{
		DemoController->ToggleThirdPersonCamera();
		RefreshHud();
	}
}

void UPCSPDemoHUDWidgetBase::HandleCameraButtonClicked()
{
	ToggleThirdPersonCamera();
}

void UPCSPDemoHUDWidgetBase::HandleObservedAgentChanged(APCSPAgentCharacter*)
{
	RefreshHud();
}

void UPCSPDemoHUDWidgetBase::HandleHudToggle()
{
	SetVisibility(GetVisibility() == ESlateVisibility::Collapsed
		? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
}

void UPCSPDemoHUDWidgetBase::GatherRunSnapshot()
{
	RunSnapshot = FPCSPHudRunSnapshot();
	UWorld* World = GetWorld();
	if (!World) { return; }

	TArray<int32> CurrentCounts;
	TArray<int32> SelectedCounts;
	CurrentCounts.Init(0, ActionCount);
	SelectedCounts.Init(0, ActionCount);
	float UrgencySum = 0.f;
	int32 UrgencySamples = 0;

	for (TActorIterator<APCSPAffordanceZone> It(World); It; ++It)
	{
		++RunSnapshot.ZoneCount;
	}

	for (TActorIterator<APCSPAgentCharacter> It(World); It; ++It)
	{
		APCSPAgentCharacter* Agent = *It;
		if (!IsValid(Agent)) { continue; }
		++RunSnapshot.AgentCount;

		EPCSPActionType CurrentAction = EPCSPActionType::IdleReflect;
		float CurrentUrgency = 0.f;
		if (const AAIController* AI = Cast<AAIController>(Agent->GetController()))
		{
			if (const UBlackboardComponent* BB = AI->GetBlackboardComponent())
			{
				if (BB->GetKeyID(PCSPBlackboard::DesiredActionType) != FBlackboard::InvalidKey)
				{
					CurrentAction = static_cast<EPCSPActionType>(BB->GetValueAsEnum(PCSPBlackboard::DesiredActionType));
				}
				if (BB->GetKeyID(PCSPBlackboard::UrgencyScore) != FBlackboard::InvalidKey)
				{
					CurrentUrgency = BB->GetValueAsFloat(PCSPBlackboard::UrgencyScore);
				}
			}
		}
		const int32 CurrentIndex = static_cast<int32>(CurrentAction);
		if (CurrentCounts.IsValidIndex(CurrentIndex)) { ++CurrentCounts[CurrentIndex]; }
		UrgencySum += CurrentUrgency;
		++UrgencySamples;

		if (const UPCSPTrajectoryLogComponent* Log = Agent->FindComponentByClass<UPCSPTrajectoryLogComponent>())
		{
			for (const FPCSPTrajectoryEntry& Entry : Log->GetRecentEvents(64))
			{
				if (Entry.EventType == EPCSPTrajectoryEvent::Decision)
				{
					++RunSnapshot.RecentDecisionCount;
				}
				else if (Entry.EventType == EPCSPTrajectoryEvent::MoveFailed
					|| Entry.EventType == EPCSPTrajectoryEvent::InteractionFailed)
				{
					++RunSnapshot.RecentFailureCount;
				}
			}
		}
	}
	for (TActorIterator<APCSPMassSpawner> It(World); It; ++It)
	{
		TArray<FPCSPMassAgentSnapshot> Snapshots;
		It->GetAllAgentSnapshots(Snapshots);
		RunSnapshot.AgentCount += Snapshots.Num();
		for (const FPCSPMassAgentSnapshot& Snapshot : Snapshots)
		{
			const int32 ActionIndex = static_cast<int32>(Snapshot.Action);
			if (CurrentCounts.IsValidIndex(ActionIndex)) { ++CurrentCounts[ActionIndex]; }
			float MinimumNeed = 1.f;
			for (const float Need : Snapshot.Needs) { MinimumNeed = FMath::Min(MinimumNeed, Need); }
			UrgencySum += 1.f - MinimumNeed;
			++UrgencySamples;
			RunSnapshot.RecentDecisionCount += Snapshot.RecentActions.Num();
		}
	}
	RunSnapshot.MeanUrgency = UrgencySamples > 0 ? UrgencySum / UrgencySamples : 0.f;

	if (AgentSnapshot.bMassEntity)
	{
		for (const FPCSPTrajectoryEntry& Entry : AgentSnapshot.RecentEvents)
		{
			const int32 Index = static_cast<int32>(Entry.Action);
			if (SelectedCounts.IsValidIndex(Index)) { ++SelectedCounts[Index]; }
		}
	}
	else if (DemoController && DemoController->GetObservedAgent())
	{
		if (const UPCSPTrajectoryLogComponent* Log =
			DemoController->GetObservedAgent()->FindComponentByClass<UPCSPTrajectoryLogComponent>())
		{
			for (const FPCSPTrajectoryEntry& Entry : Log->GetRecentEvents(64))
			{
				if (Entry.EventType != EPCSPTrajectoryEvent::Decision) { continue; }
				const int32 Index = static_cast<int32>(Entry.Action);
				if (SelectedCounts.IsValidIndex(Index)) { ++SelectedCounts[Index]; }
			}
		}
	}

	auto BuildDistribution = [](const TArray<int32>& Counts, TArray<FPCSPHudDistributionEntry>& Out)
	{
		int32 Total = 0;
		for (const int32 Count : Counts) { Total += Count; }
		for (int32 Index = 0; Index < Counts.Num(); ++Index)
		{
			if (Counts[Index] <= 0) { continue; }
			FPCSPHudDistributionEntry& Entry = Out.AddDefaulted_GetRef();
			Entry.Action = static_cast<EPCSPActionType>(Index);
			Entry.Label = UPCSPAgentDebugViewModel::ActionDisplayName(Entry.Action);
			Entry.Count = Counts[Index];
			Entry.Fraction = Total > 0 ? static_cast<float>(Entry.Count) / Total : 0.f;
			Entry.Color = ActionColor(Entry.Action);
		}
		Out.Sort([](const FPCSPHudDistributionEntry& Left, const FPCSPHudDistributionEntry& Right)
		{
			return Left.Count == Right.Count ? Left.Label < Right.Label : Left.Count > Right.Count;
		});
	};
	BuildDistribution(CurrentCounts, RunSnapshot.CurrentActionDistribution);
	BuildDistribution(SelectedCounts, RunSnapshot.SelectedActionDistribution);
}

void UPCSPDemoHUDWidgetBase::ApplyDefaultPresentation()
{
	const bool bMassPopulation = GetWorld() && TActorIterator<APCSPMassSpawner>(GetWorld());
	const FString FailureSummary = bMassPopulation ? TEXT("n/a")
		: FString::FromInt(RunSnapshot.RecentFailureCount);
	SetTextIfPresent(this, TEXT("T_RunSummary"), FString::Printf(
		TEXT("PCSP LIVE  |  %d agents  |  %d zones  |  urgency %.2f  |  failures %s"),
		RunSnapshot.AgentCount, RunSnapshot.ZoneCount, RunSnapshot.MeanUrgency,
		*FailureSummary));
	// The policy mode is the one run-level fact a viewer cannot infer from the
	// world: HybridPCSP and HybridNoPersona drive the same crowd from the same
	// model, and only the badge says which one is producing what is on screen.
	// Colour carries it at a glance — accent while personas are conditioning the
	// policy, warm while an ablation is running.
	if (PolicyBadgeText)
	{
		const bool bPersonaActive = AgentSnapshot.PolicyMode == EPCSPPolicyMode::HybridPCSP;
		const TCHAR* ModeLabel =
			AgentSnapshot.PolicyMode == EPCSPPolicyMode::BTOnly ? TEXT("BT ONLY  (no policy, no persona)")
			: AgentSnapshot.PolicyMode == EPCSPPolicyMode::HybridNoPersona ? TEXT("PERSONA OFF  (ablation)")
			: TEXT("PERSONA ON");
		// The ablation tag names the exported checkpoint, so a captured frame is
		// traceable back to the model that produced it.
		PolicyBadgeText->SetText(FText::FromString(FString::Printf(TEXT("%s   |   %s   |   P to cycle"),
			ModeLabel, *AgentSnapshot.ActiveAblation)));
		PolicyBadgeText->SetColorAndOpacity(FSlateColor(bPersonaActive
			? HudStyle::Accent : FLinearColor(1.f, 0.62f, 0.16f)));
	}
	// T_CameraMode and T_SelectionHint are collapsed in NativeConstruct: the camera
	// state is already on the follow button, and the shortcut list is static text
	// that only crowded the run badge.
	SetTextIfPresent(this, TEXT("T_CameraButtonLabel"), DemoController && DemoController->IsThirdPersonCameraActive()
		? TEXT("Exit Third Person") : TEXT("Follow in Third Person"));

	const bool bHasSelection = AgentSnapshot.PersonaId > 0;
	SetTextIfPresent(this, TEXT("T_PersonaID"), bHasSelection
		? (AgentSnapshot.bMassEntity
			? FString::Printf(TEXT("NPC #%04d  |  PERSONA #%03d"), AgentSnapshot.StableIndex, AgentSnapshot.PersonaId)
			: FString::Printf(TEXT("PERSONA #%03d"), AgentSnapshot.PersonaId))
		: TEXT("NO NPC SELECTED"));
	// The card is a fixed height, so an unbounded paragraph is what pushed the
	// description into the row below it. Trim on a word boundary instead.
	SetTextIfPresent(this, TEXT("T_PersonaText"), bHasSelection
		? ElideAtWord(AgentSnapshot.PersonaText, 260)
		: FString(TEXT("Click an NPC in the world.")));
	SetTextIfPresent(this, TEXT("T_ZoneTag"), AgentSnapshot.CurrentZoneTag.IsValid()
		? FString::Printf(TEXT("Zone  %s"), *ZoneTagLeaf(AgentSnapshot.CurrentZoneTag))
		: TEXT("Zone  -"));

	static const FName NeedBars[] = { TEXT("PB_Hunger"), TEXT("PB_Sleep"), TEXT("PB_Social"),
		TEXT("PB_Leisure"), TEXT("PB_Hygiene"), TEXT("PB_Fitness"), TEXT("PB_Work"), TEXT("PB_Learning") };
	static const FName NeedLabels[] = { TEXT("T_HungerLabel"), TEXT("T_SleepLabel"),
		TEXT("T_SocialLabel"), TEXT("T_LeisureLabel"), TEXT("T_HygieneLabel"),
		TEXT("T_FitnessLabel"), TEXT("T_WorkLabel"), TEXT("T_LearningLabel") };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(NeedBars); ++Index)
	{
		if (UProgressBar* Bar = FindTypedWidget<UProgressBar>(NeedBars[Index]))
		{
			const float Value = AgentSnapshot.Needs.IsValidIndex(Index) ? AgentSnapshot.Needs[Index] : 0.f;
			Bar->SetPercent(FMath::Clamp(Value, 0.f, 1.f));
			HudStyle::StyleBar(*Bar, Value <= 0.2f ? FLinearColor(1.f, 0.28f, 0.20f)
				: Value <= 0.45f ? FLinearColor(1.f, 0.72f, 0.20f) : HudStyle::Accent);
			if (UHorizontalBoxSlot* BarSlot = Cast<UHorizontalBoxSlot>(Bar->Slot))
			{
				BarSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
				BarSlot->SetVerticalAlignment(VAlign_Center);
				BarSlot->SetPadding(FMargin(0.f, 3.f, 0.f, 3.f));
			}
		}
		// The authored need labels sit in the same row as their bar and were
		// overlapping it; pin them to their own auto-sized column.
		if (UWidget* NeedLabel = FindWidget(NeedLabels[Index]))
		{
			if (UHorizontalBoxSlot* LabelSlot = Cast<UHorizontalBoxSlot>(NeedLabel->Slot))
			{
				LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Automatic));
				LabelSlot->SetVerticalAlignment(VAlign_Center);
				LabelSlot->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
			}
		}
	}

	SetTextIfPresent(this, TEXT("T_ObserveState"), bHasSelection
		? FString::Printf(TEXT("persona %03d / obs[33]"), AgentSnapshot.PersonaId) : TEXT("waiting"));
	SetTextIfPresent(this, TEXT("T_DecisionState"), UPCSPAgentDebugViewModel::ActionDisplayName(AgentSnapshot.DesiredAction));
	SetTextIfPresent(this, TEXT("T_AffordanceState"), FString::Printf(TEXT("%s / %.0f cm"),
		*UPCSPAgentDebugViewModel::CategoryDisplayName(AgentSnapshot.DesiredCategory), AgentSnapshot.DistanceToTarget));
	SetTextIfPresent(this, TEXT("T_InteractionState"), AgentSnapshot.bMassEntity
		? (AgentSnapshot.bMoving ? TEXT("moving / reserved")
			: AgentSnapshot.bInteracting ? TEXT("interacting") : TEXT("seeking free slot"))
		: AgentSnapshot.bAffordanceReserved ? TEXT("reserved / executing") : TEXT("seeking slot"));

	// Affordance panel: the place this NPC picked to satisfy its most urgent need,
	// how contested that place is, and how far it still has to walk. Every row now
	// names the state it is actually in, so "-" means "nothing chosen", not
	// "not implemented".
	const bool bHasZone = AgentSnapshot.CurrentZoneTag.IsValid();
	SetTextIfPresent(this, TEXT("T_AffordanceSummary"), !bHasSelection
		? TEXT("Target  -")
		: bHasZone
			? FString::Printf(TEXT("Target  %s  %s"),
				*UPCSPAgentDebugViewModel::CategoryDisplayName(AgentSnapshot.ZoneCategory),
				*ZoneTagLeaf(AgentSnapshot.CurrentZoneTag))
			: AgentSnapshot.bWanderingTarget ? TEXT("Target  strolling, no zone claimed")
			: TEXT("Target  choosing next affordance"));
	SetTextIfPresent(this, TEXT("T_Occupancy"), bHasZone && AgentSnapshot.ZoneCapacity > 0
		? FString::Printf(TEXT("Slots in use  %d / %d"),
			AgentSnapshot.ZoneOccupancy, AgentSnapshot.ZoneCapacity)
		: TEXT("Slots in use  -"));
	SetTextIfPresent(this, TEXT("T_Distance"), AgentSnapshot.DistanceToTarget >= 0.f
		? FString::Printf(TEXT("Distance  %.1f m  (%s)"), AgentSnapshot.DistanceToTarget / 100.f,
			AgentSnapshot.bInteracting ? TEXT("arrived")
			: AgentSnapshot.bMoving ? TEXT("walking") : TEXT("waiting"))
		: TEXT("Distance  -"));

	// Social panel: who else is inside this NPC's perception radius. Actor agents
	// carry a per-pair affinity ledger; crowd entities do not, so report the shared
	// activity that the crowd simulation does model rather than a placeholder.
	SetTextIfPresent(this, TEXT("T_SocialSummary"), !bHasSelection
		? TEXT("Nobody selected")
		: AgentSnapshot.bNearbyAffinityTracked
			? FString::Printf(TEXT("%d within %.0f m  |  affinity %+.2f"),
				AgentSnapshot.NearbyCount, AgentSnapshot.NearbyRadius / 100.f,
				AgentSnapshot.MeanAffinity)
			: FString::Printf(TEXT("%d within %.0f m  |  %d doing the same thing"),
				AgentSnapshot.NearbyCount, AgentSnapshot.NearbyRadius / 100.f,
				AgentSnapshot.NearbySameActivityCount));

	if (!PortfolioCanvas)
	{
	RebuildDistributionPanel(FindTypedWidget<UPanelWidget>(TEXT("VB_GlobalDistribution")),
		RunSnapshot.CurrentActionDistribution, 8);
	RebuildDistributionPanel(FindTypedWidget<UPanelWidget>(TEXT("VB_SelectedDistribution")),
		RunSnapshot.SelectedActionDistribution, 4);
	RebuildTrajectoryPanel(FindTypedWidget<UPanelWidget>(TEXT("VB_TrajectoryRows")));
	}
}

/**
 * Builds the policy badge on the HUD's own root canvas.
 *
 * It cannot live in an authored card: the only run-level card, WBP_PCSPSmallRunBadge,
 * is retired in RetiredHudPanels and collapsed wholesale, so any child of it is
 * invisible no matter what this class sets on it. Top-centre is the one region the
 * two rails leave free, and a mode banner is what belongs there.
 */
bool UPCSPDemoHUDWidgetBase::IsPolicyBadgeVisible() const
{
	if (PortfolioCanvas && PortfolioCanvas->IsVisible())
	{
		return IsVisible() && DemoController && CanalControls[0] != nullptr;
	}
	// The chip is the text block's parent border; both must be visible for the
	// badge to actually reach the screen.
	return PolicyBadgeText != nullptr
		&& PolicyBadgeText->GetParent() != nullptr
		&& PolicyBadgeText->GetParent()->IsVisible()
		&& !PolicyBadgeText->GetText().IsEmpty();
}

void UPCSPDemoHUDWidgetBase::BuildPolicyBadge()
{
	if (PolicyBadgeText) { return; }
	UCanvasPanel* Root = Cast<UCanvasPanel>(GetRootWidget());
	if (!Root) { return; }

	UBorder* Chip = WidgetTree->ConstructWidget<UBorder>();
	Chip->SetBrush(HudStyle::MakePanelBrush());
	Chip->SetPadding(FMargin(16.f, 7.f));
	Chip->SetVisibility(ESlateVisibility::HitTestInvisible);

	PolicyBadgeText = WidgetTree->ConstructWidget<UTextBlock>();
	SetCompactFont(PolicyBadgeText, HudStyle::TitleSize);
	PolicyBadgeText->SetColorAndOpacity(FSlateColor(HudStyle::Accent));
	PolicyBadgeText->SetJustification(ETextJustify::Center);
	Chip->AddChild(PolicyBadgeText);

	if (UCanvasPanelSlot* ChipSlot = Cast<UCanvasPanelSlot>(Root->AddChild(Chip)))
	{
		ChipSlot->SetAutoSize(true);
		ChipSlot->SetAnchors(FAnchors(0.5f, 0.f));
		ChipSlot->SetAlignment(FVector2D(0.5f, 0.f));
		ChipSlot->SetPosition(FVector2D(0.f, 20.f));
	}
}

void UPCSPDemoHUDWidgetBase::RebuildDistributionPanel(UPanelWidget* Panel,
	const TArray<FPCSPHudDistributionEntry>& Entries, int32 MaxRows)
{
	if (!Panel) { return; }
	Panel->ClearChildren();
	for (int32 Index = 0; Index < FMath::Min(MaxRows, Entries.Num()); ++Index)
	{
		const FPCSPHudDistributionEntry& Entry = Entries[Index];
		UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();

		UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>();
		SetCompactFont(Label, HudStyle::RowSize);
		Label->SetText(FText::FromString(Entry.Label.Left(20)));
		Label->SetColorAndOpacity(FSlateColor(HudStyle::TextPrimary));

		UProgressBar* Bar = WidgetTree->ConstructWidget<UProgressBar>();
		HudStyle::StyleBar(*Bar, Entry.Color);
		Bar->SetPercent(Entry.Fraction);
		USizeBox* BarBox = WidgetTree->ConstructWidget<USizeBox>();
		BarBox->SetHeightOverride(HudStyle::BarHeight);
		BarBox->AddChild(Bar);

		UTextBlock* Value = WidgetTree->ConstructWidget<UTextBlock>();
		SetCompactFont(Value, HudStyle::RowSize);
		Value->SetText(FText::FromString(FString::Printf(TEXT("%d   %.0f%%"),
			Entry.Count, Entry.Fraction * 100.f)));
		Value->SetColorAndOpacity(FSlateColor(HudStyle::TextSecondary));
		Value->SetJustification(ETextJustify::Right);

		// Proportional columns keep label, bar, and count aligned down the list. The
		// previous single "%-18s %2d" string padded a proportional font, so nothing
		// lined up and the count crowded the label.
		FSlateChildSize LabelSize(ESlateSizeRule::Fill);
		LabelSize.Value = 0.46f;
		FSlateChildSize BarSize(ESlateSizeRule::Fill);
		BarSize.Value = 0.36f;
		FSlateChildSize ValueSize(ESlateSizeRule::Fill);
		ValueSize.Value = 0.18f;

		UHorizontalBoxSlot* LabelSlot = Row->AddChildToHorizontalBox(Label);
		LabelSlot->SetSize(LabelSize);
		LabelSlot->SetVerticalAlignment(VAlign_Center);
		UHorizontalBoxSlot* BarSlot = Row->AddChildToHorizontalBox(BarBox);
		BarSlot->SetSize(BarSize);
		BarSlot->SetVerticalAlignment(VAlign_Center);
		BarSlot->SetPadding(FMargin(8.f, 0.f, 8.f, 0.f));
		UHorizontalBoxSlot* ValueSlot = Row->AddChildToHorizontalBox(Value);
		ValueSlot->SetSize(ValueSize);
		ValueSlot->SetVerticalAlignment(VAlign_Center);

		if (UPanelSlot* RowSlot = Panel->AddChild(Row))
		{
			if (UVerticalBoxSlot* VerticalSlot = Cast<UVerticalBoxSlot>(RowSlot))
			{
				VerticalSlot->SetPadding(FMargin(0.f, 2.f, 0.f, 2.f));
			}
		}
	}
}

void UPCSPDemoHUDWidgetBase::RebuildTrajectoryPanel(UPanelWidget* Panel)
{
	if (!Panel) { return; }
	Panel->ClearChildren();
	if (AgentSnapshot.RecentEvents.IsEmpty())
	{
		// An empty card reads as broken rather than as "nothing selected yet".
		UTextBlock* Empty = WidgetTree->ConstructWidget<UTextBlock>();
		SetCompactFont(Empty, HudStyle::RowSize);
		Empty->SetText(FText::FromString(AgentSnapshot.PersonaId > 0
			? TEXT("No decisions recorded yet.")
			: TEXT("Select an NPC to see its decisions.")));
		Empty->SetColorAndOpacity(FSlateColor(HudStyle::TextSecondary));
		Panel->AddChild(Empty);
		return;
	}
	for (const FPCSPTrajectoryEntry& Entry : AgentSnapshot.RecentEvents)
	{
		UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>();
		SetCompactFont(Text, HudStyle::RowSize);
		const FString EventText = AgentSnapshot.bMassEntity
			? FString::Printf(TEXT("%6.1fs  %s"), Entry.TimeSeconds,
				*UPCSPAgentDebugViewModel::ActionDisplayName(Entry.Action))
			: FString::Printf(TEXT("%6.1fs  %s  %s  r=%+.2f"), Entry.TimeSeconds,
				*UPCSPAgentDebugViewModel::EventDisplayName(Entry.EventType),
				*UPCSPAgentDebugViewModel::ActionDisplayName(Entry.Action), Entry.Reward);
		Text->SetText(FText::FromString(EventText));
		Text->SetColorAndOpacity(FSlateColor(Entry.EventType == EPCSPTrajectoryEvent::InteractionComplete
			? FLinearColor(0.2f, 1.f, 0.45f) : Entry.EventType == EPCSPTrajectoryEvent::Decision
			? FLinearColor(1.f, 0.75f, 0.2f) : FLinearColor(1.f, 0.25f, 0.2f)));
		Panel->AddChild(Text);
	}
}

bool UPCSPDemoHUDWidgetBase::GetSelectionMarkerAnchor(FVector2D& OutLocalPosition) const
{
	if (AgentSnapshot.PersonaId <= 0 || !DemoController) { return false; }
	const float VisualScale = DemoController->GetObservedAgentVisualScale();
	const FVector Above = AgentSnapshot.AgentLocation
		+ FVector(0.f, 0.f, FMath::Max(0.f, SelectionMarkerHeight) * VisualScale);
	FVector2D Screen;
	// bPlayerViewportRelative=false keeps this in viewport pixels, which the DPI
	// scale converts to the widget-local space the paint geometry expects.
	if (!UGameplayStatics::ProjectWorldToScreen(DemoController, Above, Screen, false))
	{
		return false;
	}
	const float ViewportScale = UWidgetLayoutLibrary::GetViewportScale(this);
	OutLocalPosition = Screen / FMath::Max(KINDA_SMALL_NUMBER, ViewportScale);
	return true;
}

/**
 * Draws the selection arrow over the inspected NPC. It is painted rather than
 * built from widgets because it has to follow a projected world position every
 * frame; a widget in a canvas slot would only move at the 10 Hz refresh.
 */
int32 UPCSPDemoHUDWidgetBase::NativePaint(const FPaintArgs& Args,
	const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId,
	const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	int32 MaxLayer = Super::NativePaint(Args, AllottedGeometry, MyCullingRect,
		OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
	MaxLayer = PaintAnalytics(AllottedGeometry, OutDrawElements, MaxLayer);
	if (bShowPerformance || (DemoController && DemoController->InStreet())) { return MaxLayer; }

	FVector2D Anchor;
	if (DemoController->IsMenuOpen() || !GetSelectionMarkerAnchor(Anchor)) { return MaxLayer; }

	// A slow bob reads as "this one" against a crowd that is itself moving; a
	// pinned glyph reads as a UI artifact stuck to the screen.
	const UWorld* World = GetWorld();
	const float Time = World ? World->GetTimeSeconds() : 0.f;
	Anchor.Y -= 4.f + FMath::Sin(Time * 3.2f) * 4.f;

	const FPaintGeometry Geometry = AllottedGeometry.ToPaintGeometry();
	const TArray<FVector2D> Head = {
		Anchor + FVector2D(-13.f, -18.f), Anchor, Anchor + FVector2D(13.f, -18.f) };
	const TArray<FVector2D> Shaft = {
		Anchor + FVector2D(0.f, -44.f), Anchor + FVector2D(0.f, -8.f) };

	// Dark pass underneath: the district has both bright plazas and dark interiors,
	// and a single light stroke disappears into one of them.
	const FLinearColor Shadow(0.f, 0.f, 0.f, 0.55f);
	FSlateDrawElement::MakeLines(OutDrawElements, MaxLayer + 1, Geometry, Head,
		ESlateDrawEffect::None, Shadow, true, 9.f);
	FSlateDrawElement::MakeLines(OutDrawElements, MaxLayer + 1, Geometry, Shaft,
		ESlateDrawEffect::None, Shadow, true, 8.f);
	FSlateDrawElement::MakeLines(OutDrawElements, MaxLayer + 2, Geometry, Head,
		ESlateDrawEffect::None, SelectionMarkerColor, true, 5.f);
	FSlateDrawElement::MakeLines(OutDrawElements, MaxLayer + 2, Geometry, Shaft,
		ESlateDrawEffect::None, SelectionMarkerColor, true, 4.f);
	return MaxLayer + 2;
}

UWidget* UPCSPDemoHUDWidgetBase::FindWidgetRecursive(FName Name) const
{
	if (!WidgetTree) { return nullptr; }
	if (UWidget* Direct = WidgetTree->FindWidget(Name)) { return Direct; }

	TArray<UWidget*> Widgets;
	WidgetTree->GetAllWidgets(Widgets);
	for (UWidget* Widget : Widgets)
	{
		if (UUserWidget* Child = Cast<UUserWidget>(Widget))
		{
			if (Child->WidgetTree)
			{
				if (UWidget* Nested = Child->WidgetTree->FindWidget(Name)) { return Nested; }
			}
		}
	}
	return nullptr;
}
