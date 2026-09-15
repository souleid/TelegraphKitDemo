#include "TelegraphSettings.h"

UTelegraphSettings::UTelegraphSettings()
{
	CategoryName = TEXT("Plugins");
	SectionName = TEXT("TelegraphKit");
}

const UTelegraphSettings& UTelegraphSettings::Get()
{
	const UTelegraphSettings* Settings = GetDefault<UTelegraphSettings>();
	check(Settings);
	return *Settings;
}
