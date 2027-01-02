Workshop 更新日志（新条目置顶；中文在上、英文在下；只写用户可见变化）

---

更新于：2027 年 1 月 2 日

中文

- 新增 “经典 / 拟真” 两种致盲算法（默认拟真）：白天按屋顶区分室内外，室内约 6 折、露天仅直射眼睛有效；加入距离与偏离光束中心衰减、多灯叠加与不同方向夹角加成、暗适应、近距离后像、中心凝视及冷白/暖红差异；屋顶数据不可用时自动回退经典。
- 新增 “音频” 设置分类：可分别关闭灯光开关音、致盲惨叫、背身惊叫和放下武器喊话；语音与开关音改为按发声者位置三维播放。
- 改进放下武器喊话：改为由实际用灯照到敌人、视线无遮挡且在 10 米内的队员自动喊话，不同队员各自冷却（同一队员 2 秒冷却、喊话覆盖 1.2 秒）；新增第 5 条英文语音，5 条语音采用洗牌袋随机，每轮都会轮到且不会立即重复；被喊话覆盖的敌人投降概率为 2 倍。
- 调整普通敌人被灯光致盲后的默认投降概率为 4%（被放下武器喊话覆盖时为 8%），可在设置中调整。
- 回放支持语音与灯光开关音按原始位置重放，并记录和重放每名队员灯光的开关、常亮、频闪状态；修复部分即时回放中灯光、语音和声音不重放的问题。
- 修复多灯叠加在低帧率、卡顿或暂停时可能随机失效的问题；现在按帧判定，连续帧内照到同一目标的灯都会计入叠加。
- 概率类设置（投降、退避、喊叫等）现在支持小数百分比（0.01% 精度），此前小数部分会被忽略。

English

- Added Classic and Realistic blind algorithms (Realistic by default): daytime uses roof data to distinguish indoors from outdoors, with about 60% effect under a roof and only direct eye hits outdoors; added distance and off-center falloff, multi-light stacking and angle bonus, dark adaptation, close-range afterimage, center gaze and cool/warm light differences; falls back to Classic when roof data is unavailable.
- Added an Audio settings category to turn off the light switch click, blind cries, back-alert shouts and drop-weapon shouts separately; voices and switch clicks now play in 3D at the speaker's position.
- Improved the drop-weapon command: only a trooper whose light actually reaches the enemy with clear line of sight and within 10 m shouts, with per-trooper cooldowns (2 s cooldown and a 1.2 s cover window for the same trooper); added a fifth English voice clip and a shuffled bag so all five clips play once per cycle with no immediate repeat; enemies covered by a shout roll 2x the surrender chance.
- Adjusted the default surrender chance for regular enemies dazzled by a light to 4% (8% when covered by a drop-weapon shout), adjustable in settings.
- Replays now restore voice clips and switch clicks at their original positions, and record/replay each trooper's light on/off, steady and strobe state; fixed some instant replays where light states, voices and sounds were not replayed.
- Fixed multi-light stacking randomly failing at low frame rates, during lag or pauses; stacking is now judged per frame, so lights hitting the same target within consecutive frames all count.
- Chance-based settings (surrender, retreat, shouts, etc.) now support fractional percentages (0.01% resolution); fractional parts were previously ignored.

---

更新于：2027 年 1 月 1 日

中文

- 新增 “自动聚光”：战术灯亮起时，若最近可见目标距离达到设定值（默认 8 米），光束会自动收窄并延长射程（默认约 25°/18 米）；近距离或没有可见目标时恢复宽光；无需快捷键，可调距离或关闭。
- 新增 “智能自动模式（Smart auto）”：单个远距离目标使用常亮；多个目标或 6 米内近距离目标使用频闪/随机频闪；每次交战只选择一次，原 Auto 的纯随机逻辑保持不变。
- 新增 “频闪过热”：持续频闪会积热，默认连续 7 秒后过热并自动退回常亮，热量降到 35% 以下才能重新频闪（满热后约 3.9 秒）；常亮和激光不受影响；过热队员头顶会显示橙色警告标志；过热时长与冷却时间可调，也可关闭限制。
- 新增 “致盲适应与退避”：同一目标被持续频闪约 4 秒后触发视觉适应，当前眩晕结束后会有约 1 秒恢复窗口，期间不会被再次致盲，并按现有退避概率尝试脱离光束；适应时间与恢复窗口可调，也可关闭。

English

- Added auto beam focus: while the tactical light is on and the nearest visible target is at or beyond the focus distance (8 m by default), the beam automatically narrows and extends its range (about 25°/18 m by default); close targets or no visible target restore the wide beam; no hotkey needed, distance adjustable or can be disabled.
- Added Smart auto mode: a single distant target uses steady light; multiple targets or a target within 6 m use strobe/random strobe; the choice is made once per engagement, and the original Auto remains purely random.
- Added strobe heat limit: continuous strobing builds heat, overheating after 7 s by default and automatically falling back to steady light; strobing can resume only after heat drops below 35% (about 3.9 s from full heat); steady light and lasers are unaffected; an overheated trooper shows an orange warning marker above their head; heat capacity and cooling time are adjustable, and the limit can be turned off.
- Added visual adaptation and retreat: continuously strobing the same target for about 4 s triggers visual adaptation; after the current stun ends, the target gets a 1 s recovery window during which it cannot be re-dazzled and also rolls the existing retreat chance to break away from the beam; adaptation duration and recovery window are adjustable and can be disabled.

