#include "TelegraphSubsystem.h"

#include "Components/DecalComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "TelegraphKit.h"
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
		FVector Center = Origin.TransformPosition(FVector(CenterOffset.X, CenterOffset.Y, 0.f));

		// Bias the box downward so it is mostly below the origin. Centred on the origin it
		// would reach as far up as it does down, and paint the boss standing in it with its
		// own warning. Projecting downward is the honest reading anyway: this marks ground.
		Center.Z += (Shape.ProjectionAbove - Shape.ProjectionHeight) * 0.5f;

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

	const UWorld* World = Cast<UWorld>(Outer);
	if (!World)
	{
		return false;
	}

	// Game worlds, obviously. Editor preview worlds too, deliberately.
	//
	// The montage editor is where a telegraph's timing actually gets decided, so an
	// animator dragging the notify bar should see the marking answer in the same window.
	// Making them launch the game to check a half-second adjustment is how a feature like
	// this quietly stops being used. Thumbnail and other worlds still get nothing.
	return World->IsGameWorld() || World->WorldType == EWorldType::EditorPreview;
}

void UTelegraphSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// Load the default material now, while the world is being set up, instead of on the
	// first Begin. See DefaultMaterial in the header for why.
	TRACE_CPUPROFILER_EVENT_SCOPE(TelegraphKit_PreloadMaterial);
	DefaultMaterial = Cast<UMaterialInterface>(UTelegraphSettings::Get().DefaultDecalMaterial.TryLoad());
}

void UTelegraphSubsystem::Deinitialize()
{
	Slots.Reset();
	PoolActor = nullptr;
	DefaultMaterial = nullptr;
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

	// No fixed Name: an editor preview world can still be holding one from an earlier open,
	// and a name clash makes SpawnActor fail by returning null - which used to leave the
	// whole system quietly doing nothing.
	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags |= RF_Transient;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	PoolActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParams);
	if (!PoolActor)
	{
		UE_LOG(LogTelegraph, Warning,
			TEXT("Could not spawn the telegraph pool actor in world '%s'. No telegraphs will draw here."),
			*World->GetName());
		return nullptr;
	}

	USceneComponent* Root = NewObject<USceneComponent>(PoolActor, TEXT("Root"));
	PoolActor->SetRootComponent(Root);
	Root->RegisterComponent();

#if WITH_EDITOR
	PoolActor->SetActorLabel(TEXT("TelegraphPool"));
#endif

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
	// All three are half-extents, so the depth is half of the total reach - which
	// MakeDecalTransform has already shifted downward off the origin.
	const float HalfDepth = FMath::Max((Slot.Shape.ProjectionHeight + Slot.Shape.ProjectionAbove) * 0.5f, 1.f);

	Slot.Decal->DecalSize = FVector(HalfDepth, HalfExtent, HalfExtent);
	Slot.Decal->SetWorldTransform(MakeDecalTransform(Slot.Shape, Slot.Origin));
}

FTelegraphHandle UTelegraphSubsystem::Begin(
	const FTelegraphShape& Shape,
	const FTransform& Origin,
	float Duration,
	float FillRatio,
	const FTelegraphStyle& Style)
{
	// Covers slot acquisition and, the first time a slot is used, the decal and MID creation.
	// The first trace of this scope found the cost somewhere else: almost all of it was the
	// default material being loaded here on the first call. That load now runs in Initialize.
	TRACE_CPUPROFILER_EVENT_SCOPE(TelegraphKit_Begin);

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
		// Registered first, then attached. SetupAttachment only applies during construction;
		// for a component made at runtime it silently does nothing.
		Slot.Decal = NewObject<UDecalComponent>(Pool);
		Slot.Decal->SetSortOrder(UTelegraphSettings::Get().DecalSortOrder);
		Slot.Decal->RegisterComponent();
		Slot.Decal->AttachToComponent(Pool->GetRootComponent(), FAttachmentTransformRules::KeepWorldTransform);
	}

	const UTelegraphSettings& Settings = UTelegraphSettings::Get();
	// An override still loads on first use. Nothing in the demo sets one; a style that does
	// should have its material loaded with the attack's other assets.
	UMaterialInterface* SourceMaterial = Style.MaterialOverride.LoadSynchronous();
	if (!SourceMaterial)
	{
		// Normally loaded in Initialize already. Trying again only if that failed keeps a bad
		// path reporting through the warning below rather than going quiet.
		if (!DefaultMaterial)
		{
			DefaultMaterial = Cast<UMaterialInterface>(Settings.DefaultDecalMaterial.TryLoad());
		}
		SourceMaterial = DefaultMaterial;
	}

	if (!SourceMaterial)
	{
		static bool bWarned = false;
		if (!bWarned)
		{
			bWarned = true;
			UE_LOG(LogTelegraph, Warning,
				TEXT("No telegraph decal material. Set one at Project Settings > Plugins > TelegraphKit > Default Decal Material. ")
				TEXT("Shapes will still resolve, but nothing will be drawn."));
		}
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
		Slot.MID->SetVectorParameterValue(TelegraphMaterialParams::Color, Style.Color);

		// The material is told how long the fill takes, not how long the telegraph lives.
		// Progress then reaches 1 early and saturates there, and that plateau is the
		// "locked in, about to land" phase a material can pulse through. The gap between
		// the moment the player had to be clear and the moment the animation actually
		// connects is most of what makes an attack feel fair, so it is worth a knob.
		UTelegraphShapeLibrary::ApplyTimingToMaterial(
			Slot.MID,
			Slot.StartTime,
			Slot.Duration * FMath::Clamp(FillRatio, 0.05f, 1.f));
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
