using UnrealBuildTool;
using System.Collections.Generic;

public class TelegraphKitDemoTarget : TargetRules
{
	public TelegraphKitDemoTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("TelegraphKitDemo");
	}
}
