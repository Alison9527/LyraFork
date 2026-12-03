// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "AbilitySystemInterface.h"
#include "AbilitySystem/Attributes/LyraHealthSet.h"
#include "AbilitySystem/LyraAbilitySystemComponent.h"
#include "Character/LyraHealthComponent.h"

#include "HordeDamageProxyActor.generated.h"

class UCapsuleComponent;
class USkeletalMeshComponent;
class UPhysicsAsset;
class USkeletalMesh;

/**
 * 服务端权威的「伤害代理」，是 Mass Entity 与 Lyra GAS 伤害系统之间的桥。
 *
 * Lyra 的武器射线在客户端本地执行（bTraceComplex=true，通道
 * Lyra_TraceChannel_Weapon），命中结果通过 TargetData RPC 发到服务器，
 * 再由武器蓝图对 HitActor 的 ASC 施加 GE_Damage。Mass Entity 不是 AActor，
 * 无法成为 HitActor，所以每个 Entity 对应生成一个本 Actor：
 *
 *   - 服务端生成、复制到客户端（NetID 是 replicated 关联键）；
 *   - 不可见，只保留命中碰撞：胶囊 + 隐藏的 SkeletalMesh(PhysicsAsset)；
 *   - 挂 ULyraAbilitySystemComponent + ULyraHealthSet + ULyraHealthComponent，
 *     伤害完全走 Lyra 的 DamageExecution / HealthSet；
 *   - 不实现队伍接口：LyraTeamSubsystem::CanCauseDamage 在目标无队伍时，
 *     只要目标带 ASC 就允许伤害（Lyra 源码里的 target dummy 后门）。
 *
 * HealthComponent 的 OnHealthChanged 只在服务端上报给
 * AMassReplicationManager，由 Mass 同步处理器消费，避免跨系统直接写 Fragment。
 * 位置不复制 Movement：客户端由 FastArray 视觉插值驱动碰撞体，保证
 * 「看到的模型」与「能打中的碰撞体」完全重合。
 */
UCLASS()
class HORDEPVERUNTIME_API AHordeDamageProxyActor : public AActor, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	AHordeDamageProxyActor();

	//~AActor interface
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	//~End of AActor interface

	//~IAbilitySystemInterface
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
	//~End of IAbilitySystemInterface

	/** 服务端 Spawn 后设置；会复制到客户端并触发注册 */
	void SetHordeNetID(int32 InNetID);
	int32 GetHordeNetID() const { return HordeNetID; }

	/** 服务端 Spawn 后设置初始最大血量；会同步修正已初始化的 ASC 属性 */
	void SetInitialMaxHealth(float InMaxHealth);

	/** 客户端：把碰撞体放到 FastArray 插值后的视觉位置 */
	void ApplyClientVisualTransform(const FVector& Location, float Yaw);

	/**
	 * 调试用：绕过武器射线，直接用 Lyra 官方 DamageGameplayEffect_SetByCaller
	 * 扣血，验证 ASC / HealthSet / HealthComponent 委托这条链路是否通。
	 * 由控制台命令 horde.Damage.Test 调用，只在服务端生效。
	 */
	void ApplyTestDamage(float Amount);

	/** 调试用：打印 NetID、位置、血量、碰撞响应等状态（horde.Damage.Dump） */
	FString GetDebugStateString() const;

protected:
	UFUNCTION()
	void HandleHealthChanged(ULyraHealthComponent* HealthComponent, float OldValue, float NewValue, AActor* DamageInstigator);

	UFUNCTION()
	void OnRep_HordeNetID();

	/** 把自身登记到复制管理器的 NetID 映射表（两端都会调用） */
	void RegisterWithManager();

	/**
	 * 初始化 ASC / HealthSet / HealthComponent，只执行一次。
	 * 必须在 InitializeComponents() 之后调用，否则 ASC 的 SpawnedAttributes
	 * 里还没有 ULyraHealthSet，写属性会触发引擎的 ensureMsgf 断言。
	 */
	void InitializeAbilitySystem();

	/** 把指定 MaxHealth 写入 ASC 属性；内部先校验 HealthSet 已登记，避免断言 */
	void ApplyHealthAttributes(float InMaxHealth);

protected:
	/** 关联的 Mass Entity 网络 ID；0 表示尚未分配 */
	UPROPERTY(ReplicatedUsing = OnRep_HordeNetID)
	int32 HordeNetID = 0;

	/** 初始最大血量，客户端只用于显示，不驱动属性 */
	UPROPERTY(Replicated)
	float InitialMaxHealth = 80.0f;

	/** 命中用的简单碰撞兜底；只 Block Lyra 的两个武器射线通道 */
	UPROPERTY(VisibleAnywhere, Category = "Horde|Damage")
	TObjectPtr<UCapsuleComponent> HitCapsule;

	/**
	 * 命中用的复杂碰撞面。Lyra 武器射线是 bTraceComplex=true，
	 * 与 LyraPawnMesh 一样靠 SkeletalMesh + PhysicsAsset 提供命中形状。
	 * 组件隐藏，显示仍由客户端高模 AHordeProxyActor 负责。
	 */
	UPROPERTY(VisibleAnywhere, Category = "Horde|Damage")
	TObjectPtr<USkeletalMeshComponent> HitMesh;

	UPROPERTY(VisibleAnywhere, Category = "Horde|Damage")
	TObjectPtr<ULyraAbilitySystemComponent> AbilitySystemComponent;

	UPROPERTY(VisibleAnywhere, Category = "Horde|Damage")
	TObjectPtr<ULyraHealthSet> HealthSet;

	UPROPERTY(VisibleAnywhere, Category = "Horde|Damage")
	TObjectPtr<ULyraHealthComponent> HealthComponent;

	/** 默认借用 Lyra Manny；正式怪物模型请在蓝图子类里替换网格与物理资产 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Damage")
	TObjectPtr<USkeletalMesh> HitMeshAsset;

	/** 必须指定 PhysicsAsset，否则 complex 射线可能打不中 */
	UPROPERTY(EditDefaultsOnly, Category = "Horde|Damage")
	TObjectPtr<UPhysicsAsset> HitPhysicsAsset;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Damage", meta = (ClampMin = "1.0"))
	float HitCapsuleRadius = 34.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Horde|Damage", meta = (ClampMin = "1.0"))
	float HitCapsuleHalfHeight = 88.0f;

private:
	bool bRegisteredWithManager = false;

	/** ASC 已初始化、ULyraHealthSet 已登记进 SpawnedAttributes */
	bool bAbilitySystemInitialized = false;
};
