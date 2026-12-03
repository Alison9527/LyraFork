// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "MassEntityTraitBase.h"

#include "HordeEnemyTrait.generated.h"

/**
 * 怪物实体特征：统一补齐 HordePvE 自定义碎片与 Mass 移动/导航所需的基础碎片。
 * 在 MassEntityConfigAsset 中作为第一个 Trait 添加即可。
 */
UCLASS(meta = (DisplayName = "Horde Enemy"))
class HORDEPVERUNTIME_API UHordeEnemyTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

protected:
	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
};
