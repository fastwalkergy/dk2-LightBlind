# Door Kickers 2 游戏内部机制记录

> 用途：汇总本项目已经查证的游戏内部接口、PDB 符号、AI 行为和判定逻辑，后续开发直接查本文，避免重复逆向。
>
> 维护约定：以后查实新的机制、符号或配置，直接追加到对应章节或新增章节，注明来源和日期；未经验证的推测必须明确标注“未验证”，不要写成结论。

## 环境与工具

- 主程序 / PDB：`DoorKickers2.exe`、`DoorKickers2.pdb`
- 当前 exe 文件版本：`1.0.16.0`（2026-12-31）
- AI 行为配置：`data\ai\ai_all_humans.xml`
- 先天能力配置：`data\entities\human_innate_abilities.xml`
- 角色档案：`%LOCALAPPDATA%\KillHouseGames\DoorKickers2\roster.xml`
- 模组设置：`%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\dk2_lightblind\settings.ini`
- 模组日志：`%LOCALAPPDATA%\KillHouseGames\DoorKickers2\dk2ml\dk2ml.log`
- 当前上传目录：`%LOCALAPPDATA%\KillHouseGames\DoorKickers2\mods_upload\dk2_visible_lasers`
- 翻译仓库：`doorkickers-translation` 仓库，本模组词条在 `mod\translations\zh\01_vlasers.txt`，同步到 `mods_upload\dk2_i18n`

PDB 查询示例：

```powershell
llvm-pdbutil dump -publics '<游戏安装目录>\DoorKickers2.pdb' |
    Select-String -Pattern '关键词'
```

代码中共享的游戏绑定集中在 `src\game\Game.h`；致盲专用绑定在 `src\gameplay\BlindGame.h`；开灯延迟绑定在 `src\lasers\LightDelay.cpp`。所有游戏符号都按 PDB 名称解析并使用 `dk2ml::Optional`，不写死偏移量。

## 已确认的 PDB 接口

| 接口 | 符号 / 绑定 | 说明 |
| --- | --- | --- |
| `Human_Server::CmdStun(int ms)` | `?CmdStun@Human_Server@@QEAAXH@Z` | 原版闪光弹眩晕。`ms <= 150` 会被忽略；把 `m_stunnedUntil` 设为 `max(当前值, 服务器游戏时间 + ms)`，并停止其指令。 |
| `Human_Server::CmdPinned()` | `Human_Server::CmdPinned` | 压制状态（状态指令 7），可能自行触发喊叫；被调用后会压住目标行动，叠加在眩晕上时目标会原地不动。 |
| `Human_Server::CmdQueueSurrender(bool)` | `?CmdQueueSurrender@Human_Server@@QEAAX_N@Z` | 排队进入投降状态。 |
| `Human_Server::Die()` | `?Die@Human_Server@@UEAAXXZ` | 当前被 Hook：在死亡处理前清除被击杀目标的 `m_isSurrendered`（服务端与客户端镜像），避免已投降 HVT 被杀后仍被算作“已逮捕”。 |
| `GameServer::GetEntity<Human_Server>(uint32_t id)` | `??$GetEntity@VHuman_Server@@@GameServer@@QEAAPEAVHuman_Server@@I@Z` | 从全局 `g_pGameServer` 按实体 ID 取服务端实体。 |
| `Brain::AddEvent(const AI::sAwarenessEvent&)` | `?AddEvent@Brain@AI@@QEAAXAEBUsAwarenessEvent@2@@Z` | 向 `Human_Server::m_pBrain` 投递 AI 感知事件。 |
| `Human_Client::GetEyePos(Vector3& eye, Vector3& look)` | `?GetEyePos@Human_Client@@QEBA_NAEAVVector3@@0@Z` | 返回敌人眼睛位置和注视点；即使返回 `false` 也会填充两个点。 |
| `Human_GetInnateAbilityBonus(const char* target, const List& abilities, float rankRatio, float fatigueModifier)` | `?Human_GetInnateAbilityBonus@@YAMPEBDAEBV?$List@UsHumanInnateAbility@@@@MM@Z` | 计算先天能力修正，参数细节见下文。 |

常用字段：`Human_Server::{m_pBrain, m_isSurrendered, m_isArrested, m_innateAbilities, m_rankCompletionRatio}`、`Human_Template::isVIP`、`Human_Client::{m_aimDirection, m_isSurrendered}`、`Entity_Common::{m_id, m_origin, m_forward, m_health}`、`GameCommon::m_gameTime`（毫秒，受慢动作影响，暂停时停止）、`AI::g_behaviors`、`AI::g_numBehaviors`。

PDB 还包含原版逃跑行为符号（当前未接入）：`AI::Activity_Flee`、`AI::Activity_FleeVIP`，以及 `CanActivate`、`Activate`、`Update`、`CleanUp`、`TryToFleeMap` 等方法。是否适合直接调用尚未验证。

## 先天能力、军衔与开灯延迟

角色面板的三个独立概念：

- **军衔**：如“总军士长 10”，对应 `Human_Server::m_rankCompletionRatio`（0~1）。
- **属性等级 / 先天能力**：如“神射枪法 / 突击射法 / 战场技法”，来自 `m_innateAbilities` 和 `human_innate_abilities.xml`。
- **技能**：面板底部徽章，对应 `m_skills`（如 `SKILL_SPEEDY_RIFLES`、`SKILL_PISTOL_TRANSITION`、`SKILL_BACKSTABBING`）。目前没有查到直接控制开灯速度的技能。

`AssaultShooting`（突击射法）定义的 modifier target 是 `minAimTime` 和 `maxAimTime`，范围都是 `+15`（未训练）到 `-15`（满训练）。调用时必须传 **target 名**，不能传能力名 `"AssaultShooting"`：

```cpp
Human_GetInnateAbilityBonus("minAimTime", abilities, rankRatio, 0.0f);
```

