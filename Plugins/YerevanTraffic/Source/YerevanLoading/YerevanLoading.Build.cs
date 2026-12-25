using UnrealBuildTool;

public class YerevanLoading : ModuleRules
{
	public YerevanLoading(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.Add("Core");
		PrivateDependencyModuleNames.AddRange(new string[] { "CoreUObject", "Engine", "InputCore", "MoviePlayer", "Slate", "SlateCore", "ImageCore" });
	}
}
