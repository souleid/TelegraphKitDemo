#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TelegraphTypes.generated.h"

class UMaterialInstanceDynamic;

// ScriptName because Python strips the E and F prefixes, and this enum and FTelegraphShape
// would both come out as TelegraphShape. Only one of them can own that name in the unreal
// module, and the editor's MCP toolsets run through Python. The struct keeps the plain name because it
// is the one scripts handle most.
UENUM(BlueprintType, meta = (ScriptName = "TelegraphShapeType"))
enum class ETelegraphShape : uint8
{
	/** Filled circle centred on the origin. */
	Circle		UMETA(DisplayName = "Circle"),

	/** Pie slice opening along +X, centred on the origin. */
	Cone		UMETA(DisplayName = "Cone"),

	/** Box extending forward from the origin along +X. */
	Rectangle	UMETA(DisplayName = "Rectangle"),

	/** Donut centred on the origin - safe in the middle. */
	Ring		UMETA(DisplayName = "Ring")
};

/**
 * The single source of truth for a telegraph's footprint.
 *
 * Both the ground decal and the hit query read this one struct. Nothing else is
 * allowed to describe the shape.
 *
 * The reason is a bug class, not tidiness: if the visual and the hit test each
 * carry their own idea of the shape, they drift, and the player gets hit by
 * something they could not see. That is the worst thing an action game can ship,
 * and it is unfixable after the fact because designers have already tuned around
 * the wrong numbers.
 *
 * Convention: all shapes live on the XY plane of the transform they are placed
 * with. +X is the shape's forward. Units are centimetres.
 */
USTRUCT(BlueprintType)
struct TELEGRAPHKIT_API FTelegraphShape
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telegraph")
	ETelegraphShape Shape = ETelegraphShape::Circle;

	/** Circle / Cone / Ring: outer radius. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telegraph",
		meta = (ClampMin = "0.0", EditCondition = "Shape != ETelegraphShape::Rectangle", EditConditionHides))
	float Radius = 300.f;

	/** Ring: inner radius. The hole the player can stand in. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telegraph",
		meta = (ClampMin = "0.0", EditCondition = "Shape == ETelegraphShape::Ring", EditConditionHides))
	float InnerRadius = 150.f;

	/** Cone: full sweep angle in degrees, centred on +X. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telegraph",
		meta = (ClampMin = "0.0", ClampMax = "360.0", EditCondition = "Shape == ETelegraphShape::Cone", EditConditionHides))
	float Angle = 90.f;

	/** Rectangle: reach along +X, measured from the origin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telegraph",
		meta = (ClampMin = "0.0", EditCondition = "Shape == ETelegraphShape::Rectangle", EditConditionHides))
	float Length = 600.f;

	/** Rectangle: total width across Y. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telegraph",
		meta = (ClampMin = "0.0", EditCondition = "Shape == ETelegraphShape::Rectangle", EditConditionHides))
	float Width = 200.f;

	/**
	 * How far the decal projection reaches below the origin. Keep this generous - it is
	 * what lets the marking hug stairs and slopes instead of being clipped flat.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telegraph", meta = (ClampMin = "1.0"))
	float ProjectionHeight = 400.f;

	/**
	 * How far the projection reaches above the origin. Deliberately small.
	 *
	 * A telegraph marks the ground, and the projection box paints everything inside it.
	 * Reach upward and the first thing it finds is the character that cast it, wearing its
	 * own warning. A few centimetres is enough to catch a step or a kerb the origin sits
	 * just below; past that there is nothing up there worth marking.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Telegraph", meta = (ClampMin = "0.0"))
	float ProjectionAbove = 40.f;

	/** Half-size of the square that bounds this shape. Drives decal extent and material normalisation. */
	float GetBoundingHalfExtent() const;

	/**
	 * Offset from the shape origin to the centre of its bounding square, in local space.
	 * Rectangle grows forward from the origin, so its decal has to be pushed forward to match.
	 * Every other shape is already centred.
	 */
	FVector2D GetLocalCenterOffset() const;
};

