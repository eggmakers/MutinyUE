# MutinyUE 强化学习方案（v2）

> 依据 2026-12-23/24 旧机会话的讨论结论重写，路径与硬件改为本机实测值。
> 旧机 `F:\EPICGame\{MutinyUE,UE_5.9}` → 本机 `D:\BaiduNetdiskDownload\MutinyUE`、`D:\Softwares\UE_4_27\UE_5.9\UE_5.9`。

## 0. 本机环境（实测）

| 项 | 值 |
|---|---|
| GPU | NVIDIA GeForce RTX 3080，10240 MiB 显存，驱动 610.88 |
| CPU | i7-12700K，12 物理核 / 12 逻辑核 |
| 内存 | 127.7 GB |
| Python | 3.11.9（`C:\Users\admin\AppData\Local\Programs\Python\Python311`） |
| PyTorch | 2.3.1+cu121，CUDA 可用（`torch.cuda.is_available() == True`） |
| CMake | 3.29.2 |
| 编译器 | VS 2022 Community 17.14，MSVC 14.44.35207，Win SDK 10.0.26100（UE 5.9 要求 14.44.35207+ / VS 17.14+） |
| 引擎 | UE 5.9 Installed Build，`D:\Softwares\UE_4_27\UE_5.9\UE_5.9` |
| 工程状态 | Editor 目标已在本机编过（`Binaries\Win64\UnrealEditor-MutinyUE.dll`），17 个 `Mutiny.Sim` 自动化测试全绿 |

相对旧方案的两点修正：

- 旧方案写的「本机无 GPU，训练迁到 3090 机器」作废——本机就是训练机，但显卡实际是 **3080 10GB**（不是 3090 24GB）。本方案网络约 200~317 万参数（§6），10GB 显存绰绰有余；真正的瓶颈是 12 核 CPU 上的候选生成（每个候选一次 `Preview*`，内部整份拷贝 `MutinySim`）。
- 旧方案里的 Python 3.8 也作废：本机是 3.11.9 + torch 2.3.1(cu121)，直接够用。

## 1. 已确认的设定

沿用上次 11 条答复，不再重开：

| # | 决定 |
|---|---|
| 1 | **一个策略控制一整队**（每次该队回合由策略决策），后续再考虑多智能体 |
| 2 | **先 3v3 双船对峙（Docks）跑通**，再扩 5v5 / 10v10 与另两张图 |
| 3 | 动作空间用**离散候选集**（候选打分），候选清单在 §4.2，动工前再让你过一遍 |
| 4 | 技术栈用推荐：**Python(PyTorch) 训练 + C++ 无头环境（DLL）**；训练完导出小 MLP 权重，游戏内纯 C++ 前向，不引第三方推理库 |
| 5 | 算法用推荐：**PPO（masked categorical + GAE）**主训，AlphaZero 式 MCTS 留作二期 |
| 6 | 奖励用推荐：**终局 ±1/0 + potential-based shaping + 小事件项**（后期退火） |
| 7 | 对手课程用推荐：**先打规则 AI → 稳定后转自对弈 + 历史对手池** |
| 8 | 摆阵阶段**交给 RL**（旧默认「沿用规则摆阵」被否决） |
| 9 | 观察**全知**（游戏本就无战争迷雾），策略内部可用 `Preview*` 生成候选特征 |
| 10 | 训练在本机（实际 RTX 3080 10GB / 12 核 / 128GB） |
| 11 | RL 代码放 `Tools/rl/`，权重放 `Content/RL/`；保留规则 AI 并可切换；播报/复盘日志记录 RL 选中的候选与分数 |

## 2. 目标

1. 3v3 Docks、**摆阵 + 战斗全交给 RL**，对现有规则 AI 胜率 ≥55%（先/后手分别统计）—— M3。
2. 自对弈后对规则 AI ≥85% —— M4。
3. 泛化到 5v5 / 10v10 与 Archipelago / Flagship —— M5。
4. 回灌 UE：Setup 页可切「规则 AI / RL AI」，实机能完整打完，决策可解释（选中分数 + 次选）—— M6。
5. 可选：推理期 MCTS / Gumbel 增强 —— M7。

## 3. 环境层（最关键的工程点）

### 3.1 目录

```
Tools/rl/
  sim_shim/                  # 无头编译层：mini UE 头 + C ABI 桥
    mini_ue/CoreMinimal.h
    mutiny_bridge.cpp
    CMakeLists.txt
  mutiny_rl/                 # Python 包
    env.py  vec_env.py  net.py  ppo.py  train.py  eval.py
  runs/                      # 训练产物（gitignored）
  RL_PLAN.md                 # 本文件
Source/MutinyUE/Sim/
  MutinySim.h/.cpp           # 现有确定性 Sim（规则不改）
  MutinyCandidates.h/.cpp    # 新增：候选生成 + 特征（UE 与无头桥共用同一份源码）
  MutinyRlPolicy.h/.cpp      # 新增：纯 C++ MLP 前向（推理）
Content/RL/policy_v1.bin     # 导出权重
```

原则：**候选生成/特征只写一份 C++**，UE 和 `mutiny_bridge` 都编它；无头桥只薄封装 Sim + 回合流程，保证训练环境 = 实机规则。

### 3.2 sim_shim（mini_ue 子集）

`MutinySim.h` 只 `#include "CoreMinimal.h"`。`MutinySim.cpp` 实际用到的符号（已扫）：`TArray`、`TMap`/`TPair`、`FString`（仅 1 处）、`FVector2D`（`ZeroVector/Distance/DistSquared/GetSafeNormal` 等）、`FMath`（Max/Min/Clamp/Abs/FloorToInt/CeilToInt/RoundToInt/Exp/Sqrt/Square/Lerp/DegreesToRadians/IsNearlyEqual…）、`FRandomStream`、`FMemory::Memzero`、`FLinearColor`、`TEXT()`、`int32/uint8/uint64`。提供一个最小子集（几百行）即可让**同一份** `MutinySim.cpp` 在 MSVC 下独立编译。

桥接层 `mutiny_bridge.cpp` 暴露 C ABI：

- `mu_init(map, team_size, seed)` / `mu_reset()`
- `mu_obs(float* out)` / `mu_obs_dim()`
- `mu_gen_candidates(...)`：返回候选数组（类型/参数/特征/mask/数量）
- `mu_apply(candidate_idx)`：执行候选 → 内部快进结算 → 新状态
- `mu_step(action_idx)`：返回 obs / reward / done / info
- `mu_state_hash()`：复现性校验用

### 3.3 回合流程以 `AMutinyGameMode` 为准

无头环境要复刻（否则训练与实机不一致，对照 [MutinyGameMode.cpp](../../Source/MutinyUE/Game/MutinyGameMode.cpp)）：

- 摆阵：`BuildPlacementSlots()`（红蓝交替，先队长后船员）→ `AdvancePlacement()` → `Sim.PlacePirate(...)`；`UpdatePlacement()` 里 AI 走 `Sim.ChooseAIPlacement`，RL 版本改为「选候选位置」。
- 战斗：`BuildBattleSlots()` → `StartBattleTurn()` → `AdvanceBattleTurn()` / `FinishBattleTurn()`（内部 `Sim.DropTurnChest()` + `Sim.ClearActionState()` + `TurnNumber++`）。
- 结算与回合结束：`Sim.ConsumeResolution(bEndsTurn)`；`NumAlive(Red)==0 || NumAlive(Blue)==0` 判胜负。
- 降落伞风向：`UpdateBattle` 里 `Sim.WindX = Clamp((TargetX - Proj.X)/140, -1, 1) * 170`；RL 候选带目标 X 时按同一公式驱动。
- 香蕉引爆：实机 AI 不手动引爆、等 5.2s 自爆 → RL 用参数化延时（候选自带 `{0.4, 0.8, 1.4, 2.2, auto}` 秒）在桥里按 Sim 时间触发 `Sim.DetonateBanana()`，等价规则、不引入新规则。
- 时间步进：`Sim.Update(dt)` 固定 `dt = 1/60` 快进，跳过所有等待/特效/镜头。

确定性校验：同 seed + 同动作序列 → `mu_state_hash()` 必须等于 UE 侧 `MutinySim` 跑出的哈希（写成 `Mutiny.Sim` 级别的 automation 对照测试）。

### 3.4 吞吐（M1 必须给出实测）

单步 = 生成 24~75 个候选（每个一次 `Preview*`）+ 网络前向 + 快进结算。预估瓶颈是 `Preview*` 的整份 Sim 拷贝；若单步 > 10 ms，按顺序尝试：裁剪候选数 → 解析弹道粗筛 + 少量精确 Preview → 多进程并行（12 核用 10~12 个 worker）。

## 4. MDP

### 4.1 观察（全知）

- 全局：地图 one-hot、W/H/WaterY、TurnNumber、当前行动队、已抛飞标记、风力 WindX、阶段标志（摆阵/战斗/金币/摆放/船炮瞄准）。
- 海盗：固定 **20 槽**（带 mask，兼容 10v10）：队伍、存活、HP、归一化位置、速度、grounded、knocked、usedThrowSelf、isCaptain、ammo[14]、燃烧计时。坐标按「当前行动队相对化」（蓝方行动时镜像 X），两队共享同一策略权重。
- 场景物件：**32 槽** + mask（kind 木箱/火药桶/船炮、team、pos、vel、hp、grounded、triggered）；宝箱 8 槽（pos/vel）；火区 16 槽（pos/radius/turnsLeft）。
- 地形：8px 格 → **64×36 占位网格**（+ 材质通道）+ **64 列表面高度**；v1 展平给 MLP（仅占位 + 高度 ≈ 3.4k 维；含材质 ≈ 5.7k 维），v2 换小型 CNN 编码器。
- 维度合计：全局 24 + 海盗 20×28=560 + 物件 32×12=384 + 宝箱 8×5=40 + 火区 16×5=80 + 地形（2368 精简 / 4672 含材质）= **3456 / 5760** 维；物件/火区槽位是观察裁量上限（Sim 本身不设上限，超出取最近/最新的槽并置 overflow 位）。
- 每个决策步另附「当前可选行动者集合」（选人步）与候选特征（§4.2）；网络 = 状态编码器 + 候选编码器 → 打分（对候选集合置换不变、支持任意候选数，方便泛化 10v10）。

### 4.2 动作空间（变体 A：分层多步候选）

原则：每个决策步由环境**确定性**生成一组合法候选 + mask，策略对候选打分 → softmax（masked categorical）；候选顺序 = f(seed, 局面, 步序号)，动作记为 `(step, candidateIndex)`，可精确复现、天然适配 MCTS / 行为克隆。所有候选映射到现有 Sim API（`ThrowSelf / UseProjectileWeapon / StartPlacementWeapon / PlacePropAt / FinishPlacement / StartPiecesWeapon / ThrowPiece / FinishPieces / PlaceCannon / FireCannon / CancelCannon / LaunchSeagull / DropSeagullBomb / DetonateBanana / UseTidalWave / EndGo`），**不改游戏规则**。

决策步序列（3v3 Docks 为例）：

- **摆阵**（每队 3 步，红蓝交替）：候选 = 己方半场合法站立点（≈48）；固定先队长后船员。
- **战斗**（每队每回合 1~N 步）：
  1. 选行动海盗：候选 = 该队存活海盗（≤3，10v10 ≤10）。
  2. 抛飞决策：`不抛` + ≤24 条采样弧线（为选定海盗生成）。
  3. 武器 / 结束回合：该海盗所有合法武器候选 + `结束回合`。
  4. 多段武器的后续子步（选到才出现）：
     - 八枚金币：最多 8 个「投掷一枚」步（每步 ≤16 候选）+ `结束投掷`（`FinishPieces`）
     - 木箱 / 火药桶：每步 12 候选；木箱 3 步、火药桶 2 步放完自动结束，也可 `结束放置`
     - 船炮：选炮位（≤16）→ 选瞄准点（12）→ `FireCannon`
     - 海鸥：航线终点 16 个；v1 按航线进度 22%/50%/78% 自动投弹（与现规则 AI 一致），v2 再给「现在投弹 / 继续飞」手动步
     - 香蕉：抛掷候选自带引爆延时 `{0.4, 0.8, 1.4, 2.2, auto(5.2s)}` 秒
     - 降落伞：候选自带风向目标 X（离散 5 档或直接瞄准点 X）
     - 巫毒娃娃：候选 = `(目标敌人, vx, vy)`
     - 海啸：无参数，1 个候选

