// Copyright Epic Games, Inc. All Rights Reserved.

#include "Mass/MassReplicationManager.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Mass/HordeProxyActor.h"
#include "Net/UnrealNetwork.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassReplicationManager)

DEFINE_LOG_CATEGORY_STATIC(LogHordeReplication, Log, All);

namespace
{
	FTransform MakeHiddenTransform()
	{
		return FTransform(FRotator::ZeroRotator, FVector::ZeroVector, FVector::ZeroVector);
	}
}

AMassReplicationManager::AMassReplicationManager()
{
	bReplicates = true;
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(30.0f);
	NetPriority = 3.0f;
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bAllowTickOnDedicatedServer = false;

	SwarmerISM = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("SwarmerISM"));
	SpitterISM = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("SpitterISM"));
	BruiserISM = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("BruiserISM"));

	SwarmerISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SpitterISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BruiserISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	ReplicatedEntities.OwnerManager = this;
}

void AMassReplicationManager::BeginPlay()
{
	Super::BeginPlay();

	// ISM 组件在构造函数中创建，网格可在蓝图里指定
	if (SwarmerISM && SwarmerMesh)  { SwarmerISM->SetStaticMesh(SwarmerMesh); }
	if (SpitterISM && SpitterMesh)  { SpitterISM->SetStaticMesh(SpitterMesh); }
	if (BruiserISM && BruiserMesh)  { BruiserISM->SetStaticMesh(BruiserMesh); }
}

void AMassReplicationManager::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// Listen Server 上服务端不会收到自己的 FastArray 回调，直接从权威数组喂本地视觉表
	if (GetLocalRole() == ROLE_Authority && GetNetMode() != NM_DedicatedServer)
	{
		for (const FHordeReplicatedMassItem& Item : ReplicatedEntities.Items)
		{
			ApplyItemToVisual(Item);
		}
	}

	TickClientVisualInterpolation(DeltaTime);
}

void AMassReplicationManager::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AMassReplicationManager, ReplicatedEntities);
}

