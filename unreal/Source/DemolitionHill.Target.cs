// SPDX-License-Identifier: GPL-3.0-or-later
using UnrealBuildTool;

public class DemolitionHillTarget : TargetRules
{
	public DemolitionHillTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		ExtraModuleNames.AddRange(new string[] { "DemolitionHill", "DHPicture" });
	}
}
