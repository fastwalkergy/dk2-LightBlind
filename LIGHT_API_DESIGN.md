# Light Blind 外部灯光扩展 API 设计

本文档记录 `dk2-LightBlind` 面向第三方模组（例如盾牌灯补丁）的灯光扩展方案，包括灯光分层、外部传入约定、C ABI、内部判定规则、渲染、兼容性和分阶段实现建议。

当前只是设计文档，不代表代码已经实现。

---

## 1. 背景

现有第三方盾牌模组通过在运行时扫描 `dk2_lightblind.dll` 的特征码定位 `Lights_Show`，再 hook 该函数并替换发光坐标，同时通过硬编码的 60 字节 `LightStyle` 布局修改射程、光束宽度和可见光锥长度。

这种方案可以工作，但有明显问题：

- 依赖二进制特征码和编译器生成的函数布局，LBTD 重新编译或调整 `Lights.cpp` 后可能失效；
- 依赖内部 `LightStyle` 字段顺序，布局变化后只能降级；
- 第三方需要自己维护 `Lights_Show` hook、额外精灵、清理和回放兼容；
- 多个模组同时修改同一名队员的灯时容易冲突。

LBTD 应该提供一个**异步、拉取式、版本化的外部灯光 provider API**，由外部模组只负责提供灯头坐标和样式倍率，LBTD 内部统一处理灯光状态、渲染、致盲、多灯叠加、音效、回放和清理。

---

## 2. 设计目标与边界

### 2.1 目标

- 外部模组能通过正式 API 提供外部灯光位置、方向和样式参数；
- LBTD 核心不出现“盾牌”“shield_light”等特定装备概念；
- 普通枪灯保持现有行为完全不变；
- 支持同一队员多灯头；
- API 失效、版本不匹配或 provider 返回无效数据时，完全回退原版/原逻辑，不影响游戏；
- 固定容量、无每帧堆分配、无额外高频射线检测；
- 兼容现有回放、语音、过热、自动聚光和交战行为。

### 2.2 非目标

- 不在 LBTD 核心维护盾牌列表、盾牌挂点、偏移 UI 或每面盾牌的默认参数；
- 不把 `Blind` 内部状态机、事件总线、`Blind_AddLight` 等内部接口暴露为公共 API；
- 不允许外部模组直接提交“独立命中”或额外随机掷骰；
- 不支持每个灯头独立开关/独立爆闪/独立过热（目前所有灯头共享所属队员的逻辑灯光状态）；
- 不承诺内部 C++ 布局、`LightStyle` 字段顺序或 `Lights_Show` 指针地址稳定。

---

## 3. 三层灯光模型

最终采用三档灯头模型：`Primary`（主灯）、`Auxiliary`（辅灯）、`VisualOnly`（视觉灯）。

| 类型 | 数量 | 作用 | 是否进入致盲判定 | 是否参与多灯加成 | 是否额外触发概率 |
|---|---:|---|---|---|---|
| `Primary` 主灯 | 每名队员 1 盏 | 默认枪灯；负责命中、眼神/余光、距离、LOS、最佳命中、背身惊动、放下武器、投降/退避/喊话/压制等全部判定 | 是 | 只计为 1 个主光源 | 每目标每次新暴露只掷一次 |
| `Auxiliary` 辅灯 | 每名队员 0..4 盏 | 真实参与爆闪后果的副灯头 | 不单独产生命中；主灯命中后检查其射程/光锥是否覆盖目标 | 覆盖目标就计入有效灯源数，按现有多灯叠加算 | 不额外掷概率 |
| `VisualOnly` 视觉灯 | 每名队员 0..4 盏（与辅灯共用额外槽位） | 纯装饰渲染 | 否 | 否 | 否 |

### 3.1 主灯（Primary）

- 每名队员必须有且只有一盏主灯。
- 没有外部 provider 时，主灯就是现有枪灯。
- 主灯走完整的灯光逻辑和判定：
  - 距离衰减、眼睛/身体命中、直射/余光；
  - 视线遮挡；
  - `best hit` 选择；
  - 背身惊动；
  - 放下武器喊话候选；
  - 投降、退避、喊话、压制、适应等状态和随机判定。
- 主灯决定 `anyStrobe`、眼神/余光结果和 `glance-budget` 消耗。

### 3.2 辅灯（Auxiliary）

辅灯是真实参与“爆闪后果”的灯头，而不是纯视觉特效。

- 辅灯不独立生成 `TargetHit`，不成为 `best hit`，不触发背身惊动、喊话、投降、退避或压制判定。
- 只有在主灯已经命中目标时，才检查每个辅灯的射程/光锥是否覆盖目标：
  - 覆盖：加入本目标的 `activeLights`；
  - 不覆盖：不计数。
