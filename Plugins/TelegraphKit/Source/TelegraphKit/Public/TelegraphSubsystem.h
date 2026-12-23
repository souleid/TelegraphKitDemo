#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "TelegraphTypes.h"
#include "TelegraphSubsystem.generated.h"

class AActor;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;

/**
 * Reference to a live telegraph.
 *
 * Index plus serial, not a pointer: the slot behind it is pooled and will be handed to
 * somebody else. The serial makes a stale handle read as stale instead of silently
 * driving a telegraph that now belongs to a different attack.
 */
USTRUCT(BlueprintType)
struct TELEGRAPHKIT_API FTelegraphHandle
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Telegraph")
	int32 Index = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Telegraph")
	int32 Serial = 0;

	bool IsSet() const { return Index != INDEX_NONE; }
	void Reset() { Index = INDEX_NONE; Serial = 0; }
};

/** Look of one telegraph. Kept apart from FTelegraphShape so the shape stays purely about geometry. */
USTRUCT(BlueprintType)
struct TELEGRAPHKIT_API FTelegraphStyle
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telegraph")
	FLinearColor Color = FLinearColor(1.f, 0.25f, 0.1f, 1.f);

	/** Overrides the project default when set. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telegraph")
	TSoftObjectPtr<UMaterialInterface> MaterialOverride;
};

/**
 * Owns the decal pool and every live telegraph in the world.
 *
 * Pooling matters here more than it looks. Telegraphs are born and die in bursts -
 * a pack of enemies winds up together - which is the worst possible allocation pattern,
 * and it lands on the same frames the renderer is already struggling with. The pool
 * turns that into a fixed, pre-registered set of decal components with a hard ceiling
 * on how many can draw at once.
 *
 * Nothing here ticks. Wind-up fill is computed in the material from StartTime, and
 * expiry is checked lazily when handles are touched.
 */
UCLASS()
class TELEGRAPHKIT_API UTelegraphSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static UTelegraphSubsystem* Get(const UObject* WorldContextObject);

	/**
	 * Show a telegraph and return a handle to it.
	 *
	 * Duration is the whole window; it does not resolve anything by itself, the caller
	 * decides when the attack lands. FillRatio is the fraction of that window the marking
	 * spends filling - the remainder is time spent already full, which is where a material
	 * can pulse to say the area is locked in.
	 */
	FTelegraphHandle Begin(const FTelegraphShape& Shape, const FTransform& Origin, float Duration, float FillRatio, const FTelegraphStyle& Style);

	/** Re-place a live telegraph. Used by attacks that track their target during the wind-up. */
	void Move(const FTelegraphHandle& Handle, const FTransform& Origin);

	/** Hide a telegraph and return its slot to the pool. Safe to call on a stale handle. */
	void End(const FTelegraphHandle& Handle);

	/**
	 * Run the hit query for a live telegraph.
	 *
	 * Reads the shape and transform the decal is currently drawn from, so the answer is
	 * the one the player was shown. This is the pay-off for making FTelegraphShape the
	 * single source of truth.
	 *
	 * Returns false for a stale handle, including one whose slot the concurrency cap gave
	 * to a newer telegraph. A caller whose attack must land regardless keeps the shape and
	 * origin itself and queries those, as UTelegraphComponent does.
	 */
	bool Resolve(
		const FTelegraphHandle& Handle,
		ECollisionChannel Channel,
		const TArray<AActor*>& IgnoredActors,
		TArray<AActor*>& OutActors) const;

	bool IsAlive(const FTelegraphHandle& Handle) const;

	/** Shape currently being drawn for this handle, or null if the handle is stale. */
	const FTelegraphShape* GetShape(const FTelegraphHandle& Handle) const;

	/** Live telegraph count. Exposed for the demo overlay and for tests. */
	int32 GetActiveCount() const { return ActiveCount; }

	/** How many times the cap has forced a recycle. A non-zero number here means content is over budget. */
	int32 GetRecycleCount() const { return RecycleCount; }

private:
	struct FSlot
	{
		TObjectPtr<UDecalComponent> Decal = nullptr;
		TObjectPtr<UMaterialInstanceDynamic> MID = nullptr;

		FTelegraphShape Shape;
		FTransform Origin = FTransform::Identity;

		float StartTime = 0.f;
		float Duration = 0.f;
		int32 Serial = 0;
		bool bActive = false;
	};

	/** Slot index to reuse: a free one if there is any, otherwise the longest-running live telegraph. */
	int32 AcquireSlot();

	void PlaceDecal(FSlot& Slot);

	AActor* GetOrCreatePoolActor();

	UPROPERTY(Transient)
	TObjectPtr<AActor> PoolActor = nullptr;

	/**
	 * Project default decal material, loaded once in Initialize.
	 *
	 * Begin used to resolve it through the soft path on every call. A trace showed what that
	 * cost: the first telegraph of a fight loaded the material on the game thread
	 * (FlushAsyncLoading, about 29 ms in an editor build), which landed as a hitch in the
	 * middle of the boss's first attack. Initialize runs while the world is being set up,
	 * so the load moves into level loading, where a stall is expected.
	 */
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> DefaultMaterial = nullptr;

	TArray<FSlot> Slots;

	int32 ActiveCount = 0;
	int32 RecycleCount = 0;
	int32 NextSerial = 1;
};