| 决策 | 候选构成 | v1 数量 | 参数 | 合法性 / 生成方式 |
|---|---|---|---|---|
| 摆阵位置 | 己方半场可站立点 | 48 | (x, y) | `GetStandablePoints` 每 48px 抽稀 + `IsPlacementValid` |
| 选人 | 存活海盗 | ≤3（≤10） | actorId | `FPirate::bAlive`（不再沿用 `PickAIActor` 的队长优先轮转） |
| 抛飞 | 不抛 + 采样弧线 | 1 + ≤24 | (vx, vy) | 复用 `PlanAISelfThrow` 的 2 方向×6 仰角×4 力度 = 48 条，`PreviewSelfThrow` 过滤落水/位移<60，落点 30px 内去重 |
| 樱桃/炸药/朗姆/香蕉/降落伞/巨石 | 角度×力度 | 每武器 16~24 | (vx, vy) [+延时/风向] | 仰角 80°→-20° 共 12 档 × 2 力度 + 每回合随机抖动 + 「解析瞄准敌人」候选；`PreviewAction` 校验；弹药 0 整组 mask |
| 锚 | 落点 x | 16 | x | 敌人附近 ± 偏移 + 等距采样，夹在地图内 |
| 海鸥 | 航线终点 | 16 | (x, y) | 以敌人位置为中心环形采样 16 条直线航线 |
| 巫毒娃娃 | 目标 × 弧线 | 敌人数量×6（≤18） | (targetId, vx, vy) | 每个敌人 6 条高速弧线 |
| 船炮·炮位 | actor 周围 60~240 合法位 | ≤16 | (x, y) | `PlaceCannon` 距离约束 + 地形合法判定 |
| 船炮·瞄准 | 朝敌人方向 ± 偏转 | 12 | (x, y) | 以各敌人方向为基准 |
| 海啸 | 无参数 | 1 | — | `UseTidalWave` |
| 木箱 / 火药桶 | 位置 | 12 / 步 | (x, y) | 我方海盗附近及掩体点采样 |
| 八枚金币 | 每枚 (vx, vy) | ≤16 / 枚 | (vx, vy) | 同抛射类，每枚一个新决策步（可看上一枚落点再修正） |
| 结束类 | 结束回合 / 结束投掷 / 结束放置 | 1 | — | `EndGo` / `FinishPieces` / `FinishPlacement` |

候选特征（由 C++ 候选生成器算好）：动作类型 one-hot(4：摆放/抛射/放置型/结束)、武器 one-hot(14) + 是否消耗弹药、actor 索引、`(vx, vy)` 归一化、预览结果（落点归一化坐标、对敌总伤害、对己总伤害、击中敌人数、预计击倒含落水、地形破坏格数估计、是否落水）、落点与最近敌人/队友距离（仅放置型）、参数（延时秒/风向目标 X）、子步标记（第几枚金币/第几步摆放/是否瞄准步）。预览值来自 `PreviewAction / PreviewSelfThrow / PreviewCannon` 的 `ImpactPos / ExplosionRadius / bHasImpact / bHitWater` + 解析伤害估算（不额外整份拷贝 Sim），规则 AI 也可复用同一套。

### 4.3 奖励（v4：宝箱/武器/巫毒落水 + 整体权重下调 + 僵局惩罚）

每个决策步的奖励 = 该步执行（含内部快进结算）期间所有事件项之和 + shaping 增量；终局再加 ±1。

**① 终局**：胜 +1 / 负 −1 / 平 0（零和，自对弈时两队共用同一算分、互为相反数）。

**② Potential-based shaping**（势函数形式，任意 γ 下都不改变最优策略）：

```
Φ(s) = η * ( (ΣmyHP0 − ΣmyHP)/(ΣmyHP0) − (ΣenemyHP0 − ΣenemyHP)/(ΣenemyHP0) )   # η = 1 起步
r_shape(t) = γ * Φ(s_{t+1}) − Φ(s_t)
```

对「摆阵交给 RL」尤其重要：摆阵本身没有即时奖励，靠 Φ 把「位置更好→后面掉血更少/输出更高」传下去。

**③ 事件项**（每项都注明取数来源，实现时直接取 stats 差值；权重已按「事件合计 ≈ 终局 ±1」重新标定）：

| 事件 | 权重 | 来源 |
|---|---|---|
| 对敌伤害 | +0.002 / 点 | `FPirateStats::DamageEnemy` |
| 直接击倒 | +0.06 / 人 | `FPirateStats::Kills` |
| 间接击倒（打落水 / 摔死 / 海啸冲走） | +0.06 / 人 | `FPirateStats::IndirectKills` |
| 误伤友军 | −0.004 / 点 | `FPirateStats::DamageFriendly` |
| 己方阵亡 | −0.06 / 人 | 我方 `bAlive` 变化 |
| **开宝箱** | **+0.05 / 个** | `FPirateStats::ChestsOpened`（`OpenChest` 里递增） |
| **开箱到手弹药** | **+0.005 / 发** | 全队 `Pirate.Ammo[]` 总和的增量（空箱为 0） |
| **巫毒娃娃把敌人扔进海里** | **+0.20 / 人** | `FPirateStats::DrownKillsByWeapon[Voodoo]`（新增被动统计，见 ⑤；叠加在间接击倒 +0.06 之上，合计 +0.26） |
| **武器使用** | `r_use(w)` × 折扣，见 ④ | `FPirateStats::WeaponUses[w]` / `WeaponHits[w]` |
| 每决策步 | −0.001 | 防拖沓 |
| 直接「结束回合」空过 | −0.01 | 无任何动作直接 `EndGo` |

不直接奖励拆地形（防刷分）。

**④ 武器使用奖励 `r_use(w)`**（每次「出手」计一次；`WeaponUses[w]` 由 `NewShot`、放置、每枚金币、每枚海鸥弹各自递增）：

| 武器 | 基础伤害（`FWeaponInfo::Damage`） | r_use（命中全额） | 说明 |
|---|---|---|---|
| 木箱 Crate | 0 | 0.002 / 个 | 放置即全额，一次 3 个 |
| 巨石 Boulder | 12 | 0.006 | 靠击飞 / 落水 |
| 八枚金币 Pieces | 18 / 枚 | 0.007 / 枚 | 8 枚合计 0.056 |
| 樱桃 Cherry | 18 | 0.008 | 无限弹药，基准值 |
| 朗姆酒瓶 Rum | 22 | 0.011 | 火焰伤害另走伤害项 |
| 海鸥 Seagull | 30 / 弹 | 0.014 / 枚 | 最多 3 枚 |
| 船炮 Cannon | 35 | 0.016 | |
| 降落伞 Parachute | 40 | 0.018 | 半径最大（120） |
| 火药桶 Barrel | 40 / 桶 | 0.018 / 桶 | 放置即全额；连锁爆炸的伤害另计 |
| 炸药 Dynamite | 45 | 0.020 | |
| 海啸 TidalWave | 45（全屏横扫） | 0.030 | 一次性、全屏，手工加成 |
| 香蕉 Banana | 50 | 0.024 | |
| 锚 Anchor | 55 | 0.026 | 直接伤害最高 |
| **巫毒娃娃 Voodoo** | 0（沿投掷方向把目标弹飞） | 0.010 | 命中即给（空射 ×0.25）；**真正的奖励是「把敌人扔进海里」，见 ⑤** |

规则：伤害型武器 `r_use ≈ 0.0005 × 基础伤害`（12→0.006 … 55→0.026），**伤害越高给得越多**；海啸 0.03、木箱 0.002/个、八枚金币 0.007/枚、海鸥 0.014/枚 为手工加成；巫毒娃娃出手只给 0.010，它靠 ⑤ 的落水加成拿大分。

**空射折扣**（每次结算后按武器聚合）：

```
weapon_use_reward(w) = r_use(w) * ( 0.25 * ΔUses[w] + 0.75 * min(ΔUses[w], ΔWeaponHits[w]) )
```

- 命中（`WeaponHits[w]` 增，含巫毒命中时 `MarkShotHit(true)` 的那次）→ 全额；未命中 → 只给 25%（保留「敢试」的梯度，堵住「为拿 r_use 乱扔重武器」）。
- 放置类（木箱 / 火药桶）不走折扣：放下即全额 `r_use`。
- 巫毒娃娃命中会计入 `WeaponHits[Voodoo]`，所以「弹飞目标」能拿到 0.010 的全额；它的大奖励在 ⑤。

**⑤ 巫毒娃娃：奖励「把敌人扔进海里」**

- 规则事实：巫毒娃娃无伤害，命中后把目标按投掷方向弹飞（`Target->Vel = VoodooLaunchVel * 0.9`，同时记 `LastDamager*`），目标若飞出船/礁落水（`Pos.Y > WaterY + 10` 等 → `KillPirate(P, /*bDrowned=*/true)`）就判定为淹死。
- 奖励：**巫毒弹飞的目标淹死 → +0.20 / 人**，叠加在普通「间接击倒 +0.06」之上（`RecordKill` 用 `LastDamagerId` 归因，`IndirectKills++`），合计 **+0.26 / 人**。
- 只弹飞没落水（`VoodooHits` 增但没淹死）→ 只有 0.010 的出手奖励（空射 0.0025），拿不到落水加成——所以策略被推向「算好方向把人丢进海里」。
- 实现：Sim 只补 2 个**被动统计**字段（不改游戏规则、不影响结算）：
  - `FPirate::LastDamagerWeapon`（`RecordDamage` 里 `= Source->Weapon`；巫毒命中处 `= EWeapon::Voodoo`）
  - `FPirateStats::DrownKillsByWeapon[NumWeapons]`（`RecordKill` 的落水分支里，按 `Victim.LastDamagerWeapon` 累加；同时把该分支的 `KillerWeapon` 取成 `Victim.LastDamagerWeapon`，首杀记录里也显示正确武器）
- env 侧：每步按队汇总 `ΔDrownKillsByWeapon[Voodoo]` → `+0.20 × Δ`；其他方式（樱桃/巨石/锚/海啸把人撞进海里）记在各自的 `DrownKillsByWeapon[w]` 里，只吃通用间接击倒 +0.06，不享受巫毒的 0.20。
- 与 M1 哈希对照的关系：两个字段只在非 preview 模式下写、不参与任何判定，同一动作序列的哈希不受影响。

**⑥ 开宝箱细节**：宝箱在本队海盗贴身时开启（`UpdateChests` → `OpenChest`），给 2 种随机武器各 +2 弹药（单项上限 3）。奖励按「开箱者所属队」计：固定 `+0.05`，另按实际到手弹药点数 `+0.005/发`（最多 4 点 → +0.02；开空箱只有 0.05）。掉进水里的箱子不给分。

**⑦ 一局典型总量（3v3）**：对敌伤害 ~350 点 → ≈ +0.7；击倒 3~4 人 → +0.2~0.3（其中巫毒落水 0~1 人 → 额外 +0~0.2）；开箱 5~8 个 → +0.3~0.45；武器使用 15~25 次 → +0.2~0.4；Φ 全程 ∈ [−1, 1]；终局 ±1。事件项合计 ≈ +1~1.7，与终局同量级，value 输出落在 ±2 内。事件项与 Φ 的权重可在 M4 后整体退火到 0，用纯胜负微调并对比胜率，复查是否刷分（重点看「武器使用奖励」是否导致空射率上升、巫毒是否变成只在能落水时才用）。

**⑧ v4 修订（2026-12-27）——训练结果是「学会拖延不赢」，于是三项一起改**

第一轮 PPO（`runs/ppo_v2`，150 轮）实测：胜率 0.7%、平均 102 回合、大量僵局。原因是事件项+势函数合计比终局还大，模型靠「活着拖延」拿分。修订：

1. **权重下调（让终局 ±1 主导）**：`event_scale = 1/3`（上表所有事件项整体 ×1/3）、`phi_scale = 1/2`（势函数 ×1/2）。终局 ±1 保持不变 → 终局成为最大的单项。
   实现：DLL 导出 `mu_set_shaping_scale(event_scale, phi_scale)`，Python 侧 `MutinyEnv.set_shaping_scale(...)`；默认值就是 1/3 与 1/2。
2. **末段退火**：训练最后 `--anneal-frac 1/3` 的轮次里把 event_scale / phi_scale 都设为 0（纯胜负 + 僵局惩罚），保证最后学到的是「赢」而不是刷分。
3. **僵局惩罚 + 第 80 回合判负**（`FRlFlow::TurnLimit = 80`，仅 RL 环境、UE 对局不变）：
   - 第 30 回合起**每回合扣分、逐回合翻倍**，0.1 封顶：`turn 30: −0.01`、`31: −0.02`、`32: −0.04`、`33: −0.08`、`34+ : −0.10`（公式 `pen = min(0.01·2^(t−30), 0.1)`）。
   - 累计：第 30→79 回合共约 −4.75；**第 80 回合仍无胜者 → `WinnerTeam = 3`（僵局判负），双方都 −1 终局**，一局合计约 −5.8。
   - 正常胜/负仍是 ±1，所以「拖到 80 回合」比「直接输」代价高约 5 倍，模型会主动结束游戏。
   - 结果码：`mu_winner()` 新增 `3 = 僵局判负`（`0 红胜 / 1 蓝胜 / 2 平 / 3 僵局判负`）；eval 里 `3` 计为负。
4. **BC 预热**（`Tools/rl/mutiny_rl/bc.py`）：用启发式 `heuristic_pick()` 当标签，600 局 → 46,224 个决策样本（obs 5760 / 候选特征 / 选中候选下标 / 终局结果），BC 训练 6 个 epoch 后 top-1 命中率 87.6%；产出的 `runs/bc/policy.pt` 直接作为 PPO 的 `--resume` 起点。BC 策略对启发式评估 200 局：红方 76.5%、蓝方 2.0%、总 39.3%（与启发式的先天先手优势一致：启发式自对弈红方全胜）。

## 5. 算法选型与优劣