- 计数进入现有多灯叠加逻辑：
  - 默认每多一个有效灯头增加 `blindStackPct`（默认 50%）；
  - 总倍率仍受最高 3.0x 上限限制；
  - 拟真白天室外的照度计算也把覆盖目标的辅灯按各自距离、横向偏移、面部余弦等贡献加入照度累加。
- 辅灯不会额外掷任何随机概率。投降、退避、喊话、压制仍然是每个目标每次新暴露最多一次。
- 夹角夹击加成仍按不同队员计算，辅灯不帮助同一名队员自己凑夹击。
- 辅灯覆盖检查的目标点与主灯判定同源：使用眼睛点（含 `blindEyeRadiusM` 容差），不用身体点，保证"辅灯只增强致盲"的语义一致。
- 与主灯距离不超过 0.5m **且光束方向一致**（方向夹角小于约 15°）的辅灯复用主灯的视线检测结果，不做额外射线；横向偏移大或方向不一致的辅灯一律独立做视线检测。只按距离复用是不够的：0.5m 的横向偏移在墙角、门框边缘可能出现"主灯→眼睛"与"辅灯→眼睛"两条连线一通一堵的情况。

### 3.3 视觉灯（VisualOnly）

视觉灯是只渲染、不参与任何逻辑的灯头。

- 不进入 `BlindLightRegistry`；
- 不参与多灯叠加、拟真照度、概率、冷却、过热、喊话、回放状态；
- 不触发任何灯效音效或语音；
- 跟随所属队员主灯的开关、常亮/爆闪、颜色、亮度闪烁和聚光状态渲染；
- 适用于装饰灯带、镜头反光、纯视觉光柱等。

> 注意：如果盾牌的多光柱要产生真实爆闪加成，它们必须通过 `Auxiliary` 传入；只有纯装饰用途才用 `VisualOnly`。

### 3.4 逻辑灯光状态

三档灯头都属于同一个队员，因此共享同一份逻辑灯光状态：

- 开关状态；
- 常亮 / 爆闪 / 随机爆闪；
- 自动聚光；
- 交战自动行为；
- 频闪过热；
- 开关音效和语音；
- 回放中的队员灯光状态。

不单独维护每个灯头的开关/过热状态。这样可以保持：

- `Lasers.cpp` / `Engagement.cpp` / `StrobeHeat` 仍按队员维护；
- 回放格式不需要改变；
- 设置界面仍按队员显示；
- 灯光清理仍按队员整体处理。

---

## 4. 外部传入设计

### 4.1 传入方式：拉取式 Provider

不采用外部每帧写入全局坐标的推送模式，而采用拉取式回调：

```text
LBTD 每帧处理存活队员时：
    按优先级询问已注册的 provider：
        provider(context, trooperId, nowMs, &outSet)
    返回 false / emitterCount == 0 / 数据非法
        -> 视为该 provider 不提供灯头
        -> 继续尝试下一个 provider 或回退默认枪灯
    返回 true 且有效
        -> LBTD 复制数据到本地固定数组
        -> 本轮使用该灯头集合
```

原因：

- 避免外部模组卸载或停止更新后遗留过期坐标；
- 生命周期由 LBTD 控制，任务开始/结束、队员死亡、回放都能统一清理；
- provider 返回的数据在回调中复制，LBTD 不持有外部指针；
- 符合现有 `Lasers -> Lights -> Blind` 分层，不增加额外的中间状态层。

### 4.2 坐标约定

- 坐标全部是世界坐标系，单位米，与 `game::Vector3` 一致。
- `origin` 必须是有限浮点数。
- `direction` 是世界空间方向；LBTD 内部归一化。
- `direction` 为零向量或非法时：
  - 优先回退主灯方向；
  - 没有主灯方向时回退角色水平朝向。
- 样式参数使用**相对主灯当前设置的倍率**，而不是绝对布局：
  - `rangeScale`：乘到当前 `rangeM` 后限制到 `2..50 m`；
  - `widthScale`：乘到当前 `widthDeg` 后限制到 `10..179 deg`；
  - `coneLengthScale`：乘到当前 `coneLengthM` 后限制到 `0.5..20 m`；
  - 未填写或非法时按 `1.0` 处理。
- 颜色、亮度、闪烁、聚光等仍来自 LBTD 当前全局设置；暂不在 v1 API 中开放逐灯头颜色覆盖。

### 4.3 数量与槽位

每名队员：

- 最多 1 个 `Primary`；
- 最多 4 个额外灯头，`Auxiliary` 和 `VisualOnly` 共用这 4 个额外槽位；
- 合计最多 5 个灯头。

