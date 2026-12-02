# LyraFork 中 `check(EffectContext)` 断言问题排查与修复

| 项目 | 内容 |
| --- | --- |
| 适用工程 | `D:/Unreal Projects/LyraFork` |
| 引擎版本 | Unreal Engine 5.8 源码引擎 |
| 问题模块 | `LyraGame` / GameplayAbilities |
| 记录日期 | 2026-12-02 |
| 结论 | `AbilitySystemGlobalsClassName` 被配置为引擎基类，导致 EffectContext 类型不匹配 |

> 说明：本文记录问题根因与修复方法。截至记录时，工程配置**尚未修改**，需按第 5 节执行修复。

---

## 1. 问题现象

在激活 `ULyraGameplayAbility` 派生技能时触发断言，程序中断在：

```cpp
// Source/LyraGame/Private/AbilitySystem/Abilities/LyraGameplayAbility.cpp:278-283
FGameplayEffectContextHandle ULyraGameplayAbility::MakeEffectContext(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const
{
    FGameplayEffectContextHandle ContextHandle = Super::MakeEffectContext(Handle, ActorInfo);

    FLyraGameplayEffectContext* EffectContext = FLyraGameplayEffectContext::ExtractEffectContext(ContextHandle);
    check(EffectContext);   // <-- 这里失败
```

触发点是第一个 `check(EffectContext)`，不是后面的 `check(ActorInfo)`。也就是说：`Super::MakeEffectContext()` 确实返回了一个 Context Handle，但里面的对象**不是 Lyra 期望的类型**。

---

## 2. 直接结论 / TL;DR

工程的 `Config/DefaultGame.ini` 把 GAS 全局类配回了引擎基类：

```ini
[/Script/GameplayAbilities.AbilitySystemGlobals]
AbilitySystemGlobalsClassName=/Script/GameplayAbilities.AbilitySystemGlobals
```

正确配置应为 Lyra 的子类：

```ini
[/Script/GameplayAbilities.AbilitySystemGlobals]
AbilitySystemGlobalsClassName=/Script/LyraGame.LyraAbilitySystemGlobals
```

由于引擎的 `UGameplayAbility::MakeEffectContext()` 是通过 `UAbilitySystemGlobals::Get().AllocGameplayEffectContext()` 分配上下文的，配成基类后分配出来的是普通 `FGameplayEffectContext`，而不是 `FLyraGameplayEffectContext`，因此 `ExtractEffectContext()` 返回 `nullptr`。

---

## 3. 关键代码与文件位置

| 文件 | 行号 | 作用 |
| --- | --- | --- |
| `Config/DefaultGame.ini` | 12-16 | 配置 `AbilitySystemGlobalsClassName`，当前错误地指向基类 |
| `Source/LyraGame/Private/AbilitySystem/Abilities/LyraGameplayAbility.cpp` | 278-283 | 调用 `ExtractEffectContext()` 并断言 |
| `Source/LyraGame/Private/AbilitySystem/LyraGameplayEffectContext.cpp` | 15-24 | `ExtractEffectContext()` 类型判定 |
| `Source/LyraGame/Public/AbilitySystem/LyraGameplayEffectContext.h` | 15-18, 51-54 | `FLyraGameplayEffectContext` 定义与 `GetScriptStruct()` |
| `Source/LyraGame/Private/AbilitySystem/LyraAbilitySystemGlobals.cpp` | 16-19 | Lyra 的分配器：返回 `FLyraGameplayEffectContext` |
| 引擎 `GameplayAbility.cpp` | 1907-1910 | `UGameplayAbility::MakeEffectContext()` 使用 Globals 分配器 |
| 引擎 `AbilitySystemComponent.cpp` | 544-546 | ASC 的无参 `MakeEffectContext()` 同样使用 Globals 分配器 |

### 3.1 出问题的配置

```ini
[/Script/GameplayAbilities.AbilitySystemGlobals]
AbilitySystemGlobalsClassName=/Script/GameplayAbilities.AbilitySystemGlobals
bUseDebugTargetFromHud=False
GlobalAttributeMetaDataTableName=None
GlobalGameplayCueManagerClass=/Script/LyraGame.LyraGameplayCueManager
```

注意这里是一个**混合配置**：`GlobalGameplayCueManagerClass` 仍然是 Lyra 的类，但 `AbilitySystemGlobalsClassName` 被改成了引擎基类。这说明不是整个 Lyra GAS 配置缺失，而是这一项被单独覆盖回了基类。

### 3.2 Lyra 本应提供的分配器

```cpp
// Source/LyraGame/Private/AbilitySystem/LyraAbilitySystemGlobals.cpp:16-19
FGameplayEffectContext* ULyraAbilitySystemGlobals::AllocGameplayEffectContext() const
{
    return new FLyraGameplayEffectContext();
}
```