| 方案 | 结论 | 要点 |
|---|---|---|
| **PPO**（masked categorical over candidates） | **主选** | 与「候选打分 + 掩码」天然匹配；稳定、成熟，自对弈 0-sum 下不易崩；不需要 replay buffer；天生支持多进程并行（CleanRL 风格 ~400 行自包含）；上限高，可接 MCTS 先验。缺点：on-policy 样本效率低（但 Sim 无渲染、毫秒级，12 核并行够）；长序列信用分配一般（本游戏每回合决策步短，GAE 可覆盖）；熵系数要调，否则确定性退化 |
| AlphaZero 式（MCTS + 策略/价值网络） | **二期** | 组合博弈上限最高；Sim 确定性且极快，适合 rollout；可直接复用候选打分网络做先验；推理期可当「变强开关」。缺点：每步要几十~几百次模拟，算力/实现成本大一个量级；分支 20~75 候选，搜索空间大；需要先有靠谱先验（PPO/BC 起步） |
| DQN / Rainbow | 不选 | 需要固定动作空间，本游戏是「状态相关的变长候选集」，用不了标准 DQN；max 偏差不稳；自对弈下非平稳 |
| SAC / TD3 | 不选 | 难优雅表达「离散选武器 + 合法性约束 + 多段子步」；离策略 + 自对弈非平稳，工程技巧多；掩码麻烦 |
| **BC 预热**（可选） | 可选 | 用规则 AI 对局采样「它选的候选」做交叉熵预训练，再 PPO 微调，避免冷启动随机策略太弱（~1 天） |
| 模型结构 | **DeepSets / pointer 候选打分** | 状态编码器 + 候选编码器 → 打分；对候选数可变、置换不变、带 mask、天然泛化 10v10；优于「把候选拼进状态喂固定动作头」 |

**最终组合**：**PPO + 候选打分网络 +（可选）BC 预热 + 规则 AI 课程 → 自对弈联赛**；二期推理期 MCTS。

## 6. 训练配置（按本机 12 核 / RTX 3080 调）

- **网络**：状态编码器 MLP `input(3456 精简 / 5760 含材质) → 512 → 256`（队伍相对坐标 + mask）；候选编码器 `40 → 64`；拼 `[state_emb(256), cand_feat(64)] → 256 → 1`（logit）+ 一个 value 头 `256 → 1`。参数量 ≈ **1.99M**（3456 输入）/ **3.17M**（5760 输入）（训练 10GB 显存无压力；每决策步 CPU 前向约 1~2 ms）。
- **并行**：**10~12 个 worker 进程**（留 2 核给 learner + torch 线程）；每个 worker 持有一个 `ctypes` 环境实例（各自 load `mutiny_rl.dll`）。obs/候选编码在 CPU worker 里做，GPU 只跑小 MLP。
- **PPO**：rollout `4096~8192` 步/更新（合计）；`γ=0.995`（或 0.99）、`λ=0.95`、`clip=0.2`、`lr=3e-4`（线性 anneal）、`entropy=0.01→0.001`、`minibatch=512`、`epochs=4`；GAE 按方归一化 / return 归一化。
- **数据记录**：每步 `(state, candidate_features, mask, chosen_idx, logp, value, reward)`；评估用 argmax 确定性策略，指标直接复用 `FPirateStats / FMatchRecords`（对敌伤害、命中率、误伤、拆船、回合数、用时）。
- **规模预估**（待 M1 benchmark 修正）：3v3 一局 40~120 决策步；M3 目标 10 万~100 万步级、M4 百万步级。3080 上网络不是瓶颈，**候选生成（CPU）才是**。

## 7. 里程碑与验收

| 阶段 | 内容 | 验收标准 |
|---|---|---|
| **M0** 已完成 | git 仓库（`b5f327e`）+ 本机重新编译 Editor 目标（`UnrealEditor-MutinyUE.dll`）+ 17 个 `Mutiny.Sim` 测试全绿 | ✅ |
| **M1** 无头环境 | `mini_ue` + `mutiny_bridge.cpp`（MSVC + CMake → `mutiny_rl.dll`）+ Python env（ctypes）+ 多进程并行 | 本机编译通过；同 seed 动作序列与 UE 侧哈希一致；给出 steps/sec 基准 |
| **M2** 候选/特征层 | `MutinyCandidates`：摆阵/选人/抛飞/14 武器/子步候选 + 特征 + mask | 单测覆盖 14 武器合法性；随机策略 vs 规则 AI 不出非法动作；`Mutiny.Sim` 全绿 |
| **M3** 对规则 AI 训 PPO | 3v3 Docks、摆阵+战斗都由 RL 学 | 对规则 AI 胜率 ≥55%（先/后手各 ≥50%），固定种子 200 局，无崩溃/卡死 |
| **M4** 自对弈 | 对手池（最近 20 个快照 + 规则 AI 混采）、ELO 跟踪、熵控制 | 对规则 AI ≥85%；对旧快照胜率 40~60%（说明还在进步、没崩） |
| **M5** 泛化 | 5v5 / 10v10、Archipelago / Flagship（地图 one-hot + 20 槽 padding） | 各配置不弱于规则 AI，3v3 不回退 |
| **M6** 回灌 UE | 导出 `Content/RL/policy_v1.bin`；`AMutinyGameMode` 加「规则 AI / RL AI」开关；`ExecuteAITurn` 与 `UpdatePlacement` 走 RL；播报/复盘日志记分数 | **已完成**（见 §12）：实机可切 RL AI 打完 3v3；同 seed 前 29~35 步与离线评估逐行一致；`Mutiny.Sim.RlPolicyParity` + 候选合法性测试全绿 |
| **M7**（可选） | 推理期 MCTS / Gumbel 增强 | 相对纯策略 Elo 提升，且每步延迟可接受 |

## 8. UE 回灌（M6）细则

- 权重 `Content/RL/policy_v1.bin`（小 MLP，纯 C++ 前向 `MutinyRlPolicy`，不引第三方推理库；二期上 CNN 再考虑 ONNX / UE NNE）。
- `AMutinyGameMode::ExecuteAITurn` / `UpdatePlacement`：保留规则 AI 路径，新增 RL 路径 = `MutinyCandidates::Generate(...)` → `MutinyRlPolicy::Score(...)` → argmax/采样 → 映射到现有 Sim 调用。
- 界面 Setup 页加「AI 类型：规则 / RL」切换。
- 行动播报：`RL 选中：<动作>（0.87），次选：<动作>（0.71）`，同时写入复盘日志「参数」列。
- 自动化测试：RL 策略离线一致性（同 seed 同决策）+ 候选生成合法性；现有 17 个测试继续全绿。

## 9. 风险与对策

| 风险 | 对策 |
|---|---|
| shim 与引擎行为漂移 | 候选/特征共用一份 C++；同 seed 哈希对照自动化测试（M1 必做） |
| `Preview*` 慢（每候选整份 Sim 拷贝） | M1 实测单步耗时；>10 ms 就裁候选 / 解析粗筛 + 少量精确 Preview / 多进程 |
| 自对弈退化 | 对手池 + ELO 跟踪 + 熵下限 + 对规则 AI 的固定种子回归 |
| 显存（3080 10GB） | 网络 ~200~317 万参数（约 8~13 MB 权重），显存无压力；obs 编码在 CPU，GPU 只跑这份 MLP |
| 训练不稳定 / 刷分 | shaping 退火 → 纯胜负微调；复盘日志 + 赛后统计人工抽查 |
| 规则改动导致训练/实机不一致 | 任何 `MutinySim` 改动都同步 M1 哈希对照 + M2 候选合法性测试 |

## 10. 下一步（确认后开工）

1. **M1**：`Tools/rl/sim_shim/`（`mini_ue` + C ABI 桥 + CMakeLists）、`Tools/rl/mutiny_rl/env.py` + `vec_env.py`、哈希对照测试、吞吐基准。
2. **M2**：`Source/MutinyUE/Sim/MutinyCandidates.h/.cpp` + 单元测试（14 武器候选合法性）。
3. 交付物：吞吐数字、候选合法性测试结果、最小 PPO 冒烟（随机策略跑通 1 局）。

---

### 附：与旧会话的差异清单

| 项 | 旧方案（2026-12-24） | 本方案（2026-12-26） |
|---|---|---|
| 工程/引擎路径 | `F:\EPICGame\MutinyUE`、`F:\EPICGame\UE_5.9` | `D:\BaiduNetdiskDownload\MutinyUE`、`D:\Softwares\UE_4_27\UE_5.9\UE_5.9` |
| 训练机 | 「本机无 GPU，迁到 3090」 | 本机即训练机：RTX 3080 10GB / i7-12700K 12 核 / 128GB |
| Python / torch | 3.8，工具链待装 | 3.11.9 + torch 2.3.1+cu121（CUDA 可用）、cmake 3.29.2 已就绪 |
| 并行 env | 16~32 进程 | 10~12 进程（12 核） |
| 工程状态 | 未编译（旧机编译） | 本机已编译 Editor 目标，17 个 `Mutiny.Sim` 测试全绿 |
| 奖励函数 | v2：事件项 0.01/点伤害、0.15/击倒…，不奖励开箱 | v3：新增「开宝箱 +0.05/个（+0.005/发弹药）」、「武器使用 `r_use(w)`（按基础伤害给分，海啸 0.03 手工加成，空射 ×0.25）」、「巫毒娃娃把敌人扔进海里 +0.20/人」（巫毒出手只给 0.010，主奖励在落水，靠新增被动统计 `DrownKillsByWeapon[Voodoo]` 判定）；事件项权重重标定为 0.002/点伤害、0.06/击倒，使事件合计 ≈ 终局 ±1 |
| 其余（动作空间/观察/算法/里程碑） | 不变 | 不变 |

---

## 11. 实现状态（2026-12-26 已落地）

### 已实现

| 计划项 | 状态 | 文件 |
|---|---|---|
| Sim 被动统计（巫毒落水归因） | ✅ `FPirate::LastDamagerWeapon`、`FPirateStats::DrownKillsByWeapon[14]` | `Source/MutinyUE/Sim/MutinySim.h/.cpp` |
| **M1** 无头环境 | ✅ `mini_ue/CoreMinimal.h`（UE 类型最小子集，`FRandomStream` 用 UE 同款 LCG）、`mutiny_bridge.cpp`（C ABI）、CMake 构建 `mutiny_rl.dll` | `Tools/rl/sim_shim/` |
| **M1** 回合流程 | ✅ `FRlFlow`：摆阵交替（先队长后船员）、战斗交替、`DropTurnChest`、降落伞风向、香蕉定时引爆、结算快进、`StateHash()` | `Source/MutinyUE/Sim/MutinyRlFlow.h/.cpp` |
| **M2** 候选/特征层 | ✅ `MutinyCandidates`：摆阵（48px 抽稀）、选人、抛飞（不抛 + ≤24 弧线）、14 武器（轨迹/锚/海鸥/巫毒/海啸/模式切换/结束）、金币、道具、船炮炮位+瞄准；40 维特征 + 启发式打分 | `Source/MutinyUE/Sim/MutinyCandidates.h/.cpp` |
| Python env | ✅ ctypes 包装 + 多进程 `RolloutPool` | `Tools/rl/mutiny_rl/env.py`, `vec_env.py` |
| PPO | ✅ `CandidatePolicy`（3.17M 参数）+ PPO(GAE) + 训练/评估脚本 | `net.py`, `ppo.py`, `train.py`, `eval.py` |
| 测试 | ✅ Python `tests/test_env.py`；UE 自动化 `Mutiny.Sim.RlFlowDeterministic`（UE 全部 18 个测试通过） | `Tools/rl/tests/`, `Source/MutinyUE/Sim/MutinySimTests.cpp` |

### 构建与运行

```bat
:: 1) 无头环境（CMake + MSVC）
cmake -S Tools\rl\sim_shim -B Tools\rl\sim_shim\build -G "Visual Studio 17 2022" -A x64
cmake --build Tools\rl\sim_shim\build --config Release

:: 2) 环境冒烟测试（确定性 / 候选合法性 / 启发式对局 / 随机策略）
cd Tools\rl && python tests\test_env.py

:: 3) PPO 训练（10 worker + GPU）
cd Tools\rl && python -m mutiny_rl.train --iters 150 --workers 10 --steps-per-worker 384 --minibatch 1024 --epochs 4 --device cuda --out runs/ppo_v1

:: 4) 评估（对内置启发式对手，先/后手各半，固定种子）
cd Tools\rl && python -m mutiny_rl.eval --ckpt runs/ppo_v1/policy.pt --games 200 --workers 10
```

### 关闭后继续训练（resume）

- **自动存盘**：每轮迭代结束后原子写入 `<out>/policy.pt`（`state_dict / arch / iter / total_steps / args`），所以 Ctrl+C、关窗口、杀进程最多只丢当前这一轮；另每 `--save-every` 轮存一份 `policy_itN.pt` 历史快照。
- **续训命令**：`python -m mutiny_rl.train --out runs/ppo_v2 --iters 150 --resume auto`
  - `--resume auto` 自动读 `<out>/policy.pt`（找不到则取最新的 `policy_itN.pt`）并从 `iter+1` 接着跑；`--iters` 始终是全局目标轮次。
  - 续训时会自动裁掉 `log.csv` 中超过 checkpoint 轮次的残留行，迭代号连续、不重复、不重写表头。
  - `--resume <path>` 可指定任意 checkpoint 文件；`--resume` 留空 = 全新 run。
- **Ctrl+C / 关终端**：捕获 SIGINT / SIGTERM / SIGBREAK，打印已保存到的轮次和续训命令后退出。
- **一键脚本** `Tools/rl/train_ppo.ps1`：

