// SPDX-License-Identifier: GPL-3.0-or-later
using UnrealBuildTool;

public class DemolitionHillEditorTarget : TargetRules
{
	public DemolitionHillEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		ExtraModuleNames.AddRange(new string[] { "DemolitionHill", "DHPicture" });
	}
}