---

更新于：2027 年 1 月 1 日

中文

- 新增 “附近交火防御”：附近敌人朝该队员方向开火且视线未被墙体阻挡时，会自动触发交战行为；新增开关与触发半径设置，不会隔墙误触发。
- 新增 “致盲后退避”：普通敌人被灯光致盲后，默认有 20% 概率在眩晕结束后短暂逃跑，然后再恢复原行为；HVT 和已投降敌人不受影响，概率与持续时间可调。
- 修复通道或相邻房间里的队员被其他队员的防御触发带着一起闪灯的问题。
- 修复最新 Modloader 下人物右键轮盘不显示可见激光、红外激光、灯光和交战行为按钮的问题，现在可自动兼容。

English

- Added nearby-fire defense: a trooper's engagement behavior now starts when a nearby enemy fires toward them with a clear line of sight; added enable toggle and trigger radius settings, with no triggering through walls.
- Added dazzle retreat: regular enemies now have a 20% chance by default to briefly flee after recovering from a dazzle before returning to normal behavior; HVT and surrendered enemies are unaffected, and chance and duration are adjustable.
- Fixed corridor or adjacent-room troopers being triggered to strobe along with teammates by nearby-fire defense.
- Fixed missing per-trooper right-click wheel buttons (visible laser, IR laser, light and engagement behavior) on the latest Modloader; compatibility is now automatic.

---

更新于：2026 年 12 月 31 日

中文

- 优化了灯光致盲与瞄准触发检测的性能；在大地图、多盏灯同时开启时，帧率开销更低。
- 修复了战术灯从常亮切换到频闪时没有开关音效的问题；现在模式切换时会播放一次提示音，频闪过程中不会重复播放。

English

- Optimized light blinding and aim-trigger detection performance for lower frame overhead in large maps with multiple active lights.
- Fixed the missing switch sound when a tactical light changes from steady to strobe; it now plays once on mode change without repeating during each strobe flash.

---

更新于：2026 年 12 月 31 日

中文

- 新增开灯启动延迟：战术灯的亮起速度由突击射击天赋和军衔决定，天赋与军衔越高，灯亮得越快；可在设置中调整延迟或关闭。
- 灯光开关提示音现在与灯光实际亮起和熄灭同步，包括启动延迟。
- 缩小直射眼睛判定范围，光锥边缘命中更多按余光处理。
- 被灯光照到的敌人不再全部站着不动：被余光命中的敌人不再被压制；被直射眼睛的敌人约一半会被压制，其余敌人眩晕结束后会自行移动或寻找掩体。
- 修复已投降的 HVT 被击杀后仍提示 “目标已被逮捕” 的问题。

English

- Added tactical light start-up delay based on Assault Shooting skill and rank: higher skill and rank make the light activate faster; the slowest and fastest delays can be adjusted or disabled in settings.
- The light switch sound now follows when the light actually turns on and off, including the start-up delay.
- Reduced the direct eye-hit cone, so edge-of-cone hits are more often treated as glances.
- Dazzled enemies no longer all stand still: glance hits are no longer pinned, and direct eye hits are pinned about half the time; the rest can move or seek cover after the stun ends.
- Fixed killed surrendered HVTs still being reported as arrested.

---

更新于：2026 年 12 月 31 日

（无正文）

---

更新于：2026 年 12 月 30 日

- 新增 `Auto`、`Strobe`、`Random strobe` 三种交战行为模式；`Auto` 每次进入交战时随机选择 `Strobe` 或 `Random strobe`，随机爆闪默认在 14–18 Hz 间逐周期变化 / Added `Auto`, `Strobe`, and `Random strobe` behavior modes; `Auto` randomly picks `Strobe` or `Random strobe` each engagement, and random strobe varies between 14–18 Hz per cycle.
- 修复直射眼睛判定：眼睛位于灯光光锥内即算直射，余光只用于眼睛不在光锥内但身体仍被照到的情况 / Fixed direct eye-hit detection: eyes inside the light cone now count as a direct hit; glance only applies when the eyes are outside the cone but the body is still covered.
- 重新整理设置分类，把余光、眼睛判定、距离衰减等内部参数收进 `Light blinding - advanced`，常用项保留在上方 / Reorganized settings: internal geometry, timing and falloff options moved to `Light blinding - advanced`, with common options kept above.
- 新增 `Debug logging` 开关，默认关闭；关闭后不再写大量致盲、喊叫、投降和回放日志，错误与警告仍然保留 / Added `Debug logging`, off by default; normal blinding, shout, surrender and replay event logs are hidden unless enabled, while errors and warnings remain logged.

---

更新于：2026 年 12 月 30 日

