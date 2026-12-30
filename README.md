# MutinyUE — 海盗军团抢宝藏（UE 5.9 原型）

受 Nitrome《Mutiny》启发的 2D 横版回合制弹道对战游戏原型。纯 C++ 实现，使用 UE 5.9 + Slate 自绘 2D 画面（无蓝图/uasset 依赖，美术由脚本生成 PNG 并在运行时加载）。

## 已实现内容

- **模式**：单人打 AI、双人合作打 AI（玩家1/玩家2轮流操作红方）、红蓝热座对战（三局两胜）
- **3 张可破坏大地图**：双船对峙（3200×1800，3v3）、群岛栈桥（4480×2520，5v5）、旗舰堡垒（5760×3240，10v10），每张图支持 1~容量 自定义人数；地图上的对战平台是带甲板、桅杆、横桁、了望台和炮窗的巨型海盗船
- **摆阵阶段**：轮流在己方半场自由放置 1 名队长 + 若干船员，绿色/红色合法提示
  - Solo：玩家 → AI；Coop：AI → P1 → AI → P2；PvP：随机先手，后摆阵方在战斗中先行动
- **回合规则**：每回合可先用「抛飞移动」把自己沿抛物线甩出去一次，再使用一件武器；也可直接结束回合
  - **抛物线移动（抛飞）**：选中己方海盗后点「抛飞移动 [F]」（或按 F），按住鼠标拖拽松手，海盗沿抛物线飞出并在落点着陆；落地后本回合仍可再使用一件武器开火（拖得越远力量越大，拖拽时显示完整抛物线预测）
  - **AI 同样用抛物线移动**：AI 每回合会先采样一批抛物线抛飞轨迹，评估落点能取得的攻击效果与接近敌人的收益；若比原地开火明显更好，就先把自己抛飞到落点，再原地规划武器开火，并在行动面板显示「抛飞移动 + 抛飞距离」
  - 抛飞落点由物理决定：撞到桅杆/地形会提前停下，飞进海里会溺水，和武器弹道相同的重力（1250）
- **14 件武器**：樱桃炸弹、炸药、朗姆酒瓶、香蕉、降落伞炸弹、木箱、火药桶、海鸥、船炮、锚、巫毒娃娃、海啸、巨石、八枚金币（水雷已移除）
  - **八枚金币**：逐枚投掷，每枚金币的爆炸半径与伤害都和樱桃炸弹完全相同；**投出后不用等金币落地就能立刻拖拽投下一枚**（可连续速射），最后一枚投出或点「完成投掷」后统一结算并结束回合
  - **海鸥**：先拖拽直线定航线 → 起飞后看准时机左键投弹（最多 3 枚）；鸟屎弹带前向速度沿抛物线落下，中心 30 伤害并强力击飞
  - **锚 / 海啸 / 巨石**体积全面加大：巨型锚头 115 爆炸半径、海啸 320 高度与更宽冲击带、巨石 34 碰撞半径与更大视觉尺寸
- **规则系统**：网格可破坏地形（爆炸挖洞）、失去支撑的地形/船体结构直接消失、重力/反弹/击退（撞击场景不掉血，只有落水才会淹死）、落水溺亡、火焰灼烧、火药桶连锁、宝箱空投（开箱者获得弹药，上限 3）、误伤友军
- **物理堆叠**：木箱、火药桶、船炮等场景物件不会被彼此穿透，可稳定堆叠；海盗可以站在箱子上，也能从侧面推动箱子
- **瞄准辅助**：完整虚线弹道预测、爆炸范围圈、自抛落点预测、船炮弹道、海鸥航线预览、降落伞鼠标气流
- **镜头**：跟随当前操作/弹道，鼠标贴近屏幕边缘自动平移，中键拖动、滚轮缩放、左上角小地图可点击跳转；手动移动视角后会保持该视角不再自动弹回，直到你选择海盗、开始行动或切换回合时才重新自动跟随
- **AI**：摆阵评分 + 弹道采样搜索 + 抛物线抛飞落点采样（规则 AI）；AI 回合会轮流由不同海盗行动（队长先、然后船员#1、#2……循环，死掉的海盗自动跳过），不会出现只有队长行动的情况。单人模式的设置页可按 `R` 把 AI 换成训练好的 **RL 策略**（见下文「强化学习」）。
- **AI 行动播报**：AI 行动时在角色头顶高亮显示所用武器，并在左侧面板持续显示「哪个 AI 海盗（队长/船员编号）+ 使用什么武器 + 执行效果（伤害、击倒、误伤、破坏地形等）」；AI 抛飞移动时同样会显示「抛飞移动 + 抛飞距离，随后开火」
- **全键盘快捷键**：所有菜单/按钮都标注并支持快捷键（1~5、1/2/3 选图、- / = 调人数、Enter 开始/继续、Esc 返回），14 件武器各有一个快捷键并显示在武器格左上角
- **复盘日志（表格式）**：每局自动生成表格记录每一步行动（CSV + Markdown），结算界面会显示保存路径
  - 保存位置：`Saved/ReplayLogs/ReplayLog_<docks|archipelago|flagship>_<时间>.csv`（Excel 可直接打开，带 UTF-8 BOM 中文不乱码）和同名 `.md`（可直接在编辑器里看 Markdown 表格）；结算界面底部会显示该局日志路径
  - 表格列：`序号 | 回合 | 队伍 | 行动者 | 行动 | 参数 | 对敌伤害 | 击倒敌人 | 误伤己方 | 己方阵亡 | 破坏地形 | 效果 | 红方血量 | 蓝方血量`
  - 记录内容：摆阵（谁放了队长/船员、坐标）、每回合的抛飞移动与武器出手（含发射速度/落点/航线参数）、实际造成的敌我伤害/击倒/地形破坏与结算后的双方血量，最后一行是回合结果（胜方、总回合、战斗用时），表头附带时间/模式/地图/人数等元信息
  - 行动开始时抓快照，结算结束（或回合结束）时再算出该行动的真实效果，所以 AI 与玩家共用同一套记录
