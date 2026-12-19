// Copyright Epic Games, Inc. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class HordePvERuntime : ModuleRules
{
	public HordePvERuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicIncludePaths.AddRange(
			new string[] {
				Path.Combine(ModuleDirectory, "Public")
			}
		);

		PrivateIncludePaths.AddRange(
			new string[] {
				Path.Combine(ModuleDirectory, "Private")
			}
		);

		// 凡是在 Public/*.h 中被继承、值包含或暴露为 UPROPERTY 的类型，其所属模块必须放在 Public 依赖中
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				// 引擎核心与网络底层（含 FFastArraySerializer、FVector_NetQuantize）
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"NetCore",
				"PhysicsCore",
				"AIModule",

				// Lyra 主干与模块化插件架构
				"LyraGame",
				"ModularGameplay",
				"ModularGameplayActors",
				"GameFeatures",

				// GAS 技能系统与原生 GameplayTags
				"GameplayAbilities",
				"GameplayTags",
				"GameplayTasks",
				"GameplayMessageRuntime",

				// MassEntity 核心仿真与表现模块
				"MassEntity",
				"MassCore",
				"MassCommon",
				"MassMovement",
				"MassNavigation",
				"MassRepresentation",
				"MassLOD",
				"MassSimulation",
				"MassSignals",
				"MassSpawner",

				// Mass AI 行为与状态树（自定义 Evaluator/Task/Condition 的基类）
				"MassAIBehavior",
				"MassNavMeshNavigation",
				"NavCorridor",
				"StateTreeModule"
			}
		);

		// 仅在 Private/*.cpp 内部实现中引用的模块，放在 Private 依赖中以加快增量编译速度
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"EnhancedInput",
				"NavigationSystem",
				"AnimGraphRuntime",
				"CommonUI",
				"UMG",
				"Slate",
				"SlateCore",
				"DeveloperSettings"
			}
		);

		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
			}
		);
	}
}