灯头使用稳定 `slot`：

- `slot 0` 固定为主灯槽；
- `slot 1..4` 为额外灯头槽；
- 同一名队员同一 `slot` 在相邻帧应保持同一定位含义；
- 内部 `emitterId = ownerId * 8 + slot`（或等价的无碰撞组合），用于多灯跟踪。`ownerId` 是 `uint32_t`，乘 8 后在 `ownerId > 2^29` 时会溢出碰撞：`emitterId` 内部类型使用 `uint64_t`，或在实现里明确断言 `ownerId < 2^29`，不得静默回绕。`slot` 突然改变视为新的灯头。

全局限定：

- 参与致盲判定的总灯头数继续受 `kMaxBlindLights = 32` 限制；
- **准入顺序必须主灯优先**：主灯无条件注册，辅灯只填剩余空位；不得按注册先后淘汰。现有 `BlindLightRegistry::AddOrUpdate` 是先到先得、满了丢弃新条目——8 名队员 × 5 灯头 = 40 > 32，先注册的辅灯会把后来队员的主灯挤掉，导致该队员致盲判定整体失效，属于行为倒退；
- 超过上限被忽略的灯头输出一次限制日志；
- 视觉灯不占致盲灯头上限，但受每队员 4 个额外槽位限制。

### 4.4 数量变化和清理

- provider 可以每帧返回不同数量的灯头；
- 某个额外槽位从存在变为不存在时：
  - 立即从本帧 `BlindLightRegistry` 和渲染中移除；
  - 释放/隐藏对应额外光晕和光锥实体；
  - 从外部动态状态中遗忘该灯头；
- 主灯消失或 provider 返回 false：
  - 回退默认枪灯；
  - 额外灯头全部清空；
- 任务开始、队员删除、死亡、离开地图时统一清空。

### 4.5 盾牌补丁接入示例

盾牌补丁不再 hook LBTD 的 `Lights_Show`，而是注册一个灯光 provider：

1. 判断当前队员是否装备了已绑定盾牌；
2. 通过游戏 `GetHelperNodeForEqp` 和角色变换计算 `shield_light` 世界坐标；
3. 加上每面盾牌的偏移，得到主灯坐标；
4. 主灯方向使用角色水平瞄准方向；
5. 按 `[shield_beams]` 配置计算其余光柱坐标：
   - 光柱 1 → `Primary`（槽位 0）；
   - 光柱 2..N → `Auxiliary`（槽位 1..N-1）；
   - 仅装饰用途的光柱才用 `VisualOnly`；
6. 返回当前盾牌的 `rangeScale / widthScale / coneLengthScale`；
7. 没有盾牌时返回 `false`，让 LBTD 使用默认枪灯。

盾牌模型查找、偏移设置、光柱数量/间距和盾牌 UI 仍由第三方模组维护。

---

## 5. 对外 C API 设计

### 5.1 导出方式

在 `dk2_lightblind.dll` 中导出稳定的 C ABI 函数（`.def` 或 `__declspec(dllexport)`），第三方通过 `GetProcAddress` 获取：

```c
uint32_t LBTD_GetApiVersion(void);
bool LBTD_GetApiV1(LBTD_ApiV1* out);
```

不在 API 中暴露：

- `Lights_Show` 地址或内部函数；
- `LightStyle` 内存布局；
- `BlindLightSource`、`BlindStateMachine`、`BlindController` 等内部类型。

### 5.2 数据类型（建议草案）

所有跨 DLL 类型使用固定宽度整数、普通 POD 和固定数组，不允许 `std::string`、`std::vector`、虚函数或引用。