- 模组独立为 Light Blind - Tactical Dazzle，改用独立设置目录，并支持自动迁移旧版设置及手动重新导入 / Standalone edition renamed to Light Blind - Tactical Dazzle with its own config directory, automatic migration from old settings, and manual re-import options.
- 新增多灯叠加：同一目标被多盏灯同时有效照射时，每多一盏灯增加 50% 致盲时长（可调，最高 3 倍）/ Added multi-light stacking: each additional effective light on the same target adds 50% blind duration (adjustable, up to 3x).
- 新增逮捕目标投降：HVT 等可逮捕目标被致盲后立即停止战斗并原地进入待逮捕状态；普通敌人每次新暴露默认 2% 概率投降并停在原地（可调，0 = 关闭）/ Added arrest-target surrender: arrest targets such as HVTs immediately stop fighting and enter a stationary arrest-ready state when dazzled; regular enemies have a 2% chance by default to surrender and stay in place on each new exposure (adjustable, 0 = off).

---

更新于：2026 年 12 月 30 日

- 新增多灯叠加：同一目标被多个队友的灯同时有效照射时，每多一盏灯额外增加 50% 致盲时长（可调，0 = 关闭，最高 3 倍） / Multi-light stacking: each additional trooper light dazzling the same target adds 50% blind time (adjustable, 0 = off, capped at 3x)
- 新增逮捕目标投降：HVT 等可逮捕目标被灯光致盲后立即结束当前行动并进入已投降/可逮捕状态，可直接逮捕无需近战；普通敌人每次新暴露默认 2% 概率投降（可在设置调整，0 = 关闭） / Arrest targets (HVT) now surrender right after being dazzled: current actions end and they become ready to arrest without melee; regular enemies have a 2% chance to surrender on each new exposure (adjustable, 0 = off)

---

更新于：2026 年 12 月 30 日

- 新增喊叫语音：新致盲默认 25%（两段惨叫随机）、背身惊动默认 45%（三段喊叫随机），不会连续重复；全局间隔 2.5 秒、同一敌人 8 秒；敌人死亡时声音立即停止 / New shout voices: 25% on a new dazzle (two blind cries) and 45% when alerted from behind (three shouts), no immediate repeats; 2.5 s global and 8 s per-enemy cooldown; the voice stops when the enemy dies
- 新增灯光开关提示音：手动开关灯光以及交战行为自动爆闪开始、结束时播放，持续频闪期间不重复 / New light switch click on manual toggle and when the automatic engagement strobe starts and stops; continuous strobing stays silent
- 致盲判定优化：增加距离预筛、已致盲目标降低视线复查频率；修复敌人被墙遮挡时背身惊动计时仍被刷新、露出后漏掉惊动的问题 / Faster blinding checks (distance prefilter, less frequent line-of-sight rechecks for already-lit targets); fixed back alerts being skipped when the enemy was briefly behind cover
- 修复插件初始化时可能访问未解析游戏全局的问题；优化瞄准判定与回放开关查询 / Fixed a possible crash during plugin initialization from unresolved game globals; faster aim checks and replay switch lookup
- 移除新致盲时的短促耳鸣音效 / Removed the short tinnitus ring on a new dazzle

---

更新于：2026 年 12 月 30 日

- 暂时关闭惊慌乱射：致盲时敌人不再随机开枪，Modloader 菜单中移除了相关设置项 / Panic fire temporarily disabled: blinded enemies no longer fire randomly, and its menu options are removed
- 致盲功能用到的游戏内部符号改为按 PDB 名称绑定并集中管理，不再使用写死的偏移；游戏更新后若缺少某个符号，只会跳过对应的小功能，其余致盲效果照常工作 / Blind feature internals now resolve by PDB name in one place instead of hardcoded offsets; if a symbol is missing after a game update, only that part is skipped and the rest keeps working

---

更新于：2026 年 12 月 29 日

- 灯光致盲：常亮每次暴露致盲一次，频闪持续致盲，支持余光与距离衰减 / Tactical lights stun enemies: steady dazzles once per exposure, strobe re-dazzles, glances and distance falloff supported
- 背身被照时惊动敌人（可设置） / Back-lit enemies are alerted and investigate the light (adjustable)
- 灯光开关与交战自动爆闪开始/结束的开关提示音，持续频闪不重复播放 / Switch click on light toggles and when the automatic engagement strobe starts or stops; continuous strobe stays silent
- 惊慌乱射、喊叫、队友致盲与护目镜选项 / Panic fire, shouts, optional teammate blinding with goggles
- 所有致盲相关设置均可在 Modloader 菜单调整；设置保存在 light_blind\settings.ini，并可一键复制原版设置 / Modloader options for all blinding settings; settings live in light_blind\settings.ini with a button to copy the original mod's settings

---

更新于：2026 年 12 月 29 日

Light Blind fork

- Tactical lights now stun enemies looking into them: steady light dazzles once per exposure, strobe re-dazzles, glances and distance falloff supported
- Panic fire: blinded gunmen can fire wildly in a random direction instead of being stunned
- Optional teammate blinding with a goggles rule (ignore glances, half duration on a direct eye hit)
- Add Modloader options for all blinding settings; settings now live in light_blind\settings.ini with a button to copy the original mod's settings