- 第一个参数传 `"AssaultShooting"` 时所有角色都会得到 `0.00`，导致所有人的延迟被归一化成中间值。
- 第三参数是 `rankCompletionRatio`，游戏自己的 `Human_ApplyInnateAbilities` 会把军衔进度传进来。
- 第四参数是疲劳修正；游戏在疲劳时大约传 `-0.3`，当前模组固定传 `0.0f`，让开灯延迟不受疲劳影响。
- 必须从 `Human_Server` 读取 `m_innateAbilities` 和 `m_rankCompletionRatio`。只读 `Human_Client::m_innateAbilities` 会缺少军衔加成。
- 延迟公式：`slowMs + (fastMs - slowMs) * clamp((15 - bonus) / 30, 0, 1)`。当前默认 `slowMs = 300`、`fastMs = 80`。
- **开灯延迟缓存**：每名队员的延迟按实体 ID 在任务内只计算一次并缓存；中途修改设置不会刷新当前任务，下一局生效。关灯后重新开灯会保留该队员缓存延迟，但会重新开始计时；任务开始和实体销毁时清理缓存。
- 2026-12-30/31 日志实测：满级 `rank 1.00 AssaultShooting -15.00 -> 80 ms`；新手 `rank 0.00 AssaultShooting 8.40 -> 252 ms`。

## AI 行为与感知事件

`data\ai\ai_all_humans.xml` 中的关键行为：

| 行为 | 逃跑相关配置 |
| --- | --- |
| `Normal Guy` / `Normal Combat` | **没有** `FLEE` 行为绑定；遇敌进入 `ENGAGE_ENEMY` / `INVESTIGATE` 等战斗行为，被致盲后不会自然四散逃跑。 |
| `HVT` / `HVT Combat` | `HVT Combat` 的 `IDLE_TICK`、`SEE_ENEMY`、`SELF_TOOK_DAMAGE`、`HEAR_THREAT` 等会切到 `FLEE_VIP`。 |
| `Civilian` / `Civilian Combat` | `Civilian Combat` 的 `IDLE_TICK`、`HEAR_COMBAT`、`SEE_ENEMY`、`SEE_DEAD_BODY`、`SELF_TOOK_DAMAGE`、`HEAR_SNIPER_SHOT` 等会切到 `FLEE`。 |
| `Hostage` | `IDLE_TICK` 进入 `IDLE_HOSTAGE`（举手、不移动、不战斗）。 |
| `Fake Hostage` | 继承 `Normal Combat`，`IDLE_TICK` 进入 `IDLE_HOSTAGE`。 |
| `BeingControlled` | `IDLE_TICK` -> `AICMD_HOLD`，`CMD_FOLLOW` -> `AICMD_FOLLOW` 等。 |

`AI::sAwarenessEvent`（64 字节）在当前项目中的布局：

```cpp
struct AwarenessEvent {
    int type;
    int subType;
    uint32_t emitterId;
    uint32_t reserved;
    void* emitter;
    void* item;
    Vector3 location;
    float radius;
    Vector3 v2;
    float tail;
};
```

背身惊动使用的是原版大声枪响同类事件：`type = 10`（`HEAR_COMBAT`）、`subType = 7`（`ST_EQUIPMENT`），`emitterId` 为开灯士兵实体 ID，`location` 为灯光位置。`Normal Guy` 收到后会 `becomeAlerted` 并进入调查。

## 投降与原地待逮捕

仅设置 `m_isSurrendered` 不足以让普通敌人停止战斗活动（`Activity_Engage` 甚至会清掉它），持续 `CmdStun` 又会冻结成错误姿态。当前方案：

1. 找到 `AI::g_behaviors` 数组中名称为 `"Hostage"` 的行为定义（通过 `sBehaviorDefinition::name` 的 `HashedString` 读取字符串）。
2. 调用 `BrainNPC::StopActiveActivity(brain, true)` 停止当前活动。
3. 把 `BrainNPC` 的 `m_defaultBehavior`、`m_combatBehavior`、`m_currentBehavior` 都指向 `Hostage` 定义。
4. 调用 `CmdQueueSurrender(true)`，同时设置服务端 `m_isSurrendered = true` 并镜像到客户端。
5. 不直接写 `m_isArrested`；原版逮捕要求目标已投降且 `!m_isArrested`（并检查 `m_isControlable` 等原版条件）。

HVT（`Human_Template::isVIP`）被灯光致盲后总是走这套流程；普通敌人每次新暴露默认 8% 概率投降，若本次成功触发“Drop your weapon!”喊话则按 3 倍（默认 24%）判定。

## 当前致盲判定与行为

`Lights_Show` 每帧用 `Blind_AddLight` 缓存当前亮着的灯，`OnFrame` 调用 `Blind_FlushFrame` 每帧统一处理一次；`EachHuman` 和 `GetEyePos` 每个目标每帧只执行一次，同一个目标的多盏灯合并为一次眩晕/压制/投降判定。

- 只处理 `HUMAN_BADGUY` / `HUMAN_GOODGUY`，排除死亡、自身、已投降目标；队友默认不致盲。
- 视线用 `GameCommon::HasLineOfSight(origin, dir, fovDeg=120, enemy, COL_VISION_BLOCK, false)` 检查。2027-01-02 实机日志发现仅传 `COL_VISION_BLOCK(8)` 时，关闭的 `door_wood_01`（`PhysicalParams blocksVision="true"`）仍会被判定为有视线：敌人在门后 2.7~4.2m 被余光命中并触发闪灯/喊话。现在统一走 `GameCommon_HasClearSight`：除原 `COL_VISION_BLOCK` 检查外，再以 PDB 枚举 `COL_MOVEMENT_BLOCK(4)` 调一次 `HasLineOfSight`，两次都通过才算无遮挡；`COL_MOVEMENT_BLOCK` 缺失时退化为原来的单次检查。该修复依据门关闭时阻挡移动的碰撞属性，尚待游戏内实测确认；`window_glass` 的 `blocksMovement/solid/blocksVision` 均为 false，光仍可透过玻璃。
- 朝向用 `Human_Client::m_aimDirection` 的水平分量（退化时用 `Entity_Common::m_forward`），默认视野角 60°。
- 几何判定：
  - 完整灯光光锥半角 `halfWidthDeg = widthDeg * 0.5` 用于身体/余光判定。
  - 直射眼睛使用内锥 `0.6 * halfWidthDeg`；另外光束轴线到眼睛距离 `<= blindEyeRadiusM`（默认 0.30m）也算直射容差。
  - 常亮灯只在直射眼睛时致盲一次；频闪灯在直射之外，若身体在完整光锥内且处于视野中，则按余光处理（默认 50% 时长，每 0.3 秒窗口最多 2 个目标）。