```c
#define LBTD_LIGHT_API_VERSION 1u
#define LBTD_MAX_EMITTERS_PER_TROOPER 5u
#define LBTD_MAX_EXTRA_EMITTERS 4u
#define LBTD_MAX_PROVIDERS 4u

typedef struct LBTD_Vec3 {
    float x;
    float y;
    float z;
} LBTD_Vec3;

typedef enum LBTD_EmitterKind {
    LBTD_EMITTER_PRIMARY = 0,
    LBTD_EMITTER_AUXILIARY = 1,
    LBTD_EMITTER_VISUAL_ONLY = 2
} LBTD_EmitterKind;

typedef struct LBTD_LightEmitterV1 {
    uint32_t slot;              /* 0 = 主灯，1..4 = 额外灯头 */
    uint32_t kind;              /* LBTD_EmitterKind */
    LBTD_Vec3 origin;           /* 世界坐标，米 */
    LBTD_Vec3 direction;        /* 世界方向，核心归一化 */
    float rangeScale;           /* 默认 1.0，非法按 1.0 */
    float widthScale;           /* 默认 1.0，非法按 1.0 */
    float coneLengthScale;      /* 默认 1.0，非法按 1.0 */
    uint32_t reserved;
} LBTD_LightEmitterV1;

typedef struct LBTD_TrooperLightSetV1 {
    uint32_t structSize;        /* sizeof(LBTD_TrooperLightSetV1) */
    uint32_t flags;
    uint32_t emitterCount;      /* 有效条目数，最大 5 */
    uint32_t reserved;
    LBTD_LightEmitterV1 emitters[LBTD_MAX_EMITTERS_PER_TROOPER];
} LBTD_TrooperLightSetV1;

/* flags */
/* bit 0: 外部声明该队员拥有外部灯光来源；即使枪械本身没有 hasLaser 也可进入灯光状态。
   如果 v1 第一阶段尚未实现无原生枪灯补灯，可先不使用该位。 */
#define LBTD_LIGHT_SET_EXTERNAL_SOURCE 0x00000001u

typedef bool (*LBTD_QueryTrooperLightsFnV1)(
    void* context,
    uint32_t trooperId,
    int32_t nowMs,
    LBTD_TrooperLightSetV1* outSet);

typedef void* LBTD_LightProviderHandle;

typedef struct LBTD_ApiV1 {
    uint32_t structSize;
    uint32_t apiVersion;
    uint32_t maxEmittersPerTrooper;
    uint32_t maxAuxiliaryEmitters;

    LBTD_LightProviderHandle (*registerProvider)(
        uint32_t priority,
        const char* name,
        LBTD_QueryTrooperLightsFnV1 fn,
        void* context);

    void (*unregisterProvider)(LBTD_LightProviderHandle handle);
} LBTD_ApiV1;
```

### 5.3 调用约定

- provider 回调只在游戏客户端主线程、LBTD 的灯光更新阶段调用；
- `nowMs` 为当前 `GameCommon::m_gameTime`，可用于外部缓存；
- 每次调用最多查询一次，LBTD 不递归调用 provider；
- 回调必须快速返回，不得阻塞、不得进行长时间文件 IO、不得调用会重入 LBTD 的功能；
- 回调返回值：
  - `false`：本队员无外部灯光，继续尝试下一个 provider 或回退枪灯；
  - `true` 且 `emitterCount > 0` 且通过校验：使用该组灯头；
  - `true` 但结构不合法：记录一次警告并忽略该 provider 本次结果，继续回退；
- `outSet->structSize` 必须由实现方填写；LBTD 读取前检查版本和尺寸；
- provider 注册/注销可以在启动或任务期间发生；注销后 LBTD 下一帧不再调用；已复制数据不会留下悬空指针；
- 同一队员最多只有一个 provider 的结果生效：按 `priority` 从高到低询问，第一个返回非空有效结果的 provider 获得该队员本轮灯组；低优先级 provider 本轮不再合并。
- 注册/注销的线程约定：provider 回调只在游戏主线程发生，但 `registerProvider` / `unregisterProvider` 本身也**必须在主线程调用**（第三方 DLL 加载线程里直接注册会有竞态）；不引入内部锁。
- 回放上下文：回放阶段也会查询 provider（用于渲染灯头位置），此时 `nowMs` 是回放时间轴而非实时游戏时间，第三方**不要用 `nowMs` 做缓存 key**，缓存按 `trooperId` 组织即可。
- provider 异常隔离：回调由 LBTD 的隔离调用层执行，调用前把输出结构清零并填入 `structSize`/容量，调用后只在成功返回且通过校验时复制数据。Windows 下用独立的 raw guard 函数配合 SEH 捕获访问违例，同时在 ABI 边界捕获 C++ 异常；发生异常时丢弃本次全部输出、清空该 provider 已缓存的灯组、把该 provider 标记为本次会话禁用（直到显式注销并重新注册），只记录一次错误日志，然后继续尝试下一个 provider 或回退默认枪灯。禁止每帧重试已经崩溃的 provider。该保护只能覆盖可恢复异常，不能保证兜底栈溢出、进程终止、死循环/阻塞、堆破坏或 provider 自己开线程导致的崩溃；绝对隔离需要独立进程，v1 不采用。
- 第三方必须在卸载自己的 DLL 前调用 `unregisterProvider`；DLL 被强行卸载、函数指针失效的情况由上述隔离层做最后兜底，不视为正常生命周期。

### 5.4 错误数据处理

