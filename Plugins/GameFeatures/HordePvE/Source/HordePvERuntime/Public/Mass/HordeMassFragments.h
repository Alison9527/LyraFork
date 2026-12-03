// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"

#include "HordeMassFragments.generated.h"

UENUM(BlueprintType)
enum class EHordeEnemyType : uint8
{
	Swarmer = 0, // 狂奔感染体
	Spitter = 1, // 酸液喷吐者
	Bruiser = 2  // 装甲暴君
};

UENUM(BlueprintType)
enum class EHordeAIActionState : uint8
{
	Idle         = 0,
	Chase        = 1,
	AttackWindup = 2, // 攻击前摇
	Attacking    = 3,
	Stunned      = 4, // 被电磁震荡波击中瘫痪
	Dead         = 5  // 死亡（触发客户端高模 Ragdoll 升维与回收）
};

UENUM()
enum class EHordeNetLOD : uint8
{
	Near = 0, // < 8m   -> 30Hz
	Mid  = 1, // 8~35m  -> 15Hz
	Far  = 2  // > 35m  -> 3Hz
};

/** 网络同步标识碎片（仅服务端 Mass 使用） */
USTRUCT()
struct HORDEPVERUNTIME_API FHordeNetworkIDFragment : public FMassFragment
{
	GENERATED_BODY()

	/** 全局唯一递增 ID，0 表示尚未注册进复制管理器 */
	int32 NetID = 0;

	/** 上次向 FastArray 提交脏数据的时间戳 */
	float LastSyncTime = 0.0f;

	/** 当前网络同步 LOD 等级 */
	EHordeNetLOD NetLOD = EHordeNetLOD::Far;

	/** 关键状态突变标志：进入前摇/瘫痪/死亡时无视 LOD 计时器立即同步 */
	bool bForceImmediateSync = true;

	/** 上次已推给 FastArray 的动作状态，用于检测突变 */
	EHordeAIActionState LastSyncedActionState = EHordeAIActionState::Idle;
};

/** AI 战斗属性与状态碎片（仅服务端 Mass 使用） */
USTRUCT()
struct HORDEPVERUNTIME_API FHordeAIStateFragment : public FMassFragment
{
	GENERATED_BODY()

	EHordeEnemyType EnemyType = EHordeEnemyType::Swarmer;
	EHordeAIActionState ActionState = EHordeAIActionState::Chase;

	float Health = 80.0f;
	float MaxHealth = 80.0f;

	/**
	 * 进入 Dead 的服务端时间戳（GetServerWorldTimeSeconds）。
	 * 0 表示尚未死亡；由 MassHordeNetworkSyncProcessor 记录，
	 * 用于延迟销毁 Entity / 回收伤害代理，给客户端留出死亡表现时间。
	 */
	float DeathTime = 0.0f;
};
