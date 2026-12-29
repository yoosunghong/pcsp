// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

/** The downloadable demo: the same game, opening on its menu. See tools/demo/README.md. */
public class PCSPDemoTarget : cnzoiTarget
{
	public PCSPDemoTarget(TargetInfo Target) : base(Target)
	{
		ProjectDefinitions.Add("PCSP_PORTABLE_DEMO=1");
		// Keep the build machine's folder out of the executable. This changes only the final link.
		bOverrideBuildEnvironment = true;
		AdditionalLinkerArguments = " /PDBALTPATH:%_PDB%";
	}
}