LBTD 在调用 provider 前先将输出结构清零，并写入 `structSize = sizeof(LBTD_TrooperLightSetV1)`、`emitterCount = 0`。provider 返回 `false` 时完全忽略 `outSet` 内容，这不是错误。返回 `true` 后按以下规则处理：

**批次级校验（任何一项失败都丢弃整批结果，不采用其中任何灯头）：**

- `structSize != sizeof(LBTD_TrooperLightSetV1)`；
- `emitterCount > LBTD_MAX_EMITTERS_PER_TROOPER`；
- `slot` 不在 `0..4`，或同一批内 `slot` 重复；
- `kind` 不是三个枚举值之一，或出现多个 `PRIMARY`，或 `PRIMARY` 出现在非 0 槽位，或 `slot 0` 条目不是 `PRIMARY`。

`emitterCount == 0` 且返回 `true` 视为“本轮无外部灯头”，按无结果回退，不记错误。批次非法时丢弃本次结果并继续尝试下一个 provider 或回退默认枪灯；同一 provider 的同类非法数据只记录一次警告，不每帧刷日志。若同一 provider 连续多帧结构非法，可直接禁用该 provider 至重新注册，避免持续无效回调开销。

**单灯头数值校验（通过批次级校验后逐条处理）：**

- `origin` 必须是有限数且处于合理世界范围（建议绝对值不超过 `1e5` 米）；`origin` 非法的灯头直接丢弃。若被丢弃的是主灯，该队员回退默认枪灯并忽略本组额外灯头。
- `direction` 非有限、长度小于 `1e-4` 或数值异常时，不导致崩溃：回退为主灯方向；没有主灯方向时回退角色水平朝向。合法方向由 LBTD 归一化。
- `rangeScale`、`widthScale`、`coneLengthScale` 为非有限数、`<= 0` 或未填写时统一按 `1.0` 处理；数值合法的极端倍率仍由 LBTD 夹紧到现有范围：`rangeM` 2..50 m、`widthDeg` 10..179°、`coneLengthM` 0.5..20 m。
- 没有有效 `PRIMARY` 时忽略该组全部 `AUXILIARY`/`VISUAL_ONLY`，回退默认枪灯；不允许仅靠辅灯/视觉灯制造致盲。
- 未知 `flags` 位忽略；`reserved` 字段忽略且不参与决定逻辑。
- 只读取 `emitters[0..emitterCount-1]`，不读取未声明条目；LBTD 只把校验后的值复制到自己的固定数组，不保存 provider 返回的内存指针、字符串指针或回调上下文中的对象。

所有数据错误都只影响该 provider 当次结果：最坏情况回退默认枪灯，不能导致 LBTD 崩溃或改变其他队员的逻辑状态。外部结构体布局、C++ 对象、异常和越界写入不属于数据校验能修复的范围，由 5.3 的调用隔离和第三方契约约束。

---

## 6. 内部数据流与判定规则

### 6.1 数据流

```text
外部 provider
    ↓ 每帧复制
LBTD ExternalLightSet（按 ownerId 固定数组缓存）
    ↓
Lights 层：
    Primary    -> 现有主灯渲染路径（Spot + Glow + Cone + 阴影）
    Auxiliary  -> 额外光晕/光锥精灵 + 进入 Blind 候选
    VisualOnly -> 额外光晕/光锥精灵，仅渲染
    ↓
BlindLightRegistry：
    Primary / Auxiliary 各自拥有 emitterId + ownerId
    VisualOnly 不进入
    ↓
BlindObservationCollector：
    对每个存活目标：
        主灯走原有几何/LOS/眼神/余光/背身惊动
        只有主灯已有命中时，检查同 owner 的辅灯是否覆盖目标
        记录主灯命中 + 覆盖的辅灯 emitterId
    ↓
BlindStateMachine：
    主灯决定 direct/glance、best hit、anyStrobe、晕眩时长基础值
    辅灯只增加 activeLights 和拟真照度累加
    多灯倍率 -> boostedMs
    原有概率判定仍每目标每次新暴露只执行一次
    ↓
BlindEffectExecutor：
    喊话、投降、退避、压制、CmdStun、CmdPinned、日志
```

### 6.2 概率与判定规则

**只能由主灯触发或决定：**

- 目标是否被照到；
- 直射眼睛 vs 余光；
- `glanceUsed_` 预算消耗；
- `best hit`（距离、命中类型、距离衰减）；
- 背身惊动；
- 放下武器喊话候选；
- 适应触发（`anyStrobe` 跟随主灯/所属队员状态）；
- 投降、退避、喊话、压制等随机掷骰。

**辅灯可以影响：**

