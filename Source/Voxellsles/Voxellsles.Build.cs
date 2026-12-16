// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class Voxellsles : ModuleRules
{
	public Voxellsles(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "PCG" });
		PrivateDependencyModuleNames.AddRange(new string[] { "AssetRegistry", "RHI", "RenderCore", "ProceduralMeshComponent" });

		// Editor-only tooling (console commands, mesh authoring, Blueprint test harness).
		// Keeping these out of non-Editor targets is required for Game/Shipping builds.
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore", "PropertyEditor", "ToolMenus", "LevelEditor" });
			PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd" });
		}

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });
		
		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
