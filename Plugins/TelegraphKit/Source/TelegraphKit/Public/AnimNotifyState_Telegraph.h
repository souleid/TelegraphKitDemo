#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "TelegraphSubsystem.h"
#include "TelegraphTypes.h"
#include "AnimNotifyState_Telegraph.generated.h"

/**
 * Drives a telegraph from a montage timeline.
 *
 * This is the point of the whole plugin. A telegraph is not really a gameplay object -
 * it is the wind-up half of an animation, and the only person who can say when the
 * warning should appear and how long it lasts is whoever authored the swing. Putting it
 * on the timeline as a notify state hands that decision to them: drag the bar to move
 * the warning, stretch it to give the player more time to dodge. No code, no round trip
 * through a programmer, and the warning cannot drift out of sync with the animation
 * because it *is* the animation.
 *
 * NotifyState rather than Notify because a telegraph is a window, not an instant, and
 * Begin/Tick/End map onto appear / follow / land with nothing left over.
 *
 * Per-actor state lives on UTelegraphComponent: one notify object is shared by every
 * actor playing the montage, so it cannot hold a handle itself.
 */
UCLASS(EditInlineNew, Const, HideCategories = Object, CollapseCategories, meta = (DisplayName = "Telegraph"))
class TELEGRAPHKIT_API UAnimNotifyState_Telegraph : public UAnimNotifyState
{
	GENERATED_BODY()

public:
	UAnimNotifyState_Telegraph();

	/** Footprint of the attack. Drives the decal and the hit query alike. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Telegraph")
	FTelegraphShape Shape;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Telegraph")
	FTelegraphStyle Style;

	/** Anchor the shape to this socket instead of the actor root. Leave empty for the root. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Telegraph")
	FName Socket;

	/**
	 * Aim the shape off the anchor's forward, in degrees. Positive turns right.
	 *
	 * Only yaw is offered, because only yaw survives: a telegraph is a ground shape, so
	 * pitch and roll are thrown away when the origin is built. A swing that comes in from
	 * the side is aimed here, not by rotating the mesh.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Telegraph", meta = (UIMin = "-180.0", UIMax = "180.0"))
	float YawOffset = 0.f;

	/** Extra offset in the shape's own frame, applied after YawOffset. Pushes a cone out in front. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Telegraph")
	FVector LocalOffset = FVector::ZeroVector;

	/**
	 * Fraction of the notify window the marking spends filling. The rest is spent already
	 * full, which is the material's cue to pulse.
	 *
	 * The point of the split is that the moment a player has to be clear of the ground is
	 * not the moment the animation connects - there is a beat in between where the outcome
	 * is already decided and the boss is still swinging. Sizing that beat is most of what
	 * makes an attack feel fair rather than cheap, and the person sizing it should be the
	 * one who authored the swing.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Telegraph", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float FillRatio = 0.75f;

	/**
	 * Re-place the shape every frame so it follows the boss as it turns.
	 *
	 * Off is usually the better answer: a marking that keeps chasing the player cannot be
	 * dodged by moving, which is the one thing the marking is asking them to do. Turn it on
	 * for attacks that are meant to track, and leave it off for everything the player is
	 * supposed to step out of.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Telegraph")
	bool bFollowOwner = false;

	/**
	 * Run the hit query when the window closes.
	 *
	 * On by default so the notify is self-contained: the end of the bar is the moment the
	 * attack lands. Turn it off when an ability system owns the damage and the notify is
	 * only being asked to draw.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Telegraph")
	bool bResolveOnEnd = true;

	virtual void NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyTick(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float FrameDeltaTime, const FAnimNotifyEventReference& EventReference) override;
	virtual void NotifyEnd(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference) override;

	virtual FString GetNotifyName_Implementation() const override;

#if WITH_EDITOR
	virtual bool CanBePlaced(UAnimSequenceBase* Animation) const override;
#endif

private:
	/** Finds the owner's telegraph component, adding one if the actor has not got it yet. */
	static class UTelegraphComponent* ResolveComponent(USkeletalMeshComponent* MeshComp);
};
