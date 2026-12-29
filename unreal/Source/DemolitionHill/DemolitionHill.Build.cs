// SPDX-License-Identifier: GPL-3.0-or-later
using System.IO;
using UnrealBuildTool;

public class DemolitionHill : ModuleRules
{
	public DemolitionHill(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		// Core and native/core keep file-local names that clash when merged.
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "AudioMixer", "SignalProcessing" });
		PrivateDependencyModuleNames.AddRange(new string[] { "ApplicationCore", "Chaos", "DHPicture", "EngineSettings", "HTTP", "ImageWrapper", "MeshDescription", "StaticMeshDescription", "PhysicsCore", "ProceduralMeshComponent", "InputDevice", "Json", "RHI", "RenderCore", "Sockets", "Slate", "SlateCore", "VorbisAudioDecoder" });
		PrivateIncludePathModuleNames.Add("TargetPlatform");  // IAudioFormat.h
		PrivateIncludePaths.AddRange(new string[] {
			Path.Combine(ModuleDirectory, "Core"),
			Path.Combine(ModuleDirectory, "../../../native/core/include"),
		});

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemLibraries.AddRange(new string[] { "hid.lib", "setupapi.lib" });  // DHGamepad.cpp
		}

		// Joining by code (unreal/Link, built with cargo). The game does without it.
		string Link = Path.GetFullPath(Path.Combine(ModuleDirectory, "../../../build/link/release/dh_link.dll"));
		ExternalDependencies.Add(Link);  // has the build tool look again when it comes or goes
		if (Target.Platform == UnrealTargetPlatform.Win64 && File.Exists(Link))
		{
			RuntimeDependencies.Add("$(ProjectDir)/Binaries/Win64/dh_link.dll", Link);
		}
	}
}
