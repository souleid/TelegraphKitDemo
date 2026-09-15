#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TelegraphSubsystem.h"
#include "TelegraphTypes.h"
#include "TelegraphComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnTelegraphResolved, const TArray<AActor*>&, HitActors, FTelegraphShape, Shape);

/**
 * Per-actor owner of that actor's telegraphs.
 *
 * It exists because of how UAnimNotifyState works: one notify object is shared by every
 * actor playing the montage, so the notify itself cannot hold a handle. The state has to
 * live somewhere per-actor, and this is that somewhere. Keying by the notify object also
 * lets a single montage run several telegraphs at once.
 *
 * Deliberately does not tick. Following is driven by the notify's own tick, which only
 * runs while a telegraph is actually on screen.
 */
UCLASS(ClassGroup = (Telegraph), meta = (BlueprintSpawnableComponent))
class TELEGRAPHKIT_API UTelegraphComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UTelegraphComponent();

	/** Fires when a telegraph resolves, with the actors that were inside the shape. */
	UPROPERTY(BlueprintAssignable, Category = "Telegraph")
	FOnTelegraphResolved OnTelegraphResolved;

	/** Collision channel the hit query runs against. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telegraph")
	TEnumAsByte<ECollisionChannel> QueryChannel = ECC_Pawn;

	/** Leave on so a boss never telegraphs itself into its own attack. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telegraph")
	bool bIgnoreOwner = true;

	/**
	 * Show a telegraph. Origin is built from the owner, offset by Socket when one is named.
	 * Key is any object used to identify this telegraph later - the notify passes itself.
	 */
	FTelegraphHandle BeginTelegraph(
		const UObject* Key,
		const FTelegraphShape& Shape,
		const FTelegraphStyle& Style,
		float Duration,
		FName Socket,
		const FVector& LocalOffset,
		float YawOffset);

	/** Re-place a live telegraph against the owner's current transform. */
	void UpdateTelegraph(const UObject* Key, const FTelegraphShape& Shape, FName Socket, const FVector& LocalOffset, float YawOffset);

	/** Take the telegraph down, optionally running the hit query first. */
	void EndTelegraph(const UObject* Key, bool bResolve);

	/** Blueprint-facing one-shot: show a shape for Duration, then resolve. */
	UFUNCTION(BlueprintCallable, Category = "Telegraph")
	void PlayTelegraph(const FTelegraphShape& Shape, const FTelegraphStyle& Style, float Duration, FName Socket, float YawOffset = 0.f);

	/**
	 * Shape origin for this owner: socket transform when named, actor transform otherwise,
	 * flattened to the ground plane and aimed by YawOffset.
	 */
	FTransform BuildOrigin(FName Socket, const FVector& LocalOffset, float YawOffset) const;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void ResolveInternal(const FTelegraphHandle& Handle);

	/** Live telegraphs, keyed by whoever started them. */
	TMap<TWeakObjectPtr<const UObject>, FTelegraphHandle> ActiveTelegraphs;

	FTimerHandle OneShotTimer;
	FTelegraphHandle OneShotHandle;
};
