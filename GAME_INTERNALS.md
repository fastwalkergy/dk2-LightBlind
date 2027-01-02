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

代码中共享的游戏绑定集中在 `src\game\Game.h`；致盲专用绑定在 `src\gameplay\blind\adapter\BlindGame.h`；开灯延迟绑定在 `src\lasers\LightDelay.cpp`。致盲模块位于 `src\gameplay\blind\`，按 `model/rule/state/runtime/effect/adapter/util` 分层，对外入口为 `BlindEntry.cpp`。所有游戏符号都按 PDB 名称解析并使用 `dk2ml::Optional`，不写死偏移量。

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

HVT（`Human_Template::isVIP`）被灯光致盲后总是走这套流程；普通敌人每次新暴露默认 4% 概率投降，若本次被实际照到它的队员的“Drop your weapon!”喊话覆盖则按 2 倍（默认 8%）判定。2027-01-02 起 HVT 有单独的余光/门槛处理：保留 LOS、距离衰减、室内外与昼夜照度计算，但拟真白天室外不再直接丢弃 HVT 的余光命中（余光按 `baseMs=glanceMs` 计并在室外照度求和中计入），且拟真有效时长门槛从 150ms 降为 50ms（`kHvtMinStunMs`）；HVT 余光不受全局 `glanceMax` 预算限制也不消耗该预算。达到门槛后进入正常 `ApplyDazzle` 并立即强制投降。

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
- 多灯叠加：同一帧或上一帧（按每帧递增的帧号判定，见 `src/gameplay/blind/util/LightHitTracker.h`，2027-01-02 由 2ms 游戏时间窗改为帧号，避免低帧率/卡顿/暂停时游戏时间一步跨过窗口导致叠加随机失效）内同一目标被多个不同队友的灯照到，每多一盏额外 +50%，最高 3 倍；最多记录 4 个来源。`blindStackPct > 0` 时，多灯夹角夹击加成在标准与拟真模式下都生效（最高 +25%，仍封顶 3 倍）；`blindStackPct = 0` 时关闭夹角加成。拟真模式的白天露天由照度相加取代固定 +50% 叠加。时间回退（回放/暂停跳转）时清空目标的来源记录，避免旧时间戳来源复活；来源记录与倍率计算在 `src/gameplay/blind/util/LightHitTracker.h`，离线单测 `tests/blind/LightHitTrackerTests.cpp` 覆盖同帧多灯、同队员重复、快速交替、时间回退、来源上限与倍率封顶。
- 状态施加：
  - 所有命中目标都吃 `CmdStun`。
  - 敌人被余光命中不调用 `CmdPinned`；被直射眼睛时约 50% 概率调用 `CmdPinned`，其余只吃眩晕，眩晕结束后交给原版 AI 恢复行动。队友仍保持原有始终 pinned 逻辑。
  - 被压制的目标在本次曝光内保持压制；频闪刷新不会重新随机切换。
- 之前敌人“全部杵着”的原因是所有命中都无条件调用 `CmdStun + CmdPinned`，而直射判定原本覆盖整个完整光锥，导致几乎所有目标都进入长眩晕 + 压制。

## 拟真致盲算法（昼夜 + 室内外）

- 来源与日期：2027-01-02 从当前 `DoorKickers2.pdb` 查得公开静态符号 `?IsPointUnderAnyRoof@Roof_Client@@SA_NAEBVVector3@@_N@Z`，即 `bool Roof_Client::IsPointUnderAnyRoof(const Vector3& origin, bool ignorePower)`；同时确认地图 XML 使用 `<Entity template="Roof">` 的 `<PolyShape>` 描述屋顶轮廓。`src\gameplay\blind\adapter\BlindGame.h` 以 `dk2ml::Optional` 按 PDB 名称绑定，不写偏移。
- 地图覆盖（2027-01-02 读取游戏 `data_store.zip` XML 统计）：原版地图 118 张中 115 张有 `Roof` 实体；随机地图 zip 的 66 个 XML 模板中 22 个有 `Roof` 实体（随机生成时是否另有屋顶未验证）。
- 判定与公式（`src\gameplay\blind\state\BlindStateMachine.cpp`、`src\gameplay\blind\rule\BlindRules.cpp`、`src\gameplay\blind\runtime\BlindObservation.cpp`）：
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
  - 白天露天：普通目标跳过所有 `glance` 命中（余光清零）；HVT 例外，余光命中仍计入距离/照度计算（`OutdoorDayFactor(..., includeGlance = isVip)`）。先对通过 LOS 的命中计算归一化照度贡献并求和：
    `c_i = (1.8 / d_i)^2 * center_i * colorFactor_i * gazeFactor_i * (focused_i ? 1.4 : 1)`，`S = min(1, Σ c_i)`，`dayMul = 0.5 * S²`；每个命中 `appliedMs = int(baseMs_i * dayMul)`。单灯 2m 中心约 0.5 秒、2.5m 约 0.2 秒，多灯叠加可让原本偏弱/偏心的光重新接近 0.5 倍上限；`blindStackPct` 的固定 +50% 叠加在此分支不使用，避免和照度相加重复计算。
  - `baseMs = (glance ? glanceMs : stunMs) * DistanceFalloff(distance, rangeM)`（浮点）；拟真倍率乘完后，普通目标若 `<= 150ms` 直接跳过该次命中，不再抬到 `151ms`；HVT 有效门槛为 `<= 50ms` 才跳过（`kHvtMinStunMs`）。队友护目镜的减半/最小 151ms 规则保持在后。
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
- `Lights_UpdateOverheat` 在 `UpdatePost` 中按队员更新独立运行时实体 `dk2ml_vlasers_overheat`（`mod/entities/dk2ml_vlasers.xml`，贴图 `mod/textures/hud/dk2ml_vlasers_overheat.dds`，由 `tools/make_overheat_icon.ps1` 生成）：每帧用相机位置手动构造朝向相机的正交矩阵（避免世界实体的 billboard 透视压扁），使用普通混合并关闭光照/SSAO/阴影，位置为角色 origin 上方约 2.05m、大小约 0.28m；过热开始显示，恢复阈值以下设色为 0 并标记删除；模板创建失败只记录一次错误，不影响灯光和热量限制。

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
- 多灯叠加：同一目标在当前帧或上一帧内被不同开灯士兵的灯照到（按帧号判定，不用游戏时间），最多记录 4 个来源；`stackMul = clamp(1 + (activeLights - 1) * blindStackPct / 100, 1, 3)`；最终 `boostedMs = int(appliedMs * stackMul)`。默认每多一盏 +50%，上限 3 倍。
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
- 自动聚光：`lightAutoFocus` 默认开启，`lightFocusDistanceM` 默认 8m（范围 3~20m）。灯亮且最近可见目标距离 `>=` 阈值时使用聚光样式：`focusedWidthDeg = clamp(baseWidthDeg * 0.5, 10, baseWidthDeg)`，`focusedRangeM = clamp(baseRangeM * 1.8, baseRangeM, 25)`；进入聚光后需距离降到 `阈值 - 1m` 以下才退出，避免目标在阈值附近时频闪；否则或没有可见目标时使用基础宽光。`UpdatePre` 将聚光结果存入状态位 `kLightFocused=128`，`UpdatePost` 只复制一份 `LightStyle` 栈对象并同时传给 `Lights_Show` / `Blind_AddLight`，不加快捷键。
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
  - 适应触发时对普通敌人调用现有 `RetreatAfterDazzle(..., newExposure=true, remainingStunMs, now)`：复用 `blindRetreatPct` 随机，`remainingStunMs = max(lastStunEndMs - now, 0)`，已在退避中的目标只延长，不新增随机或行为。
- 旧机制兼容：`blindAdaptAfterS = 0` 时跳过适应检查并清除已有 `adaptUntilMs`，行为回到原来的频闪续晕；HVT 投降、普通敌人投降概率和退避规则不变。

### 随机数、概率与语音规则

- 致盲模块使用 `std::mt19937 g_rng{std::random_device{}()}`；`RollChance(percent)` 实现为 `percent > 0 && percent < 100` 时 `(rng() % 10000) / 10000.0 < percent * 0.01`（0.01% 分辨率，支持小数百分比；2027-01-02 前为 `int(rng() % 100) < int(percent)`，小数被截断），`percent >= 100` 恒真、`<= 0` 恒假。以下概率都只在 `newExposure` 时掷一次：
  - 敌人直射眼睛是否 `CmdPinned`：固定 `50%`；余光不掷（不压制）；队友固定压制；
  - 普通致盲喊叫：`blindShout`，默认 25%；
  - 背身惊动喊叫：`blindBackShout`，默认 45%；
  - 普通敌人致盲投降：`blindAiSurrenderPct`，默认 4%；HVT 必定投降，不掷随机。普通敌人在 `newExposure` 时掷一次，若本次命中被放下武器喊话覆盖（`dropWeapon == true`），判定概率乘 `2.0`（默认 8%）并封顶 100%；未被覆盖时仍按普通概率判定。旧配置里的 `blindAiSurrenderPct=2` 通过 `blindProbabilityV2` 迁移为 8，再通过 `blindProbabilityV3` 迁移为 4。
  - 普通敌人致盲后退避：`blindRetreatPct`，默认 20%；在 `newExposure` 且未投降/未逮捕/非 HVT 时掷一次；视觉适应触发时也会以 `newExposure=true` 再掷一次（已退避中只延长，不重复掷）；HVT 不掷。
  - 附近敌方开火不掷随机，只按 250ms 时间窗、默认 12m 半径、90° 开火方向范围和 LOS 判定。
- 放下武器喊话改为逐个队员自动判定（不再掷概率，设置项 `blindDropWeapon` 默认 true；旧 `blindDropWeaponPct > 0` 迁移为开启，0 迁移为关闭）：条件为 `newExposure && isEnemy && !alreadyStunned`（`now >= exposed.lastStunEndMs`）、喊话者必须是实际用灯光照到该敌人的队员且 `hits[i].distance <= 10m`。`hits` 在本帧已通过 `GameCommon_HasClearSight`（`COL_VISION_BLOCK` + `COL_MOVEMENT_BLOCK`）视线检查，因此喊话者必有清晰视线（关闭门/墙后不会喊话）。多灯同时命中同一敌人时按灯光距离从近到远尝试，跳过冷却中/超出 10m 的队员，选第一个可用队员喊话。冷却按队员独立记录（固定 32 槽数组 `g_dropCommands`，按 `trooperId` 查找；32 个以上时才轮换复用）：同一队员 2000ms 冷却，喊话后该队员的 1200ms 覆盖窗口内其新命中的敌人直接返回 `dropWeapon = true`（不重复创建语音）；其他队员不受该冷却和覆盖窗口影响，必须各自满足视线/10m 并各自喊话。命令触发时调用 `PlayDropWeaponVoice` 从 5 条喊话中洗牌袋伪随机选一条，不受普通惨叫/背身喊叫的全局 2500ms 与同目标 8000ms 冷却限制（避免被其他语音挤掉）；`dropWeapon == true` 时本次不再尝试敌人惨叫，否则仍按 `blindShout` 尝试。语音创建失败或静音不改变命令结果（仍返回 true），静音时 `PlaySound` 返回 true 且更新冷却；检测到时间倒退（`now < g_dropCommandClockMs`）或任务开始时清空全部队员状态。
- 语音片段选择：致盲惨叫池 2 段、背身喊叫池 3 段、放下武器喊话池 5 段（`dk2ml_vlasers_drop_weapon_1..5.wav`，均为单声道 48kHz 16-bit；音频素材以当前仓库文件为准，不要覆盖）。惨叫与背身喊叫：`index = rng() % count`，每个语音池分别记录上一次片段，若选中片段与该池上一段相同且池长度 > 1，则改为 `(index + 1) % count`，避免同一池连续重复。放下武器喊话采用洗牌袋伪随机：`g_dropWeaponBag[5]` 每次用 `BlindRng()` 做 Fisher-Yates 洗牌后依次取完，袋子取空再洗牌，并确保新袋首条不与上一轮末条相同，因此每 5 次喊话恰好覆盖全部 5 条且跨轮不立即重复；任务开始时清空袋子状态。为兼容旧回放，新增的 `dk2ml_vlasers_drop_weapon_3` 追加在 `SoundTemplate` 枚举末尾（索引 9），原有 0..8 索引不变。惨叫/背身喊叫全局冷却 `2500ms`、同一目标冷却 `8000ms`（`Exposed.lastVoiceMs`）；只有成功创建并播放才更新冷却和“上一段”记录。放下武器喊话成功播放时也会更新 `g_lastVoiceMs` 和 `exposed.lastVoiceMs`（用于避免紧接着叠叫）。概率判定在进入冷却检查前执行。
- 音频分组开关（`Plugin.cpp` 的 `Audio` 分类）：`soundLightSwitch`、`soundBlindCry`、`soundBackShout`、`soundDropWeapon`，默认均为开启（`1`）。逻辑触发时 `PlaySound` 先记录回放事件，再检查分组开关；`CreateSound`/`CreateSwitchSound` 在静音时直接返回 true，不播放，但冷却与玩法判定保持不变。
- 位置音效（2027-01-02 接入）：新增 `gameplay/PositionalSound.cpp`，通过 PDB 符号 `HashedString` 构造函数 `??0HashedString@@QEAA@PEBD_N@Z`（对象 16 字节，`false` 不复制字符串，仅写入 FNV-1a 哈希）、`SoundManager::IsSoundIDValid` 与 `SoundManager::Play` 播放；`Play` 签名按 PDB 为 `(const HashedString& soundID, uint32_t variantNameId, uint32_t ownerId, const sPlaybackOptions* options, const Vector3* pPos)`，`sPlaybackOptions` 为 32 字节，偏移 +8 为 `fVolumeModifier`（1.0）、+12 为 `fPitchModifier`（1.0）；`variantNameId` 与 `ownerId` 传 0，位置传世界坐标（脚底原点 + 1.5m 头部）。这参考了 FHB_Ballistics 插件当前可用的调用方式。`SoundManager::Play` 解析失败或声音 ID 无效时自动回退到原 `SoundEmitter` 实体路径；旧 `SoundEmitter` 模板仍保留在 `mod/entities/dk2ml_vlasers.xml` 作为兜底。语音按说话者实体 ID 取当前位置；开关音按开灯队员位置播放。由于不再创建 `SoundEmitter`，`Blind_SoundTick` 的位置播放路径不再在说话者死亡时主动停音，原兜底路径仍保留该行为。
- 回放音频与灯光状态：`era.vlasers.voice` 格式 v1 不变（仍为 `i32 timeMs, u8 template, u32 sourceId`），回放时按 `sourceId` 当前所在位置播放；`era.vlasers.lightsfx` 升级为格式 v2：`u16 version(2), u32 count`，每条 `i32 timeMs, u32 sourceId, u8 state(0关/1常亮/2频闪), u8 mode`，兼容读取 v1（仅 `i32 timeMs` 点击，无来源与状态）。回放时按事件时间更新每名队员的 `g_replayLightStates`，并让 `Lasers.cpp` 的 `UpdatePre` 直接用记录状态决定灯是否亮以及常亮/频闪（不再依赖回放的 `Engagement_Active`），回放中跳过 `Lights_NotifyActive` 与 `Blind_AddLight`，避免回放视觉驱动再次致盲或污染实时记录；`Lights_Show` 仍通过原有激光/灯光渲染路径显示。旧 v1 回放没有状态数据时退回原来的实时交战判定。`era.vlasers` 的 `g_replayAll` 初始值改为 -1，并在 `LoadReplay` 中重置，避免地图加载前或未触发地图加载时把所有开关误判为关闭。回放中 `Units_On` 一律读取回放记录，`Shown`/`LightRequested` 不再用当前全局 `Settings_On` 阻断记录中的开关（同时修正全局模式热键和设置窗口切换不记录回放的问题：统一走 `Units_SetAll`）。回放中 `UpdatePre` 首次执行会写一条 `replay: laser update hook active (light=.. ray=..)` 诊断日志，用于确认回放是否走该渲染 Hook 以及激光组件是否存在。仍未进行游戏内实测。
- 2027-01-02 实机日志发现 dk2ml 2.1.1 的即时回放时序问题：Save 回调刚把三个键写入回放（日志 `saved ... into last_replay_29.rpl`，最终回放文件内数据块完整可解析），约 30ms 后 Load 回调却对所有数据键（包括 FHB_Ballistics 与原有 `era.vlasers`）传入 NULL/0，并记录 `replay: no plugin data in ...last_replay_29.rpl`；结果是回放时开关不回放、语音与开关音也不重放。插件侧增加兜底：三个 `SaveReplay` 同时在本进程内存保存最近一次数据快照（`Units.cpp` / `BlindVoice.cpp` / `Lights.cpp`），`LoadReplay` 在收到空数据时若距保存/上次兜底使用不超过 5 秒则改用该快照，并在回放期间每帧（`Units_ReplayTick` / `Blind_AudioReplayTick` / `Lights_AudioReplayTick`）刷新时间戳以支持暂停、重进、跳过；一旦 Load 收到有效文件数据则以文件为准并清空兜底。该兜底只覆盖本模组的三个键，其他插件由各自处理。
- `Blind_SoundTick` 每帧最多做一次 `EachHuman` 遍历，同时检查全部存活 SoundEmitter 槽位的说话者是否存活；没有存活槽位时直接返回，不会按槽位重复遍历人类列表。SoundEmitter 槽位固定 `kSoundCount = 10`，无堆分配。
- 已停用的 PanicFire 原型（`BlindPanic.cpp` 当前未接线）若恢复，使用 `uniform_real_distribution<float>` 随机：`angle ∈ [0, 2π)`、`distance ∈ [min(panicMin, panicMax), max(panicMin, panicMax)]` 米、`height ∈ [0.3, 1.5]` 米，生成一个随机弹着点。

### 灯光渲染数值

- 灯光亮度闪烁（确定性，不使用随机数）：`t = gameTimeMs / 1000`，`phase = frac(entityId * 0.6180339887 + 0.61)`，`Wobble(x, phase) = (sin(2π(x + phase)) + 0.5 sin(2π(2.3x + 2.17phase + 0.31)) + 0.25 sin(2π(4.1x + 3.41phase + 0.73))) / 1.75`，`level = 1 + flicker * 0.05 * Wobble(3.0 * t, phase)`；灯光 `colorMultiplier = brightness * level`。
- 光锥 sprite：`length = min(coneLengthM, lightReachM)`，`length < 0.1m` 隐藏；宽度 `= 1.3 * 2 * length * tan(widthDeg / 2)`；透明度 `alpha = clamp(128 * coneStrength * level, 1, 255)`。
- 镜头方向光晕：`glowSizeM = 0.3 * glowSize`；光束与相机夹角超过 `glowAngleDeg` 后按 `20°` 做 smoothstep 淡出；`seen = min(GlowSeen * level, 1)`，alpha 和 RGB 都乘以 `seen`。激光粗细、亮度、点大小等样式值直接作为渲染倍率使用，不再额外计算。

## 公式与概率速查

> 本类只记录通用数学公式、判定阈值、概率与随机规则，不绑定具体设置名、对象名或文件名。

### 时间、距离与角度

- 距离衰减因子（满额距离 \(d_0\)，射程 \(R\)，边缘保留比例 \(f_R\)）：
\[
f(d)=
\begin{cases}
1, & d\le d_0\ \text{或}\ R\le d_0,\\
1-\min\left(\dfrac{d-d_0}{R-d_0},1\right)(1-f_R), & d>d_0\ \text{且}\ R>d_0.
\end{cases}
\]
默认 \(d_0=2\,\text{m}\)，\(f_R=0.4\)。

- 时长合成：\(t_0=t\cdot f(d)\)；常规施加时长 \(t_a=\max(\lfloor t_0\rfloor,151\,\text{ms})\)（\(t_0\le150\,\text{ms}\) 时跳过；经典模式）。队友护目镜：直射减半 \(t_a'=\max(\lfloor t_a/2\rfloor,151\,\text{ms})\)，余光无效。
- 余光预算：每 \(0.3\,\text{s}\) 窗口最多施加 \(2\) 次余光，窗口按客户端游戏时间重置。
- 曝光间隔：\(t_{\text{new}}=(now<lastLit)\ \lor\ (now-lastLit>\Delta_{\text{steady}})\)。
- 频闪刷新：\(t_{\text{refresh}}=\max(\lfloor t_{\text{boosted}}/2\rfloor,\Delta_{\min})\)；距上次施加未达到该值时只刷新暴露时间，不重复施加眩晕。
- 朝向阈值：\(c_{\text{face}}=\cos(\operatorname{clamp}(\theta_{\text{face}},1^\circ,180^\circ))\)；水平朝向与指向光源方向的点积 \(\ge c_{\text{face}}\) 视为面向光源。
- 光锥：半角 \(h=\theta_{\text{width}}/2\)；身体/余光判定使用完整半角 \(h\)；直射眼睛的内锥角为 \(0.6h\)，或眼睛到光束轴线的垂直距离 \(\ell\le r_{\text{eye}}\)。

### 多灯叠加与夹角

- 单盏灯的光束垂直偏离系数：
\[
c_{\text{center}}=\frac{1}{1+\ell^2/r^2},\qquad r=\max(r_{\text{eye}},0.05\,\text{m}).
\]
- 多灯时长叠加（\(n\) 为实际照到目标的不同光源数，最多记录 \(4\) 个）：
\[
m_{\text{stack}}=\operatorname{clamp}\left(1+(n-1)r_s,\ 1,\ 3\right),\qquad r_s=\frac{\text{每多一盏灯的加成百分比}}{100}.
\]
默认 \(r_s=0.5\)；关闭叠加时 \(m_{\text{stack}}=1\)。
- 多方向夹角项：令 \(u_i\) 为目标眼睛到第 \(i\) 个光源的水平单位向量，
\[
\operatorname{spread}=1-\frac{\left\lVert\sum_{i=1}^{n}u_i\right\rVert}{n},\quad
t_c=\operatorname{clamp}\left(\frac{\operatorname{spread}-0.05}{0.35},0,1\right),\quad
m_{\text{cross}}=1+0.25t_c.
\]
同向时 \(1.0\)，约 \(90^\circ\) 时约 \(1.17\)，反向时 \(1.25\)；\(n<2\) 或关闭叠加时 \(m_{\text{cross}}=1\)。
- 总倍率：标准模式及拟真模式的夜晚/室内为
\[
m_{\text{total}}=\min\left(3,\ m_{\text{stack}}\cdot m_{\text{cross}}\right);
\]
拟真模式白天露天不使用固定叠加，改用照度求和，取
\[
m_{\text{total}}=m_{\text{cross}}.
\]

### 系数、拟真倍率与照度

- 凝视系数（\(c\) 为水平朝向点积，\(c_{\text{face}}\) 为视野边缘余弦）：
\[
g=0.9+0.15\cdot\operatorname{clamp}\left(\frac{c-c_{\text{face}}}{1-c_{\text{face}}},0,1\right).
\]
视野边缘 \(0.90\)，正对中心 \(1.05\)。
- 灯光颜色系数（\(G,B\in[0,255]\) 为灯光预设的绿/蓝通道）：
\[
k_c=\frac{0.85+0.09\cdot G/255+0.14\cdot B/255}{1.08}.
\]
- 自动聚光：聚光宽度 \(W_f=\operatorname{clamp}(0.5W,10,W)\)，聚光射程 \(R_f=\operatorname{clamp}(1.8R,R,25)\)（单位度/米）；聚光时照度贡献乘数 \(m_f=1.4\)，非聚光为 \(1\)。
- 暗适应系数：
\[
k_d=
\begin{cases}
1.15, & \text{启用拟真，新暴露，夜晚或屋顶下，且距上次被照}\ge4000\,\text{ms（或时间倒退）},\\
1, & \text{其他情况}.
\end{cases}
\]
- 夜间拟真时长：\(t_{\text{real}}=\lfloor t_0\cdot k_c\cdot g\cdot k_d\rfloor\)。
- 白天屋顶下：\(t_{\text{real}}=\lfloor t_0\cdot0.6\cdot k_c\cdot g\cdot k_d\rfloor\)，不额外做偏离中心衰减。
- 白天露天（忽略余光）：对每个命中计算归一化照度贡献
\[
c_i=\left(\frac{1.8}{d_i}\right)^2 c_{\text{center},i}\cdot k_{c,i}\cdot g_i\cdot m_{f,i},
\]
求和并按平方封顶：
\[
S=\min\left(1,\sum_i c_i\right),\qquad m_{\text{day}}=0.5S^2,\qquad t_{\text{real}}=\lfloor t_0\cdot m_{\text{day}}\rfloor.
\]
若结果 \(\le150\,\text{ms}\) 则跳过；白天露天不走固定多灯叠加。
- 近距离后像：启用拟真、新暴露、直射、\(d\le2\,\text{m}\) 且 \(t_{\text{real}}>150\,\text{ms}\) 时，额外加 \(250\,\text{ms}\)；同一目标只加一次，之后再进行护目镜减半。

### 开灯延迟

- 能力修正值 \(b\in[-15,15]\)，归一化进度：
\[
s=\operatorname{clamp}\left(\frac{15-b}{30},0,1\right),
\]
- 延迟毫秒数：
\[
\tau=\operatorname{round}\left(M_{\text{slow}}+(M_{\text{fast}}-M_{\text{slow}})s\right).
\]
默认 \(M_{\text{slow}}=300\,\text{ms}\)，\(M_{\text{fast}}=80\,\text{ms}\)；军衔进度先截断到 \([0,1]\) 再参与能力加成计算。

### 频闪与频率

- 普通频闪：周期 \(P=\lfloor1000/f\rfloor\)，相位 \((now+id\cdot137)\bmod P<P/2\) 时点亮，占空比 \(50\%\)；\(P<2\,\text{ms}\) 按常亮处理。
- 随机频闪：每个周期用确定性哈希取均匀值 \(u\in[0,1]\)：
\[
h=H(id\cdot2654435761\oplus H(k+1)),\qquad u=\frac{h\mathbin{\&}0xFFFF}{65535},
\]
\[
f=f_{\min}+(f_{\max}-f_{\min})u,\qquad P=\max(\lfloor1000/f\rfloor,2),
\]
占空比仍为 \(50\%\)。其中 32 位哈希为
\[
H(x):\ x\leftarrow x\oplus(x\gg16),\ x\leftarrow(0x7feb352d\cdot x)\bmod2^{32},\ x\leftarrow x\oplus(x\gg15),
\]
\[
x\leftarrow(0x846ca68b\cdot x)\bmod2^{32},\ x\leftarrow x\oplus(x\gg16).
\]
- 自动二选一模式：每次交战开始取一个独立均匀随机位 \(r\mathbin{\&}1\)，两种结果各 \(1/2\)，整场交战保持不变。

### 热量与视觉适应

- 热量状态 \(h\in[0,1]\)，时间步 \(\Delta t=\operatorname{clamp}(now-last,0,1000)\,\text{ms}\)，\(\Delta t_s=\Delta t/1000\)：
\[
h\leftarrow\min\left(1,h+\frac{\Delta t_s}{T_h}\right)\quad(\text{频闪}),\qquad
h\leftarrow\max\left(0,h-\frac{\Delta t_s}{T_c}\right)\quad(\text{非频闪}).
\]
\(h\ge1\) 触发过热并强制转常亮；降到 \(h\le0.35\) 解除（滞回）。默认 \(T_h=7\,\text{s}\)、\(T_c=6\,\text{s}\)，从满热降到 \(0.35\) 需 \(0.65T_c=3.9\,\text{s}\)。
- 视觉适应：连续频闪间隔不超过 \(500\,\text{ms}\) 时累计，连续时间达到 \(T_a\) 后触发；默认 \(T_a=4\,\text{s}\)，恢复窗口 \(T_w=1\,\text{s}\)。适应窗口截止时刻：
\[
t_{\text{adapt}}=\max(now,\ t_{\text{stunEnd}})+T_w.
\]
在 \(now<t_{\text{adapt}}\) 期间不施加新的眩晕、压制或投降判定，窗口结束后重新计时。

### 概率与随机选择

- 百分比判定：\(p_{\text{eff}}=\min(100,\max(0,\lfloor p\rfloor))/100\)；取均匀整数 \(r\in\{0,\ldots,99\}\)，\(r<\lfloor p\rfloor\) 时成功（\(p\le0\) 恒失败，\(p\ge100\) 恒成功）。
- 关键概率：
  - 直射眼睛触发压制：\(p=0.50\)；余光：\(0\)；队友：\(1\)。
  - 致盲喊叫：\(p=0.25\)。
  - 背身惊动喊叫：\(p=0.45\)。
  - 普通目标致盲投降：\(p=\min(1,\ p_0\cdot m)\)，未被喊话覆盖时 \(m=1\)，被覆盖时 \(m=2\)；默认 \(p_0=0.04\)，即 \(0.04\) 或 \(0.08\)。
  - 致盲后退避：\(p=0.20\)。
  - 自动模式二选一：各 \(0.5\)。
- 语音随机：
  - 小语音池：\(i=\lfloor U\cdot n\rfloor\)，\(U\sim\mathrm{Uniform}[0,1)\)；若 \(i\) 与上一段相同且 \(n>1\)，改为 \((i+1)\bmod n\)。
  - 洗牌袋：每轮对 \(n=5\) 个片段做均匀随机排列（Fisher–Yates），一轮内每个片段恰出现一次；若新一轮首条与上一轮末条相同，交换首两个位置。
- 已停用的随机散布原型（仅记录公式）：角度 \(U[0,2\pi)\)，距离 \(U[\min,\max]\)，高度 \(U[0.3,1.5]\,\text{m}\)。

### 时间窗与几何阈值

- 附近开火触发：最近 \(250\,\text{ms}\) 内、半径 \(12\,\text{m}\)（可调范围 \(4\sim30\,\text{m}\)）、开火方向全角 \(90^\circ\)（半角 \(45^\circ\)）且视线无遮挡；每名队员视线复查间隔上限 \(50\,\text{ms}\)。
- 瞄准触发：前方 \(25\,\text{m}\)、水平方向 \(\pm10^\circ\)、视线视角 \(20^\circ\)、眼高 \(1.8\,\text{m}\)；保持时间 \(T_{\text{settle}}\)、\(T_{\text{hold}}\)。
- 距离/角度扫描节拍：瞄准扫描 \(100\,\text{ms}\)，自动聚光 \(200\,\text{ms}\)，各实体按 ID 错开相位。
- 视线判定：视觉遮挡与移动遮挡两次射线检查均通过才算无遮挡；第二项绑定缺失时退化为单次视觉检查。

### 灯光渲染

- 亮度闪烁：时间 \(t=now/1000\)，相位 \(\phi=\operatorname{frac}(id\cdot0.6180339887+0.61)\)，
\[
W(x,\phi)=\frac{\sin(2\pi(x+\phi))+0.5\sin(2\pi(2.3x+2.17\phi+0.31))+0.25\sin(2\pi(4.1x+3.41\phi+0.73))}{1.75},
\]
\[
L=1+f\cdot0.05\cdot W(3t,\phi).
\]
- 光锥：长度 \(L_c=\min(\ell_c,R)\)，\(L_c<0.1\,\text{m}\) 隐藏；底部宽度 \(=2.6L_c\tan(\theta/2)\)；透明度
\[
\alpha=\operatorname{clamp}(128\cdot s\cdot L,\ 1,\ 255).
\]
- 镜头方向光晕：尺寸 \(=0.3g\)；夹角超过阈值后按 \(20^\circ\) 做 smoothstep 淡出，可见度 \(=\min(\text{seen}\cdot L,1)\)，并同时乘到透明度和 RGB。

## 已知未解决与踩坑

- **PanicFire 已停用**：旧原型依赖反汇编偏移/底层字段，容易随游戏更新失效且曾导致崩溃，当前代码未接入；相关设置字段仍残留在配置结构中。恢复前应改用高层 PDB 接口并重新验证，不要直接搬回偏移逻辑。
- **普通敌人逃跑**：`Normal Combat` 本身没有 `FLEE` 绑定，解除 pinned 后最常见的是恢复交战或找掩体。当前尝试通过临时把 `BrainNPC` 三个行为槽切到 `"Civilian Combat"`（绑定 `FLEE`）实现退避，默认概率 20%、持续 2 秒，并保留原始行为槽以便恢复；该切换对持枪普通敌人的实际表现尚未在游戏内验证，若出现异常应直接禁用，不继续尝试底层偏移。
