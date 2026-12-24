using UnrealBuildTool;
using System.Collections.Generic;

public class MutinyUEEditorTarget : TargetRules
{
	public MutinyUEEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		ExtraModuleNames.Add("MutinyUE");
	}
}
