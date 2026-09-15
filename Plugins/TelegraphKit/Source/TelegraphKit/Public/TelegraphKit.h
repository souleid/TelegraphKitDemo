#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

TELEGRAPHKIT_API DECLARE_LOG_CATEGORY_EXTERN(LogTelegraph, Log, All);

class FTelegraphKitModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;
};