- `activeLights` 计数：
  - 同一灯头在本帧或上一帧内只计一次（`LightHitTracker` 现按帧号判定活跃，不用游戏时间窗口，见 `LightHitTracker.h` 2027-01-02 的改动）；
  - 同一队员不同辅灯头分别计数；
- 多灯叠加倍率：
  - 沿用 `LightStackMultiplier` 和 `blindStackPct`；
  - 默认每个额外有效灯头 +50%，最高 3.0x；
- 拟真白天室外照度：
  - 辅灯按其自身 origin/distance/lateral/faceCos 计算贡献并加入照度累加；
  - 只有主灯命中且辅灯覆盖目标时才加入。

**辅灯不会：**

- 增加独立的 `TargetHit`；
- 改变 `best hit`、`glance`/`direct` 结果；
- 增加任何随机判定次数；
- 增加夹角夹击加成；
- 单独触发背身惊动或放下武器喊话；
- 消耗额外 `glance-budget`。

### 6.3 多灯跟踪（LightHitTracker）

- `LightHit` 记录 `emitterId` 而不是 `trooperId`；
- 同一 `emitterId` 重复命中只刷新帧号，不新增来源；
- 不同 `emitterId` 即使 `ownerId` 相同，也分别计数；
- 同一帧/相邻帧窗口内的来源数继续受 `kLightHitSlots` 限制；
- 建议把 `kLightHitSlots` 从 4 提高到 8，以容纳“主灯 + 4 辅灯”并保留旧记录余量；注意这会使 `BlindTargetState` 中该数组体积翻倍，确认状态存储容量与内存布局可接受，单测同步覆盖 8 槽场景；
- 时间回退/回放跳转仍清空所有来源记录；
- 旧单灯行为保持不变：普通队员只有一个 emitterId，计数结果与原逻辑一致；
- 对应更新测试：
  - 同一 emitter 重复命中 -> 1 个来源；
  - 同一 owner 两个 emitter -> 2 个来源并叠加倍率；
  - 不同 owner 多灯 -> 原有叠加；
  - 时间回退清理；
  - 倍率封顶。

### 6.4 回放、音频与 UI

- 回放 `era.vlasers.lightsfx` 仍按队员记录开关/常亮/爆闪，不记录每个灯头；回放时灯头位置重新由 provider 提供；
- 如果回放时 shield patch 未加载或 provider 未返回，主灯回退默认渲染，额外灯头消失，不破坏回放状态；
- 语音、开关音、过热、自动聚光、交战自动触发仍按队员逻辑处理；
- 不为每个灯头单独播放开关音或语音；
- 现有设置项、UI 按钮、每队员开关仍只控制所属队员的整个灯组。

---

## 7. 渲染设计

### 7.1 主灯

- 继续使用现有 `Lights.cpp` 的 `Tracked` 路径：
  - Spot `Light_Client`；
  - Glow；
  - Cone；
  - 阴影；
  - 颜色、亮度、闪烁、聚光、频闪相位。

### 7.2 辅灯 / 视觉灯

- 每个队员额外增加固定槽位的渲染记录（最多 4 个额外灯头）；
- 使用现有 `dk2ml_vlasers_glow` / `dk2ml_vlasers_cone` 模板创建额外光晕/光锥精灵；
- 不创建额外的带阴影 `Light Spot`，控制性能；
- 跟随主灯的颜色、亮度闪烁、频闪相位、聚光宽度/长度；
- 位置和方向来自外部 emitter；
- 主灯关闭/频闪熄灭阶段/队员删除/任务切换时隐藏或销毁；
- 模板缺失时只禁用额外渲染，不影响辅灯的判定数据；主灯照常工作；
- 视觉灯与辅灯使用同一套额外精灵渲染，但仅辅灯进入致盲/多灯逻辑。

### 7.3 性能限制

- 每队员 1 主灯 + 最多 4 个额外灯头；
- 额外渲染使用固定数组，不每帧 new/delete；
- 辅灯覆盖检查只做距离/光锥计算；
- 距离主灯 <= 0.5m 且光束方向一致（夹角 < 15°）的辅灯复用主灯 LOS，不增加射线；
- 横向偏移大、方向不一致或更远的辅灯才单独调用视线检测；
- 每帧不新增 `EachHuman` 遍历；外部查询只在现有灯光更新路径中按已处理的友军触发；
- 没有 provider 时零额外开销。

---

## 8. 现有代码改动映射

按模块职责，不把逻辑堆到 `Plugin.cpp`：

1. **外部 API 模块**（建议新目录 `src/integration/` 或 `src/lights/` 下独立文件）：
   - `LightApi.h`：公开 C ABI 类型与导出函数声明；
   - `LightApi.cpp`：版本查询、provider 注册/注销、优先级队列、数据校验和固定数组缓存；
   - 只做接口和复制校验，不做致盲判定和渲染。