- **更快的结算节奏**：结算收尾等待 0.26s→0.08s、海啸横扫 660→1150 px/s、海鸥飞行 340→620 px/s、AI 思考/出手间隔与摆阵间隔大幅缩短、AI 不再选需要等 5 秒自爆的香蕉、回合结束延迟 1.35s→0.75s
- **美术**：`Tools/generate_art.py`（Pillow）生成扁平卡通精灵、待机/爆炸/火焰/水花帧动画、3 张背景

## 操作

| 操作 | 说明 |
|---|---|
| 左键点击海盗 | 选中己方海盗，打开武器面板 |
| 抛飞移动 | 选中己方海盗后点「抛飞移动」或按 F，按住鼠标拖拽松手（弹弓式反向拉，拖得越远力量越大），海盗沿抛物线飞出并在落点着陆；每回合一次，落地后仍可再使用一件武器；面板左侧显示「抛飞：可用 [F] / 已用」 |
| 武器面板 | 点击武器图标选择；悬停显示说明；右键取消选择 |
| 左键按住拖拽松手 | 弹弓式瞄准发射（拖得越远力量越大）；可以直接从选中的海盗身上按住拖拽，未选武器时默认使用樱桃炸弹；「抛飞移动」同理 |
| 木箱/火药桶 | 选择后点击地图放置，放完或点「完成放置」结束回合；箱子之间可物理堆叠 |
| 船炮 | 点击海盗周围 240 范围内摆放，再移动鼠标瞄准、左键发射；发射后船炮消失 |
| 八枚金币 | 每次拖拽投出 1 枚金币（每枚伤害与樱桃炸弹相同），可连续拖拽快速投出不用等上一枚爆炸；第 8 枚投出或点「完成投掷」、右键、按空格后统一结算并结束回合 |
| 海鸥 | 先按住拖拽出一条直线定航线，松手后海鸥起飞；飞行中看准时机左键点击投下鸟屎弹（最多 3 枚，抛物线落下，30 伤害并击飞） |
| 巫毒娃娃 | 先点击一名敌人锁定，再拖拽投掷娃娃 |
| 香蕉 | 投出后再次左键点击引爆（5 秒自动爆炸） |
| 结束回合 | 点击「结束回合」或按空格（也支持 Enter）；「完成放置」「完成投掷」同样用空格 |
| 镜头 | 鼠标移到屏幕边缘平移；中键拖动、滚轮缩放；点击小地图跳转；手动调整后视角保持不变（选择海盗/行动/换回合时自动跟随）；右键取消当前瞄准 |
| 武器快捷键 | 樱桃 1、炸药 2、朗姆 3、香蕉 4、降落伞 5、木箱 6、火药桶 7、海鸥 8、船炮 9、锚 0、巫毒 Q、海啸 W、巨石 E、八枚金币 R；未选海盗时会自动选中己方队长/首个海盗 |
| 按钮快捷键 | 主菜单 1~5；对局设置 返回 Esc、选图 1/2/3、人数 - / =、开始 Enter；摆阵 队长 1 / 船员 2 / 返回 Esc；战斗 抛飞移动 F、结束回合/完成 空格/Enter；结算 下一局/再来一场 Enter、返回菜单 Esc |
| Esc | 返回上层/取消瞄准 |