- 距离衰减：2m 内满时长，灯光射程边缘剩默认 40%。
- 拟真算法：`blindAlgorithm` 默认 `kBlindRealistic`（1，拟真），`0` 为 `kBlindClassic`（经典）；旧配置键 `blindRealistic` 仅在新键缺失时用于迁移。经典使用标准公式；拟真白天先按 `Roof_Client::IsPointUnderAnyRoof(eye, true)` 判断目标头顶是否有屋顶：屋顶下乘 `0.6`，露天忽略余光并按多灯照度相加、距离、自动聚光、偏离中心衰减；另包含暗适应首次闪光、近距离首次直眼后像、中心凝视、灯光颜色加成。详见下文“拟真致盲算法（昼夜 + 室内外）”。
- 多灯叠加：同一帧/2ms 内同一目标被多个不同队友的灯照到，每多一盏额外 +50%，最高 3 倍；最多记录 4 个来源。`blindStackPct > 0` 时，多灯夹角夹击加成在标准与拟真模式下都生效（最高 +25%，仍封顶 3 倍）；`blindStackPct = 0` 时关闭夹角加成。拟真模式的白天露天由照度相加取代固定 +50% 叠加。
- 状态施加：
  - 所有命中目标都吃 `CmdStun`。
  - 敌人被余光命中不调用 `CmdPinned`；被直射眼睛时约 50% 概率调用 `CmdPinned`，其余只吃眩晕，眩晕结束后交给原版 AI 恢复行动。队友仍保持原有始终 pinned 逻辑。
  - 被压制的目标在本次曝光内保持压制；频闪刷新不会重新随机切换。
- 之前敌人“全部杵着”的原因是所有命中都无条件调用 `CmdStun + CmdPinned`，而直射判定原本覆盖整个完整光锥，导致几乎所有目标都进入长眩晕 + 压制。

## 拟真致盲算法（昼夜 + 室内外）

- 来源与日期：2027-01-02 从当前 `DoorKickers2.pdb` 查得公开静态符号 `?IsPointUnderAnyRoof@Roof_Client@@SA_NAEBVVector3@@_N@Z`，即 `bool Roof_Client::IsPointUnderAnyRoof(const Vector3& origin, bool ignorePower)`；同时确认地图 XML 使用 `<Entity template="Roof">` 的 `<PolyShape>` 描述屋顶轮廓。`src\gameplay\BlindGame.h` 以 `dk2ml::Optional` 按 PDB 名称绑定，不写偏移。
- 地图覆盖（2027-01-02 读取游戏 `data_store.zip` XML 统计）：原版地图 118 张中 115 张有 `Roof` 实体；随机地图 zip 的 66 个 XML 模板中 22 个有 `Roof` 实体（随机生成时是否另有屋顶未验证）。
- 判定与公式（`src\gameplay\Blind.cpp`）：
  - 仅当设置 `blindAlgorithm == kBlindRealistic`、`GameCommon::m_isNightTime` 可读且屋顶绑定可用时启用（`realisticEnabled`）；屋顶绑定或夜/昼标志不可用时全部按经典公式 fail-open。`realisticDay = realisticEnabled && !m_isNightTime`。
  - 在 `Blind_FlushFrame` 的 `OnFrame` 阶段读取真实 `m_isNightTime`，不受 `Lasers.cpp` 临时伪造夜视标志影响。
  - 取敌人眼睛点 `eye` 调 `IsPointUnderAnyRoof(&eye, true)`；`ignorePower = true`（PDB 局部变量名，语义按“忽略电源状态、只按屋顶几何判断”使用，**未验证**）。
  - 物理依据（2027-01-02 社区网友校正）：69000–100000 cd 的枪灯在白天室外约 1.66–2.0 m 处中心照度才降到 25000 lux（\(E=I/d^2\)）；25000 lux 仅是中心热点数值，周围和偏离中心处迅速衰减，人眼目标又很小，因此白天室外只有贴近且中心命中才有效。
  - 通用参数：设 `faceCos = cos(clamp(blindFaceConeDeg, 1, 180) * π / 180)`，水平朝向余弦为 `faceCosine`：
    - 凝视系数 `gazeFactor = 0.9 + 0.15 * clamp((faceCosine - faceCos) / (1 - faceCos), 0, 1)`（正对中心 1.05，视野边缘 0.90）。
    - 颜色系数按灯光实际 RGB（预设取 `kColorPresets` 的 G/B，Custom 取 `style.green/blue`）计算：`colorFactor = (0.85 + 0.09 * G/255 + 0.14 * B/255) / 1.08`；默认白光约 1.0，红约 0.79，绿约 0.87，蓝预设约 0.94，暖白约 0.91。在 `Blind_AddLight` 每帧每盏灯算一次。
    - 偏离中心项 `center = 1 / (1 + lateral² / r²)`，`lateral` 为眼睛到光束轴线的垂直距离，`r = max(blindEyeRadiusM, 0.05)`（默认 0.3m）；直接使用 `lateral²` 避免额外开方。
    - 自动聚光：`Blind_AddLight` 接收 `focused` 标志；聚光时白天室外照度贡献乘 `kFocusCandelaMul = 1.4`（等效把中心有效参考距离由 1.8m 提到约 2.13m），不改变夜间/室内基础倍率。
    - 暗适应加成：`darkMul = 1.15` 当 `realisticEnabled && newExposure && (!realisticDay || underRoof) && (timeRewind || now - exposed.lastLitMs >= 4000ms)`；否则 1.0。即夜晚/室内目标至少约 4 秒未被灯照过时，首次曝光时长 +15%，白天室外无加成。
    - 近距离后像：拟真模式下 `newExposure && !glance && distance <= 2.0m` 且乘完基础/拟真倍率后 `> 150ms` 时，额外加 `250ms`；每名目标只在首次强曝光加一次，队友护目镜减半在后。
  - 夜晚（`realisticEnabled && !realisticDay`）：`appliedMs = int(baseMs * colorFactor * gazeFactor * darkMul)`；不再是完全不变，白灯正对中心首次约 ×1.05×1.15，再叠后像/比例叠加。
  - 白天屋顶下：`appliedMs = int(baseMs * 0.6 * colorFactor * gazeFactor * darkMul)`；不做偏离中心额外衰减，也不清零余光。
  - 白天露天：跳过所有 `glance` 命中（余光清零）。先对通过 LOS 的全部直眼命中计算归一化照度贡献并求和：
    `c_i = (1.8 / d_i)^2 * center_i * colorFactor_i * gazeFactor_i * (focused_i ? 1.4 : 1)`，`S = min(1, Σ c_i)`，`dayMul = 0.5 * S²`；每个命中 `appliedMs = int(baseMs_i * dayMul)`。单灯 2m 中心约 0.5 秒、2.5m 约 0.2 秒，多灯叠加可让原本偏弱/偏心的光重新接近 0.5 倍上限；`blindStackPct` 的固定 +50% 叠加在此分支不使用，避免和照度相加重复计算。
  - `baseMs = (glance ? glanceMs : stunMs) * DistanceFalloff(distance, rangeM)`（浮点）；拟真倍率乘完后若 `<= 150ms` 直接跳过该次命中，不再抬到 `151ms`；队友护目镜的减半/最小 151ms 规则保持在后。
  - 多灯夹角加成（标准与拟真模式通用）：若通过 LOS/衰减过滤后仍有 `>= 2` 个命中且 `blindStackPct > 0`，对每个光源取目标眼睛到灯的水平单位向量 `u_i`，`spread = 1 - |Σu_i| / n`，`t = clamp((spread - 0.05) / 0.35, 0, 1)`，`crossfireMul = 1 + 0.25 * t`（同向 1.0，约 90° 约 1.17，反向 1.25）。标准模式、拟真夜晚/室内：`stackMul = min(3, baseStack * crossfireMul)`；拟真白天露天：`stackMul = crossfireMul`（照度相加已计入多灯）。`blindStackPct = 0` 时 `crossfireMul = 1`。
  - 室内外结果按目标实体 ID 缓存在 `Exposed`，目标移动超过 0.35m 才重新查询；非白天、关闭拟真或绑定缺失时不调用屋顶函数。
  - 性能：不新增 Hook、射线、容器遍历或堆分配；颜色系数每帧每灯一次；照度求和与多灯夹角向量都是对既有命中数组的 O(n) 额外遍历（命中上限 32，夹角向量仅在 `>= 2` 个命中且 `blindStackPct > 0` 时计算）；`TargetHit` 增加 1 个 float；夜晚/屋顶外不额外调用屋顶查询。