2. **`BlindModels.h`**：
   - `BlindLightSource` 增加 `emitterId`、`ownerId`、`kind`/`primary`；
   - `TargetObservation` 增加辅灯贡献信息（至少 emitterId、距离、横向偏移、faceCos）；
   - 视觉灯不进入该结构。

3. **`BlindObservation.h/.cpp`**：
   - `BlindLightRegistry` 按 `emitterId` 存 Primary/Auxiliary，不再按 `trooperId` 覆盖；
   - 收集主灯命中；主灯命中后遍历同 owner 的辅灯做射程/光锥覆盖检查；
   - 0.5m 内且方向一致复用主灯 LOS，否则独立 LOS；
   - 记录辅灯的照度贡献，不让辅灯进入主灯命中/背身惊动逻辑；
   - `LoggedLight`（灯开关音效状态记录）仍按主灯/ownerId 维护，**辅灯不注册 LoggedLight**，避免开关音重复触发和状态错乱；`backAlerts` 同样只由主灯产生。

4. **`LightHitTracker.h`**：
   - `LightHit` 字段改为 `emitterId`；
   - `kLightHitSlots` 酌情升到 8；
   - 更新单测和注释。

5. **`BlindStateMachine.cpp`**：
   - `activeLights` 从 `obs` 提供的主灯 + 覆盖辅灯 emitterId 列表记录；
   - `OutdoorDayFactor` 接受辅灯照度贡献；
   - `best`、`glance`、`anyDirect`、`anyStrobe` 仍只由主灯命中决定；
   - 适应、多灯、倍率逻辑保持原公式。

6. **`BlindEffectExecutor.cpp` / effect 模块**：
   - 随机判定保持不变，辅灯不增加掷骰次数；
   - 日志输出区分主灯和辅灯有效数量/倍率，便于验证。

7. **`Lights.cpp` / `Lights.h`**：
   - 保留主灯渲染路径；
   - 增加每队员额外灯头精灵槽位和清理；
   - 在主灯渲染入口接入 provider 查询和外部灯头列表（或由上游 `Lasers.cpp` 传入）。

8. **`Lasers.cpp` / 外部灯光可用性（分阶段）**：
   - 第一阶段可先支持“已有灯光上的坐标/样式覆盖”，无灯手枪仍由外部模组保持补灯方案；
   - 第二阶段实现 `LBTD_LIGHT_SET_EXTERNAL_SOURCE`，让无原生 `hasLaser` 的枪械也能由 LBTD 自己创建逻辑灯光状态，第三方不再需要临时改共享枪械模板的 `hasLaser`。

9. **CMake / 导出**：
   - 给 DLL 增加公开导出函数（`.def` 或 `__declspec(dllexport)`）；
   - 不影响现有 `DK2ML_PluginInit` 导出。

10. **文档**：
    - 本文件作为设计文档；
    - 实现后更新 `README.md`、`GAME_INTERNALS.md`，说明稳定契约和已知限制。

---

## 9. 分阶段实施建议

### Phase 1：最小可用 API + 三层灯模型

Phase 1 内部再拆两步，把风险最高的部分独立出来：

- **1a：Primary 坐标覆盖 + VisualOnly（先做）**
  - 导出 `LBTD_GetApiVersion` / `LBTD_GetApiV1`；
  - provider 返回的主灯覆盖默认枪灯坐标/样式倍率，`VisualOnly` 纯渲染；
  - `VisualOnly` 不触碰任何判定数据流，风险最低，可先行验证渲染、清理和回放表现；
  - 无灯手枪暂时仍可由第三方保持自己的补灯方案。
- **1b：Auxiliary 叠加（后做）**
  - 辅灯是唯一改动核心判定数据流（`BlindObservationCollector` / `BlindStateMachine` / `LightHitTracker`）的部分，单独成步、独立可回退；
  - 实现主灯判定不变、辅灯多灯叠加、拟真照度贡献；
  - 保持现有枪灯逻辑不变；
  - 让盾牌补丁把原来的 hook `Lights_Show` 迁移到 provider（或保留回退）。

### Phase 2：外部灯光来源与清理

- 实现 `LBTD_LIGHT_SET_EXTERNAL_SOURCE`，允许 LBTD 为没有原生枪灯的队员创建灯光状态；
- 第三方不再修改 `EqpFirearm_Template::hasLaser`；
- 若有多 provider 冲突，按优先级和单队员唯一结果规则处理。

### Phase 3：可选增强

