#include "TelegraphTypes.h"

#include "DrawDebugHelpers.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace TelegraphMaterialParams
{
	const FName ShapeIndex(TEXT("ShapeIndex"));
	const FName Radius(TEXT("Radius"));
	const FName InnerRadius(TEXT("InnerRadius"));
	const FName CosHalfAngle(TEXT("CosHalfAngle"));
	const FName HalfLength(TEXT("HalfLength"));
	const FName HalfWidth(TEXT("HalfWidth"));
	const FName StartTime(TEXT("StartTime"));
	const FName Duration(TEXT("Duration"));
	const FName Color(TEXT("Color"));
}

float FTelegraphShape::GetBoundingHalfExtent() const
{
	switch (Shape)
	{
	case ETelegraphShape::Rectangle:
		return FMath::Max(Length * 0.5f, Width * 0.5f);

	case ETelegraphShape::Circle:
	case ETelegraphShape::Cone:
	case ETelegraphShape::Ring:
	default:
		return Radius;
	}
}

FVector2D FTelegraphShape::GetLocalCenterOffset() const
{
	// Rectangle is the only shape that grows out of the origin rather than around it.
	return (Shape == ETelegraphShape::Rectangle)
		? FVector2D(Length * 0.5f, 0.f)
		: FVector2D::ZeroVector;
}

void UTelegraphShapeLibrary::ApplyToMaterial(UMaterialInstanceDynamic* MID, const FTelegraphShape& Shape)
{
	if (!MID)
	{
		return;
	}

	// Everything below is expressed as a fraction of the decal's half extent, so the
	// material never needs to know how big this particular telegraph is.
	const float HalfExtent = FMath::Max(Shape.GetBoundingHalfExtent(), KINDA_SMALL_NUMBER);
	const float InvHalfExtent = 1.f / HalfExtent;

	MID->SetScalarParameterValue(TelegraphMaterialParams::ShapeIndex, static_cast<float>(Shape.Shape));
	MID->SetScalarParameterValue(TelegraphMaterialParams::Radius, Shape.Radius * InvHalfExtent);
	MID->SetScalarParameterValue(TelegraphMaterialParams::InnerRadius, Shape.InnerRadius * InvHalfExtent);
	MID->SetScalarParameterValue(TelegraphMaterialParams::HalfLength, Shape.Length * 0.5f * InvHalfExtent);
	MID->SetScalarParameterValue(TelegraphMaterialParams::HalfWidth, Shape.Width * 0.5f * InvHalfExtent);

	// Trig once here rather than per pixel in the shader.
	MID->SetScalarParameterValue(
		TelegraphMaterialParams::CosHalfAngle,
		FMath::Cos(FMath::DegreesToRadians(Shape.Angle * 0.5f)));
}

void UTelegraphShapeLibrary::ApplyTimingToMaterial(UMaterialInstanceDynamic* MID, float InStartTime, float InDuration)
{
	if (!MID)
	{
		return;
	}

	MID->SetScalarParameterValue(TelegraphMaterialParams::StartTime, InStartTime);
	MID->SetScalarParameterValue(TelegraphMaterialParams::Duration, FMath::Max(InDuration, KINDA_SMALL_NUMBER));
}

bool UTelegraphShapeLibrary::IsPointInside(const FTelegraphShape& Shape, const FTransform& Origin, const FVector& WorldPoint)
{
	// Work in the shape's own frame: +X forward, XY is the ground plane.
	const FVector Local = Origin.InverseTransformPosition(WorldPoint);
	const FVector2D P(Local.X, Local.Y);
	const float DistSq = P.SizeSquared();

	switch (Shape.Shape)
	{
	case ETelegraphShape::Circle:
	{
		return DistSq <= FMath::Square(Shape.Radius);
	}

	case ETelegraphShape::Ring:
	{
		return DistSq <= FMath::Square(Shape.Radius)
			&& DistSq >= FMath::Square(Shape.InnerRadius);
	}

	case ETelegraphShape::Cone:
	{
		if (DistSq > FMath::Square(Shape.Radius))
		{
			return false;
		}
		if (DistSq <= KINDA_SMALL_NUMBER)
		{
			// Standing on the apex: inside every cone.
			return true;
		}

		// dot(normalize(P), forward) where forward is (1, 0), so just P.X / |P|.
		const float CosToPoint = P.X * FMath::InvSqrt(DistSq);
		const float CosHalf = FMath::Cos(FMath::DegreesToRadians(Shape.Angle * 0.5f));
		return CosToPoint >= CosHalf;
	}

	case ETelegraphShape::Rectangle:
	{
		return P.X >= 0.f
			&& P.X <= Shape.Length
			&& FMath::Abs(P.Y) <= Shape.Width * 0.5f;
	}

	default:
		return false;
	}
}

