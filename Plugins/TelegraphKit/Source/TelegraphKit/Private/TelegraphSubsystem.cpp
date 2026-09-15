#include "TelegraphSubsystem.h"

#include "Components/DecalComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "TelegraphSettings.h"

namespace
{
	/**
	 * A decal projects along -X of its own transform, so pitching it down by 90 degrees
	 * aims it at the ground. Yaw then carries the shape's facing.
	 */
	FTransform MakeDecalTransform(const FTelegraphShape& Shape, const FTransform& Origin)
	{
		const FVector2D CenterOffset = Shape.GetLocalCenterOffset();
		const FVector Center = Origin.TransformPosition(FVector(CenterOffset.X, CenterOffset.Y, 0.f));

		FRotator Rotation = Origin.Rotator();
		Rotation.Pitch -= 90.f;
		Rotation.Roll = 0.f;

		return FTransform(Rotation, Center);
	}
}

bool UTelegraphSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}

	// Editor preview and thumbnail worlds have no business owning a decal pool.
	const UWorld* World = Cast<UWorld>(Outer);
	return World && (World->IsGameWorld());
}

void UTelegraphSubsystem::Deinitialize()
{
	Slots.Reset();
	PoolActor = nullptr;
	ActiveCount = 0;

	Super::Deinitialize();
}

UTelegraphSubsystem* UTelegraphSubsystem::Get(const UObject* WorldContextObject)
{
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	return World ? World->GetSubsystem<UTelegraphSubsystem>() : nullptr;
}

AActor* UTelegraphSubsystem::GetOrCreatePoolActor()
{
	if (PoolActor)
	{
		return PoolActor;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.Name = TEXT("TelegraphPool");
	SpawnParams.ObjectFlags |= RF_Transient;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	PoolActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
	if (PoolActor)
	{
		USceneComponent* Root = NewObject<USceneComponent>(PoolActor, TEXT("Root"));
		PoolActor->SetRootComponent(Root);
		Root->RegisterComponent();

#if WITH_EDITOR
		PoolActor->SetActorLabel(TEXT("TelegraphPool"));
#endif
	}

	return PoolActor;
}

int32 UTelegraphSubsystem::AcquireSlot()
{
	const UTelegraphSettings& Settings = UTelegraphSettings::Get();
	const int32 Cap = FMath::Max(1, Settings.MaxConcurrentTelegraphs);

	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		if (!Slots[Index].bActive)
		{
			return Index;
		}
	}

	if (Slots.Num() < Cap)
	{
		return Slots.AddDefaulted();
	}

	// At the ceiling. Recycle whichever telegraph has been on screen longest - it is the
	// one closest to resolving, so it is the one the player has had the most time to read.
	int32 OldestIndex = 0;
	float OldestStart = TNumericLimits<float>::Max();
	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		if (Slots[Index].StartTime < OldestStart)
		{
			OldestStart = Slots[Index].StartTime;
			OldestIndex = Index;
		}
	}

	++RecycleCount;
	return OldestIndex;
}

void UTelegraphSubsystem::PlaceDecal(FSlot& Slot)
{
	if (!Slot.Decal)
	{
		return;
	}

	const float HalfExtent = FMath::Max(Slot.Shape.GetBoundingHalfExtent(), 1.f);

	// DecalSize.X is the projection depth; Y and Z are the footprint on the surface.
	Slot.Decal->DecalSize = FVector(Slot.Shape.ProjectionHeight, HalfExtent, HalfExtent);
	Slot.Decal->SetWorldTransform(MakeDecalTransform(Slot.Shape, Slot.Origin));
}