- 设置键：`settings.ini` 的 `[lasers]` 下 `blindAlgorithm=1`（默认拟真），`0` 为经典；旧版 `blindRealistic=0/1` 在 `blindAlgorithm` 不存在时自动迁移。Modloader 选项标签 `Blind algorithm`，选项 `Classic` / `Realistic`（中文译文：致盲算法 / 经典 / 拟真）。
- 回退：`Roof_Client::IsPointUnderAnyRoof` 缺失时 `CanCheckRoof()` 为 false，自动退回经典致盲公式；`NightFlag()` 为空也不启用拟真。没有 `Roof` 实体的地图会让查询返回 false，从而按室外处理。
- **未验证**：`ignorePower` 的实际语义、无屋顶数据地图上的体感、`IsPointUnderAnyRoof` 对多层建筑/门廊的判定范围，以及新增的颜色/凝视/聚光/多灯叠加/夹角/暗适应/后像数值手感均需游戏内实测确认；当前只完成离线静态检查与编译验证。

## 附近交火防御触发

- 复用 `Engagement.cpp` 现有的 `Human_Client_Net_ReceiveEvent` hook，只额外记录 `HUMAN_BADGUY` 的 `EV_HUMAN_FIREARM_SHOT`。
- 用固定 8 条数组保存 `shooterId`、开火者指针、开火者位置 `origin`、水平瞄准方向 `aim` 和客户端时间 `time`；同一敌人连发只更新已有槽位，数组满时替换最旧记录；不分配内存、不在事件回调中遍历人类。
- `Engagement_Active` 中检查近期记录：`now - shot.time <= 250ms`，目标在队员 `defendRadiusM`（默认 12m，范围 4~30m）内、位于敌人开火方向 90° 全角范围内（`aim` 未知时不限制），并且 `GameCommon::HasLineOfSight` 从队员眼位到敌人位置无墙阻挡（`fovDeg=360`，仅检查遮挡）时，才更新该队员的 `g_lastEngaged`，之后仍由 `holdS` 决定保持时间。
- LOS 检查按队员用固定数组节流，最多每 50ms 一次；只对最近的候选开火记录做一次 LOS，避免机枪连发时每帧大量射线检测；开火者指针通过 `GameCommon::m_entityPool` 校验存活后才用于 LOS。
- 未开启 `defendOnNearbyFire`、没有近期记录或记录已过期时走常数级快速路径；不遍历全部人类。
- 该触发与 `Auto` / `Steady on` / `Strobe` / `Random strobe` 以及两个夜视视图的行为配置共用；`onlyIfOn` 语义不变。

## 致盲后退避

- 普通敌人（`HUMAN_BADGUY`）每次 `newExposure` 且未被投降/逮捕、不是 HVT 时，按 `blindRetreatPct`（默认 20%）掷一次概率；已经在退避中的目标再次被命中只延长 `untilMs`，不重复切换行为。
- 用固定 32 条数组保存退避目标（实体 ID、原始三个行为槽、`startedMs`、`untilMs`），不使用 `unordered_map` 或堆分配。
- 通过 `Blind_FindBehavior("Civilian Combat")` 在 `AI::g_behaviors` 中按名称查找行为定义；`data\ai\ai_all_humans.xml` 中 `Civilian Combat` 的 `IDLE_TICK`、`SEE_ENEMY`、`HEAR_COMBAT` 等事件绑定到 `FLEE`。首次查找成功后缓存。
- 找到后保存目标 `BrainNPC` 的 `m_defaultBehavior`、`m_combatBehavior`、`m_currentBehavior`，调用 `BrainNPC::StopActiveActivity(brain, true)`，再把三个槽位临时指向 `Civilian Combat`。
- 退避时间内不调用 `CmdPinned`；HVT 和随机投降流程先执行，已投降目标跳过退避，不会覆盖 `Hostage` 行为。
- `Blind_RetreatFrame` 在 `OnFrame` 每帧调用，但 `count == 0` 立即返回；只在 `now >= untilMs` 时调用 `GetEntityHuman` 检查目标，若存活、未投降、未被捕且 `m_currentBehavior` 仍是 `Civilian Combat`，则停止当前活动并恢复保存的三个行为槽；若当前行为已被游戏改成其他行为，只清除记录。
- `untilMs = now + max(boostedMs, 0) + blindRetreatS * 1000`，默认退避持续 2 秒。
- 绑定缺失、行为定义未找到或列表已满时 fail-open：只禁用/跳过该次退避并记录一次错误或 debug 日志，不修改硬编码偏移。
- **未验证**：`Civilian Combat` 对持枪普通敌人是否能稳定进入 `FLEE`、是否出现丢枪、姿态或动画异常，仅从 `ai_all_humans.xml` 和 PDB 行为槽切换推断；需要在游戏内实测确认。

