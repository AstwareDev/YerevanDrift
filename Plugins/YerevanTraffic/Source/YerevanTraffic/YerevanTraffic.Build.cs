using UnrealBuildTool;

public class YerevanTraffic : ModuleRules
{
	public YerevanTraffic(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;  // the files use the same short names
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "PhysicsCore", "InputCore", "ChaosVehicles", "ChaosVehiclesCore", "Chaos", "ProceduralMeshComponent", "Slate", "SlateCore", "RenderCore", "RHI", "ImageCore", "HTTP", "Json", "YerevanLoading" });
	}
}
