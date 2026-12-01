#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "TelegraphSettings.generated.h"

class UMaterialInterface;

/**
 * Project Settings > Plugins > TelegraphKit.
 *
 * Exposed here rather than hard-coded so a project can swap the look and the budget
 * without touching the plugin. That is the whole point of shipping this as a plugin:
 * the team that adopts it should never have to fork it to retune it.
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "TelegraphKit"))
class TELEGRAPHKIT_API UTelegraphSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UTelegraphSettings();

	/** Decal material used when a telegraph does not name its own. Must expose the TelegraphMaterialParams names. */
	UPROPERTY(config, EditAnywhere, Category = "Rendering", meta = (AllowedClasses = "/Script/Engine.MaterialInterface"))
	FSoftObjectPath DefaultDecalMaterial;

	/**
	 * Hard ceiling on telegraphs drawn at once.
	 *
	 * This is a rendering budget, not a gameplay one. Telegraph decals are translucent and
	 * they overlap most in exactly the moment the frame is already worst - several enemies
	 * winding up together. Capping the count fixes the ceiling on overdraw instead of
	 * hoping the content never gets busy.
	 *
	 * Over the cap, the oldest live telegraph is recycled. Its gameplay resolve still runs;
	 * only the marking disappears early. UTelegraphComponent keeps its own copy of each
	 * shape and origin for exactly this case, so callers that go through it need do nothing.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Budget", meta = (ClampMin = "1", ClampMax = "256"))
	int32 MaxConcurrentTelegraphs = 24;

	/** Sort order for telegraph decals, so they land above ground decals like blood and scorch marks. */
	UPROPERTY(config, EditAnywhere, Category = "Rendering")
	int32 DecalSortOrder = 100;

	/** Draw the authoritative shape as debug lines alongside the decal. Use it to prove the two agree. */
	UPROPERTY(config, EditAnywhere, Category = "Debug")
	bool bDrawDebugShapes = false;

	static const UTelegraphSettings& Get();
};
