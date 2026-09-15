using UnrealBuildTool;

public class TelegraphKitDemo : ModuleRules
{
	public TelegraphKitDemo(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"TelegraphKit"
		});
	}
}