类声明在：

```cpp
// Source/LyraGame/Public/AbilitySystem/LyraAbilitySystemGlobals.h:11-19
UCLASS(Config=Game)
class ULyraAbilitySystemGlobals : public UAbilitySystemGlobals
{
    GENERATED_UCLASS_BODY()

    virtual FGameplayEffectContext* AllocGameplayEffectContext() const override;
};
```

`UCLASS(Config=Game)` 表示这个类的配置来自 **Game.ini**，也就是 `Config/DefaultGame.ini`，不是 `DefaultEngine.ini`。

### 3.3 引擎侧的分配入口

```cpp
// 引擎 GameplayAbility.cpp:1907-1910
FGameplayEffectContextHandle UGameplayAbility::MakeEffectContext(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo *ActorInfo) const
{
    FGameplayEffectContextHandle Context = FGameplayEffectContextHandle(UAbilitySystemGlobals::Get().AllocGameplayEffectContext());
    Context.SetAbility(this);
    ...
}
```

ASC 的无参版本也一样：

```cpp
// 引擎 AbilitySystemComponent.cpp:544-546
FGameplayEffectContextHandle UAbilitySystemComponent::MakeEffectContext() const
{
    FGameplayEffectContextHandle Context = FGameplayEffectContextHandle(UAbilitySystemGlobals::Get().AllocGameplayEffectContext());
    ...
}
```

因此，**技能路径和 ASC 直接 Apply GE 的路径都会受影响**。

---

## 4. 根因分析

### 4.1 配置使 Globals 单例退化成基类

`UAbilitySystemGlobals` 是启动期创建的全局单例，其具体类名由配置 `AbilitySystemGlobalsClassName` 决定。

当前配置：

```ini
AbilitySystemGlobalsClassName=/Script/GameplayAbilities.AbilitySystemGlobals
```

于是 `UAbilitySystemGlobals::Get()` 实际拿到的是引擎基类实例，`AllocGameplayEffectContext()` 走基类实现，返回：

```cpp
new FGameplayEffectContext();
```

而不是 Lyra 的：

```cpp
new FLyraGameplayEffectContext();
```

### 4.2 `ExtractEffectContext()` 为什么返回空

```cpp
// Source/LyraGame/Private/AbilitySystem/LyraGameplayEffectContext.cpp:15-24
FLyraGameplayEffectContext* FLyraGameplayEffectContext::ExtractEffectContext(struct FGameplayEffectContextHandle Handle)
{
    FGameplayEffectContext* BaseEffectContext = Handle.Get();
    if ((BaseEffectContext != nullptr) && BaseEffectContext->GetScriptStruct()->IsChildOf(FLyraGameplayEffectContext::StaticStruct()))
    {
        return (FLyraGameplayEffectContext*)BaseEffectContext;
    }

    return nullptr;
}
```

`Handle.Get()` 不是空，因为 `Super::MakeEffectContext()` 已经创建了上下文。失败的是类型判定：

```cpp
BaseEffectContext->GetScriptStruct()->IsChildOf(FLyraGameplayEffectContext::StaticStruct())
```

当实际对象是基类时：

- `GetScriptStruct()` 返回 `FGameplayEffectContext::StaticStruct()`
- `FLyraGameplayEffectContext::StaticStruct()` 是它的子类
- 父类 `IsChildOf(子类)` 结果为 `false`

所以函数返回 `nullptr`，随后 `check(EffectContext)` 必然触发。

### 4.3 为什么是“每次调用技能都触发”

因为 `ULyraGameplayAbility::MakeEffectContext()` 是 Lyra 技能的统一入口：

```cpp
FGameplayEffectContextHandle ContextHandle = Super::MakeEffectContext(Handle, ActorInfo);
FLyraGameplayEffectContext* EffectContext = FLyraGameplayEffectContext::ExtractEffectContext(ContextHandle);
check(EffectContext);
```

只要 Globals 分配器没换成 Lyra 的，所有走这条路径的技能都会拿到基类 Context，断言就是 100% 复现，而不是偶发问题。

### 4.4 不是这些原因

- **不是 `ActorInfo` 为空**：失败发生在 `check(ActorInfo)` 之前。
- **不是 `Handle.Get()` 为空**：`Super::MakeEffectContext()` 已经构造了对象。
- **不是 `FLyraGameplayEffectContext` 的反射实现坏了**：`USTRUCT`、`GetScriptStruct()`、`Duplicate()`、`NetSerialize()` 都是标准 Lyra 实现。
- **不建议通过删除 `check()` 绕过**：后续 `EffectContext->SetAbilitySource()` 会把 Lyra 专用数据写到错误类型的对象上，问题会变得更隐蔽。

---

