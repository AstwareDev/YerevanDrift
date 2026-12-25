using UnrealBuildTool;

public class YerevanTraffic : ModuleRules
{
	public YerevanTraffic(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "PhysicsCore", "InputCore", "ChaosVehicles", "ChaosVehiclesCore", "Chaos", "ProceduralMeshComponent", "Slate", "SlateCore", "RenderCore", "RHI", "ImageCore", "YerevanLoading" });
	}
}
