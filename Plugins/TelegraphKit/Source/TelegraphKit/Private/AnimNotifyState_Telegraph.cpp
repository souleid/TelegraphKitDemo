#include "AnimNotifyState_Telegraph.h"

#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "TelegraphComponent.h"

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
		Component->BeginTelegraph(this, Shape, Style, TotalDuration, Socket, LocalOffset);
	}
}

void UAnimNotifyState_Telegraph::NotifyTick(
	USkeletalMeshComponent* MeshComp,
	UAnimSequenceBase* Animation,
	float FrameDeltaTime,
	const FAnimNotifyEventReference& EventReference)
{
	Super::NotifyTick(MeshComp, Animation, FrameDeltaTime, EventReference);

	if (!bFollowOwner)
	{
		// Nothing to do. A stationary telegraph costs no CPU after it is placed - the fill
		// animation runs entirely in the material.
		return;
	}

	if (UTelegraphComponent* Component = ResolveComponent(MeshComp))
	{
		Component->UpdateTelegraph(this, Shape, Socket, LocalOffset);
	}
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