/** Scalar/vector parameter names the telegraph decal material is expected to expose. */
namespace TelegraphMaterialParams
{
	/** float - matches ETelegraphShape as a number. */
	TELEGRAPHKIT_API extern const FName ShapeIndex;

	/** float - outer radius, normalised so 1.0 is the edge of the decal. */
	TELEGRAPHKIT_API extern const FName Radius;

	/** float - inner radius, same normalisation. */
	TELEGRAPHKIT_API extern const FName InnerRadius;

	/**
	 * float - cos(Angle / 2), precomputed on the CPU.
	 * The shader then decides a cone with one dot product and one compare,
	 * instead of running an acos per pixel per telegraph.
	 */
	TELEGRAPHKIT_API extern const FName CosHalfAngle;

	/** float - half length along X, normalised. */
	TELEGRAPHKIT_API extern const FName HalfLength;

	/** float - half width along Y, normalised. */
	TELEGRAPHKIT_API extern const FName HalfWidth;

	/**
	 * float - world seconds at which the wind-up began.
	 * The material derives its fill from (Time - StartTime) / Duration itself, so the
	 * CPU never has to push a progress value per frame and the component never ticks.
	 */
	TELEGRAPHKIT_API extern const FName StartTime;

	/** float - wind-up length in seconds. */
	TELEGRAPHKIT_API extern const FName Duration;

	/** Vector - tint. */
	TELEGRAPHKIT_API extern const FName Color;
}

UCLASS()
class TELEGRAPHKIT_API UTelegraphShapeLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Push a shape onto a decal material instance.
	 *
	 * Distances are normalised against the shape's bounding half extent, so one
	 * material serves every size. One material, four shapes - adding a fifth shape
	 * must stay a data change, never a new material asset to keep in sync.
	 */
	static void ApplyToMaterial(UMaterialInstanceDynamic* MID, const FTelegraphShape& Shape);

	/** Start the material's wind-up animation. Call once; the shader carries it from there. */
	static void ApplyTimingToMaterial(UMaterialInstanceDynamic* MID, float InStartTime, float InDuration);

	/**
	 * Exact containment test, in the same frame the decal is drawn in.
	 * This is the half of the contract that makes the decal honest.
	 */
	UFUNCTION(BlueprintPure, Category = "Telegraph")
	static bool IsPointInside(const FTelegraphShape& Shape, const FTransform& Origin, const FVector& WorldPoint);

	/**
	 * Actors standing inside the shape when it goes off.
	 *
	 * Broad phase is a sphere overlap on Channel; narrow phase is IsPointInside against
	 * each actor's location.
	 *
	 * Known limitation: the narrow phase treats an actor as a point, so a capsule clipping
	 * the very edge of the shape reads as a miss. That is deliberate for now - it is the
	 * forgiving direction, and the alternative (sweeping the real capsule against four
	 * analytic shapes) is a lot of surface area for a margin players cannot perceive.
	 */
	UFUNCTION(BlueprintCallable, Category = "Telegraph", meta = (WorldContext = "WorldContextObject", AutoCreateRefTerm = "IgnoredActors"))
	static void QueryOverlappingActors(
		const UObject* WorldContextObject,
		const FTelegraphShape& Shape,
		const FTransform& Origin,
		ECollisionChannel Channel,
		const TArray<AActor*>& IgnoredActors,
		TArray<AActor*>& OutActors);

	/**
	 * Draw the shape with debug lines - the authoritative one, traced from the same
	 * predicate the hit test uses. Duration <= 0 draws for a single frame.
	 */
	UFUNCTION(BlueprintCallable, Category = "Telegraph", meta = (WorldContext = "WorldContextObject"))
	static void DrawDebugShape(
		const UObject* WorldContextObject,
		const FTelegraphShape& Shape,
		const FTransform& Origin,
		FLinearColor DrawColor,
		float Duration = 0.f);
};
