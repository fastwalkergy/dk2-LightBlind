# Light Blind - Tactical Dazzle

## 中文

Door Kickers 2 模组：**era's Lights and Lasers** 的 Light Blind 改版——在保留原版激光、战术灯和交战行为的基础上，让战术灯真正能够致盲敌人。

> **需要 Door Kickers 2 Modloader（dk2ml）**：<https://github.com/gabrweu/doorkickers-modloader/releases>。未安装 Modloader 时本模组不会加载；启用后必须完全退出游戏并重新启动。

### 汉化

可以订阅 [Translation Framework（dk2_i18n）](https://steamcommunity.com/sharedfiles/filedetails/?id=3864897450) 模组。

### 原版功能（全部保留）

- 可见激光、红外激光（随夜视切换）与战术灯
- 按枪械自定义激光/灯光位置、颜色、亮度、粗细、光点、光锥、光晕等
- 交战行为：瞄准或射击目标时自动开启激光/灯光，支持常亮与频闪
- 人物右键菜单按钮（可见/红外激光、灯光、交战行为）：在 Modloader API 4 上使用原生轮盘按钮，在 API 3 上自动回退到原版 `gui/vlasers_unit.xml` 菜单项；若仍不显示可查看 `dk2ml.log` 中的按钮绑定日志
- 所有设置可在 Modloader 菜单中调整，也可在游戏中按 `Esc` 打开专属设置窗口

### Light Blind 新增内容

用战术灯照射敌人眼睛时，会施加原版闪光弹的眩晕效果：

- **常亮灯光**：每次暴露致盲一次；交战行为的 **频闪** 会在光束持续照眼时反复致盲
- **余光**：频闪灯光出现在敌人视野中但光束未命中眼睛时，造成部分致盲，每次闪光窗口内限定目标数量
- **致盲算法**：设置中提供「经典 / 拟真」选项，默认「拟真」。经典使用标准公式；拟真白天用游戏自带的屋顶数据区分室内外：屋顶下（室内）约 6 折，露天只保留直接照眼（余光无效），多灯照度相加，按 1.8 米参考距离和偏离光束中心衰减，自动聚光会提高中心光强；此外还模拟夜/暗处首次闪光的暗适应加成、近距离首次直接照眼的后像、中心凝视略强、冷白略强/暖红略弱；屋顶数据不可用时自动回退到经典公式
- **距离衰减**：默认 2 米内满时长，灯光射程边缘剩 40%
- **多灯叠加**：同一目标被多个队友的灯同时有效照射时，每多一盏灯额外增加 50% 致盲时长（可调，0 = 关闭，最高 3 倍；只统计真正照到目标的灯）；多盏灯从不同方向夹击时另有角度加成（最高 +25%，标准与拟真模式均生效，`Extra blind per extra light %` 为 0 时关闭）
- **背身惊动**：灯光照到背对的敌人时会惊动它，使其转身调查灯光来源（可关闭）
- **喊叫**：只在新暴露/新致盲时判定，正面默认 25%、背身惊动默认 45%，分别从两段、三段语音中随机且不连续重复；全局至少间隔 2.5 秒、同一敌人至少间隔 8 秒；语音按发声者的实际位置进行三维播放
- **放下武器喊话**：新的灯光命中敌人时（直射或余光均可），只有实际用灯照到该敌人、视线无遮挡且距离该敌人 10 米内的开灯队员才会自动从 5 条随机英文语音中喊出放下武器命令（洗牌袋伪随机，每轮 5 条都会轮到，不会连续重复）；已投降或仍处于致盲中的敌人不重复喊；同一队员 2 秒内最多喊一次，一次喊话覆盖该队员 1.2 秒内的新命中并共享 2 倍投降概率加成；不同队员各自冷却、互不共享喊话效果；可在设置中开关
- **音频开关**：设置中新增「音频」分类，可分别关闭灯光开关音、致盲惨叫、背身惊动喊叫和放下武器喊话；关闭音效只静音，不改变对应的玩法判定
- **回放音频**：语音与灯光开关音会随任务记录写入回放文件，观看回放时按原时刻、原片段和原发声位置重放；旧回放没有音频数据时保持静音
- **队友致盲与护目镜**：默认只致盲敌人；开启队友致盲后，队友可佩戴护目镜，免疫余光且直射眼睛时长减半
- **逮捕目标投降**：HVT 等可逮捕目标被灯光致盲后会立即停止战斗并原地切换到待逮捕状态，可直接下达逮捕，不必近战；普通敌人每次新暴露默认有 4% 概率投降并停在原地，若本次命中被“Drop your weapon!”喊话覆盖则按 2 倍（默认 8%）判定（可调，0 = 关闭）
- **致盲后退避**：普通敌人每次新暴露被致盲时，默认有 20% 概率在眩晕结束后短暂逃跑约 2 秒，然后恢复原行为（可调或关闭）；HVT、已投降/被逮捕目标和队友不参与，相关游戏行为不可用时自动禁用
- **附近交火自动防御**：交战行为除了瞄准或开火外，附近敌人朝这边开火且视线未被墙阻挡时也会自动启动（默认半径 12 米，可调或关闭）；沿用原来的自动/常亮/频闪模式与保持时间
- **音效**：灯光实际开启/关闭时以及交战自动爆闪开始与结束时播放开关提示音；持续频闪不重复播放
- **开灯响应速度**：战术灯从按下到实际亮起有短暂启动延迟，由队员的突击射击（Assault Shooting）天赋与军衔决定，天赋/军衔越高开灯越快（默认 0.30–0.08 秒，可调或关闭）；每名队员的延迟在任务开始时计算一次并缓存
- **自动聚光**：灯亮时若最近可见目标距离达到设定值（默认 8 米），光束自动收窄并延长射程（默认约为 25°/18 米）；近距离或没有可见目标时恢复宽光；无需快捷键，可关闭或调整距离
- **智能自动模式（Smart auto）**：单个远目标使用常亮；多个目标或 6 米内近目标使用频闪/随机频闪（50/50，沿用 Auto 的随机选择）；每次交战只选择一次，原 Auto 的纯随机逻辑保持不变
- **频闪过热**：战术灯持续频闪会积热，默认连续 7 秒后过热并自动退回常亮，直到热量降到 35% 以下才能重新频闪（满热后约 3.9 秒）；正常常亮和激光不受影响；过热队员头顶会显示一个小型橙色警告标志，可关闭该限制
- **致盲适应与退避**：同一目标被持续频闪约 4 秒后触发视觉适应，当前眩晕结束后会有约 1 秒恢复窗口，期间不会被再次致盲，并按现有退避概率尝试脱离光束（可关闭适应或调长时间）

默认致盲时长 1.5 秒，将「灯光致盲 / Light blinds」设为 0 可关闭全部致盲效果。其余参数（余光比例、朝向角、眼睛命中半径、距离衰减、喊叫、背身惊动、多灯叠加加成、普通敌人致盲投降概率、致盲后退避概率与时长、附近开火防御半径、频闪过热与视觉适应参数等）均可在 Modloader 设置中调整。

### 安装

1. 安装 Door Kickers 2 Modloader（dk2ml）：<https://github.com/gabrweu/doorkickers-modloader/releases>
2. 启用本模组后**完全退出游戏并重新启动**（模组菜单里的重启选项不会加载 DLL 模组）
3. 不要与原版 era's Lights and Lasers 同时启用，二者 Hook 同一段游戏代码

### 设置文件

本模组使用自己的 Modloader 配置目录：`dk2ml\dk2_lightblind\settings.ini`，不会读写原版或旧版 Light Blind 的设置文件。首次运行时会优先从旧版 Light Blind 的设置 `dk2ml\dk2_visible_lasers\light_blind\settings.ini` 迁移一份；若没有，再从原版 `dk2ml\dk2_visible_lasers\settings.ini` 复制。之后也可以随时用「Copy previous Light Blind settings / 复制旧版 Light Blind 设置」或「Copy the original mod's settings / 复制原版模组的设置」按钮重新导入对应来源。

---

## English

A Light Blind edition based on **era's Lights and Lasers** for Door Kickers 2: keeps all the original visible/IR lasers, tactical lights and Engagement behavior, and makes tactical lights actually blind enemies.

> **Requires the Door Kickers 2 Modloader (dk2ml)**: <https://github.com/gabrweu/doorkickers-modloader/releases>. The mod will not load without it; after enabling, quit the game completely and restart.

### Localization

You can subscribe to the [Translation Framework (dk2_i18n)](https://steamcommunity.com/sharedfiles/filedetails/?id=3864897450) mod for the Chinese localization.

### Original features (all kept)

- Visible lasers, IR lasers (switches with night vision) and tactical lights
- Per-gun laser/light position, color, brightness, beam thickness, dot, cone, lens glow, etc.
- Engagement behavior: automatically turn the laser/light on (steady or strobe) while aiming at or shooting a target
- Per-trooper laser/light/behavior buttons use Modloader API 4; on API 3 loaders the mod falls back to the legacy `gui/vlasers_unit.xml` waypoint menu. If they still don't show, check the button-binding lines in `dk2ml.log`.
- All options configurable in the Modloader menu, plus an in-game settings window opened with `Esc`

### Light Blind additions

Shine a tactical light into an enemy's eyes and it applies the game's own flashbang stun:

- **Steady light**: dazzles once per exposure; the Engagement behavior's **Strobe** keeps re-dazzling while the beam stays on the eyes
- **Glance**: a strobing light seen in view without the beam on the eyes gives a share of the blind, limited to a few targets per flash window
- **Blind algorithm**: choose **Classic** or **Realistic** in the settings (default: Realistic). Classic uses the standard formula. Realistic uses the game's roof data for daytime: under a roof the blind is about 60%; outdoors only direct eye hits count (glances are ignored), multiple lights add together, distance and off-center falloff apply, and auto focus boosts center intensity. It also models a dark-adaptation bonus on first flash in darkness, a short afterimage on close first direct hits, and slightly stronger center gaze and cool light (weaker warm/red); if roof data is unavailable it falls back to Classic
- **Distance falloff**: full duration within 2 m, 40% left at the light's range edge by default
- **Multi-light stacking**: each additional trooper light actually dazzling the same target adds 50% blind time (adjustable, 0 = off, capped at 3x); lights from different directions add an angle bonus up to +25%, in both standard and realistic modes, disabled when `Extra blind per extra light %` is 0
- **Back-lit alert**: a light covering an enemy's turned back alerts it and it turns to investigate the light (can be turned off)
- **Shout**: rolled only on a new exposure / new blind; 25% by default when dazzled and 45% when alerted by a light on the turned back, picked at random without immediate repeats from two blind cries / three shouts; global cooldown 2.5 s, 8 s per enemy; each clip is played in 3D at the speaker's position
- **Drop weapon command**: when a new light hit lands on an enemy (direct or glance), only the flashing trooper whose light actually reaches that enemy with clear line of sight and within 10 m automatically shouts a drop-weapon command using one of five random English voice clips (shuffled bag: every clip plays once per cycle with no immediate repeat); surrendered or still-stunned enemies are skipped; each trooper shouts at most once every 2 s, and one shout covers that trooper's new hits for 1.2 s and gives them the 2x surrender chance; troopers cool down separately and never share a shout's effect; adjustable in settings
- **Audio toggles**: a new Audio section lets you turn off the light switch sound, blind cries, back-alert shouts and drop-weapon shouts individually; muting only silences audio and does not change gameplay checks
- **Replay audio**: voice clips and light switch clicks are saved in the replay file and replayed at their recorded times and positions with the same clips; the recorded light on/steady/strobe state also drives the visible tactical light during playback; older replays without audio data stay silent
- **Teammates & goggles**: enemies only by default; when teammate blinding is enabled, teammates can wear goggles to ignore glances and take half the time from a direct eye hit
- **Arrest targets surrender**: an arrest target (HVT) dazzled by the light immediately stops fighting and switches to a stationary arrest-ready state, so it can be arrested without melee; regular enemies have a 4% chance by default to surrender and stay in place on each new exposure, or 2x that chance (8% by default) when covered by a Drop your weapon shout; adjustable, 0 = off
- **Retreat after dazzle**: a regular enemy dazzled on a new exposure has a 20% chance by default to briefly flee for about 2 s after its stun ends, then return to normal behavior (adjustable or off); HVT, surrendered/arrested targets and teammates are unaffected, and the feature disables itself if the needed game behavior is unavailable
- **Nearby fire defense**: the Engagement behavior also starts when an enemy fires nearby toward this side with a clear line of sight (12 m radius by default, adjustable or off), even if the trooper is not aiming or shooting; it keeps the same mode and hold time
- **Sound**: a switch click plays when the physical light turns on/off and when the automatic engagement strobe starts and stops; continuous strobing stays silent
- **Light switch response**: tactical lights take a brief moment to switch on, based on the trooper's Assault Shooting innate ability and rank: higher skill/rank switches faster (0.30–0.08 s by default, adjustable or off); each trooper's delay is computed once and cached at mission start
- **Auto beam focus**: while the light is on, a nearest visible target at or beyond the focus distance (8 m by default) automatically narrows the beam and extends its range (about 25°/18 m by default); close targets or no visible target keep the wide beam; no hotkey, adjustable or off
- **Smart auto mode**: one distant target stays steady; multiple targets or a target within 6 m use strobe/random strobe (50/50, reusing Auto's random choice); the choice is fixed per engagement and the old Auto stays purely random
- **Strobe heat limit**: continuous tactical-light strobing builds heat; by default after 7 s of continuous strobing the light overheats and falls back to steady on until heat drops to 35% (about 3.9 s from full heat); steady light and lasers are unaffected; an overheated trooper shows a small orange warning marker above their head, and the limit can be turned off
- **Visual adaptation and retreat**: continuously strobing the same target for about 4 s triggers visual adaptation: after the current stun ends there is a 1 s recovery window in which the target cannot be re-dazzled, and it rolls the existing retreat chance to break away from the beam; adaptation can be turned off or adjusted

Blinding lasts 1.5 s by default; set **Light blinds** to 0 to turn it off. Glance share, facing cone, eye-hit radius, distance falloff, shouts, back-lit alert, multi-light stacking bonus, regular-enemy surrender chance, retreat-after-dazzle chance/time, nearby-fire defense radius, strobe heat/adaptation settings and more are all adjustable in the Modloader settings.

### Installation

1. Install the Door Kickers 2 Modloader (dk2ml): <https://github.com/gabrweu/doorkickers-modloader/releases>
2. After enabling the mod, quit the game completely and start it again (the restart option in the Mods menu does not load DLL mods)
3. Do not enable this together with the original era's Lights and Lasers: they hook the same game code

### Settings file

This mod uses its own Modloader config directory: `dk2ml\dk2_lightblind\settings.ini`. It never writes to the original or old Light Blind settings files. On first run it migrates the old Light Blind settings from `dk2ml\dk2_visible_lasers\light_blind\settings.ini` if present, otherwise copies the original `dk2ml\dk2_visible_lasers\settings.ini`. Later, the **Copy previous Light Blind settings** or **Copy the original mod's settings** button re-imports from either source at any time.

---

## Credits & Acknowledgements

- Original project and code: **era (gabrweu)** — <https://github.com/gabrweu/doorkickers-visible-lasers>
- Light Blind - Tactical Dazzle: **GYXS (孤影)** — <https://github.com/fastwalkergy/dk2-LightBlind>

Many thanks to **era (gabrweu)** for creating and open-sourcing *era's Lights and Lasers*; this project would not exist without it.

- Original repository: <https://github.com/gabrweu/doorkickers-visible-lasers>
- Base commit: [`57fb1f5032fd2a736ca943ddc3cae090f99a4318`](https://github.com/gabrweu/doorkickers-visible-lasers/commit/57fb1f5032fd2a736ca943ddc3cae090f99a4318) — *add support for the new trooper-wheel button api* (2026-12-05)
- Original copyright notice is retained in `LICENSE` alongside this project's copyright notice (MIT License); the upstream license, attribution, the list of files unchanged from upstream and the separate notice for the vendored Door Kickers 2 Modloader SDK headers (`dk2ml/`) are kept in `LICENSE_UPSTREAM`.