## 频闪过热与过热标志

- `src/lasers/StrobeHeat.cpp` 用固定 32 条数组按 `Human_Client*` 保存热量状态，不分配内存，不新增 PDB 或 Hook；数组满时 fail-open（该队员不限制频闪并写一条 DebugLog）。
- 只有战术灯在实际逻辑频闪（`lightRequested && lightReady && engaging && behaviors.onLight && Guns_HasLight && IsStrobeMode(mode)`）时累积热量；常亮、关灯、只开激光、开灯延迟阶段和暂停（`dt = 0`）不累积。过热时 `Lasers.cpp::UpdatePre` 只把**灯光**模式降为 `kBehaviorSteady`，激光仍保留原模式；状态位 `kLightOverheated = 256` 供 HUD 标志使用。
- 过热限制在任务开始和实体销毁时清理；切换设置关闭时清空全部热量状态；`blind` 以外日志前缀 `strobe heat:`（仅在列表满时 DebugLog）。
- `Lights_UpdateOverheat` 在 `UpdatePost` 中按队员更新独立运行时实体 `dk2ml_vlasers_overheat`（`mod/entities/dk2ml_vlasers.xml`，贴图 `mod/textures/hud/dk2ml_vlasers_overheat.dds`，由 `tools/make_overheat_icon.ps1` 生成）：billboard、`disableDepthTest="true"`、位置为角色 origin 上方约 2.05m、大小约 0.28m；过热开始显示，恢复阈值以下设色为 0 并标记删除；模板创建失败只记录一次错误，不影响灯光和热量限制。

## 人物右键轮盘按钮兼容

- 当前官方 Modloader v2.1.1（2026-12-31 发布）的 `DK2ML_API_VERSION` 为 3，日志显示 `Modloader 2.1.1, api v3`；虽然 `dk2ml/dk2ml.h` 头文件已经是 API 4，但该版本的 `AddWheelButton` 字段不存在，插件调用时会记录 `this loader has no trooper-wheel buttons (plugin API 3, they need 4)`。
- `src/ui/UnitButton.cpp` 现在检测 `DK2ML_API` 的 `structSize`：有 `AddWheelButton`（API 4）时使用原生轮盘按钮；否则回退到原版 `mod/gui/vlasers_unit.xml`，Hook `GameGUI::OpenWaypointMenu`（PDB 名称 `?OpenWaypointMenu@GameGUI@@QEAAXPEBVActionWP_Client@@W4eOpenWaypointsType@1@@Z`），把 `#dk2ml_vlasers_*` GUI 项移入 `#waypoint_menu` 并绑定点击事件。
- 回退路径使用可选绑定：`GameGUI_OpenWaypointMenu`、`ActionWP_Client::m_action`、`sActionWP::ownerId`、`GUI::Item::eItemEventType::EVENT_CLICK`；缺失时会记录 `legacy per-trooper wheel GUI bindings missing` 并退回快捷键控制。
- `mod/gui/vlasers_unit.xml` 已从上游 `57fb1f5^` 恢复用于 API 3 兼容，贴图仍使用 `mod/textures/hud/dk2ml_vlasers_*.dds`，不需要额外 GUI 图标。

## 日志

- 详细事件日志由 `debugLog` 开关控制，默认关闭；必要的绑定缺失、创建失败等错误日志不受该开关影响。
- 常见日志前缀：`blind:`（致盲、适应、投降、背身惊动）、`light delay:`（开灯延迟计算）、`strobe heat:`（频闪过热状态列表满）。

## 模组数值计算与随机规则

### 致盲数值

- 基础眩晕：`stunMs = int(blindS * 1000)`；`stunMs <= 150`（或 `blindS = 0`）时不生效。默认 `blindS = 1.5s`。
- 余光眩晕：`glanceMs = int(stunMs * blindGlancePct / 100)`；默认 `blindGlancePct = 50%`。余光只在频闪时成立，且要求 `glanceMs > 150`、身体点在完整光锥内并处于视野内。
- 距离衰减：`near = blindFalloffNearM`，`far = blindFalloffFarPct / 100`，`d` 为灯到眼睛的距离，`range = light.rangeM`：
  - `d <= near` 或 `range <= near`：`falloff = 1`；
  - 否则 `t = min((d - near) / (range - near), 1)`，`falloff = 1 - t * (1 - far)`。
  - 默认 2m 内 100%，射程边缘 40%。