```powershell
cd D:\BaiduNetdiskDownload\MutinyUE\Tools\rl
.\train_ppo.ps1                      # 后台续训 runs/ppo_v2（默认 150 轮、10 worker、GPU）
.\train_ppo.ps1 -Foreground          # 前台运行，Ctrl+C 可安全中断
.\train_ppo.ps1 -Watch               # 实时看 console.log + log.csv
.\train_ppo.ps1 -Fresh -Out runs/ppo_v3 -Iters 150   # 全新 run
.\train_ppo.ps1 -Out runs/ppo_v2 -Iters 300          # 接着训到 300 轮
```

### 实测数字（本机）

- 单进程（候选生成 + 启发式对局，ctypes 调用）：约 **1490 决策步/s**（3v3 Docks）
- 10 worker + RTX 3080 训练：约 **1200~1300 learner 决策步/s**（一轮 4.2k 步 ≈ 3.4 s，其中收集 ~3.2 s、PPO 更新 ~0.3 s）
- 候选数：摆阵 26~28（抽稀）、选人 ≤3、抛飞 3~9、武器 100~155、八枚金币 ≤15、船炮瞄准 12、炮位 16
- 观察 5760 维（含 64×36 材质）、候选特征 40 维、网络 3.17M 参数
- 启用统计：`Mu_state_hash` 复现；`mu_candidate_features` 40 维/候选

### 可视化（无头对局的画面）

训练本身是**纯逻辑无头快进**（`mutiny_rl.dll` 里没有 UE 渲染器 / Slate / 贴图），所以训练时不会有游戏画面——这是为了吞吐（约 1000+ 决策步/秒，比 UE 编辑器快两三个数量级）。想「看棋」用 `Tools/rl/mutiny_rl/view.py`（matplotlib 画图，读同一份 DLL）：

```powershell
cd Tools\rl
python -m mutiny_rl.view --seed 123 --save runs/view/demo.gif --fps 4        # 启发式自对弈录 GIF
python -m mutiny_rl.view --policy runs/ppo_v2/policy.pt --seed 5 --save runs/view/rl.gif  # 看当前策略下棋
python -m mutiny_rl.view --show --fps 6 --seed 123                           # 弹窗实时播放
python -m mutiny_rl.view --seed 123 --stills runs/view/stills                # 导出若干关键帧 PNG
```

画面内容：地形（木/石/草 64×36 网格）、水线、海盗（红/蓝圆点 + 血条，队长白边）、道具（木箱/火药桶/船炮）、宝箱（黄）、火区（橙），标题栏显示 step / 回合 / 双方总血 / 当前动作。每帧是**一个决策步结束后**的状态（不是 60fps 物理动画）。

### 现状与待办