## 构建与运行

引擎：`D:\Softwares\UE_4_27\UE_5.9\UE_5.9`

本工程只有 `Source/`，`Binaries/`、`Intermediate/` 不入库。换机器或首次拉取后，必须先编译一次 Editor 目标，否则双击 `MutinyUE.uproject` 时编辑器会提示 `MutinyUE` 模块缺失/过期，C++ 模块无法加载（看起来就像"用不了 C++"）。编译需要安装 Visual Studio 2022（含 C++ 桌面开发工作负载，MSVC 14.44+）与 Windows SDK 10.0.26100。

编译 Editor 目标：

```bat
call "D:\Softwares\UE_4_27\UE_5.9\UE_5.9\Engine\Build\BatchFiles\Build.bat" MutinyUEEditor Win64 Development ^
  -Project="D:\BaiduNetdiskDownload\MutinyUE\MutinyUE.uproject" -WaitMutex -FromMsBuild
```

用 Visual Studio 编辑/调试 C++ 前先生成工程文件（`MutinyUE.sln`，已加入 .gitignore）：

```bat
set "DOTNET_ROOT=D:\Softwares\UE_4_27\UE_5.9\UE_5.9\Engine\Binaries\ThirdParty\DotNet\10.0\win-x64"
"%DOTNET_ROOT%\dotnet.exe" "D:\Softwares\UE_4_27\UE_5.9\UE_5.9\Engine\Binaries\DotNET\UnrealBuildTool\UnrealBuildTool.dll" ^
  -projectfiles -project="D:\BaiduNetdiskDownload\MutinyUE\MutinyUE.uproject" -game -progress
```

直接以游戏窗口运行（`-ResX/-ResY` 为逻辑分辨率，高 DPI 显示器会自动放大）：

```bat
"D:\Softwares\UE_4_27\UE_5.9\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe" "D:\BaiduNetdiskDownload\MutinyUE\MutinyUE.uproject" ^
  -game -windowed -ResX=720 -ResY=405 -nosplash -NoSound
```

Game 目标也可以编译（`Build.bat MutinyUE Win64 Development -Project=...`），但未 Cook/Pak 时直接运行 `Binaries\Win64\MutinyUE.exe` 会因缺少 ShaderCodeLibrary 退出；原型阶段请使用上面的 `UnrealEditor.exe -game` 方式运行，或后续用 UAT `BuildCookRun` 打包后再运行独立版。

## 自动化测试

```bat
"D:\Softwares\UE_4_27\UE_5.9\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "D:\BaiduNetdiskDownload\MutinyUE\MutinyUE.uproject" ^
  -ExecCmds="Automation RunTests Mutiny.Sim; Quit" -unattended -nop4 -nosplash -nullrhi -log -stdout
```

覆盖：3 张地图摆阵合法性、14 件武器全流程结算与逐件效果验证（伤害/击飞/连锁/放置等）、抛物线抛飞移动（弧线轨迹、落点与预览一致、不结束回合、每回合一次、落地后仍可开火、跨回合刷新）、AI 上场者轮换、锚/爆炸挖洞、无支撑地形消失、箱子/火药桶堆叠、撞击场景不掉血、海鸥航线+手动投弹、八枚金币单枚伤害等于樱桃与连续速射（投出后无需等待即可投下一枚、最后一枚或完成投掷后统一结算并结束回合）、船炮发射后移除、溺水、宝箱、近身投掷不自杀、预览与确定性。

## 代码结构

- `Source/MutinyUE/Sim/MutinySim.h/.cpp`：纯 C++ 确定性 2D 模拟核心（无 UObject，可复制用于 AI 搜索/预览/离线 RL）
- `Source/MutinyUE/Sim/MutinyCandidates.h/.cpp`：RL 候选动作生成 + 44 维特征（含 4 维掩体/暴露）+ 启发式打分（无头训练与游戏内共用）
- `Source/MutinyUE/Sim/MutinyRlFlow.h/.cpp`、`MutinyRlObs.h/.cpp`：RL 回合流程与 5764 维观察构建（训练/游戏共用）
- `Source/MutinyUE/Sim/MutinyRlPolicy.h/.cpp`：导出的策略权重加载与前向推理（游戏内 RL AI 用）
- `Content/RL/policy_red.bin` / `policy_blue.bin`：训练好的策略权重（分别为执红 / 执蓝两份，`Tools/rl/export_policy.py` 导出）
- `Source/MutinyUE/Sim/MutinySimTests.cpp`：Automation 测试
- `Source/MutinyUE/Game/MutinyGameMode.h/.cpp`：流程、模式、回合顺序、镜头、占位 AI / RL AI、地形纹理
- `Source/MutinyUE/Game/SMutinyViewport.h/.cpp`：Slate 自绘世界/HUD/菜单与输入
- `Source/MutinyUE/Game/MutinyPlayerController.h/.cpp`：鼠标控制器
- `Tools/generate_art.py`：占位美术生成脚本（Pillow）
- `Content/Art/Sprites`、`Content/Art/Backgrounds`：运行时加载的 PNG

