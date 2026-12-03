// Copyright Epic Games, Inc. All Rights Reserved.

#include "HordePvERuntimeModule.h"

#include "AI/HordePlayerTargetSubsystem.h"
#include "MassTypeManager.h"

#define LOCTEXT_NAMESPACE "FHordePvERuntimeModule"

namespace
{
	// 静态注册进每个新建 FTypeManager，覆盖「模块已加载、但 WorldSubsystem 尚未 Initialize」的窗口期。
	// 已存在的 EntityManager 由 UMassTickableSubsystemBase::Initialize 负责注册。
	UE::Mass::FTypeManager::FStaticTypeRegistrationHandle GHordePlayerTargetSubsystemTypeRegistration;
}

void FHordePvERuntimeModule::StartupModule()
{
	GHordePlayerTargetSubsystemTypeRegistration =
		UE::Mass::FTypeManager::RegisterStaticType<UHordePlayerTargetSubsystem>();
}

void FHordePvERuntimeModule::ShutdownModule()
{
	GHordePlayerTargetSubsystemTypeRegistration =
		UE::Mass::FTypeManager::FStaticTypeRegistrationHandle();
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FHordePvERuntimeModule, HordePvERuntime)