- **第一轮 PPO（`runs/ppo_v2`，150 轮）结果**：胜率 0.7%（200 局评估），平均 102 回合，大量僵局——**只学会了拖延不输，没有学会赢**（事件项+势函数合计超过终局 ±1，模型靠「活着拖延」拿分）。据此做了 v4 修订（§4.3 ⑧）。
- **第二轮（`runs/ppo_v3`，BC 预热 → PPO）**：BC 命中率 87.6%（对启发式 39.3% / 红方 76.5% / 蓝方 2.0%）；PPO 用新奖励（事件 ×1/3、Φ ×1/2、第 30 回合起每回合翻倍扣分、第 80 回合判负、末段 1/3 退火纯胜负）从 BC 权重起步 120 轮。
  - **最终评估（200 局确定性 vs 启发式）：胜率 51.0%（101 胜 / 2 平 / 97 负）、平均 13.4 回合、僵局判负 0 局**；红方 93.0%、蓝方 9.0%。
  - 同一评估口径下启发式自对弈基线：红方 96%、蓝方 1%、平均 21.6 回合（红先手优势极大）。
  - 训练中采样胜率从 26% 升到 58~60%、平均回合 33 → 17~20；训练后期不再出现拖延（此前 ppo_v2 平均 102 回合）。
  - 复现命令（`Tools/rl` 下）：
    ```powershell
    python -m mutiny_rl.bc --games 600 --workers 10 --epochs 6 --out runs/bc
    python -m mutiny_rl.train --out runs/ppo_v3 --iters 120 --resume runs/bc/policy.pt --workers 10 `
        --steps-per-worker 384 --minibatch 1024 --epochs 4 --device cuda --anneal-frac 0.3333
    python -m mutiny_rl.eval --ckpt runs/ppo_v3/policy.pt --games 200 --workers 10
    python -m mutiny_rl.plot --run runs/ppo_v3
    python -m mutiny_rl.view --policy runs/ppo_v3/policy.pt --seed 7 --save runs/view/rl_v3.gif
    ```
- **对局角色修正（2026-12-27 晚）**：训练/评估时**策略固定执红方，蓝方永远是基线启发式 AI**（不再红蓝交替）。
  - `vec_env.RolloutPool.collect(..., learner_side=0)` / `train.py --learner-side red|blue|alternate`（默认 red）；`eval.py --learner-side` 同样默认 red。
  - 含义：网络仍只有一份（镜像视角），但训练分布只覆盖「红方策略 vs 蓝方基线」——与游戏 Solo 模式（玩家红方、AI 蓝方）一致。
  - `runs/ppo_v4`：从 `runs/bc/policy.pt` 起、红方固定 vs 蓝方基线、reward v4，跑 120 轮（495,399 步 / 383 秒）：
    - 训练采样胜率 48% → **81%**（末 10 轮 78~88%），平均回合 32 → 15.5。
    - **200 局评估（策略=红 vs 基线蓝，确定性 argmax）：胜率 99.0%（196 胜 / 4 平 / 0 负）、平均 13.4 回合、僵局判负 0**。
    - 同口径对照：BC 79.2%（10 局僵局判负）、启发式自对弈红方 96%、ppo_v3（红蓝混训）执红 93%。
  - 复现：`python -m mutiny_rl.train --out runs/ppo_v4 --iters 120 --resume runs/bc/policy.pt --workers 10 --steps-per-worker 384 --minibatch 1024 --epochs 4 --device cuda --anneal-frac 0.3333 --learner-side red`（默认即 red）。
- **策略执蓝的专项训练（`runs/ppo_v5_blue`，2026-12-27）**：之前两个 run 都只训练了红方，拿去执蓝几乎不会赢（ppo_v4 执蓝 0%、BC 执蓝 2%）。
  - 命令：`python -m mutiny_rl.train --out runs/ppo_v5_blue --iters 200 --resume runs/bc/policy.pt --workers 10 --steps-per-worker 384 --minibatch 1024 --epochs 4 --device cuda --anneal-frac 0.3333 --learner-side blue`
  - 200 轮 / 826,575 步 / 645.5 秒；采样胜率 10% → 89~94%（末 10 轮），平均回合 36 → 18.7。
  - **1000 局评估（策略=蓝 vs 启发式红，确定性 argmax）：胜率 99.9%（999 胜 / 1 负）、平均 10.1 回合、僵局判负 0**（200 局时为 99.5%）——比红方版本（99.0% / 13.4 回合）又快又稳（蓝方后手，对手先技会更少）。
  - 导出：`python export_policy.py --policy runs/ppo_v5_blue/policy.pt --out ../../Content/RL/policy_blue.bin`。
- **两个 AI 互相对战训练（`runs/league`，2026-12-27 夜）**：`duel.py` 让红/蓝两个最终策略直接对打，`train.py --opponent-ckpt` 让对手变成另一份权重，`league.py` 交替训练（红打冻结蓝 → 蓝打冻结红，3 轮 × 每方 30 轮）。
  - 训练前对撞：ppo_v4（红）2.5% vs ppo_v5_blue（蓝）96.5%（200 局）。
  - 3 轮后：`runs/league/red` 对启发式 **100.0%**（1000 局 / 11.9 回合，优于 ppo_v4 的 99.1% / 13.2），对 `ppo_v5_blue` **54.0%**；`runs/league/blue` 对启发式掉到 90.0%（把精力花去克制红方了），对 `league/red` 53.0%。
  - 游戏内最终配置：红用 `league/red`、蓝仍用 `ppo_v5_blue`；详见 §12.4。
- 内置对手当前是**启发式打分**（`ScoreCandidate`：预览伤害/击倒/落水 + 摆阵/位置规则），不是 `AMutinyGameMode` 的 `ComputeAIPlan` 规则 AI；后续可用同一候选空间把规则 AI 封装为对手策略再评估。
- 无头 DLL 与 UE 模块编译同一份源码；逐位浮点结果在个别冲突解算上有 ~1 ulp 差异（不同编译设置），因此跨构建的 `StateHash` 不相同；各自构建内确定性已验证（同 seed + 同动作序列哈希一致）。
- 尚缺：自对弈对手池。

## 12. 游戏内对打（M6 已落地）

训练好的策略已经能在游戏里替换 AI 对手，玩家可以亲自和它对打。

### 12.1 新增文件

| 文件 | 作用 |
| --- | --- |
| `Source/MutinyUE/Sim/MutinyRlObs.h/.cpp` | 5760 维观察构建（从 `mutiny_bridge.cpp` 抽出，训练 DLL 与 UE 模块编译同一份） |
| `Source/MutinyUE/Sim/MutinyRlPolicy.h/.cpp` | 读取 `Content/RL/*.bin`（magic `MUTRLP01` + dims + 12 个 float32 张量）+ 纯线性/ReLU 前向 + 候选 argmax |
| `Tools/rl/export_policy.py` | `policy.pt` → `.bin` 导出（PyTorch 权重按固定顺序 dump，行主序） |
| `Content/RL/policy_red.bin` | 策略执红方的权重（`runs/league/red/policy.pt`，1000 局评估 100.0%，见 §12.4） |
| `Content/RL/policy_blue.bin` | 策略执蓝方的权重（`runs/ppo_v5_blue/policy.pt`，1000 局评估 99.9%） |
| `Tools/rl/verify_parity.py` | 用 DLL + PyTorch 打印与 UE 测试同格式的决策轨迹，用于跨实现比对 |

`AMutinyGameMode` 新增（`bUseRlAI` 打开时生效，仅 Solo 模式）：
`EnsureRlPolicy()` 加载权重、`UpdateRlPlacement()` 摆阵、`UpdateRlAI()` 战斗驱动、`RlApplyCandidate()`/`RlApplyWeapon()` 把候选映射到现有 `MutinySim` API（与 `FRlFlow::ApplyCandidate/ApplyWeapon` 一一对应）。决策语义与训练完全一致：

```
战斗回合：选海盗 → 抛飞(或不抛) → 武器(→ 金币/木箱/火药桶/船炮 的多步子决策) → 结束回合
```

- 观察：`MutinyRlObs::Build(Sim, Perspective, ActorId, TeamSize, DecisionTeam, Out)`，与训练逐位一致。
- 候选：`MutinyCandidates::Generate*`（同一份源码；所有 Generate 都不使用 Salt，所以游戏内可复现同一候选集与顺序）。
- 节奏：每个可见动作之间 0.22 秒；结算期间等待（`IsBattleBusy()/HasActiveSeagull()/HasActiveBanana()`）。
- 香蕉：候选里的 `Param` 作为定时引信，`UpdateRlAI` 按计时调用 `Sim.DetonateBanana()`（与 `FRlFlow::FastForward` 一致）。
- 降落伞：`AIWindTargetX = Param`，复用原有的风向引导。
- 兜底：策略选中的候选无法执行时退回启发式选择（同 `eval.py`），候选为空/全失败则结束回合；权重文件缺失则整局退回规则 AI。
- 先后手：红方始终先摆阵、先行动（与训练一致）；RL AI 可以执红也可以执蓝（`RlAiTeam`），玩家执另一方。选哪一边就加载对应侧的权重（`policy_red.bin` / `policy_blue.bin`）。`SlotDisplayName` / `PirateOwnerLabel` / HUD / 摆阵顺序提示都按 `RlAiTeam` 动态显示。

### 12.2 怎么玩

1. 重建：`Build.bat MutinyUEEditor Win64 Development -Project="...\MutinyUE.uproject"`。
2. 启动：`UnrealEditor.exe MutinyUE.uproject -game -windowed -ResX=1280 -ResY=720 -nosplash -NoSound`（或编辑器里 Play）。
3. 主菜单 → `单人打 AI` → 设置页按 `R`（或点「AI 对手」按钮）循环切换 4 档：
   - `AI 对手：规则 AI（AI 执蓝 / 你执红）`（默认）
   - `AI 对手：RL 策略执蓝（你执红）`
   - `AI 对手：RL 策略执红（你执蓝）`
   - `观战：RL 红方 vs RL 蓝方（AI 自动对打）` —— **红方用 `policy_red.bin`、蓝方用 `policy_blue.bin`，两张网络各管一边**，玩家不操作，纯看（回合结束可点「再来一局」）。

   选好后 `Enter` 开始。想直接进观战：`set MUTINY_RL_SPECTATE=1` 后启动游戏（跳过菜单，直接开一局红蓝 RL 对打）。
4. 换权重：直接替换 `Content/RL/policy_red.bin` / `policy_blue.bin`，或设环境变量 `MUTINY_RL_POLICY=<导出的 .bin>`（对当前所选侧生效）。

导出新权重：`cd Tools\rl && python export_policy.py --policy runs/league/red/policy.pt --out ../../Content/RL/policy_red.bin`（蓝方把 `runs/ppo_v5_blue/policy.pt` 导成 `policy_blue.bin`）。

### 12.3 验证

- **UE 自动化测试**（`Source/MutinyUE/Sim/MutinySimTests.cpp`）：`Mutiny.Sim.RlPolicyParity` 加载 `Content/RL/policy_red.bin`（红=策略 / 蓝=启发式）、`Mutiny.Sim.RlPolicyParityBlue` 加载 `Content/RL/policy_blue.bin`（蓝=策略 / 红=启发式），各打 8 个种子、断言胜 ≥ 6，并打印 `PARITY ...` / `PARITYB ...` 轨迹。实测两侧均 **8/8 胜**（红 10~13 回合、蓝 8~10 回合）。
- **跨实现比对**：`python verify_parity.py --ckpt <policy.pt> --side red|blue` 用 DLL + PyTorch 打同样 8 个种子。
  - 蓝方（ppo_v5_blue）：8 个种子前 40 步**逐字节一致**，且整局结果（winner / turns / steps）也完全一致。
  - 红方（当前为联赛版 `runs/league/red`）：8 个种子中 7 个前 40 步逐行一致，1 个（seed 7）从第 31 步起因两套构建的浮点舍入（~1 ulp，见 §11）导致物理状态漂移而分叉——即**推理一致，物理非逐位一致**（与跨构建 `StateHash` 不同是同一原因）；更早的 ppo_v4 也是前 29~35 步一致。
- **整局冒烟**：`set MUTINY_RL_AUTOPLAY=1` 启动游戏（`-game`），直接开一局观战（RL 红 vs RL 蓝，两张网络）打完自动退出：
  - 日志：`RL policy loaded: .../policy_red.bin` → `RL policy loaded: .../policy_blue.bin` → `RL_AUTOPLAY result: winner=0 turns=27 seconds=123.9`（联赛红胜，与离线对撞 54% 一致），无卡死、无报错。
  - 之前单网络版本（双方都用同一份权重）的冒烟结果：`winner=0 turns=7 seconds=32.9`（红）/ `winner=1 turns=32 seconds=86.4`（蓝）。
  - 日志里摆阵坐标与 `verify_parity.py` 的轨迹一致。
- 回归：`Automation RunTests Mutiny.Sim` **20 个测试全绿**；`python tests/test_env.py` 全绿。

### 12.4 两个 AI 互相对战（league 对战训练）

把最终的红方与蓝方策略放到一起打（双方都是确定性 argmax），并让它们互相当对手继续训练：

```powershell
python -m mutiny_rl.duel --red runs/ppo_v4/policy.pt --blue runs/ppo_v5_blue/policy.pt --games 200
python -m mutiny_rl.league --rounds 3 --iters 30 --games 120 --out runs/league \
    --red runs/ppo_v4/policy.pt --blue runs/ppo_v5_blue/policy.pt
```

- `duel.py`：一个进程同时载入两份权重，红方用 red 网络、蓝方用 blue 网络。
- `train.py --opponent-ckpt <p>` + `vec_env` 的 `opponent="policy"`：非 learner 一方改用另一份权重的 argmax（取代启发式基线）。
- `league.py`：每轮“红方打冻结的蓝方 K 轮 → 蓝方打冻结的新红方 K 轮 → 对战 + 对启发式基线各评一次”，结果写入 `runs/league/league.csv`。

**实测（训练前）**：ppo_v4（红）vs ppo_v5_blue（蓝）的 200 局：红 2.5% / 蓝 96.5%（2 局僵局判负）——两份都是只对启发式基线练出来的，直接对撞时蓝方明显更强。

**联赛 3 轮 × 每方 30 轮（共 18.7 分钟，每轮一个迭代 ~5.5 秒）**：

| 轮 | 对战（120 局）红 : 蓝 | 红 vs 启发式 | 蓝 vs 启发式 |
| --- | --- | --- | --- |
| 1 | 0 : 120 | 100% | 100% |
| 2 | 85 : 31（2 平 / 2 僵局） | 100% | 87.5% |
| 3 | 52 : 60（7 平 / 1 僵局） | 100% | 86.2% |

对战训练后的终局（500 局）：

- `runs/league/red` vs `runs/league/blue`：红 40.4% / 蓝 53.0%（平 18、僵局判负 15），平均 35 回合——互相适应后趋于均势（典型的 self-play 摇摆）。
- `runs/league/red` vs 游戏里的 `ppo_v5_blue`：红 54.0% / 蓝 36.2%（平 12、僵局判负 37）——联赛红方已经反超原来的蓝方。
- 对启发式基线（1000 局）：`league/red` **100.0%**（平均 11.9 回合），优于 ppo_v4 的 99.1% / 13.2；`league/blue` **90.0%**（平均 29.4、僵局判负 38），明显下滑——它把精力全用去适应强红方了。

因此游戏里保留的配置：

| 侧 | 使用的权重 | 理由 |
| --- | --- | --- |
| 红 | `runs/league/red/policy.pt` → `Content/RL/policy_red.bin` | 对启发式 100% + 对蓝方 AI 54%，全面优于 ppo_v4 |
| 蓝 | `runs/ppo_v5_blue/policy.pt` → `Content/RL/policy_blue.bin` | 对启发式 99.9%（联赛蓝只有 90%） |

导入新权重后重跑 §12.3：`Mutiny.Sim.RlPolicyParity` 8/8 胜（100% 基线）、`RlPolicyParityBlue` 8/8 胜，`Automation RunTests Mutiny.Sim` 20/20 全绿；`verify_parity.py --side red --ckpt runs/league/red/policy.pt` 的 8 个种子与 UE 侧 `PARITY_RESULT` 逐字相同（7/8 种子前 40 步逐行一致，1 个种子第 31 步起物理漂移）。

## 13. 2026-12-28 的一轮修复与增强

### 13.1 修复：AI 不放木箱 / 火药桶 / 船炮（游戏内自锁 bug）

- **现象**：实机里 AI 几乎从不用木箱/火药桶/船炮，训练统计里也几乎没有（`MODE:crate` 40 局 1 次）。
- **根因 1（游戏内死锁）**：`UpdateRlAI` 用 `Sim.IsBattleBusy()` 当「等待物理结算」的闸门，但 `IsBattleBusy()` 包含 `bPlacing` / `bCannonAiming`——那正是 RL 自己刚进入的多步子决策状态（木箱/火药桶 → 待放置；船炮 → 待瞄准）。于是 AI 一切换进这些模式就把自己锁死。
  修法：闸门只用 `Sim.IsResolving() || Sim.HasActiveSeagull() || Sim.HasActiveBanana()`（`UpdateRlAI` 两处 + 循环 break 条件）。
- **根因 2（奖励信号太弱 + 退火清零）**：`r_use(Crate)=0.002/个` 并且事件项会被 `--anneal-frac` 退火到 0，木箱既不造成伤害、又没有足够的使用奖励。
  修法：`r_use(Crate) 0.002 → 0.012/个`，并把**武器使用奖励单独算**：`R += max(GEventScale, 0.4) * r_use_sum`（退火期保底 ×0.4，避免木箱这类「无直接伤害」武器被完全忘掉）。
- **效果**（40 局决策统计，红方）：

| 版本 | 木箱（进入模式 / 放置） | 火药桶 |
| --- | --- | --- |
| league/red（修前） | 1 / 3 | 0 / 0 |
| v6_red（奖励 0.006） | 3 / 9 | 1 / 2 |
| v7_red（奖励 0.012 + 保底） | **6 / 18** | 3 / 6 |

  实机冒烟里也出现了蓝方船炮开火（`船炮 瞄准(-1,0) 破坏地形 297 格`），说明多步模式现在能正常走完。

### 13.2 观战系列赛计分 + 自动连场

- 观战模式（设置页 `R` 第 4 档 / `MUTINY_RL_SPECTATE=1`）现在会自动连打：一局结束展示 3 秒 → 自动开下一局，HUD 副标题显示 `观战 · RL 红 3 : 2 RL 蓝 · 第 N 回合`，比分累加到重新进设置页开局为止。
- 回归冒烟：`MUTINY_RL_AUTOPLAY=1` 仍会打完一局打印 `RL_AUTOPLAY result:` 并退出（`winner=0 turns=21 seconds=90.2`）。

### 13.3 难度档：采样温度

- `FMutinyRlPolicyNet::Select(..., Temperature)`：`0` = 确定性 argmax（标准），`>0` = `softmax(logits/T)` 采样。
- 设置页按 `T` 循环 `标准 / 0.5 / 1.0`（提示行会显示「采样温度 0.5 [T]」），只影响场上（和对局日志里的 `AI: ... 采样温度=0.5`）。

### 13.4 对手池 + Elo

- `train.py --opponent-pool "heuristic,<a.pt>,<b.pt>"`：每局轮换抽一个对手（`vec_env` 的 `opponent="policy"`），用来避免只对启发式过拟合；`--map -1` 让每局轮换三张地图。
- `python -m mutiny_rl.elo --red "name=path,..." --blue "name=path,..." --games 60`：红蓝两侧候选做二分图循环赛 + Elo 拟合，同时给每份权重的「对启发式胜率」。
- **实测（60 局/对，Docks）**：

| 选手 | 侧 | Elo | 对启发式 |
| --- | --- | --- | --- |
| v8_blue | 蓝 | **1893** | 100% |
| v7_red | 红 | 1512 | 100% |
| v5_blue | 蓝 | 1503 | 100% |
| league_red | 红 | 1487 | 100% |
| league_blue | 蓝 | 1466 | 82.5% |
| v6_red | 红 | 1403 | 100% |
| v6_blue | 蓝 | 1390 | 98.3% |
| v4 | 红 | 1346 | 99.2% |

  v8_blue 对池里所有红方都是 60:0（它额外和红方政策对练过 55 轮），v7_red 对 v5_blue 44:9、对 league_blue 22:33。

### 13.5 地图泛化（Docks / Archipelago / Flagship）

- `train.py --map -1`（每局轮换三图）+ `eval.py/duel.py --map <0|1|2|-1>` 与 `--team-size N`。
- **实测（300 局/图，对启发式；括号为训练前）**：

| 权重 | Docks | Archipelago | Flagship |
| --- | --- | --- | --- |
| v7_red（红） | 99.7%（100.0%） | **99.3%**（37.5%） | **100.0%**（32.5%） |
| v8_blue（蓝） | 100.0%（99.9%） | **99.2%** | 37.5%（22.5%） |

  红方三张图都解决；**蓝方在 Flagship 仍是短板**（平均 63 回合、61% 对局打到 80 回合僵局判负——蓝方后手在旗舰图打不动启发式红方）。已单独在 Flagship 上追加 30 轮（v8_blue）只从 35.3% 抬到 37.5%，说明是结构性问题而不是训练量不够；下一步可以试「Flagship 专属课程 + 更长细调」或给蓝方换开局策略。
  注意：80 回合僵局判负只是 RL 环境规则，游戏里没有回合上限，这些对局实机会继续打下去。

### 13.6 人类战绩看板

- `python -m mutiny_rl.human_stats`：解析 `Saved/ReplayLogs/ReplayLog_*.csv`，按「模式 / 对手（规则 or RL）/ 地图 / 人数」统计你的胜负与平均回合，并列出 AI 最常用的动作。
- 为此对局日志元信息新增 `# AI: 规则 | RL执蓝 | RL执红 | 观战 RL红 vs RL蓝 采样温度=0.0`，行动者名字也区分成了 `红方 RL AI · 队长` / `红方 AI · 队长`。
- 现有 11 局日志的统计示例：单人打规则 AI（双船对峙 3v3）9 局 5 胜 2 负 2 平；合计 11 局 6 胜 2 负（55% / 18%）。

### 13.7 本轮产出的权重（已导出进游戏）

| 文件 | 来源 | 说明 |
| --- | --- | --- |
| `Content/RL/policy_red.bin` | `runs/ppo_v7_red`（it 275） | 联赛红 → v6（对手池+三图）→ v7（新武器奖励）；三图 99.7/99.3/100，Elo 1512 |
| `Content/RL/policy_blue.bin` | `runs/ppo_v8_blue`（it 295） | v5_blue → v6 → v7 → v8（Flagship 追加）；Docks 100 / Archi 99.2 / Flagship 37.5，Elo 1893 |

导入后 `Mutiny.Sim.RlPolicyParity` / `RlPolicyParityBlue` 仍 8/8 胜，`Automation RunTests Mutiny.Sim` 20/20 全绿。

### 13.8 未做：地形 CNN 编码（留在二期）

- 现状：5760 维观察里地形占 4672 维（64×36 占位 + 64×36 材质 + 64 列高），是扁平 MLP 直接吃网格。
- 换成小 CNN 需要：改 `net.py` 结构 + 导出格式（magic 版本号）+ UE 侧 `MutinyRlPolicy` 的卷积前向 + 重新训练两份权重 + 重做 parity 校验；由于两份权重现在三张图已经 99~100%，收益主要是参数量/泛化理论值，ROI 低，故本轮未做。

## 14. 摆阵抱团 / 误伤惩罚（reward v5）与 10v10

### 14.1 改动

1. **reward v5（桥接层，`mutiny_bridge.cpp`）**：新增一个退火期保底的 `Safety` 桶（`R += max(GEventScale, 0.5) * Safety`），避免这些行为在纯胜负微调阶段被忘掉：
   - **摆阵抱团**（`GFlow.Sim.Phase == Placement` 时）：`ClusterVuln = Σ_{己方两两} max(0, 1 - d/200)`（200px ≈ 炸药 110 / 锚 115 / 降落伞 120 半径的两倍，两人间距 < 200 就会被对手一发范围武器同时打中），每次增量 × 0.25 扣分；
   - **误伤**：`DamageFriendly × 0.02`（v4 是 0.004 → **严 5 倍**）、`FriendlyKills × 0.25`（新，误杀队友）。
2. **候选层堵住抱团**（`MutinyCandidates::GeneratePlacement`）：生成摆阵候选时排除与己方已放海盗距离 < 200px 的点（不足时依次退到 150px → 不限制），从源头杜绝"贴在一起摆"，与上面的扣分配合。
3. **修 `FRlFlow::BeginBattle` 漏设 `Phase = ERlFlowPhase::Battle`**：之前 `mu_phase()` 在战斗阶段仍返回 0，摆阵质量统计因此读错阶段。
4. **`train.py --lr-fixed`**：细调时用恒定学习率。此前 lr 按 `frac = 1-(it-1)/(iters-1)` 衰减，`--iters` 设成细调目标时 lr 只剩 ~3e-5，细调几乎学不动（v6~v9 的摆阵行为因此与旧版逐位相同）。
5. **`--team-size -1`**：按地图满员人数轮换训练（Docks 3 / Archipelago 5 / Flagship 10，奇数局减 2 人）。
6. 新工具 `python -m mutiny_rl.placement_report`（+ `env.team_positions()` / C ABI `mu_team_positions`）：摆阵结束瞬间统计「紧贴对 / vuln / 最近两人间距 / 平均最近邻」。

### 14.2 摆阵质量（Flagship 10v10，15 局均值）

| 权重 | 紧贴对(<200px) | vuln | 最近两人间距 | 平均最近邻 |
| --- | --- | --- | --- | --- |
| 启发式基线 | 0.00 | 0.00 | 216 px | 262 px |
| v7_red | 5.00 | 1.64 | 96 px | 324 px |
| v8_blue | 5.00 | 1.64 | 96 px | 146 px |
| v10_blue（只加 v5 奖励细调） | 4.00 | 0.79 | 96 px | 234 px |
| v11_red / v11_blue（再加候选间距） | **0.00** | **0.00** | **200 px** | 389 / 297 px |

结论：光靠奖励细调只能部分改善（v10_blue vuln 1.64→0.79），把间距约束写进候选层才彻底解决（贴不到一起了）。

### 14.3 胜率（对启发式，150 局）

| 权重 | Docks 3v3 | Archipelago 5v5 | Flagship 10v10 |
| --- | --- | --- | --- |
| v7_red | 100% | 49.0% | 0%（150/150 打满 80 回合判负） |
| v11_red | 98.0% | 27.8% | 0% |
| v8_blue | 100% | 16.3% | 0% |
| v11_blue | 100% | **88.7%** | 0% |

- 5v5：蓝方 v11 大幅提升（16.3% → 88.7%），红方 v11 反而降到 27.8% → 最终按侧取强的：**红= v7_red，蓝= v11_blue**。
- **10v10 的真正瓶颈不是摆阵而是回合数**：大图 10 人 vs 10 人，AI 80 回合内打不完，全部触到 RL 环境的僵局判负（`TurnLimit=80`；游戏里没有这条规则，实机会继续打）。下一步建议：按队伍人数/地图缩放回合上限，或给「终结能力」加课程（如推进战线、集火残血）。

## 15. 10v10 回合上限 200 + 摆阵后「前五个回合被打中」惩罚（reward v5.1）

### 15.1 改动

1. **回合上限随队伍人数缩放**（`FRlFlow`）：`TurnLimit = 80 + (TeamSize-3) * 150/7`，夹在 [80, 230]：
   3v3 = **80**、5v5 = **123**、10v10 = **230**（`mu_turn_limit()` 现在返回本局实际值，不再是常量）。
   僵局扣分的起始回合同步缩放（`TurnLimit * 3/8`）：80 → 第 30 回合起，230 → 第 86 回合起，仍逐回合翻倍、封顶 0.1/回合。
   同步把 `--max-steps`（单局决策步上限）从 3000 提到 4000，避免 230 回合的 10v10 局被提前截断。
2. **摆阵暴露惩罚**（`mutiny_bridge.cpp`，仍在退火期保底 `Safety` 桶里）：
   开战后前 5 个战斗回合，每次「自己被敌方打中」的伤害按回合递减扣分——
   `扣分 = 0.02 × clamp(3/TeamSize, 0.3, 1) × 0.5^(战斗回合-1) × 受到伤害`
   即第 1 回合最重（3v3 每点 0.01，30 点伤害 ≈ -0.3），第 2~5 回合依次减半（1/2、1/4、1/8、1/16，轻微惩罚）。
   （`FTeamSnap` 新增 `TakenEnemy`，`GBattleStartTurn` 记录开战时的 `TurnNumber`。）

### 15.2 重训结果（v12，红 140 轮 / 蓝 40 轮，`--map -1 --team-size -1 --lr-fixed 1.5e-4`）

| 权重 | Docks 3v3 | Archipelago 5v5 | Flagship 10v10（新 230 回合上限） |
| --- | --- | --- | --- |
| v7_red（在用） | 100% | 49.0% | 3.0%（91% 打满 230 回合） |
| v12_red | 93.3% | 35.0% | 1.0%（91% 打满 200 回合） |
| v11_blue（在用） | 100% | 88.7% | 1.0%（91% 打满 230 回合） |
| v12_blue | 89.3% | 51.7% | 0.0%（95% 打满 200 回合） |

- **结论 1**：把上限放宽到 230 回合依然**没有**解决 10v10 —— 双方 10 人的大图对局里，AI 依然打不掉启发式对手（平均 221~225 回合，91% 触顶）。10v10 需要专门的手段（只训大队伍、加终结/集火奖励、或给大图换更弱的对手课程），不是调回合数能解决的。
- **结论 2**：`--team-size -1` 三档混训会**拉低**小规模表现（3v3 100→93，5v5 49→35 / 89→52），所以本轮 v12 没有替换现役权重，仍用 **红 v7_red / 蓝 v11_blue**。
- 说明：游戏里没有回合上限规则，10v10 实机只是会打得很长（不会判负）。

## 16. 10v10 到底需要多少回合？（实测，2026-12-28）

先把上限改回 200（`TurnLimitMax = 200`，3v3 80 / 5v5 114 / 10v10 200），然后用新加的
`mu_set_turn_limit(0)`（取消僵局判负）实测「一局 10v10 自然分出胜负要多少回合」。
工具：`python -m mutiny_rl.turn_stats --map 2 --team-size 10 --games N [--red ...] [--blue ...]`。

### 16.1 实测数据（Flagship 10v10，无回合上限，确定性 argmax）

| 对局 | 局数 | 分出胜负 | 胜方 | 胜局回合数 min / 中位 / p90 / max |
| --- | --- | --- | --- | --- |
| 启发式红 vs 启发式蓝 | 30 | 12（18 局打满 4 万决策步仍未分胜负） | 红 11 : 蓝 1 | min 1568 / 中位 13282 / max 13317 |
| **v7_red vs 启发式蓝** | 60 | 53（7 局未完） | **红 24 : 蓝 29** | min 93 / 中位 **727** / p90 2017 / max 6328 |
| 启发式红 vs **v11_blue** | 40 | 39（1 局未完） | **红 33 : 蓝 5** | min 87 / 中位 **792** / p90 1602 / max 1787 |
| v7_red vs v11_blue | 30 | 30 | 红 24 : 蓝 6 | min 65 / 中位 144 / p90 519 / max 1436 |

「在第 N 回合前已分出胜负」占全部胜局的比例：

| 对局 | 200 | 230 | 300 | 400 | 500 | 750 | 1000 | 1500 |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| v7_red vs 启发式 | 4% | 4% | 8% | 11% | 28% | **53%** | 62% | 81% |
| 启发式 vs v11_blue | 13% | 13% | 16% | 21% | 32% | **47%** | 68% | 87% |

### 16.2 结论

1. **80 / 200 / 230 回合对 10v10 都太小**：按上表，200 回合只能让 4~13% 的对局自然结束，其余全靠僵局判负；
   RL 在 10v10 的胜率之所以是 0~3%，是因为对手 10 人几乎不可能在 80~230 回合内被清光。
2. **要让一半对局自然分出胜负，10v10 需要 ~750 回合**（p90 要 2000 回合，九成要 1500 回合）；
   启发式内战更是经常永远打不完（30 局里 18 局在 4 万步后仍未分胜负）。
3. **但放开回合数并不等于 AI 就赢**：长局下 v7_red 对启发式蓝是 **24 : 29**（反而输多），
   v11_blue 对启发式红是 **5 : 33**。也就是说 10v10 是「AI 实力」问题，不只是回合数问题：
   大队伍大图里 AI 的清场/终结能力明显弱于启发式。
4. 建议：
   - 训练/评估若继续用 10v10，上限取 **400~750**（兼顾「有相当比例自然结束」与单局成本：750 回合≈2500 决策步）；
   - 真正的解法是补 10v10 的短板：大队伍专属课程（只训 10v10）、加「击倒/清场」奖励与士气打断、或给大图用更弱的对手课程；
   - 游戏内没有回合上限规则，10v10 实机只会打很久（不会被判负）。

## 17. 按 §16 的建议试了：分档回合上限 + 10v10 专项课程（2026-12-28）

### 17.1 改动

1. **分档回合上限**（`FRlFlow::InitMatch`）：3v3 = **80**、5v5 = **150**、10v10 = **750**（依据 §16 的无限制实测中位数）。
2. **僵局扣分封顶改为「总量定额」**：`Cap = 5.0 / (TurnLimit - Start)`，3v3 仍是 0.1/回合（与旧版逐位一致），10v10 ≈ 0.0107/回合 —— 否则 750 回合会累计 -46 分，完全压过终局 ±1。
3. **清场奖励**（不退火，进 `Safety` 桶）：`+0.08 / 击倒（Kills + IndirectKills）`，清掉 10 人 ≈ +0.8，推动大队伍对局真正打完。

### 17.2 10v10 专项课程实验（30 轮/侧方，仅 Flagship 10v10，`--lr-fixed 1.5e-4`，对手池 = 启发式 + 对方策略）

| 权重 | Docks 3v3 | Archipelago 5v5 | Flagship 10v10（750 回合规则） |
| --- | --- | --- | --- |
| v7_red（在用） | 100% | 49.0% | **10.0%**（41/60 僵局） |
| v13_red（10v10 课程） | 94.0% | — | 1.7%（59/60 僵局） |
| v11_blue（在用） | 100% | 88.7% | 3.3%（26/60 僵局） |
| v13_blue（10v10 课程） | 99.3% | 32.7% | **10.0%**（52/60 僵局） |

- 10v10 专项课程**没有净收益**：红方 10%→1.7%、且 3v3 4个点回退；蓝方 10v10 3.3%→10%，但 5v5 从 88.7% 垂到 32.7%。所以**仍不替换现役权重**（红 v7_red / 蓝 v11_blue）。
- 结合 §16：无回合上限时 v7_red 在 10v10 能与启发式打成 24:29（平均约 700 回合）；加上 750 回合判负后只剩 10%。也就是说 **10v10 的瓶颈仍是「时间/清场效率」**：一局大队伍对局往往 700~2000 回合。

### 17.3 后续可选方向

1. **10v10 单独一套权重**：游戏按（地图, 人数）选权重（例如 `policy_red_10v10.bin`），不影响 3v3/5v5 的现役权重；
2. **10v10 只做强度训练**（对手只用启发式、更多迭代 + 更大步长），或把 Flagship 大队伍当作另一个任务（观察里加“已击杀数/总血量差”强化）；
3. 或干脆接受现状：游戏里 10v10 没有回合上限，AI 会打得很长但不会被判负（对启发式约 45% 胜率）。

## 18. 10v10 专用权重 + 掩体意识 + AOE 大幅奖励（reward v6，2026-12-28）

### 18.1 需求与改动

| 需求 | 落点 |
| --- | --- |
| 演示统一用 10v10 | `MUTINY_RL_SPECTATE` 现在默认 **Flagship 10v10**（`MUTINY_RL_MAP` / `MUTINY_RL_TEAM` 可覆盖），`spectate.bat` 同步；10v10 的 AI 决策步间隔 0.22s → **0.08s**（一局决策步太多，否则看一局要十几分钟） |
| 10v10 单独权重 | `Content/RL/policy_<side>_<N>v<N>.bin` 存在就优先加载（`EnsureRlPolicy`，按本局人数选；缺失自动退回 `policy_<side>.bin`） |
| AI 没有掩体意识 | 候选特征 **40 → 44**（[40] 头顶掩体 [41] 锚暴露度 [42] 同锚连带 [43] AOE 抱团）；摆阵候选额外补 12 个「头顶有掩体」的点；奖励 v6 的暴露惩罚（见下） |
| 开局被锚一发打残 | 摆阵期：`AnchorRisk` 增量 ×2.5 + `AnchorCluster` 增量 ×1.5（都按人数归一并落在 `Safety` 桶）；开打前 5 回合被打中 0.02→**0.05**/点；战斗期每回合按露头比例扣 `1.2 / TurnLimit` |
| AOE 一定要大幅奖励 | 新增 `FPirateStats::AoeExtra`（一发打中第 2 个及以后的敌人）/ `AoeShots`（一发打中 ≥2 人）：**+0.15 / 个、+0.06 / 发（不退火）**；木箱挡弹 `CrateBlocks` **+0.10 / 发**；`RUse(Crate)` 0.012→0.02 |
| 旧权重兼容 | 候选特征只「追加」不改前缀；`MutinyRlPolicy::Load` 允许 `FeatDim < RLNumCandidateFeatures`（只读前 FeatDim 个），Python 侧 `make_policy` 自动零填充旧 ckpt —— 老权重逐位不变 |