- 基础时长：`appliedMs = int((glance ? glanceMs : stunMs) * falloff)`；若结果 `<= 150ms` 则抬到 `151ms`。队友护目镜开启时：余光直接无效；直射眼睛 `appliedMs = max(appliedMs / 2, 151)`。
- 余光预算：每 `blindGlanceWindowS`（默认 0.3s）窗口内最多成功施加余光 `blindGlanceMax`（默认 2）次；`blindGlanceMax <= 0` 不限制；窗口按客户端游戏时间重置。
- 多灯叠加：同一目标在 2ms 内被不同开灯士兵的灯照到，最多记录 4 个来源；`stackMul = clamp(1 + (activeLights - 1) * blindStackPct / 100, 1, 3)`；最终 `boostedMs = int(appliedMs * stackMul)`。默认每多一盏 +50%，上限 3 倍。
- 频闪刷新：`exposureGapMs = int(blindSteadyGapS * 1000)`，`minIntervalMs = int(blindMinIntervalS * 1000)`；`appliedRefreshMs = max(boostedMs / 2, minIntervalMs)`。频闪在上次 `lastStunMs` 后未达到 `appliedRefreshMs` 时视为刷新帧，不重复调用 `CmdStun`，只更新暴露时间；刷新期间 LOS 复查间隔 `losRecheckMs = clamp(exposureGapMs / 2, 20, 150)`。
- 曝光判定：`newExposure = now < lastLitMs || now - lastLitMs > exposureGapMs`；常亮灯同一次曝光只致盲一次，频闪按刷新周期重复施加。
- 视野与眼睛：
  - `faceCos = cos(clamp(blindFaceConeDeg, 1, 180) * π / 180)`；敌人朝向水平分量与指向灯光方向的点积 `>= faceCos` 才算正对灯光。默认 `blindFaceConeDeg = 60°`。
  - 灯光样式 `widthDeg` 先 clamp 到 `1..179`，`halfWidthDeg = widthDeg / 2`；身体/余光判定使用完整光锥 `cos(halfWidthDeg)`。
  - 直射内锥使用 `cos(halfWidthDeg * 0.6)`；或者眼睛到光束轴线的垂直距离 `<= clamp(blindEyeRadiusM, 0, 5)`（默认 0.30m）也算直射容差。`kEyeConeScale = 0.6` 为固定值。
  - 灯光方向由 `Lights.cpp` 把瞄准方向下压 `8°`（`kTiltDeg`）并归一化后传入致盲判定。

### 开灯延迟数值

- `slowMs = lround(clamp(lightDelaySlowS, 0, 1) * 1000)`，`fastMs = lround(clamp(lightDelayFastS, 0, 1) * 1000)`；默认 `slowMs = 300`、`fastMs = 80`。
- `rankRatio = clamp(Human_Server::m_rankCompletionRatio, 0, 1)`；
- `bonus = Human_GetInnateAbilityBonus("minAimTime", m_innateAbilities, rankRatio, 0.0f)`；
- `skill01 = clamp((15 - bonus) / 30, 0, 1)`；
- `delayMs = lround(slowMs + (fastMs - slowMs) * skill01)`。
- 每名队员按实体 ID 只计算一次 `delayMs`；`lightDelayBySkill = false` 时直接为 0。`lightAtStart` 开局已亮时不延迟；关灯再开灯保留 `delayMs` 并从 `now + delayMs` 重新计时；任务开始和实体销毁清空缓存。

### 交战与频闪数值

- 普通频闪：`period = uint32(1000 / strobeHz)`；`period < 2ms` 时视为常亮；`phase = (nowMs + entityId * 137) % period`；`phase < period / 2` 时点亮，占空比 50%。`strobeHz` 设置范围 2..15 Hz。
- 随机频闪：先将 `minHz = max(minHz, 1)`、`maxHz = max(maxHz, minHz)`；若 `maxHz > 30` 则 `maxHz = 30` 并把 `minHz` 压到不超过 30。每个周期 `cycle` 用确定性哈希计算：`h = Hash32(id * 2654435761u ^ Hash32(cycle + 1))`，`t = (h & 0xFFFF) / 65535.0`，`hz = minHz + (maxHz - minHz) * t`，`period = max(int(1000 / hz), 2)`；`phase < period / 2` 时点亮，占空比 50%。周期结束递增 `cycle`；暂停或回放跳变超过 5000ms 时重置 `cycle = 0`；完全不使用运行期随机数，重放按实体 ID 和周期号可复现。默认随机范围 `14~18 Hz`，设置范围 `4~30 Hz`。其中 `Hash32(x)` 为 `x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16;`（32 位溢出运算）。
- Auto 模式：每次交战开始时用独立 `mt19937 g_autoRng`（`random_device` 种子）取 `g_autoRng() & 1`：结果为 1 选随机频闪，为 0 选普通频闪；选择按 `Human_Client` 缓存到本次交战结束/脱战，再交战时重新随机；非 Auto 模式或脱战会清除缓存。因此 Auto 是 50/50 权重，不是按敌人数量或状态动态决定，且不同运行不保证复现。
- Smart auto 模式：`BehaviorMode` 在末尾追加值 4（原有 Auto/Steady/Strobe/Random 的 0~3 保存值不变）。每次交战开始按目标快照选择一次并复用 `g_autoModes` 缓存：有可见目标且候选数量 `<=1` 且最近可见目标距离 `>6m` 时选 `Steady on`；候选数量 `>=2`、最近可见目标距离 `<=6m` 或没有可见目标时，沿用 Auto 的 50/50 随机选择 `Strobe`/`Random strobe`。旧 Auto 的纯随机逻辑不变。
- 目标快照：`AimedEnemy` 扫描返回最近可见敌人 ID、最近可见距离和瞄准锥内候选数量；候选数量只按存活/未投降/非 FOW 隐藏/距离/±10° 方向过滤，不逐个候选做 LOS，仅对最近可见目标做 LOS。`Aim`/Smart auto 扫描按 `kAimCheckMs = 100ms` 节流，自动聚光按 `kFocusCheckMs = 200ms` 节流，均按实体 ID 错开；`Aim` 结构同时保存 `candidateCount` 和 `nearestDistanceM`，Smart auto 与自动聚光共用同一份快照，不新增每帧 `EachHuman` 或候选级射线。
- 自动聚光：`lightAutoFocus` 默认开启，`lightFocusDistanceM` 默认 8m（范围 3~20m）。灯亮且最近可见目标距离 `>=` 阈值时使用聚光样式：`focusedWidthDeg = clamp(baseWidthDeg * 0.5, 10, baseWidthDeg)`，`focusedRangeM = clamp(baseRangeM * 1.8, baseRangeM, 25)`；否则或没有可见目标时使用基础宽光。`UpdatePre` 将聚光结果存入状态位 `kLightFocused=128`，`UpdatePost` 只复制一份 `LightStyle` 栈对象并同时传给 `Lights_Show` / `Blind_AddLight`，不加快捷键。
- 交战触发：`engageOnAim` 时搜索前方 25m、±10°、LOS 视角 20°、眼高 1.8m 内最近的可见敌人；先收集锥内候选并按距离从近到远做 LOS，找到最近可见目标即停止；同一敌人保持 `aimSettleS * 1000` 毫秒后触发；开火或瞄准触发后保持 `holdS * 1000` 毫秒；瞄准扫描最多每 100ms 一次，各队员按实体 ID 错开首次检测相位；`aimSettleS = 0` 仍保留 100ms 节流；破拆霰弹门不触发开火事件。附近敌方开火（250ms 窗口、默认 12m 半径、90° 开火方向内且有视线、LOS 每名队员最多每 50ms 一次）同样会设置 `g_lastEngaged` 并按 `holdS` 保持。
- 交付给 `Blind_AddLight` / `Blind_FlushFrame` 的频闪状态与 `Lights` 的物理开关状态分离：频闪只是渲染相位；开关提示音在逻辑状态（关闭 / 常亮 / 频闪）切换时播放一次，频闪内部明暗帧不重复播放；常亮切到频闪也会播放一次。