- 开放只读基础样式查询（如果外部需要根据 LBTD 当前参数做自定义 UI）；
- 多 provider 合并策略（目前建议一队员只取最高优先级有效 provider，避免复杂冲突）；
- 外部多灯头的独立开关/独立频闪（如果未来确实需要，需要把状态、过热、回放升级到 emitter 级，属于大改）。

---

## 10. 兼容性与风险

- 第三方旧版仍可用特征码 hook 运行，但未来不再保证其二进制扫描命中；
- 新 API 使用 `structSize`、`apiVersion` 和 feature flags，破坏性修改必须升版本；
- 主灯/辅灯/视觉灯的所有外部数据每帧复制，不使用回调返回的指针做持久保存；
- 任何 provider 的可恢复异常、空数据、非法数据都按 no-op/回退处理，保持 LBTD 最坏情况 fail-open；访问违例/C++ 异常由隔离调用层捕获后禁用该 provider，但进程级崩溃、死循环和堆破坏无法在进程内兜底；
- 多灯头完全叠加到 3.0x 时需要关注平衡性，因为 `blindStackPct` 是现有设置项，默认 50%；注意 1 主灯 + 4 辅灯 = 5 个灯头，按默认 +50% 计算恰好是 +200% = 3.0x，单盾牌即可撞满上限。建议 v1 内部就为同 owner 辅灯使用单独的增量系数（例如每辅灯 +25% 而非 +50%），只改内部默认、不改 API 语义，避免实测过强后再动行为定义；如果后续发现仍过强，可以只调整同 owner 的增量或单独设置上限，不改变 API 语义；
- 视觉灯不进入 blind 列表，避免“装饰越多判定越强”；
- 辅灯的照度贡献和 LOS 复用是性能与现实的折中，需通过游戏内日志和帧率验证。

---

## 11. 验证清单

实现后至少需要验证：

- 无 provider / provider 版本不匹配：与旧版普通枪灯完全一致；
- 单主灯：行为与当前发布版本一致；
- 主灯 + 1/2/4 个辅灯：
  - 主灯命中且辅灯覆盖：`activeLights`、`boostedMs` 正确增加；
  - 辅灯未覆盖/被墙挡：不增加；
  - 同一 emitter 重复帧不重复计数；
  - 同一 owner 不同 emitter 正常叠加；
- 视觉灯：
  - 不产生任何日志中的命中/跳过、不改变倍率、不改变随机概率；
- 概率：
  - 投降、退避、喊话、压制、背身惊动仍然每目标每次新暴露只触发一次；
- 视线：
  - 主灯被墙挡时辅灯不得单独造成致盲；
  - 近距且方向一致的辅灯 LOS 复用正确，横向偏移/方向不一致或远距辅灯独立 LOS 正确；
- 上限：
  - 多盾场景（总灯头数 > 32）下主灯优先准入正确，任何队员的主灯都不被辅灯挤出；
  - 辅灯不注册 `LoggedLight`，开关音不重复、状态不错乱；
- 状态：
  - 开关、常亮/爆闪、过热、死亡、任务切换时所有额外灯头正确隐藏/销毁；
  - 回放保存/加载不崩、不重复致盲；
- provider：
  - 返回 false 回退枪灯；
  - 缺少 primary、重复 slot、NaN、超量、非法倍率被安全忽略；
  - provider 回调抛出 C++ 异常/触发访问违例后，该次数据被丢弃、provider 被禁用且 LBTD 回退枪灯继续运行；
  - 注销/重新注册后无悬空回调；
- 性能：
  - 多个队员同时开盾牌灯时无新增每帧堆分配、无额外 `EachHuman`、帧率无明显下降；
  - 记录每帧独立 LOS 射线次数（远距/横向偏移辅灯），确认最坏情况（多兵多目标全命中）的射线量可接受；覆盖检查本身是纯数学，天然只在主灯命中时执行，但独立 LOS 是真实射线，需要实测数据。

---

## 12. 最终结论

采用 **1 主灯 + 最多 4 个额外灯头（辅灯/视觉灯共用槽位）** 的三层模型：

- **主灯负责所有判定与概率**；
- **辅灯真实参与现有多灯叠加和拟真照度，不额外掷概率**；
- **视觉灯只负责渲染**；
- 外部通过版本化 provider API 传入世界坐标、方向和样式倍率；
- LBTD 内部负责渲染、致盲、多灯、音频、回放、清理和失败降级；
- 核心不出现盾牌专用逻辑，第三方继续维护盾牌挂点、偏移、数量/间距和 UI。

这套方案同时满足现实性、代码可维护性、第三方扩展性和最坏情况 fail-open。
