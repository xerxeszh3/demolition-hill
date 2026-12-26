// SPDX-License-Identifier: GPL-3.0-or-later
using System.IO;
using UnrealBuildTool;

// AMD FSR and Anti-Lag 2, from what Scripts/get_fsr.py fetches. Without that,
// or anywhere but on Windows, it only says there's no such thing. A module of
// its own because its shader has to be known before the engine starts.
public class DHPicture : ModuleRules
{
	public DHPicture(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicIncludePaths.Add(ModuleDirectory);
		PublicDependencyModuleNames.Add("Core");
		PrivateDependencyModuleNames.AddRange(new string[] { "CoreUObject", "Engine", "RHI", "RenderCore", "Renderer" });

		string Kit = Path.GetFullPath(Path.Combine(ModuleDirectory, "../../../build/fsr"));
		string[] Libraries = { "amd_fidelityfx_loader_dx12.dll", "amd_fidelityfx_upscaler_dx12.dll" };
		bool bThere = Target.Platform == UnrealTargetPlatform.Win64;
		foreach (string Library in Libraries)
		{
			bThere = bThere && File.Exists(Path.Combine(Kit, "bin", Library));
			// Has the build tool look again when it comes or goes.
			ExternalDependencies.Add(Path.Combine(Kit, "bin", Library));
		}
		PrivateDefinitions.Add("DH_FSR=" + (bThere ? "1" : "0"));
		if (bThere)
		{
			PrivateIncludePaths.Add(Path.Combine(Kit, "include"));
			PrivateDependencyModuleNames.Add("D3D12RHI");
			AddEngineThirdPartyPrivateStaticDependencies(Target, "DX12");
			foreach (string Library in Libraries)
			{
				RuntimeDependencies.Add("$(ProjectDir)/Binaries/Win64/" + Library, Path.Combine(Kit, "bin", Library));
			}
		}
	}
}
