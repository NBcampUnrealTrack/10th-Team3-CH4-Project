// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class CH4 : ModuleRules
{
	public CH4(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "UMG" });

		PublicDependencyModuleNames.AddRange(new string[] { "UMG", "OnlineSubsystem" });
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore", "OnlineSubsystemUtils", "Water", "LevelSequence", "MovieScene", "Niagara", "AnimGraphRuntime" });

		PublicIncludePaths.AddRange(new string[] { "CH4" });

	
	}
}