### 频闪过热与视觉适应数值

- 热量状态：每名队员独立 `heat ∈ [0, 1]`；`dt = clamp(nowMs - lastMs, 0, 1000)` 毫秒，`dtS = dt / 1000`。
- 频闪加热：`heat = min(1, heat + dtS / strobeHeatMaxS)`；非频闪降温：`heat = max(0, heat - dtS / strobeCoolS)`。热量按实际逻辑频闪时间累计，不按频闪次数，和频闪频率/占空比无关；暂停时 `dt = 0`。
- 过热判定：`heat >= 1` 置为过热并强制灯光常亮；过热后必须降到 `heat <= 0.35` 才解除过热（滞回）。默认 `strobeHeatMaxS = 7s`、`strobeCoolS = 6s`，冷态连续频闪 7 秒过热；满热后停止频闪 `6 * (1 - 0.35) = 3.9` 秒降到 35% 恢复。`strobeHeatEnabled = false` 时不限制并清空热量。
- 过热/降温计算完全确定性，不使用随机数；`wantStrobe` 在开灯延迟尚未结束、非交战或非频闪模式时为 false。
- 视觉适应：`blindAdaptAfterS` 默认 4s（范围 0..10s，0 = 关闭），`blindAdaptWindowS` 默认 1s（范围 0.25..5s）。`Exposed` 中记录 `continuousSinceMs`（本次连续频闪起点）、`lastStunEndMs`（上次 `CmdStun` 预计结束时刻 `now + boostedMs`）、`adaptUntilMs`（适应截止）。
  - 每次实际施加眩晕后 `lastStunEndMs = now + boostedMs`。
  - `anyStrobe` 命中时更新 `lastStrobeMs = now`；频闪连续性使用固定阈值 `kStrobeContinuityGapMs = 500ms`（覆盖最低 2Hz 频闪的 250ms 灭半周期和帧间隔余量，不复用 `blindSteadyGapS`）：若时间倒退、`continuousSinceMs < 0`、`lastStrobeMs < 0`、`now < lastStrobeMs` 或 `now - lastStrobeMs > 500`，重置 `continuousSinceMs = now`。仅命中常亮时 `newExposure` 仍会重置 `continuousSinceMs = now`；因此连续频闪计时只统计频闪照射，常亮或超过 500ms 的频闪中断不累计适应时间。
  - 频闪持续照射且 `now - continuousSinceMs >= blindAdaptAfterS * 1000` 时触发适应（不再要求 `!newExposure`）：`adaptUntilMs = max(now, lastStunEndMs) + blindAdaptWindowS * 1000`，并重置 `continuousSinceMs = now`；本帧不调用 `CmdStun`、投降或压制。
  - 当 `now < adaptUntilMs` 时不再施加新眩晕/压制/投降判定，只更新 `lastLitMs`；因此无论多灯叠加把眩晕延长到多久，目标在眩晕结束后至少获得完整 `blindAdaptWindowS` 的恢复窗口。
  - 适应窗口结束后重置 `continuousSinceMs = now`，若仍被照到可重新进入下一轮致盲/适应循环；时间倒退（`now < lastLitMs`）时清空适应计时。
  - 适应触发时对普通敌人调用现有 `Blind_RetreatAfterDazzle(..., newExposure=true, remainingStunMs, now)`：复用 `blindRetreatPct` 随机，`remainingStunMs = max(lastStunEndMs - now, 0)`，已在退避中的目标只延长，不新增随机或行为。
- 旧机制兼容：`blindAdaptAfterS = 0` 时跳过适应检查并清除已有 `adaptUntilMs`，行为回到原来的频闪续晕；HVT 投降、普通敌人投降概率和退避规则不变。

### 随机数、概率与语音规则

- 致盲模块使用 `std::mt19937 g_rng{std::random_device{}()}`；`BlindRollChance(percent)` 实现为 `percent > 0 && int(rng() % 100) < int(percent)`，`percent` 会截断为整数百分比（例如 2.9 按 2 处理）。以下概率都只在 `newExposure` 时掷一次：
  - 敌人直射眼睛是否 `CmdPinned`：固定 `50%`；余光不掷（不压制）；队友固定压制；
  - 普通致盲喊叫：`blindShout`，默认 25%；
  - 背身惊动喊叫：`blindBackShout`，默认 45%；
  - 背身惊动喊叫：`blindBackShout`，默认 45%；
  - 普通敌人致盲投降：`blindAiSurrenderPct`，默认 8%；HVT 必定投降，不掷随机。普通敌人在 `newExposure` 时掷一次，若本次命中被放下武器喊话覆盖（`dropWeapon == true`），判定概率乘 `3.0`（默认 24%）并封顶 100%；未被覆盖时仍按普通概率判定。旧配置里的 `blindAiSurrenderPct=2` 通过 `blindProbabilityV2` 迁移为 8。
  - 普通敌人致盲后退避：`blindRetreatPct`，默认 20%；在 `newExposure` 且未投降/未逮捕/非 HVT 时掷一次；视觉适应触发时也会以 `newExposure=true` 再掷一次（已退避中只延长，不重复掷）；HVT 不掷。
  - 附近敌方开火不掷随机，只按 250ms 时间窗、默认 12m 半径、90° 开火方向范围和 LOS 判定。