## 5. 修复方法

### 5.1 修改配置

编辑 `D:\Unreal Projects\LyraFork\Config\DefaultGame.ini`：

```diff
 [/Script/GameplayAbilities.AbilitySystemGlobals]
-AbilitySystemGlobalsClassName=/Script/GameplayAbilities.AbilitySystemGlobals
+AbilitySystemGlobalsClassName=/Script/LyraGame.LyraAbilitySystemGlobals
 bUseDebugTargetFromHud=False
 GlobalAttributeMetaDataTableName=None
 GlobalGameplayCueManagerClass=/Script/LyraGame.LyraGameplayCueManager
```

其他项保持原样。

### 5.2 让修改生效

`UAbilitySystemGlobals` 是进程启动期单例，改完配置后必须：

1. **重启 Unreal Editor**，不要只重开 PIE。
2. 如果是独立游戏或已打包客户端，**必须重新 Cook/打包**，因为配置会被打进 pak。
3. 检查是否存在运行时覆盖配置：

```text
Saved/Config/WindowsEditor/Game.ini
Saved/Config/Windows/Game.ini
Saved/Config/Linux/Game.ini
```

本工程当前全项目搜索 `AbilitySystemGlobalsClassName` 只命中 `Config/DefaultGame.ini` 一处，没有发现其他覆盖。

### 5.3 修复后的预期行为

- `UAbilitySystemGlobals::Get()` 实际类型为 `ULyraAbilitySystemGlobals`
- `AllocGameplayEffectContext()` 返回 `FLyraGameplayEffectContext`
- `ExtractEffectContext()` 返回非空
- `check(EffectContext)` 不再触发
- `SetAbilitySource()` / `AddInstigator()` / `AddSourceObject()` 写入的是正确的 Lyra 上下文

---

## 6. 验证步骤

### 6.1 加临时日志确认类型

可在 `ULyraGameplayAbility::MakeEffectContext()` 中临时加入：

```cpp
UE_LOG(LogTemp, Warning, TEXT("[GAS] Globals=%s ContextStruct=%s"),
    *UAbilitySystemGlobals::Get().GetClass()->GetName(),
    ContextHandle.Get() ? *ContextHandle.Get()->GetScriptStruct()->GetName() : TEXT("null"));
```

修复前预期：

```text
[GAS] Globals=AbilitySystemGlobals ContextStruct=GameplayEffectContext
```

修复后预期：

```text
[GAS] Globals=LyraAbilitySystemGlobals ContextStruct=LyraGameplayEffectContext
```

验证通过后移除临时日志。

### 6.2 回归检查清单

- [ ] 编辑器重启后启动 PIE，激活任意 `ULyraGameplayAbility` 派生技能，不再断言
- [ ] 带伤害的 GE 正常执行，`LyraDamageExecution` 中 `ExtractEffectContext()` 也返回非空
- [ ] `LyraGameplayAbilityTargetData_SingleTargetHit` 的 Context 处理正常
- [ ] ASC 直接 `MakeEffectContext()` / `ApplyGameplayEffectToSelf()` 路径正常
- [ ] 重新 Cook 后的 Win64 Client 与 Linux Server 均不再触发该断言

---

## 7. 对 HordePvE 插件的补充说明

HordePvE 作为 GameFeature 插件，不应再注册一个指向基类 Globals 的配置，也不要自行创建返回 `FGameplayEffectContext` 的分配器。

如果未来确实需要自定义 Globals，必须满足：

```cpp
class UHordeAbilitySystemGlobals : public ULyraAbilitySystemGlobals
{
    GENERATED_BODY()

    virtual FGameplayEffectContext* AllocGameplayEffectContext() const override
    {
        return new FLyraGameplayEffectContext(); // 或返回其子类
    }
};
```

并在配置中指向这个子类，同时确保该模块在启动期已加载。否则会再次出现同类问题。

---

## 8. 排查命令 / 搜索关键词

在工程中搜索：

```text
AbilitySystemGlobalsClassName
AllocGameplayEffectContext
ExtractEffectContext
GetScriptStruct()->IsChildOf
```

检查点：

```text
Config/DefaultGame.ini
Config/DefaultEngine.ini
Saved/Config/*/Game.ini
Plugins/**/Config/*.ini
打包产物中的 DefaultGame.ini（必要时用 UnrealPak -List / -Extract 检查）
```

---

## 9. 一句话总结

`check(EffectContext)` 失败不是技能逻辑问题，而是 **GAS 全局上下文分配器配置错误**：`AbilitySystemGlobalsClassName` 必须从 `/Script/GameplayAbilities.AbilitySystemGlobals` 改回 `/Script/LyraGame.LyraAbilitySystemGlobals`，然后重启编辑器或重新 Cook/打包才能生效。
