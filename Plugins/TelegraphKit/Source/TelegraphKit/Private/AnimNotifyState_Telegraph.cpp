#include "AnimNotifyState_Telegraph.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "TelegraphComponent.h"
#include "TelegraphSettings.h"

UAnimNotifyState_Telegraph::UAnimNotifyState_Telegraph()
{
#if WITH_EDITORONLY_DATA
	// Warm colour in the montage timeline, matching what the notify actually draws.
	NotifyColor = FColor(235, 90, 40);
#endif
}

UTelegraphComponent* UAnimNotifyState_Telegraph::ResolveComponent(USkeletalMeshComponent* MeshComp)
{
	AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	if (!Owner)
	{
		return nullptr;
	}

	if (UTelegraphComponent* Existing = Owner->FindComponentByClass<UTelegraphComponent>())
	{
		return Existing;
	}

	// Add one on demand. An animator dropping this notify onto a montage should not have to
	// go and ask someone to put a component on the blueprint first - the notify is the
	// interface, and it should just work.
	UTelegraphComponent* Added = NewObject<UTelegraphComponent>(Owner, UTelegraphComponent::StaticClass(), TEXT("Telegraph"));
	Added->RegisterComponent();
	return Added;
}

void UAnimNotifyState_Telegraph::NotifyBegin(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	float TotalDuration,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyBegin(MeshComp, Animation, TotalDuration, EventReference);

	if (UTelegraphComponent* Component = ResolveComponent(MeshComp))
	{
		// TotalDuration is the length of the notify window, so the material's fill lines up
		// with the bar the animator dragged. Stretch the bar, and the wind-up stretches with it.
		Component->BeginTelegraph(this, Shape, Style, TotalDuration, FillRatio, Socket, LocalOffset, YawOffset);
	}
}

void UAnimNotifyState_Telegraph::NotifyTick(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	float FrameDeltaTime,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);

	UTelegraphComponent* Component = nullptr;

	if (bFollowOwner)
	{
		Component = ResolveComponent(MeshComp);
		if (Component)
		{
			Component->UpdateTelegraph(this, Shape, Socket, LocalOffset, YawOffset);
		}
	}
	// Otherwise nothing to do: a stationary telegraph costs no CPU once placed, because
	// the fill animation runs entirely in the material.

#if ENABLE_DRAW_DEBUG
	// Drawn every frame the telegraph is alive rather than once at the resolve, so the decal
	// can be checked against the authoritative shape continuously instead of in one flash.
	// Purely opt-in: this is a verification tool, not a substitute for the decal. Somewhere
	// with no surface to project onto - a preview scene with the floor switched off - it is
	// the only thing that shows, and then it still answers the timing question.
	if (UTelegraphSettings::Get().bDrawDebugShapes)
	{
		if (!Component)
		{
			Component = ResolveComponent(MeshComp);
		}

		if (Component)
		{
			UTelegraphShapeLibrary::DrawDebugShape(
				Component,
				Shape,
				Component->BuildOrigin(Socket, LocalOffset, YawOffset),
				Style.Color,
				/*Duration=*/0.f);
		}
	}
#endif // ENABLE_DRAW_DEBUG
}

void UAnimNotifyState_Telegraph::NotifyEnd(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	const FAnimNotifyEventReference& EventReference)
{
	if (UTelegraphComponent* Component = ResolveComponent(MeshComp))
	{
		Component->EndTelegraph(this, bResolveOnEnd);
	}

	Super::NotifyEnd(MeshComp, Animation, EventReference);
}

FString UAnimNotifyState_Telegraph::GetNotifyName_Implementation() const
{
	// Shows the shape on the timeline bar, so a montage full of these stays readable.
	const UEnum* ShapeEnum = StaticEnum<ETelegraphShape>();
	const FString ShapeName = ShapeEnum ? ShapeEnum->GetDisplayNameTextByValue(static_cast<int64>(Shape.Shape)).ToString() : TEXT("Shape");
	return FString::Printf(TEXT("Telegraph (%s)"), *ShapeName);
}

#if WITH_EDITOR
bool UAnimNotifyState_Telegraph::CanBePlaced(UAnimSequenceBase* Animation) const
{
	return Animation != nullptr;
}
#endif