掩体几何（`MutinyCandidates::AnchorImpactY / AnchorExposure / AnchorClusterCount / AoeClusterCount`）：
锚从顶端垂直落下，`AnchorImpactY` 找 X 列上第一块「上方留空」的实心地形（= 锚头撞上的位置），
`AnchorExposure` 按 `ExplodeAt` 的同一套伤害公式算归一化受伤比例（0 = 头顶足够厚，锚打不到；1 = 露天正中）。
它同时进「候选特征」和「奖励惩罚」，所以是一种**可学习**的加成，而不是硬规则。

### 18.2 训练与评估（Flagship 10v10，对基线启发式，确定性 argmax，60 局）

| 权重 | 训练路径 | 胜率 | 摆阵暴露度 | 开局 5 回合被打（其中敌方用锚） | AOE extra / 局 | 平均回合 | 僵局 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| v7_red（原 10v10 红） | — | 10.0% | 0.500 | 44.7（44.7） | 7.07 | 640.6 | 38/60 |
| **v16_red_10v10（新）** | v7_red → v14（60 轮，弱惩罚）→ v16（40 轮，强惩罚） | **56.7%** | 0.500 | 45.7（45.7） | 10.65 | 488.0 | 24/60 |
| v11_blue（原 10v10 蓝） | — | 5.8% | 0.667 | 124.4（45.7） | 6.27 | 590.8 | 30/60 |
| **v17_blue_10v10（新）** | v11_blue → v15（40 轮）→ v17（60 轮） | **31.7%** | **0.000** | 48.5（36.5） | 10.15 | 615.4 | 41/60 |

