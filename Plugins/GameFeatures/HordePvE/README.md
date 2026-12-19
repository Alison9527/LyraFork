# HordePvE 尸群演示

用项目对应的 UE 5.8.4 编译 LyraEditor，打开 `/HordePvE/Maps/L_Expanse_Horde`，用 Play（单人、Standalone）进入。地图已放置 `HordeMassTestSpawner_1` 和 `BP_HordeReplicationManager_C_1`，无需再拖入生成器。已有的 `B_HordePvEExperience` 加载完成后开始 10 秒预热。多人模式最多等待 30 秒集结，再进入预热。

| 阶段 | 默认时长 | 同时存在的 Mass 实体目标 | 主要来向 |
| --- | ---: | ---: | --- |
| 第一波 | 60 秒 | 320 | 出生点前方，沿世界 +X 展开 |
| 第二波 | 75 秒 | 640 | 正面与两翼 |
| 第三波 | 90 秒 | 1,024 | 四周 |
| 撤离 | 最长 120 秒 | 仅保留第三波剩余实体 | 回到世界原点周围 8 米内，累计驻守 30 秒，队友加速 |

战斗期间每秒最多补入约 100 个实体，尸体回收后再补位。波间清场并休息 15 秒，沿用现有复活规则。生成点会避开所有玩家近身区域，优先选择距某位玩家 28–63 米的可达位置。贴近边界时允许换到另一侧。

## 现场调节

在 UE 控制台逐条输入。要从第一波观察千人规模，可在单人预热期间输入 `horde.Zombie.WaveSize 1024`。如果还要放宽画面中的网格预算，输入 `horde.Zombie.MaxVisible 1024`。实际显示数仍取决于视锥、生成进度和硬件负载。

| 控制台变量 | 默认值 | 生效范围 |
| --- | ---: | --- |
| `horde.Zombie.WaveSize` | 0 | 服务端下一波开始时覆盖目标数量，0 恢复生成器的 Wave Populations |
| `horde.Zombie.MaxEntities` | 1024 | 服务端下一波数量上限，支持 0–2048，包含尚未回收的尸体 |
| `horde.Zombie.MaxVisible` | 320 | 每个客户端在视锥内显示的网格预算，优先近处，每帧最多新增 32 个网格组件 |
| `horde.Zombie.Damage` | 5 | 每次生效的近身伤害，0 可用于无伤观察 |
| `horde.Zombie.Stats` | 1 | 显示存活数和本地提交的网格数，0 关闭 |

可在关卡生成器 Details 的 **Horde → Zombie Waves** 调整每波数量和生成速率。关闭 **Use Zombie Waves** 可回到原来的 EntityConfig / StateTree 测试路径。两条路径只在开局选择一次。地图中的旧 Count 参数只作用于原测试路径。

## 射击和受伤

每只僵尸初始生命值为 80。准星对准可见的活僵尸即可射击。伤害由 Lyra 现有的 Gameplay Effect 计算，保留武器伤害和距离衰减。胶囊覆盖全身，暂不区分头部和躯干。僵尸受伤时会短暂后仰。生命值归零后停止移动和攻击，倒地后不再挡住后方目标，约 2.5 秒后回收。

在单人游戏中，准星对准目标后输入 `horde.Damage.Probe`，查看输出日志中的 `NetID` 和 `ZombieASC`。要查看实际扣血，在服务端输入 `Log LogHordeAI Verbose` 后射击，搜索 `[Zombie] NetID=`。同一次 Mass 更新中的多次命中按目标合计。`horde.Damage.Dump` 可查看实体总数和视觉状态数。尸群模式下 `Proxies=0` 是正常现象，`horde.Damage.Test` 只针对旧版独立代理。

## 丧尸近战

在波次模式下，丧尸进入玩家周围 1.38 米时开始挥击。前摇约 0.42 秒，期间离开攻击范围或切换目标会取消该次攻击。命中时还会检查静态遮挡。单只丧尸每隔 1.4–2.1 秒尝试下一次挥击。多只丧尸围攻同一玩家时，每个玩家独立享有 0.85 秒的受伤间隔。

服务端由尸群管理器的 `ZombieASC` 创建 `GE_Damage_Basic_SetByCaller`，通过 `SetByCaller.Damage` 传入伤害并施加到玩家 ASC。未分队的合作玩家默认属于队伍 0，尸群属于队伍 1。Lyra 负责队伍判定、免伤、扣血和死亡。可在管理器蓝图的 **Horde → Damage → Zombie Melee Effect** 中指定兼容的瞬时效果。

进入 Horde 关卡后，左下角的 `W_Healthbar` 显示本地玩家的生命值和受伤动画。`HordeGamePhaseComponent` 在玩家的生命组件初始化后添加血条。要核对实际扣血，直接在服务端输出日志搜索 `[Zombie] Melee`，每条记录都包含攻击者编号、目标、效果名称和玩家受击前后的生命值。控制台输入 `horde.Zombie.Damage 10` 可将单次伤害调到 10，设为 0 可关闭近战扣血，默认值为 5。

## 玩家视角后坐力

使用 Lyra 远程射击技能时，每次成功提交开火都会让本地玩家的视角上抬并轻微左右偏移。连发时偏移会累积，停火后平滑回正。玩家手动修正过的角度会从回正量中扣除。这套逻辑也适用于使用相同技能的其他游戏模式。

可在继承自 `LyraRangedWeaponInstance` 的蓝图类默认值中按 **Recoil** 分类调整。默认每次上抬 0.85°，水平偏移范围为 ±0.22°，连续上抬上限为 6°。完全瞄准时强度为 60%。停火 0.16 秒后开始回正，默认恢复速度为 10。

可用 `lyra.Recoil.Scale 0` 关闭本地视角后坐力，用 `lyra.Recoil.Scale 1` 恢复默认倍率。输入 `lyra.Recoil.Debug 1` 后在日志中搜索 `[ViewRecoil]`，可以检查每次触发和回正后的角度。输入 `lyra.Recoil.Debug 0` 关闭日志。

## 代码与适用范围

- `HordeZombieSimulation` 在服务端通过 MassEntity 批量创建实体，约 20 Hz 分块处理位置、追击、局部分离、攻击和死亡。独立的尸群原型不运行旧的逐个 StateTree 寻路。波次由 `HordeGamePhaseComponent` 驱动。
- `HordeCrowdField` 根据 Expanse 的平面范围、Z = -40 cm 和开局静态碰撞生成共享流场。它适用于当前单层平地。楼梯、移动障碍、翻墙和攀爬堆叠尚未实现。
- `MassReplicationManager` 通过 FastArray 同步位置、血量和动作。每个可见的活僵尸拥有跟随插值位置的射线碰撞胶囊，所有僵尸共享管理器的 GAS 接收组件。服务端根据命中携带的 NetID 累加伤害，Mass 实体各自保存生命值。旧的 40 米范围和 `horde.Zombie.MaxProxies` 上限已移除。每名玩家受到的近战伤害有 0.85 秒保护间隔。
- `HordeZombieVisuals` 使用 `/Game/Zombie/Meshes/UE5/SK_Zombie_UE5` 和 `/Game/Zombie/Animations/Unreal5` 下的同骨架动画。四组跑步、待机、攻击共六个共享姿势，死亡使用旋转倒地。资源只有 LOD0，增大显示数会增加渲染开销。将工程移交给其他人时需一并提供本地的 Zombie 资源及依赖。