AMassReplicationManager* AMassReplicationManager::Get(const UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}

	for (TActorIterator<AMassReplicationManager> It(const_cast<UWorld*>(World)); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

//==============================================================================
// Server
//==============================================================================

int32 AMassReplicationManager::RegisterServerEntity(EHordeEnemyType Type, const FVector& InitPos, float InitYaw, float MaxHealth)
{
	const int32 NetID = NextNetID++;

	FHordeReplicatedMassItem Item;
	Item.NetID = NetID;
	Item.EnemyType = Type;
	Item.Position = InitPos;
	Item.CompressedYaw = FRotator::CompressAxisToByte(InitYaw);
	Item.ActionState = EHordeAIActionState::Chase;
	Item.HealthQuantized = 255;

	const int32 Index = ReplicatedEntities.Items.Add(Item);
	ServerNetIDToIndexMap.Add(NetID, Index);
	ReplicatedEntities.MarkItemDirty(ReplicatedEntities.Items[Index]);

	return NetID;
}

void AMassReplicationManager::UpdateServerEntity(int32 NetID, const FVector& NewPos, float NewYaw, EHordeAIActionState NewState, float HealthRatio)
{
	int32* IndexPtr = ServerNetIDToIndexMap.Find(NetID);
	if (!IndexPtr)
	{
		return;
	}

	FHordeReplicatedMassItem& Item = ReplicatedEntities.Items[*IndexPtr];
	Item.Position = NewPos;
	Item.CompressedYaw = FRotator::CompressAxisToByte(NewYaw);
	Item.ActionState = NewState;
	Item.HealthQuantized = static_cast<uint8>(FMath::Clamp(HealthRatio, 0.0f, 1.0f) * 255.0f);
	ReplicatedEntities.MarkItemDirty(Item);

	if (GetNetMode() != NM_DedicatedServer)
	{
		ApplyItemToVisual(Item);
	}
}

void AMassReplicationManager::UnregisterServerEntity(int32 NetID)
{
	int32* FoundIndexPtr = ServerNetIDToIndexMap.Find(NetID);
	if (!FoundIndexPtr)
	{
		return;
	}

	const int32 IndexToRemove = *FoundIndexPtr;
	const int32 LastIndex = ReplicatedEntities.Items.Num() - 1;

	// RemoveAtSwap 会把最后一个元素换过来，必须修正它的索引映射
	if (IndexToRemove != LastIndex)
	{
		const int32 SwappedNetID = ReplicatedEntities.Items[LastIndex].NetID;
		ServerNetIDToIndexMap[SwappedNetID] = IndexToRemove;
	}

	ReplicatedEntities.Items.RemoveAtSwap(IndexToRemove);
	ServerNetIDToIndexMap.Remove(NetID);
	ReplicatedEntities.MarkArrayDirty();

	// DS 上没有本地玩家，但 Listen Server 需要同步清理自己的视觉表
	if (GetNetMode() != NM_DedicatedServer)
	{
		OnClientEntityRemoved(NetID);
	}
}

//==============================================================================
// Client callbacks
//==============================================================================

void AMassReplicationManager::OnClientEntityAdded(const FHordeReplicatedMassItem& Item)
{
	ApplyItemToVisual(Item);
}

void AMassReplicationManager::OnClientEntityChanged(const FHordeReplicatedMassItem& Item)
{
	ApplyItemToVisual(Item);
}

void AMassReplicationManager::OnClientEntityRemoved(int32 NetID)
{
	FHordeClientVisualState* VisualState = ClientVisualMap.Find(NetID);
	if (!VisualState)
	{
		return;
	}

	if (VisualState->HydratedProxyActor.IsValid())
	{
		ReleaseProxy(VisualState->HydratedProxyActor.Get());
	}
	if (VisualState->ISMInstanceIndex != INDEX_NONE)
	{
		ReleaseISMInstance(VisualState->EnemyType, VisualState->ISMInstanceIndex);
	}

	ClientVisualMap.Remove(NetID);
}

void AMassReplicationManager::ApplyItemToVisual(const FHordeReplicatedMassItem& Item)
{
	FHordeClientVisualState& Visual = ClientVisualMap.FindOrAdd(Item.NetID);
	Visual.EnemyType = Item.EnemyType;
	Visual.ActionState = Item.ActionState;
	Visual.TargetLocation = FVector(Item.Position);
	Visual.TargetYaw = FRotator::DecompressAxisFromByte(Item.CompressedYaw);

	if (Visual.ISMInstanceIndex == INDEX_NONE)
	{
		const FTransform InitialTransform(FRotator(0.0f, Visual.TargetYaw, 0.0f), Visual.TargetLocation);
		Visual.CurrentLocation = Visual.TargetLocation;
		Visual.CurrentYaw = Visual.TargetYaw;
		Visual.ISMInstanceIndex = AcquireISMInstance(Item.EnemyType, InitialTransform);
	}
}

//==============================================================================
// Client visual
//==============================================================================

void AMassReplicationManager::TickClientVisualInterpolation(float DeltaTime)
{
	if (ClientVisualMap.IsEmpty())
	{
		return;
	}

	FVector LocalPlayerLocation = FVector::ZeroVector;
	if (GetWorld())
	{
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
		{
			if (APawn* Pawn = PC->GetPawn())
			{
				LocalPlayerLocation = Pawn->GetActorLocation();
			}
		}
	}

	// 每兵种一份定长数组：下标 == ISM 实例下标，保证批量提交不打乱映射
	TArray<FTransform> SwarmerTransforms;
	TArray<FTransform> SpitterTransforms;
	TArray<FTransform> BruiserTransforms;
	TArray<FTransform>* TypeTransforms[3] = { &SwarmerTransforms, &SpitterTransforms, &BruiserTransforms };
	UInstancedStaticMeshComponent* TypeISMs[3] = { SwarmerISM, SpitterISM, BruiserISM };

	for (int32 TypeIndex = 0; TypeIndex < 3; ++TypeIndex)
	{
		if (TypeISMs[TypeIndex])
		{
			TypeTransforms[TypeIndex]->Init(MakeHiddenTransform(), TypeISMs[TypeIndex]->GetInstanceCount());
		}
	}

	for (auto& Pair : ClientVisualMap)
	{
		FHordeClientVisualState& State = Pair.Value;
		State.CurrentLocation = FMath::VInterpTo(State.CurrentLocation, State.TargetLocation, DeltaTime, 15.0f);
		State.CurrentYaw = FMath::FixedTurn(State.CurrentYaw, State.TargetYaw, DeltaTime * 540.0f);

		UpdateEntityHydrationState(Pair.Key, State, LocalPlayerLocation);

		if (State.ISMInstanceIndex == INDEX_NONE || State.HydratedProxyActor.IsValid())
		{
			continue; // 升维中，ISM 槽位保持零缩放
		}

		const int32 TypeIndex = FMath::Clamp(static_cast<int32>(State.EnemyType), 0, 2);
		TArray<FTransform>* Transforms = TypeTransforms[TypeIndex];
		if (Transforms && State.ISMInstanceIndex < Transforms->Num())
		{
			(*Transforms)[State.ISMInstanceIndex] =
				FTransform(FRotator(0.0f, State.CurrentYaw, 0.0f), State.CurrentLocation);
		}
	}

	// 单次批量提交至 GPU 缓冲，避免逐实例触发渲染线程脏标记
	for (int32 TypeIndex = 0; TypeIndex < 3; ++TypeIndex)
	{
		if (UInstancedStaticMeshComponent* ISM = TypeISMs[TypeIndex])
		{
			const TArray<FTransform>& Transforms = *TypeTransforms[TypeIndex];
			if (!Transforms.IsEmpty())
			{
				ISM->BatchUpdateInstancesTransforms(0, Transforms, true, true, false);
			}
		}
	}
}

void AMassReplicationManager::UpdateEntityHydrationState(int32 NetID, FHordeClientVisualState& VisualState, const FVector& LocalPlayerLoc)
{
	const bool bNeedsProxy = VisualState.ActionState == EHordeAIActionState::Dead
		|| FVector::Dist2D(VisualState.CurrentLocation, LocalPlayerLoc) <= HydrationDistanceThreshold;

	if (bNeedsProxy && !VisualState.HydratedProxyActor.IsValid())
	{
		if (AHordeProxyActor* Proxy = AcquireProxy())
		{
			VisualState.HydratedProxyActor = Proxy;
			SetISMInstanceHidden(VisualState.EnemyType, VisualState.ISMInstanceIndex, true);
		}
	}
	else if (!bNeedsProxy && VisualState.HydratedProxyActor.IsValid())
	{
		ReleaseProxy(VisualState.HydratedProxyActor.Get());
		VisualState.HydratedProxyActor = nullptr;
		SetISMInstanceHidden(VisualState.EnemyType, VisualState.ISMInstanceIndex, false);
	}

	if (AHordeProxyActor* Proxy = VisualState.HydratedProxyActor.Get())
	{
		Proxy->ApplyVisual(VisualState.EnemyType, VisualState.ActionState, VisualState.CurrentLocation, VisualState.CurrentYaw);
	}
}

UInstancedStaticMeshComponent* AMassReplicationManager::GetISMForType(EHordeEnemyType Type) const
{
	switch (Type)
	{
	case EHordeEnemyType::Spitter: return SpitterISM;
	case EHordeEnemyType::Bruiser: return BruiserISM;
	default:                       return SwarmerISM;
	}
}

int32 AMassReplicationManager::AcquireISMInstance(EHordeEnemyType Type, const FTransform& Transform)
{
	UInstancedStaticMeshComponent* ISM = GetISMForType(Type);
	if (!ISM)
	{
		return INDEX_NONE;
	}

	const uint8 TypeKey = static_cast<uint8>(Type);
	if (TArray<int32>* FreeList = FreeISMIndices.Find(TypeKey))
	{
		if (!FreeList->IsEmpty())
		{
			const int32 ReusedIndex = FreeList->Pop(EAllowShrinking::No);
			ISM->UpdateInstanceTransform(ReusedIndex, Transform, true, true, false);
			return ReusedIndex;
		}
	}

	return ISM->AddInstance(Transform, true);
}

void AMassReplicationManager::ReleaseISMInstance(EHordeEnemyType Type, int32 InstanceIndex)
{
	if (InstanceIndex == INDEX_NONE)
	{
		return;
	}

	SetISMInstanceHidden(Type, InstanceIndex, true);
	FreeISMIndices.FindOrAdd(static_cast<uint8>(Type)).Add(InstanceIndex);
}

void AMassReplicationManager::SetISMInstanceHidden(EHordeEnemyType Type, int32 InstanceIndex, bool bShouldHide)
{
	UInstancedStaticMeshComponent* ISM = GetISMForType(Type);
	if (!ISM || InstanceIndex == INDEX_NONE || InstanceIndex >= ISM->GetInstanceCount())
	{
		return;
	}

	if (bShouldHide)
	{
		FTransform CurrentTransform;
		ISM->GetInstanceTransform(InstanceIndex, CurrentTransform, true);
		CurrentTransform.SetScale3D(FVector::ZeroVector);
		ISM->UpdateInstanceTransform(InstanceIndex, CurrentTransform, true, true, false);
	}
	// bShouldHide == false 时无需单独处理：下一次批量提交会用正常缩放覆盖该槽位
}

AHordeProxyActor* AMassReplicationManager::AcquireProxy()
{
	for (AHordeProxyActor* Proxy : ProxyPool)
	{
		if (Proxy && !Proxy->IsPoolActive())
		{
			Proxy->SetPoolActive(true);
			Proxy->SetActorHiddenInGame(false);
			return Proxy;
		}
	}

	if (!GetWorld())
	{
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AHordeProxyActor* Proxy = GetWorld()->SpawnActor<AHordeProxyActor>(AHordeProxyActor::StaticClass(), Params);
	if (Proxy)
	{
		Proxy->SetPoolActive(true);
		ProxyPool.Add(Proxy);
		UE_LOG(LogHordeReplication, Verbose, TEXT("Proxy pool grown to %d"), ProxyPool.Num());
	}
	return Proxy;
}

void AMassReplicationManager::ReleaseProxy(AHordeProxyActor* Proxy)
{
	if (!Proxy)
	{
		return;
	}

	Proxy->SetPoolActive(false);
	Proxy->SetActorHiddenInGame(true);
}