- 放下武器喊话改为自动判定（不再掷概率，设置项 `blindDropWeapon` 默认 true；旧 `blindDropWeaponPct > 0` 迁移为开启，0 迁移为关闭）：条件为 `newExposure && isEnemy && !alreadyStunned`（`now >= exposed.lastStunEndMs`）、距离 `hits[best].distance <= 10m`；已投降敌人在 `Blind_FlushFrame` 开头已被跳过。全队共享 5000ms 冷却，触发喊话后设置 1500ms 覆盖窗口，窗口内其余新曝光敌人直接返回 `dropWeapon = true`（不重复创建语音）；窗口外且冷却中的新曝光返回 false。命令触发时调用 `PlayDropWeaponVoice` 从 4 条喊话中随机选一条（不连续重复），不受普通惨叫/背身喊叫的全局 2500ms 与同目标 8000ms 冷却限制（避免被其他语音挤掉）；`dropWeapon == true` 时本次不再尝试敌人惨叫，否则仍按 `blindShout` 尝试。语音创建失败或静音不改变命令结果（仍返回 true），静音时 `PlaySound` 返回 true 且更新冷却；`g_dropCommandUntilMs` / `g_lastDropCommandMs` 在任务开始或检测到时间倒退时重置。
- 语音片段选择：致盲惨叫池 2 段、背身喊叫池 3 段、放下武器喊话池 4 段（`dk2ml_vlasers_drop_weapon_1/_2/_4/_5.wav`，均为单声道 48kHz 16-bit）；`index = rng() % count`；若选中片段与上一段全局播放片段相同且池长度 > 1，则改为 `(index + 1) % count`，避免连续重复。惨叫/背身喊叫全局冷却 `2500ms`、同一目标冷却 `8000ms`（`Exposed.lastVoiceMs`）；只有成功创建并播放才更新冷却和“上一段”记录。放下武器喊话成功播放时也会更新 `g_lastVoiceMs` 和 `exposed.lastVoiceMs`（用于避免紧接着叠叫）。概率判定在进入冷却检查前执行。
- 音频分组开关（`Plugin.cpp` 的 `Audio` 分类）：`soundLightSwitch`、`soundBlindCry`、`soundBackShout`、`soundDropWeapon`，默认均为开启（`1`）。逻辑触发时 `PlaySound`/`Lights_PlaySwitchSound` 先记录回放事件，再检查分组开关；`CreateSound`/`CreateSwitchSound` 在静音时直接返回 true，不创建实体，但冷却与玩法判定保持不变。
- 回放音频：使用现有 `AddReplayData`（API 3）新增两个独立键，不改动 `era.vlasers`。`era.vlasers.voice`（格式 v1：`u16 version, u32 count`，每条 `i32 timeMs, u8 template(0..8), u32 sourceId`）记录惨叫/背身喊叫/放下武器喊话；`era.vlasers.lightsfx`（格式 v1：`u16 version, u32 count`，每条 `i32 timeMs`）记录灯光开关点击。记录仅在非回放时进行（静音也记录，播放时按当前音频开关决定是否静音）；回放模式下抑制实时创建 mod 音频，改由 `Blind_AudioReplayTick` / `Lights_AudioReplayTick` 按 `GameCommon_m_gameTime` 游标调用 `CreateSound` / `CreateSwitchSound`。游标首次有效帧若时间 >500ms 则跳到当前时间之后（支持跳过/快进不补播历史事件），时间倒退或单帧前进 >5000ms 也直接跳过；`LoadReplay` 重置游标并排序事件，`*_MissionStart` 只清实时记录和游标、保留已加载的回放数据；回放期间 `Blind_SoundTick` 不按实时说话者死亡停止录音回放。旧回放没有这两个键时保持静音。以上回放音频与自动喊话逻辑尚未进行游戏内实测。
- `Blind_SoundTick` 每帧最多做一次 `EachHuman` 遍历，同时检查全部存活 SoundEmitter 槽位的说话者是否存活；没有存活槽位时直接返回，不会按槽位重复遍历人类列表。SoundEmitter 槽位固定 `kSoundCount = 9`，无堆分配。
- 已停用的 PanicFire 原型（`BlindPanic.cpp` 当前未接线）若恢复，使用 `uniform_real_distribution<float>` 随机：`angle ∈ [0, 2π)`、`distance ∈ [min(panicMin, panicMax), max(panicMin, panicMax)]` 米、`height ∈ [0.3, 1.5]` 米，生成一个随机弹着点。

### 灯光渲染数值

- 灯光亮度闪烁（确定性，不使用随机数）：`t = gameTimeMs / 1000`，`phase = frac(entityId * 0.6180339887 + 0.61)`，`Wobble(x, phase) = (sin(2π(x + phase)) + 0.5 sin(2π(2.3x + 2.17phase + 0.31)) + 0.25 sin(2π(4.1x + 3.41phase + 0.73))) / 1.75`，`level = 1 + flicker * 0.05 * Wobble(3.0 * t, phase)`；灯光 `colorMultiplier = brightness * level`。
- 光锥 sprite：`length = min(coneLengthM, lightReachM)`，`length < 0.1m` 隐藏；宽度 `= 1.3 * 2 * length * tan(widthDeg / 2)`；透明度 `alpha = clamp(128 * coneStrength * level, 1, 255)`。
- 镜头方向光晕：`glowSizeM = 0.3 * glowSize`；光束与相机夹角超过 `glowAngleDeg` 后按 `20°` 做 smoothstep 淡出；`seen = min(GlowSeen * level, 1)`，alpha 和 RGB 都乘以 `seen`。激光粗细、亮度、点大小等样式值直接作为渲染倍率使用，不再额外计算。

## 已知未解决与踩坑

- **PanicFire 已停用**：旧原型依赖反汇编偏移/底层字段，容易随游戏更新失效且曾导致崩溃，当前代码未接入；相关设置字段仍残留在配置结构中。恢复前应改用高层 PDB 接口并重新验证，不要直接搬回偏移逻辑。
- **普通敌人逃跑**：`Normal Combat` 本身没有 `FLEE` 绑定，解除 pinned 后最常见的是恢复交战或找掩体。当前尝试通过临时把 `BrainNPC` 三个行为槽切到 `"Civilian Combat"`（绑定 `FLEE`）实现退避，默认概率 20%、持续 2 秒，并保留原始行为槽以便恢复；该切换对持枪普通敌人的实际表现尚未在游戏内验证，若出现异常应直接禁用，不继续尝试底层偏移。