FTelegraphHandle UTelegraphSubsystem::Begin(
	const FTelegraphShape& Shape,
	const FTransform& Origin,
	float Duration,
	const FTelegraphStyle& Style)
{
	FTelegraphHandle Handle;

	UWorld* World = GetWorld();
	AActor* Pool = GetOrCreatePoolActor();
	if (!World || !Pool)
	{
		return Handle;
	}

	const int32 Index = AcquireSlot();
	FSlot& Slot = Slots[Index];

	// Recycling a live slot: drop the previous occupant before taking it over.
	if (Slot.bActive)
	{
		--ActiveCount;
	}

	if (!Slot.Decal)
	{
		Slot.Decal = NewObject<UDecalComponent>(Pool);
		Slot.Decal->SetupAttachment(Pool->GetRootComponent());
		Slot.Decal->SetSortOrder(UTelegraphSettings::Get().DecalSortOrder);
		Slot.Decal->RegisterComponent();
	}

	const UTelegraphSettings& Settings = UTelegraphSettings::Get();
	UMaterialInterface* SourceMaterial = Style.MaterialOverride.LoadSynchronous();
	if (!SourceMaterial)
	{
		SourceMaterial = Cast<UMaterialInterface>(Settings.DefaultDecalMaterial.TryLoad());
	}

	// One MID per slot, created once and reused for the life of the pool.
	if (SourceMaterial && (!Slot.MID || Slot.MID->Parent != SourceMaterial))
	{
		Slot.MID = UMaterialInstanceDynamic::Create(SourceMaterial, Slot.Decal);
		Slot.Decal->SetDecalMaterial(Slot.MID);
	}

	Slot.Shape = Shape;
	Slot.Origin = Origin;
	Slot.StartTime = World->GetTimeSeconds();
	Slot.Duration = FMath::Max(Duration, KINDA_SMALL_NUMBER);
	Slot.Serial = NextSerial++;
	Slot.bActive = true;
	++ActiveCount;

	if (Slot.MID)
	{
		UTelegraphShapeLibrary::ApplyToMaterial(Slot.MID, Slot.Shape);
		UTelegraphShapeLibrary::ApplyTimingToMaterial(Slot.MID, Slot.StartTime, Slot.Duration);
		Slot.MID->SetVectorParameterValue(TelegraphMaterialParams::Color, Style.Color);
	}

	PlaceDecal(Slot);
	Slot.Decal->SetVisibility(true);

	Handle.Index = Index;
	Handle.Serial = Slot.Serial;
	return Handle;
}

void UTelegraphSubsystem::Move(const FTelegraphHandle& Handle, const FTransform& Origin)
{
	if (!IsAlive(Handle))
	{
		return;
	}

	FSlot& Slot = Slots[Handle.Index];
	Slot.Origin = Origin;
	PlaceDecal(Slot);
}

void UTelegraphSubsystem::End(const FTelegraphHandle& Handle)
{
	if (!IsAlive(Handle))
	{
		return;
	}

	FSlot& Slot = Slots[Handle.Index];
	Slot.bActive = false;
	Slot.Serial = 0;
	--ActiveCount;

	if (Slot.Decal)
	{
		// Hidden, not destroyed. The component and its MID stay put for the next attack.
		Slot.Decal->SetVisibility(false);
	}
}

bool UTelegraphSubsystem::IsAlive(const FTelegraphHandle& Handle) const
{
	return Handle.IsSet()
		&& Slots.IsValidIndex(Handle.Index)
		&& Slots[Handle.Index].bActive
		&& Slots[Handle.Index].Serial == Handle.Serial;
}

const FTelegraphShape* UTelegraphSubsystem::GetShape(const FTelegraphHandle& Handle) const
{
	return IsAlive(Handle) ? &Slots[Handle.Index].Shape : nullptr;
}

bool UTelegraphSubsystem::Resolve(
	const FTelegraphHandle& Handle,
	ECollisionChannel Channel,
	const TArray<AActor*>& IgnoredActors,
	TArray<AActor*>& OutActors) const
{
	OutActors.Reset();

	if (!IsAlive(Handle))
	{
		return false;
	}

	const FSlot& Slot = Slots[Handle.Index];
	UTelegraphShapeLibrary::QueryOverlappingActors(this, Slot.Shape, Slot.Origin, Channel, IgnoredActors, OutActors);

	if (UTelegraphSettings::Get().bDrawDebugShapes)
	{
		UTelegraphShapeLibrary::DrawDebugShape(this, Slot.Shape, Slot.Origin, FLinearColor::Red, 1.f);
	}

	return true;
}