- 暴露度 = 摆阵结束时 `Σ AnchorExposure / 人数`（0 = 全员在掩体里，1 = 全员露天）。
- **导出**：`Content/RL/policy_red_10v10.bin`（v16_red）、`Content/RL/policy_blue_10v10.bin`（v17_blue）；3v3/5v5 仍用 `policy_red.bin` / `policy_blue.bin`（现役 v7_red / v11_blue 未动）。
- 3v3/5v5 未受影响：`Mutiny.Sim.RlPolicyParity`（8/8 胜）/ `RlPolicyParityBlue`（7/8 胜）与 20 项 `Mutiny.Sim` 自动化测试全绿。
- 蓝方学满了掩体（暴露度 0.667→0.000、开局 5 回合被打 124→48、全场被打 605→153），红方保留了一半露天（0.5）：**同样权重下红方「留一半露天」打赢 56.7%、「全员掩体」的蓝方只有 31.7%** —— 掩体不是免费午餐，站进洞里就少一半射击弧线。

### 18.3 「惩罚更有用还是奖励更有用」—— 消融实验

同一 v7_red 起点、同样 40 轮 / `--lr-fixed 1.2e-4` / Flagship 10v10 / 红方，只切 `--reward-flags`（bit0 = AOE+木箱奖励，bit1 = 掩体暴露惩罚），评估 40 局：

| 臂 | reward-flags | 胜率 | 摆阵暴露度 | AOE extra / 局 | 平均回合 | 僵局 |
| --- | --- | --- | --- | --- | --- | --- |
| 只奖励（AOE / 木箱） | 1 | 35.0% | 0.600 | **16.73** | 615.3 | 25/40 |
| 只惩罚（掩体暴露） | 2 | **0.0%** | 0.500 | **0.88** | 750.0 | **40/40** |
| 两者都开 | 3 | 43.3%（v14，30 局）/ 56.7%（v16） | 0.500 | 10.65~22.4 | 488 | 16/60 |

- **只惩罚会退化成「什么都不做」**：0% 胜率、40 局全部打满 750 回合僵局、AOE 多杀掉到 0.88/局（起点 7.07），连「开局被锚打」都只有 34.1 —— AI 学会的是「躲」，不是「打」。惩罚只告诉 AI「别做这个」，不告诉它「该做什么」。
- **只奖励能把新行为拉出来**：AOE 多杀 7.07 → 16.73/局（2.4×），胜率 13.3% → 35.0%。奖励负责「开疆」，对抗「整局都在摆烂」的退化。
- **两者配合最好**：56.7%。规律是——**惩罚用于「压住已有的坏动作」**（误伤 0.004→0.02、抱团、露头、僵局），**奖励用于「召唤它自己不会想到的好动作」**（AOE 多杀、用木箱、放木箱）。且惩罚必须小：v12 那种「每回合翻倍」的僵局惩罚把 3v3/5v5/10v10 全训崩（§15），本节的暴露惩罚也只在权重提到 2.5 后才真的改变摆阵。

### 18.4 遗留问题

1. 红方仍是 50% 露天 —— 不是学不会（贪心全掩体能放到 0.000），是权衡后选择「一半露天」。若想强制更保守，把 `Safety` 里 `RiskGrowth` 系数从 2.5 再往上调（代价是胜率）。
2. **木箱仍然基本不用**（挡弹 0.00~0.03 发/局）：`RUse(Crate)` 与 `+0.10/挡弹` 都在，但抛射武器大多从箱子上面飞过去，箱子只在少数低平弹道上有用。要让木箱真正有用，得给它一个「挡住敌方直线弹道/炮击」的明确场景（例如船炮）。
3. 10v10 蓝方 31.7% 仍偏低（红方 56.7%）：蓝方先摆阵后行动、且 `GeneratePlacement` 的掩体候选数量左右对称，但先手优势在 10v10 里很明显。

## 19. P0–P5：时间特征 / 红蓝互打 / 掩体惩罚分档 / 5v5 复检 / 木箱掩体 / 观战速度（2026-12-28）

### 19.1 改动一览

| 项 | 改动 | 落点 |
| --- | --- | --- |
| **P0 时间特征** | 观察 **5760 → 5764**，末尾追加 `Turn/TurnLimit`、`剩余回合比例`、`存活人数差`、`血量差`（`FRlFlow::TurnLimitFor` 统一口径）；`MutinyRlPolicy::Load` 允许 `ObsDim <= 5764`，Python `make_policy` 对老 ckpt 零填充 `state_enc.0.weight` | `MutinyRlObs.h/.cpp`、`MutinyRlPolicy.cpp`、`net.py`、`train.py` |
| **P1 红蓝互打** | `--opponent-pool` 里放对方 10v10 权重；`elo.py` 算 Elo | `train.py`、`runs/ppo_v20/v21/v22` |
| **P2 掩体惩罚分档** | 摆阵暴露惩罚：3v3/5v5 仍 2.5 / 1.5，**10v10 降到 1.2 / 0.8**；战斗期每回合 1.2× 露头比例 / `TurnLimit` 不变 | `mutiny_bridge.cpp` |
| **P3 5v5 复检** | 重训两版 5v5 红，均不如现役 → 不替换；**并发现「补的掩体摆阵候选」会让小队伍的现役权重行为漂移**，因此该批候选**只在 10v10 追加**（`Sim.TeamSize >= 8`） | `MutinyCandidates.cpp` |
| **P4 木箱挡爆炸** | 规则补充：爆炸点与海盗之间隔着未毁木箱 → **爆炸伤害减半**（`IsShieldedByCrate` / `FindShieldingCrateOwner`，预览估计同步）；新增 `FPirateStats::CrateShielded` 统计 + 奖励 **+0.08/人次** | `MutinySim.h/.cpp`、`MutinyCandidates.cpp`、`MutinyGameMode.cpp`、`mutiny_bridge.cpp` |
| **P5 观战速度** | 观战按 **G** 切 3 档：正常 / 快（×0.35）/ 极速（×0.08），HUD 显示当前档位 | `MutinyGameMode.h/.cpp`、`SMutinyViewport.cpp` |

`mu_team_stats` 扩到 12 项（新增 `crate_uses`、`crate_shielded`），`cover_report.py` 同步显示。

### 19.2 结果

**10v10（Flagship，对基线启发式，确定性 argmax，60 局）**

| 权重 | 训练 | 胜率 | AOE extra/局 | 木箱（放 / 挡弹 / 挡爆） | 摆阵暴露度 |
| --- | --- | --- | --- | --- | --- |
| v16_red（现役红） | 上节 | 56.7% *(Elo 局 60.0%)* | 10.65 | 4.6 / 0.00 / 0.05 | 0.500 |
| v21_red | v16 + 对手池{启发式, v20蓝} | 36.7% | 15.55 | 6.95 / 0.13 / 0.20 | 0.500 |
| v22_red | v16 + 对手池{启发式×2, v20蓝} | 38.3% | 20.88 | 14.95 / 0.05 / 0.67 | 0.500 |
| v17_blue（原蓝） | 上节 | 31.7% *(Elo 局 38.3%)* | 10.15 | 4.6 / 0.03 / — | 0.000 |
| **v20_blue（现役蓝）** | v17 + 对手池{启发式, v16红}，60 轮 | **43.3%** *(Elo 局 40.0%)* | **20.73** | 10.80 / 0.22 / 0.12 | 0.000 |

**红蓝直接对撞（各 60 局）与 Elo**

| 对局 | 结果 | 僵局 | 平均回合 |
| --- | --- | --- | --- |
| v16_red vs v17_blue | 18 : 5 | 37 | 650 |
| v16_red vs v20_blue | **5 : 24** | 31 | 631 |
| v21_red vs v17_blue | 21 : 6 | 33 | 619 |
| v21_red vs v20_blue | 2 : 2 | 56 | 742 |
| v22_red vs v20_blue | 3 : 23 | 34 | 631 |

Elo（red/blue 二分池、重新居中到 1500）：**v20 1562.3 > v21 1539.1 > v16 1474.6 > v17 1424.0**。

- **蓝方大涨**：31.7% → 43.3%（Elo +138），并且能压着 v16 红打（24:5）。AOE 多杀从 10.2 → 20.7/局，木箱从 4.6 → 10.8 个/局。
- **红方训练反而退化**：只要把 v20 蓝放进对手池，红方对启发式就从 56.7% 掉到 36.7~38.3%，同时也没能压住 v20（2:2、3:23，且 56/60 打成僵局）。→ **红方仍用 v16**。
- 结论：10v10 是明显的「矛与盾」循环——每一轮对手池训练都能让被训练方适应对手，但会牺牲对基线/对另一方的泛化；目前的最强组合是 **v16 红 + v20 蓝**（蓝方占优）。

**5v5 / 3v3 复检（100 局，均为当前 build）**

| 权重 | 3v3 | 5v5（掩体候选只在 10v10 追加，即最终配置） | 5v5（掩体候选对所有人数开放，已废弃） |
| --- | --- | --- | --- |
| v7_red | 100% | **69.0%** | 84.0% |
| v11_blue | 100% | **89.0%** | 72.0% |
| v18_red_5v5（5v5 专项，旧配置） | — | 76.0% | — |
| v19_red_5v5（5v5 专项，最终配置） | 40.8% | 58.0% | — |

- 「5v5 红方只有 49%」这条旧记录在当前 build 下已不成立（69%），重训两版（76% / 58%）都没能超过现役 → **5v5 红仍用 v7_red**，但确认了：**向小队伍追加的掩体摆阵候选会改写现役权重的行为（蓝 89%→72%、红 69%→84%）**，所以最终只在 10v10 追加，蓝方的 88.7% 完整保留。

**P4 木箱**：加了「隔箱减伤 50%」的规则后，10v10 的放箱数从 4.6 → 10.8（v20）→ 15.0（v22），挡爆人次 0.05 → 0.67，**仍然很少**：抛射武器从箱子上方飞过、爆炸又大多落在人脚下，`Along` 必须落在「爆炸点—海盗」连线上才触发。木箱要真正成为掩体，需要改物理（箱子能架在半空 / 更大 / 挡直线弹道与船炮），单靠奖励解决不了。

**P5**：`G` 键三档（正常 0.08s / 快 0.028s / 极速 0.0064s），HUD 副标题显示「速度 快/极速 [G]」。443 回合的一局从 ~997 秒压到极速档约 1~2 分钟。

### 19.3 校验

- `Automation RunTests Mutiny.Sim`：**20/20 绿**（含 `RlPolicyParity` / `RlPolicyParityBlue`，旧的 5760 观察 / 40 维特征权重零填充后仍然加载成功）。
- `verify_parity.py`：红方 320 行轨迹**逐行一致**；蓝方 320 行中 14 对翻转（同角度、初速略不同的两个候选 logit 在 1 ulp 内持平，跨构建 argmax 翻转，非模型错误）。
- `tests/test_env.py`：全绿（obs 5764 / feat 44 断言对齐）。
- UE 模块重建通过；实机 `MUTINY_RL_SPECTATE` 起 10v10：红 = v16（obs 5760）、蓝 = v20（obs 5764）都正确加载。

### 19.4 下一步

