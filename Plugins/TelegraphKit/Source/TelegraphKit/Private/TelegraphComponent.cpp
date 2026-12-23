#include "TelegraphComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "TelegraphSettings.h"
#include "TimerManager.h"

UTelegraphComponent::UTelegraphComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UTelegraphComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UTelegraphSubsystem* Subsystem = UTelegraphSubsystem::Get(this))
	{
		for (const TPair<TWeakObjectPtr<const UObject>, FActiveTelegraph>& Pair : ActiveTelegraphs)
		{
			Subsystem->End(Pair.Value.Handle);
		}
		if (OneShot.IsSet())
		{
			Subsystem->End(OneShot->Handle);
		}
	}
	ActiveTelegraphs.Reset();
	OneShot.Reset();

	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(OneShotTimer);
	}

	Super::EndPlay(EndPlayReason);
}

FTransform UTelegraphComponent::BuildOrigin(FName Socket, const FVector& LocalOffset, float YawOffset) const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return FTransform::Identity;
	}

	FTransform Base = Owner->GetActorTransform();

	if (!Socket.IsNone())
	{
		if (const USkeletalMeshComponent* Mesh = Owner->FindComponentByClass<USkeletalMeshComponent>())
		{
			if (Mesh->DoesSocketExist(Socket))
			{
				Base = Mesh->GetSocketTransform(Socket, RTS_World);
			}
		}
	}

	// Telegraphs are ground shapes, so pitch and roll are discarded: a boss that leans
	// mid-swing must not tip its marking off the floor, and the decal has to keep
	// projecting straight down. Yaw is the only rotation that means anything here, which
	// is why the knob exposed to animators is yaw and nothing else.
	FRotator Rotation = Base.Rotator();
	Rotation.Pitch = 0.f;
	Rotation.Roll = 0.f;
	Rotation.Yaw += YawOffset;

	// Offset is applied after the aim, in the shape's own frame - so pushing a cone
	// forward sends it out along where it points, not along where the boss happens to face.
	const FVector Location = Base.GetLocation() + Rotation.RotateVector(LocalOffset);

	return FTransform(Rotation, Location, FVector::OneVector);
}

FTelegraphHandle UTelegraphComponent::BeginTelegraph(
	const UObject* Key,
	const FTelegraphShape& Shape,
	const FTelegraphStyle& Style,
	float Duration,
	float FillRatio,
	FName Socket,
	const FVector& LocalOffset,
	float YawOffset)
{
	FTelegraphHandle Handle;

	UTelegraphSubsystem* Subsystem = UTelegraphSubsystem::Get(this);
	if (!Subsystem || !Key)
	{
		return Handle;
	}

	// A montage restarting on the same actor should replace its telegraph, not stack one.
	if (const FActiveTelegraph* Existing = ActiveTelegraphs.Find(Key))
	{
		Subsystem->End(Existing->Handle);
	}

	FActiveTelegraph& Telegraph = ActiveTelegraphs.Add(Key);
	Telegraph.Shape = Shape;
	Telegraph.Origin = BuildOrigin(Socket, LocalOffset, YawOffset);
	Telegraph.Handle = Subsystem->Begin(Telegraph.Shape, Telegraph.Origin, Duration, FillRatio, Style);
	return Telegraph.Handle;
}

void UTelegraphComponent::UpdateTelegraph(const UObject* Key, const FTelegraphShape& Shape, FName Socket, const FVector& LocalOffset, float YawOffset)
{
	FActiveTelegraph* Telegraph = Key ? ActiveTelegraphs.Find(Key) : nullptr;
	if (!Telegraph)
	{
		return;
	}

	// The record moves even when the decal is gone, so a tracking attack that lost its
	// marking to the cap still lands where the boss is now aiming.
	Telegraph->Origin = BuildOrigin(Socket, LocalOffset, YawOffset);

	if (UTelegraphSubsystem* Subsystem = UTelegraphSubsystem::Get(this))
	{
		Subsystem->Move(Telegraph->Handle, Telegraph->Origin);
	}
}

void UTelegraphComponent::EndTelegraph(const UObject* Key, bool bResolve)
{
	UTelegraphSubsystem* Subsystem = UTelegraphSubsystem::Get(this);
	if (!Subsystem || !Key)
	{
		return;
	}

	FActiveTelegraph Telegraph;
	if (!ActiveTelegraphs.RemoveAndCopyValue(Key, Telegraph))
	{
		return;
	}

	if (bResolve)
	{
		ResolveInternal(Telegraph);
	}

	Subsystem->End(Telegraph.Handle);
}

void UTelegraphComponent::ResolveInternal(const FActiveTelegraph& Telegraph)
{
	TArray<AActor*> Ignored;
	if (bIgnoreOwner && GetOwner())
	{
		Ignored.Add(GetOwner());
	}

	// Resolve from the component's own copy, not from the subsystem's slot. While the decal
	// is up the two hold the same shape and origin, so listeners still get the footprint the
	// player was shown. Once the cap has recycled the slot, only this copy is left, and the
	// attack has to land anyway: the cap is a rendering budget and must not change who gets hit.
	TArray<AActor*> HitActors;
	{
		// The hit test alone. The broadcast below runs game code, so it stays outside.
		TRACE_CPUPROFILER_EVENT_SCOPE(TelegraphKit_ResolveQuery);
		UTelegraphShapeLibrary::QueryOverlappingActors(this, Telegraph.Shape, Telegraph.Origin, QueryChannel, Ignored, HitActors);
	}

	if (UTelegraphSettings::Get().bDrawDebugShapes)
	{
		UTelegraphShapeLibrary::DrawDebugShape(this, Telegraph.Shape, Telegraph.Origin, FLinearColor::Red, 1.f);
	}

	OnTelegraphResolved.Broadcast(HitActors, Telegraph.Shape);
}

void UTelegraphComponent::PlayTelegraph(const FTelegraphShape& Shape, const FTelegraphStyle& Style, float Duration, FName Socket, float YawOffset, float FillRatio)
{
	UWorld* World = GetWorld();
	UTelegraphSubsystem* Subsystem = UTelegraphSubsystem::Get(this);
	if (!World || !Subsystem)
	{
		return;
	}

	if (OneShot.IsSet())
	{
		Subsystem->End(OneShot->Handle);
	}

	FActiveTelegraph& Telegraph = OneShot.Emplace();
	Telegraph.Shape = Shape;
	Telegraph.Origin = BuildOrigin(Socket, FVector::ZeroVector, YawOffset);
	Telegraph.Handle = Subsystem->Begin(Telegraph.Shape, Telegraph.Origin, Duration, FillRatio, Style);

	World->GetTimerManager().ClearTimer(OneShotTimer);
	World->GetTimerManager().SetTimer(
		OneShotTimer,
		FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			if (!OneShot.IsSet())
			{
				return;
			}

			// Taken out before resolving, so a listener that starts the next one-shot from
			// OnTelegraphResolved does not have it ended along with this one.
			const FActiveTelegraph Landed = OneShot.GetValue();
			OneShot.Reset();

			ResolveInternal(Landed);
			if (UTelegraphSubsystem* Sub = UTelegraphSubsystem::Get(this))
			{
				Sub->End(Landed.Handle);
			}
		}),
		FMath::Max(Duration, KINDA_SMALL_NUMBER),
		/*bLoop=*/false);
}
