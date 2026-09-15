#include "TelegraphComponent.h"

#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"

UTelegraphComponent::UTelegraphComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UTelegraphComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UTelegraphSubsystem* Subsystem = UTelegraphSubsystem::Get(this))
	{
		for (const TPair<TWeakObjectPtr<const UObject>, FTelegraphHandle>& Pair : ActiveTelegraphs)
		{
			Subsystem->End(Pair.Value);
		}
		Subsystem->End(OneShotHandle);
	}
	ActiveTelegraphs.Reset();
	OneShotHandle.Reset();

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
	if (FTelegraphHandle* Existing = ActiveTelegraphs.Find(Key))
	{
		Subsystem->End(*Existing);
	}

	Handle = Subsystem->Begin(Shape, BuildOrigin(Socket, LocalOffset, YawOffset), Duration, Style);
	ActiveTelegraphs.Add(Key, Handle);
	return Handle;
}

void UTelegraphComponent::UpdateTelegraph(const UObject* Key, const FTelegraphShape& Shape, FName Socket, const FVector& LocalOffset, float YawOffset)
{
	UTelegraphSubsystem* Subsystem = UTelegraphSubsystem::Get(this);
	const FTelegraphHandle* Handle = Key ? ActiveTelegraphs.Find(Key) : nullptr;
	if (!Subsystem || !Handle)
	{
		return;
	}

	Subsystem->Move(*Handle, BuildOrigin(Socket, LocalOffset, YawOffset));
}

void UTelegraphComponent::EndTelegraph(const UObject* Key, bool bResolve)
{
	UTelegraphSubsystem* Subsystem = UTelegraphSubsystem::Get(this);
	if (!Subsystem || !Key)
	{
		return;
	}

	FTelegraphHandle Handle;
	if (!ActiveTelegraphs.RemoveAndCopyValue(Key, Handle))
	{
		return;
	}

	if (bResolve)
	{
		ResolveInternal(Handle);
	}

	Subsystem->End(Handle);
}

void UTelegraphComponent::ResolveInternal(const FTelegraphHandle& Handle)
{
	UTelegraphSubsystem* Subsystem = UTelegraphSubsystem::Get(this);
	if (!Subsystem || !Subsystem->IsAlive(Handle))
	{
		return;
	}

	TArray<AActor*> Ignored;
	if (bIgnoreOwner && GetOwner())
	{
		Ignored.Add(GetOwner());
	}

	// Read the shape back off the subsystem rather than rebuilding it: listeners need the
	// footprint the player was actually shown, including any edits made mid wind-up.
	const FTelegraphShape* ResolvedShape = Subsystem->GetShape(Handle);

	TArray<AActor*> HitActors;
	if (ResolvedShape && Subsystem->Resolve(Handle, QueryChannel, Ignored, HitActors))
	{
		OnTelegraphResolved.Broadcast(HitActors, *ResolvedShape);
	}
}

void UTelegraphComponent::PlayTelegraph(const FTelegraphShape& Shape, const FTelegraphStyle& Style, float Duration, FName Socket, float YawOffset)
{
	UWorld* World = GetWorld();
	UTelegraphSubsystem* Subsystem = UTelegraphSubsystem::Get(this);
	if (!World || !Subsystem)
	{
		return;
	}

	Subsystem->End(OneShotHandle);
	OneShotHandle = Subsystem->Begin(Shape, BuildOrigin(Socket, FVector::ZeroVector, YawOffset), Duration, Style);

	World->GetTimerManager().ClearTimer(OneShotTimer);
	World->GetTimerManager().SetTimer(
		OneShotTimer,
		FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			ResolveInternal(OneShotHandle);
			if (UTelegraphSubsystem* Sub = UTelegraphSubsystem::Get(this))
			{
				Sub->End(OneShotHandle);
			}
			OneShotHandle.Reset();
		}),
		FMath::Max(Duration, KINDA_SMALL_NUMBER),
		/*bLoop=*/false);
}