1. 红方仍然是弱侧（对 v20 只有 5:24）：继续「对方权重进对手池」会继续牺牲对基线的泛化，建议下一轮**红方用「自己 vs 自己 + 启发式」的混合池**（`v16,heuristic`），或者用 `league.py` 做多轮自对弈再挑 Elo 最高的。
2. 10v10 僵局仍多（v20 34/60）：P0 的时间特征刚进来（v20 才训练 60 轮），再训一轮看僵局率是否下降。
3. 木箱要么改物理（半空可架 / 更大），要么把奖励换成「挡直线弹道 / 船炮」的场景；当前形态下它只是心理安慰。

## 20. 10v10 后期「只跳不打」的根因与修复（2026-12-28）

用户反馈：10v10 要打很多回合，是因为后期 AI 只是跳一下、不愿攻击。**实测确认属实，但根因有三个，层层叠加**：

### 20.1 根因定位（都是量出来的）

| 层 | 现象（实测） | 根因 |
| --- | --- | --- |
| ① 瞄准网格太粗 | v16 在 seed 900001 第 251 回合：敌人 385px，**82 个武器候选里「预计伤害 > 0」的是 0 个**，AI 只能选「结束动作」 | `AddAimTrajectories` 是 3 档仰角 × 2 档速度的粗网格 + 6 发覆盖扇面，近距离几乎必然全打偏 |
| ② 选错行动海盗 | 同一回合 9 个红方海盗里 **7 个能打到人（预计伤害 36~62）**，策略偏偏选了唯一打不到的那个（idx=1） | `SelectActor` 候选的 26~36 号特征恒为 0（没有预览估计、没有距离），策略完全没有「谁能打到」的信息 |
| ③ 没有「追上去」的动力 | 只算「>300 回合的己方回合」：**97% 什么都没打**；终局双方隔着 1000+ px（樱桃最大射程只有 ~650px） | 终局 ±1 与僵局扣分在 γ=0.995、每回合 3~4 步、动辄 400+ 回合的折扣下 = 0.995^1400 ≈ 0，只有每步的即时惩罚可见（掩体暴露惩罚还推着它躲）→ 原地跳是局部最优 |

### 20.2 改动

1. **解析弹道解**（`MutinyCandidates::SolveBallisticVelocity`，10v10 生效）：给定初速与重力反推发射角（低伸 / 高抛两解），`u = tanθ` 满足 `A u² + X u + (A − dy) = 0`；对最近 1~2 个敌人 × 2 档速度 × 2 条弧线生成候选，再做一次出手点偏移（`Pos+(0,-10)+dir*30`）修正。**保证「能打到」的候选一定存在**。
2. **`SelectActor` 候选补「打不打得到」特征**（10v10 生效）：对每个候选海盗，用解析解 + `PreviewAction` 估算对最近敌人的最佳伤害，写进 F[30]/F[32]，并补 F[35]/F[36]（到最近敌人 / 队友的距离）。
3. **「追上去」奖励**（reward v6.1）：`Battle` 阶段、自己行动、且最近距离 > 450px 时，按距离缩短量给密集奖励（`0.30 × min(Δ,400)/400`）；对手的回合不计。
4. **长视野折扣**：10v10 训练改用 `--gamma 0.998 --lam 0.97`（原 0.995 / 0.95）。
5. **`MAX_CANDIDATES` 256 → 384**（加了求解候选后单步最多 ~187 个）。

### 20.3 结果（Flagship 10v10，对基线启发式，60 局）

| 权重 | 胜率 | 平均回合 | 僵局 | 备注 |
| --- | --- | --- | --- | --- |
| v16_red（修前） | 56.7% | 640.6 | 24/60 | — |
| **v24_red（新，现役红）** | **68.3%** | **425.0** | **16/60** | 晚期「只跳不打」64% |
| v20_blue（修前） | 43.3% | 596.7 | 34/60 | — |
| **v26_blue（新，现役蓝）** | **53.3%** | **514.1** | **28/60** | 晚期「只跳不打」97% |

- 红蓝直接对撞（40 局）：**蓝 24 : 红 3**，僵局 13/40，**平均 462.6 回合**（上一版 v16 vs v20 是 631 回合 / 31/60 僵局）。
- 红方 10 个种子里只剩 1 个僵局（seed 900002：8 红 vs 2 蓝、最近 539px，两个蓝方躲在洞里打不到）。
- **3v3 / 5v5 必须把新候选「关掉」**：实测解析解 + SelectActor 特征对旧权重是破坏性的（v11_blue 5v5 **89% → 56% 甚至 10%**，v7_red 5v5 69% → 87%），所以三者（掩体摆阵候选 / 弹道解析解 / SelectActor 特征）**全部只在 `TeamSize >= 8` 生效**。关掉后 3v3 100%/100%、5v5 65.8%/86.7%，与训练时分布一致。

### 20.4 还剩什么

1. 「躲进洞里」的残局（红方 16 个僵局里的大头）：不是不会打，是**打不到** —— 抛射物进不去，锚也被洞顶挡住。要彻底解决得给「挖洞」一个明确收益（例如每次对洞顶造成的地形破坏给分），或者允许木箱/炸药对地形做穿透。
2. 蓝方晚期「只跳不打」仍 97%，但它的胜率反而更高（53.3%，靠前中期 10 个锚 + 22 次 AOE/局结束战斗）。
3. 蓝方 v26 又是压着红方打（24:3）：红方想翻盘还得再来一轮「对手池」训练（注意 P1 的经验：对手池会牺牲对基线的泛化）。

## 21. 按 §20.4 的建议再训练一轮（2026-12-28 晚）

### 21.1 改动

1. **挖掩体奖励（reward v6.2）**：`MutinySim::RoofGap(Pos)` 返回「正上方第一块实心地形离多远」（露天 = 600）；`ExplodeAt` 在炸之前记录爆炸半径 260px 内敌方海盗的 `RoofGap`，炸完再量一次，差值（按 100px 归一）累加到 `FPirateStats::RoofDug`，奖励 **+0.10 / 100px**（不退火，`mu_team_stats[13]` 可查）。目的：残局里对手躲在洞里时，给它「把洞顶炸开」的密集梯度。
2. 继续上一节的设置（弹道解析解 + SelectActor 命中特征 + 追人奖励 + `γ 0.998 / λ 0.97`），10v10 再各训 60 轮，并给红方加一轮「对手池 = 启发式 + 蓝 v28」。

### 21.2 结果（Flagship 10v10，对基线启发式，60 局）

| 权重 | 训练 | 胜率 | 平均回合 | 僵局 | 晚期只跳不打 |
| --- | --- | --- | --- | --- | --- |
| v24_red | §20 | 68.3% | 425.0 | 16/60 | 64% |
| **v27_red** | v24 + 60 轮（reward v6.2） | **83.3%** | **347.1** | **10/60** | 41% |
| v26_blue | §20 | 53.3% | 514.1 | 28/60 | 97% |
| **v28_blue** | v26 + 60 轮（reward v6.2） | **78.3%** | **347.2** | **13/60** | 96% |
| **v29_red（现役红）** | v27 + 60 轮，对手池 = 启发式 + v28 蓝 | 81.7% | 350.6 | 11/60 | **29%** |

**红蓝直接对撞（各 40 局）**

| 对局 | 结果 | 僵局 | 平均回合 |
| --- | --- | --- | --- |
| v24_red vs v26_blue | 蓝 24 : 红 3 | 13/40 | 462.6 |
| v27_red vs v28_blue | 蓝 22 : 红 2 | 16/40 | 507.2 |
| **v29_red vs v28_blue（现役组合）** | 蓝 33 : 红 6 | **1/40** | **209.2** |

- **回合数目标达成**：对启发式 640.6（修前）→ 347（现在）；红蓝对撞 631 → **209 回合**，僵局 31/60 → **1/40**。
- **对手池这次没有再牺牲泛化**：v29 对启发式 81.7%（v27 83.3%，噪声内），但对蓝方从 2:22 变成 6:33 —— 至少「不再互相磨到僵局」，基本每局 200 回合就分出胜负。
- **挖掩体奖励实际没有触发**（0.0 百px/局）：现在的权重已经把游戏打到 350 回合内，自己就把洞里的对手清掉了，很少出现「打不到只能炸洞」的残局。奖励留在代码里，等以后再出现洞穴残局时会生效。
- 蓝方晚期「只跳不打」仍是 96% —— 因为它靠前中期 10 个锚 + 19 次 AOE/局 就把对手打崩，后期没有活可干；这不是问题。

### 21.3 校验

- `Automation RunTests Mutiny.Sim`：**20/20 绿**；`tests/test_env.py` 全绿。
- UE 模块重建通过；10v10 观战用 `policy_red_10v10.bin`(v29) / `policy_blue_10v10.bin`(v28) 实机跑起来（日志确认两个权重都 `obs=5764 feat=44` 加载成功）。
- 3v3 / 5v5 的候选层没动（新候选与解析解仍然只在 `TeamSize >= 8` 生效），权重也没换。

### 21.4 还能做什么

1. 红方仍然打不过蓝方（6:33）：要么继续对手池（每一轮都能涨一点对蓝方的胜率，但很慢），要么给蓝方也加一轮对手池做对称联赛。
2. 3v3/5v5 的权重是「老分布」训练出来的，如果想让它们也吃到解析解 / SelectActor 特征的红利，需要用小队伍重新训练（当前 3v3 100%/100%、5v5 66%/87%）。

## 22. 残局 1v1「烂战」：只有樱桃可用，要真的用它打（2026-12-29）

用户反馈：后期打烂战，只剩第一个武器（樱桃炸弹）可用 —— 得让 AI 用它打起来。

### 22.1 根因（实测 seed 950002，红 v29 vs 蓝 v28）

第 401 回合：红 1 人 (3948, 2180) vs 蓝 1 人 (1635, 2180) —— **相隔 2313 px**，而樱桃最大射程只有 **~650 px**（`v²/g = 920²/1300`）。

| 现象 | 数据 |
| --- | --- |
| 红方每回合都在抛飞，但**往反方向跳** | 当前 2313 px → 落点 2501 px（候选里最近的只 1850 px） |
| 蓝方直接点「结束回合」 | 38 个候选里选 `is_end` |
| 红方每回合都开火，但**预计伤害恒为 0** | 樱桃/炸药/巨石全部 0 |
| 于是双方原地磨到 750 回合判负 | 499 个 >250 回合的回合里 264 个没开火 |

根因和 §20 的 SelectActor 一样：**`SelfThrow` 候选没有「落点离敌人多远」的特征**（`F[35]/F[36]` 只填了摆阵 / 道具 / 炮位 / 10v10 的 SelectActor），策略看不出哪个落点更近 → 学不到「跳过去」。

### 22.2 改动

1. **`SelfThrow` 候选补 `F[35]/F[36]`**（落点到最近敌人 / 最近队友的距离，仍只在 `TeamSize >= 8` 生效，保护 3v3/5v5 老权重）。
2. **追人奖励加反向惩罚**（reward v6.3）：`MinEnemyDist > 450 px` 时，靠近 `+0.30 × Δ/400`（原有），**拉开距离 `-0.10 × Δ/400`**（新增）。
3. 沿用上一节全部设置（解析弹道解 / SelectActor 命中特征 / 挖掩体奖励 / γ 0.998、λ 0.97）。

### 22.3 结果（Flagship 10v10，对基线启发式，60 局）

| 权重 | 胜率 | 平均回合 | 僵局 | 备注 |
| --- | --- | --- | --- | --- |
| v27_red（上轮） | 83.3% | 347.1 | 10/60 | — |
| **v30_red** | **96.7%** | **215.3** | **2/60** | 残局不再磨：会跳过去用樱桃打 |
| v28_blue（上轮） | 78.3% | 347.2 | 13/60 | — |
| **v31_blue** | **93.3%** | **122.0** | **2/60** | 平均 122 回合结束 |
| v32_red（联赛轮：对手池 = 启发式 + v31 蓝） | 86.7% | 331.1 | 8/60 | 对蓝方更能打 |

**红蓝直接对撞（各 40 局）**

| 对局 | 结果 | 僵局 | 平均回合 |
| --- | --- | --- | --- |
| v29 vs v28（上一轮现役） | 蓝 33 : 红 6 | 1/40 | 209.2 |
| v30 vs v31 | 蓝 37 : 红 2 | 1/40 | **185.0** |
| **v32 vs v31（现役组合）** | 蓝 24 : 红 11 | 4/40 | 248.7 |

- 从用户最初反馈到现在：**对启发式平均回合 640.6 → 215（红）/ 122（蓝）**，僵局 24/60、34/60 → **各 2/60**；红蓝对撞 631 回合、31/60 僵局 → **248.7 回合、4/40 僵局**。
- **现役选了 v32 红 + v31 蓝**：v30 红更强（96.7% / 215 回合 / 2 僵局），但对撞是 2:37（观战一边倒）；v32 让红蓝对撞变成 11:24（更有看头），代价是对启发式 86.7%、僵局 8/60。想要更强就把 `Content/RL/policy_red_10v10.bin` 换成 `runs/ppo_v30_red_10v10/policy.pt` 的导出。
- 3v3 / 5v5 未受影响（新特征仍只在 `TeamSize >= 8` 生效）：3v3 100%，5v5 蓝 87%。

### 22.4 校验

- `Automation RunTests Mutiny.Sim`：**20/20 绿**；`tests/test_env.py` 全绿；UE 模块重建通过。
- 实机 `MUTINY_RL_SPECTATE` 起 10v10：`policy_red_10v10.bin`(v32)/`policy_blue_10v10.bin`(v31) 都加载成功并已开打。



