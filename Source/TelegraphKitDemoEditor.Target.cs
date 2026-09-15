using UnrealBuildTool;
using System.Collections.Generic;

public class TelegraphKitDemoEditorTarget : TargetRules
{
	public TelegraphKitDemoEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("TelegraphKitDemo");
	}
}