void UTelegraphShapeLibrary::QueryOverlappingActors(
	const UObject* WorldContextObject,
	const FTelegraphShape& Shape,
	const FTransform& Origin,
	ECollisionChannel Channel,
	const TArray<AActor*>& IgnoredActors,
	TArray<AActor*>& OutActors)
{
	OutActors.Reset();

	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!World)
	{
		return;
	}

	// Broad phase: one sphere big enough to contain the shape, centred on its bounds.
	const FVector2D CenterOffset = Shape.GetLocalCenterOffset();
	const FVector BroadCenter = Origin.TransformPosition(FVector(CenterOffset.X, CenterOffset.Y, 0.f));
	const float BroadRadius = FMath::Sqrt(FMath::Square(Shape.GetBoundingHalfExtent()) + FMath::Square(Shape.ProjectionHeight));

	FCollisionQueryParams Params(SCENE_QUERY_STAT(TelegraphOverlap), /*bTraceComplex=*/false);
	Params.AddIgnoredActors(IgnoredActors);

	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByChannel(
		Overlaps,
		BroadCenter,
		FQuat::Identity,
		Channel,
		FCollisionShape::MakeSphere(BroadRadius),
		Params);

	// Narrow phase: the exact same predicate the decal is drawn from.
	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Actor = Overlap.GetActor();
		if (!Actor || OutActors.Contains(Actor))
		{
			continue;
		}

		if (IsPointInside(Shape, Origin, Actor->GetActorLocation()))
		{
			OutActors.Add(Actor);
		}
	}
}

void UTelegraphShapeLibrary::DrawDebugShape(
	const UObject* WorldContextObject,
	const FTelegraphShape& Shape,
	const FTransform& Origin,
	FLinearColor DrawColor,
	float Duration)
{
#if ENABLE_DRAW_DEBUG
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!World)
	{
		return;
	}

	const FColor Color = DrawColor.ToFColor(true);
	const float LineThickness = 2.f;

	// Duration <= 0 means this frame only, which is what a per-tick preview draw wants.
	// Persistent lines would stack one full set per frame and never clear themselves.
	const bool bPersistent = false;
	const float LifeTime = (Duration > 0.f) ? Duration : -1.f;

	// Trace the outline by walking the same predicate the hit test uses, so the debug
	// draw cannot quietly disagree with the thing it is meant to verify.
	auto LocalToWorld = [&Origin](float X, float Y)
	{
		return Origin.TransformPosition(FVector(X, Y, 0.f));
	};

	constexpr int32 SegmentCount = 48;

	switch (Shape.Shape)
	{
	case ETelegraphShape::Circle:
	case ETelegraphShape::Ring:
	{
		const float Radii[2] = { Shape.Radius, Shape.InnerRadius };
		const int32 RingsToDraw = (Shape.Shape == ETelegraphShape::Ring) ? 2 : 1;

		for (int32 RingIndex = 0; RingIndex < RingsToDraw; ++RingIndex)
		{
			const float R = Radii[RingIndex];
			for (int32 i = 0; i < SegmentCount; ++i)
			{
				const float A0 = 2.f * PI * i / SegmentCount;
				const float A1 = 2.f * PI * (i + 1) / SegmentCount;
				DrawDebugLine(World,
					LocalToWorld(R * FMath::Cos(A0), R * FMath::Sin(A0)),
					LocalToWorld(R * FMath::Cos(A1), R * FMath::Sin(A1)),
					Color, bPersistent, LifeTime, 0, LineThickness);
			}
		}
		break;
	}

	case ETelegraphShape::Cone:
	{
		const float Half = FMath::DegreesToRadians(Shape.Angle * 0.5f);
		const float R = Shape.Radius;

		for (int32 i = 0; i < SegmentCount; ++i)
		{
			const float A0 = FMath::Lerp(-Half, Half, static_cast<float>(i) / SegmentCount);
			const float A1 = FMath::Lerp(-Half, Half, static_cast<float>(i + 1) / SegmentCount);
			DrawDebugLine(World,
				LocalToWorld(R * FMath::Cos(A0), R * FMath::Sin(A0)),
				LocalToWorld(R * FMath::Cos(A1), R * FMath::Sin(A1)),
				Color, bPersistent, LifeTime, 0, LineThickness);
		}

		// The two edges back to the apex.
		DrawDebugLine(World, LocalToWorld(0.f, 0.f), LocalToWorld(R * FMath::Cos(-Half), R * FMath::Sin(-Half)),
			Color, bPersistent, LifeTime, 0, LineThickness);
		DrawDebugLine(World, LocalToWorld(0.f, 0.f), LocalToWorld(R * FMath::Cos(Half), R * FMath::Sin(Half)),
			Color, bPersistent, LifeTime, 0, LineThickness);
		break;
	}

	case ETelegraphShape::Rectangle:
	{
		const float HalfW = Shape.Width * 0.5f;
		const FVector Corners[4] =
		{
			LocalToWorld(0.f, -HalfW),
			LocalToWorld(Shape.Length, -HalfW),
			LocalToWorld(Shape.Length,  HalfW),
			LocalToWorld(0.f,  HalfW)
		};

		for (int32 i = 0; i < 4; ++i)
		{
			DrawDebugLine(World, Corners[i], Corners[(i + 1) % 4], Color, bPersistent, LifeTime, 0, LineThickness);
		}
		break;
	}
	}
#endif // ENABLE_DRAW_DEBUG
}