## 强化学习（RL）

详细方案见 [Tools/rl/RL_PLAN.md](Tools/rl/RL_PLAN.md)（候选打分动作空间、全知观察、奖励、PPO 选型、里程碑、UE 回灌）。

训练：无头 DLL（`Tools/rl/sim_shim`）+ Python PPO；游戏内推理：`MutinyRlPolicy` 读 `Content/RL/policy_*.bin`（3.17M 参数的候选打分网络，纯线性+ReLU）。现有权重（都是对基线启发式评估，确定性 argmax）：

| 权重 | 训练 run | 执哪一方 | 胜率 | 平均回合 |
| --- | --- | --- | --- | --- |
| `Content/RL/policy_red.bin` | `runs/ppo_v7_red`（联赛红 + 对手池 + 三图） | 红方 | 100%（3v3）/ 66%（5v5） | 9.8 |
| `Content/RL/policy_blue.bin` | `runs/ppo_v11_blue`（蓝方专项 + 对手池 + 三图 + reward v5） | 蓝方 | 100%（3v3）/ 87%（5v5） | 10.6 |
| `Content/RL/policy_red_10v10.bin` | `runs/ppo_v32_red_10v10`（10v10 专项 + 弹道解析解 + 追人/挖掩体奖励 + 对手池） | 红方 | 86.7%（Flagship 10v10，60 局） | 331 |
| `Content/RL/policy_blue_10v10.bin` | `runs/ppo_v31_blue_10v10`（10v10 专项 + 弹道解析解 + 追人/挖掩体奖励） | 蓝方 | 93.3%（Flagship 10v10，60 局） | 122 |

10v10 有单独一套权重：`Content/RL/policy_<side>_<N>v<N>.bin`（按本局人数选，例如 `policy_red_10v10.bin`），不存在时退回 `policy_<side>.bin`；所以 10v10 的专项训练不会影响 3v3/5v5。10v10 的候选层额外带「精确弹道解候选」、`SelectActor` 的「能不能打到」特征、`SelfThrow` 的「落点离敌人多远」特征、以及「把敌人头上掩体炸薄」的奖励（这些都只在 10v10 启用——3v3/5v5 的现役权重是在没有它们的分布上训练的）。

**和训练好的 AI 对打 / 观战**：主菜单 → `单人打 AI` → 设置页按 `R`（或点「AI 对手」按钮）循环切换 4 档：规则 AI（AI 执蓝）→ **RL 策略执蓝（你执红）** → **RL 策略执红（你执蓝）** → **观战：RL 红 vs RL 蓝（双方自动对打，你只管看）**。选好后 `Enter` 开始；红方始终先摆阵先行动（与训练一致），选哪侧就加载对应侧的权重。想直接进观战：`set MUTINY_RL_SPECTATE=1` 后启动游戏 —— **默认就是 Flagship 10v10**（`set MUTINY_RL_MAP=0/1/2`、`set MUTINY_RL_TEAM=5` 可改），也可以用 `Tools/rl/spectate.bat` 一键起。

- 换权重：直接替换 `Content/RL/policy_red.bin` / `policy_blue.bin`（或 `policy_<side>_10v10.bin`），或设 `set MUTINY_RL_POLICY=D:\path\policy_xxx.bin`（对当前所选侧生效）；权重缺失时自动退回规则 AI。
- 观战速度：战斗中按 **G** 切三档（正常 / 快 / 极速），HUD 副标题显示当前档位。
- 自测：`set MUTINY_RL_AUTOPLAY=1` 后启动游戏，双方都由 RL 驱动自动打完一局，日志里输出 `RL_AUTOPLAY result:` 并退出。
- 一致性：`Mutiny.Sim.RlPolicyParity` / `Mutiny.Sim.RlPolicyParityBlue`（UE 自动化测试）与 `python verify_parity.py --side red|blue` 用同一 seed 打印同一份决策轨迹，用于核对 C++ 推理与 PyTorch 策略一致。
