// Copyright Epic Games, Inc. All Rights Reserved.

#include "Mass/HordeEnemyTrait.h"

#include "Mass/HordeMassAIFragments.h"
#include "Mass/HordeMassFragments.h"
#include "MassCommonFragments.h"
#include "MassEntityTemplateRegistry.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(HordeEnemyTrait)

void UHordeEnemyTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	// Transform 是所有移动/同步处理器的前提；Agent Radius/Height 由
	// Mass NavMesh Navigation Trait 提供，避免重复添加导致模板冲突。
	BuildContext.AddFragment<FTransformFragment>();

	// HordePvE 自定义碎片
	BuildContext.AddFragment<FHordeNetworkIDFragment>();
	BuildContext.AddFragment<FHordeAIStateFragment>();
	BuildContext.AddFragment<FHordeTargetFragment>();
}
