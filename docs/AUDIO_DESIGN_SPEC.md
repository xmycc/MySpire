# 《灰烬穹顶》原创暗黑奇幻音频设计规范（AUDIO_DESIGN_SPEC）

> **项目定位**：完全原创的暗黑奇幻 / 哥特 / 奥术 / 工业风格卡牌构筑音效体系（**Ashen Vault Soundscape**）。绝不引用、模仿或复用任何现有商业卡牌游戏的官方音频资产、旋律或命名。
>
> **目标平台**：Cocos2d-x（Win32 桌面端 + Android 移动端）。
>
> **资产规模**：**18 首 BGM 曲目**（Google Flow Music / Lyria 提示词就绪 + 18 首 DSP 无缝兜底循环）+ **55 个独立 SFX 音效**（全数 44.1 kHz Vorbis `.ogg` 程序化 DSP 精调合成）。

---

## 一、核心技术指标与编码规范

| 项目 | BGM（背景音乐） | SFX（战斗/界面/角色音效） |
|---|---|---|
| **容器与编码** | Ogg Vorbis (`.ogg`, `libvorbis`) | Ogg Vorbis (`.ogg`, `libvorbis`) |
| **采样率** | `44100 Hz`（严格统一，防止 Android/Win32 重采样爆音） | `44100 Hz` |
| **声道** | Stereo（双声道，2ch） | 居中瞬态打击/UI/卡牌用 Mono（1ch）；空间/元素/房型用 Stereo（2ch） |
| **目标响度** | **-14.0 LUFS**（EBU R128 双遍 `loudnorm=I=-14:TP=-1.5:LRA=11`） | **峰值 -6.0 dBFS**（去直流偏移 + 软限幅防削波） |
| **动态与质量** | VBR `-q:a 5`（约 160 kbps，兼顾包体与频响空气感） | VBR `-q:a 5`（紧致瞬态，无预回声拖泥带水） |
| **禁止格式** | **严禁在 `Resources/audio/` 下残留 `.wav` 文件**（Cocos2d-x Win32 统一走 `.ogg`） | 同左 |

### 平台适配要点
1. **Win32（OpenAL / AudioEngine）**：统一 44.1 kHz Vorbis 解码，避免混用 48 kHz 导致的 pitch 偏移或解码延迟。
2. **Android（AudioEngine / OpenSL ES）**：高频短促 SFX（如 `card_draw`、`silent_shiv`、`atk_multi`）采用单声道短时包络与零静音前导（`<= 2 ms` 微淡入），大幅降低并发抢占与延迟。
3. **动态闪避（Ducking）**：建议 C++ 音频管理器在播放 `ui_achievement`、`ancient_blessing`、`necro_doom`、`bgm_victory`/`bgm_defeat` 等关键事件时将 BGM 音量临时压低 **-4 dB ~ -6 dB**（淡出 120 ms，恢复 450 ms）。

---

## 二、音乐架构与无缝循环规则

### 2.1 整体调性地图与张力层级

```mermaid
flowchart LR
    T["主界面 bgm_title<br/>D Dorian · 72 BPM"] --> L["备战大厅 bgm_lobby<br/>A Minor · 80 BPM"]
    L --> A1["Act I 蔓延林地<br/>E Phrygian · 112 BPM"]
    A1 --> B1["Act I 首领<br/>D Phrygian Dom. · 126 BPM"]
    B1 --> A2["Act II 沉溺船坞<br/>C Harmonic Minor · 104 BPM"]
    A2 --> B2["Act II 首领<br/>C Minor · 130 BPM"]
    B2 --> A3["Act III 腐化蜂巢<br/>F# Locrian · 124 BPM"]
    A3 --> B3["Act III 首领<br/>F Minor · 138 BPM"]
    B3 --> A4["Act IV 辉煌圣域<br/>G# Minor · 116 BPM"]
    A4 --> B4["Act IV 终裁首领<br/>G# Harmonic Minor · 140 BPM"]
    B4 --> V["凯旋 bgm_victory<br/>D Major · 98 BPM"]
    A1 -.-> F["陨落 bgm_defeat<br/>D Minor · 54 BPM"]
```

- **核心主题（Spire Theme）**：`D–F–A–G#–E–D` 六音暗蚀拱形动机。主界面以大提琴独奏 + 管风琴踏板呈示；凯旋曲 `bgm_victory` 将其反转升调为 **D Major** 晨光号角；陨落挽歌 `bgm_defeat` 将其崩解为下坠的大提琴叹息。
- **情绪呼吸节奏**：战斗曲目（104–140 BPM，高密度打击与低音固定音型）与非战斗房型（60–96 BPM，拨弦/竖琴/八音盒/营火环境床）形成鲜明对比，保障长时间构筑游玩的听觉舒适度。

### 2.2 无缝循环（Seamless Loop）工程准则
1. **小节对齐（Bar-Aligned）**：循环体时长按 `60 / BPM × 4 × N` 整小节裁切，确保强拍落在 Loop 接缝。
2. **尾首等功率交叉淡化（Tail-to-Head Equal-Power Crossfade）**：
   - 将原音频末尾 `X` 秒（默认 `1.5 s`；氛围曲 `2.0–2.2 s`；快节奏首领战 `1.4–1.6 s`）通过 `qsin` 正弦/余弦等功率曲线叠入开头 `0..X` 秒。
   - 混响残响自然跨越循环接缝，**零静音断层、零相位咔哒声**。
3. **非循环终结曲（Stingers）**：`bgm_victory` 与 `bgm_defeat` 标记 `"loop": false`，保留完整乐句尾音自然衰减至静音。

---

## 三、六大角色专属主导动机（Leitmotif）与音色签名

| 角色 | 核心音乐动机 / 调式倾向 | 核心音色特征 | 代表 SFX 标识 |
|---|---|---|---|
| **铁甲战士 (Ironclad)** | 重锤五度 + 半音下行的熔炉进行（D Phrygian / 小调力量和弦） | 铜管低吼、熔炉火焰带通轰鸣、厚重板甲与铁砧余震 | `ironclad_rage`、`atk_heavy`、`block_gain` |
| **静默猎手 (Silent)** | 紧绷半音游走的潜影低音（E Phrygian / 弗里吉亚二音） | 极窄高频钢针擦风、玻璃毒瓶酸液沸腾与低语嘶声 | `silent_shiv`、`silent_poison`、`card_sly` |
| **亡灵契约师 (Necrobinder)** | 三全音幽冥丧钟（A/D 小调 + 减五度悬停） | 干裂空心指骨叩击、墓园铁钟共鸣、冰冷灵体抽风 | `necro_osty`、`necro_doom` |
| **摄政王 (Regent)** | 皇家利底亚升四度星辉（F# / E Lydian） | 水晶玻璃钟琴、镀金大理石铁砧、星尘泛音合唱 | `regent_star`、`regent_forge` |
| **故障机器人 (Defect)** | 机械等距琶音 + 电磁谐波锁相（精密冷冽合成声场） | 电容充能扫频、电弧爆裂、冰晶折射、重力暗核脉动、等离子融光 | `defect_channel`、`defect_evoke`、`defect_lightning`、`defect_frost`、`defect_dark`、`defect_plasma` |
| **愚者 (Fool)** | 戏谑跳跃的半音装饰音（G Dorian 宫廷弄臣摇摆感） | 弹簧机关飞镖弹射、铁钉穿木闷响、回弹拔刺弹簧嗡鸣 | `fool_shoot`、`fool_impale`、`fool_dislodge` |

---

## 四、四大幕（Act）声景调色盘

| 幕数 | 区域名称 | 色彩与材质 | 核心乐器组合 | 空间混响特征 |
|---|---|---|---|---|
| **Act I** | **蔓延林地 (Overgrowth)** | 潮湿古石、苔藓、藤蔓、兽骨 | 标签琴（Tagelharpa）、羊皮手鼓（Bodhran）、中空木鼓、骨笛、干籽沙锤 | 半开放密林湿润空气感（中短衰减 `0.95`） |
| **Act II** | **沉溺船坞 (Underdocks)** | 黑潮油污、锈铁锁链、腐木船体 | 弱音次中音长号、水琴（Waterphone）、铁砧与铁链、低音单簧管、船体呻吟 | 湿冷地下岩洞长回声（低中频厚重） |
| **Act III** | **腐化蜂巢 (Hive)** | 甲壳、腔体搏动、异质神经 | 击弓小提琴（Col Legno）、陶瓷达拉布卡鼓、预置钢琴、脉冲模拟低音 | 贴耳干脆瞬态 + 深邃有机次低音共振 |
| **Act IV** | **辉煌圣域 (Glory)** | 彩绘玻璃、镀金大理石、悲壮圣光 | 教堂管风琴簧管、羽管键琴、玻璃琴、拨奏弦乐六重奏、青铜钟组 | 宏伟圣殿穹顶混响（`size=1.25`） |

---

## 五、18 首 BGM 完整清单与 Google Flow Music (Lyria) 提示词

完整机器可读清单见：[bgm_prompts.json](file:///e:/testspire2/Resources/audio/bgm_prompts.json)

| # | ID | 场景（中文） | BPM | 调式 | 循环 | 目标时长 | 核心情绪关键词 |
|---|---|---|---|---|---|---|---|
| 1 | `bgm_title` | 主界面 · 灰烬穹顶序曲 | 72 | D Dorian | ✓ | 90s (兜底 16s) | monumental, gothic, mysterious, ancient, ominous |
| 2 | `bgm_lobby` | 备战大厅 · 宿命秤盘 | 80 | A Minor | ✓ | 80s (兜底 15s) | contemplative, tactile, anticipatory, arcane, lantern-lit |
| 3 | `bgm_overgrowth` | 第一幕战斗 · 蔓延林地 | 112 | E Phrygian | ✓ | 100s (兜底 17.1s) | feral, ancient woodland, ritualistic, driving, tense |
| 4 | `bgm_underdocks` | 第二幕战斗 · 沉溺船坞 | 104 | C Harmonic Minor | ✓ | 100s (兜底 18.5s) | industrial, submerged, metallic, syncopated, claustrophobic |
| 5 | `bgm_hive` | 第三幕战斗 · 腐化蜂巢 | 124 | F# Locrian | ✓ | 100s (兜底 15.5s) | alien, skittering, visceral, hypnotic, swarming |
| 6 | `bgm_glory` | 第四幕战斗 · 辉煌圣域 | 116 | G# Minor | ✓ | 105s (兜底 16.6s) | regal, radiant, tragic, crystalline, cathedral |
| 7 | `bgm_elite` | 精英遭遇 · 猎杀律动 | 128 | B Minor | ✓ | 96s (兜底 15.0s) | urgent, perilous, razor-sharp, aggressive, martial |
| 8 | `bgm_boss_overgrowth` | 第一幕首领 · 古根巨骸 | 126 | D Phrygian Dominant | ✓ | 120s (兜底 15.2s) | colossal, primal, wrathful, earthy, apocalyptic |
| 9 | `bgm_boss_underdocks` | 第二幕首领 · 渊港铁兽 | 130 | C Minor | ✓ | 120s (兜底 14.8s) | leviathan, mechanical, thunderous, dread, metallic |
| 10 | `bgm_boss_hive` | 第三幕首领 · 巢母圣骸 | 138 | F Minor | ✓ | 120s (兜底 13.9s) | frenetic, nightmarish, majestic, ferocious, alien |
| 11 | `bgm_boss_glory` | 第四幕首领 · 穹顶终裁 | 140 | G# Harmonic Minor | ✓ | 135s (兜底 13.7s) | apotheosis, catastrophic, sublime, gothic, climax |
| 12 | `bgm_ancient` | 古神祭坛 · 失落誓约 | 60 | F Lydian | ✓ | 75s (兜底 16.0s) | transcendent, otherworldly, numinous, solemn, awe |
| 13 | `bgm_shop` | 幽影市集 · 秘银秤声 | 96 | G Dorian | ✓ | 75s (兜底 15.0s) | sly, warm, quirky, mercantile, cozy-dark |
| 14 | `bgm_rest` | 余烬营火 · 喘息之夜 | 66 | C Lydian | ✓ | 75s (兜底 18.2s) | safe, weary, warm, melancholic, soothing |
| 15 | `bgm_event` | 未知奇遇 · 迷雾低语 | 76 | F# Dim / A Harmonic | ✓ | 75s (兜底 15.8s) | enigmatic, eccentric, suspenseful, curious, theatrical |
| 16 | `bgm_treasure` | 遗宝密室 · 琉璃微光 | 88 | E Lydian | ✓ | 65s (兜底 16.4s) | sparkling, precious, wonder, magical, serene |
| 17 | `bgm_victory` | 凯旋终章 · 黎明破晓 | 98 | D Major | ✗ | 18s (兜底 11.0s) | triumphant, cathartic, noble, dawn, earned |
| 18 | `bgm_defeat` | 陨落挽歌 · 烬归寂灭 | 54 | D Minor | ✗ | 16s (兜底 10.5s) | funereal, hollow, final, melancholic, ashen |

### 逐曲 Google Flow Music (Lyria) 英文生成提示词

> 以下提示词可直接复制粘贴进 Google Flow Music (Lyria) 生成高质量器乐（已明确声明无歌词、无版权名称、可循环性）。生成后放入任意目录运行 `python tools/import_flow_bgm.py --scan-dir <目录>` 一键响度标准化并导入 `Resources/audio/bgm/`。

- **`bgm_title`**: Original dark-fantasy gothic orchestral title theme at 72 BPM in D Dorian, seamless loopable instrumental, no vocals. Opens over a cavernous cathedral pipe organ pedal drone and brushed wind texture; a lone resonant cello introduces a brooding six-note ascending-and-falling minor motif answered by distant hammered bronze tubular bells and warm muted French horns. Subtle hurdy-gurdy resonance shimmers beneath, with deep sparse felt-mallet timpani heartbeats marking slow ceremonial phrases. Cinematic dynamic swell that settles cleanly back to the low D drone for effortless looping. Rich hall reverb, warm analog saturation, pristine wide stereo separation, zero modern synth pop elements, no choir words.
- **`bgm_lobby`**: Intimate dark-fantasy chamber soundtrack for a character-selection hall at 80 BPM in A Minor, seamless loopable instrumental, no vocals. Delicate fingerpicked nylon lute plays an intricate medieval-arcane arpeggio interlaced with tiny antique brass clockwork ticks and hushed contrabass pizzicato. Glassy celesta overtones and wispy bowed viola harmonics drift across the mid-highs like dust motes in lantern light. A gentle brushed frame drum enters in the second phrase to build quiet anticipation for an expedition. Transparent, balanced midrange that leaves space for crisp UI clicks, smooth tail resolution back to bar one for continuous looping.
- **`bgm_overgrowth`**: Original dark-fantasy folk-orchestral combat loop set in a cursed overgrown stone forest, 112 BPM in E Phrygian, instrumental only, no vocals. Gritty rhythmic tagelharpa bowing interlocks with taut bodhran skin drums, hollow log strikes, and dry seed-pod shakers. Low staccato contrabass drives a relentless mossy ostinato while haunting wooden bone-flute fragments dart between shadows. Crisp acoustic transients, earthy midrange wood resonance, subtle humid forest air bed without overpowering the beat. Escalating tension that loops seamlessly on an E Phrygian pedal resolution.
- **`bgm_underdocks`**: Dark-fantasy industrial-nautical combat music set in drowned subterranean docks, 104 BPM in C Harmonic Minor, seamless loopable instrumental, no vocals. Heavy clanking iron chains, dampened blacksmith anvil hits, and groaning wooden hull creaks lock into a swaggering syncopated half-time groove. Raspy muted tenor trombone swells trade snarls with dark woody bass clarinet runs over a brooding detuned upright bassline. Eerie metallic waterphone harmonics shimmer like oil on black tidewater. Wet cavernous cavern acoustics, punchy low-mid grit, clean rhythmic loop seam.
- **`bgm_hive`**: Unsettling dark-fantasy bio-mechanical combat track inside a subterranean living hive, 124 BPM in F# Locrian, seamless loopable instrumental, no vocals. Rapid col legno violin tapping, sharp ceramic darabuka polyrhythms, and damped prepared-piano strikes create a skittering chitinous pulse. A viscous pulsing low analog drone mimics breathing chambers while dissonant muted horn clusters swell like a restless swarm. Dry, hyper-detailed close-mic transients contrasted against cavernous organic sub-reverb. Relentless kinetic tension tailored to tactical turn-based combat with a seamless hypnotic loop point.
- **`bgm_glory`**: Regal yet tragic dark-fantasy cathedral combat music set in a blinding golden sanctuary, 116 BPM in G# Minor, seamless loopable instrumental, no vocals. Driving spiccato strings and ornate harpsichord arpeggios propel an aristocratic minor progression beneath soaring pipe organ reed chords and solemn brass fifths. High crystalline glass harmonica gleams like stained-glass sunlight cutting through marble dust, while disciplined martial snare tattoos heighten the stakes. Grand luminous acoustics, crystal-clear separation across lows and sparkling highs, seamless bar-aligned loop.
- **`bgm_elite`**: High-stakes dark-fantasy elite battle cue at 128 BPM in B Minor, seamless loopable instrumental, no vocals. Thunderous taiko and low war toms lock onto an urgent sixteenth-note double-bass ostinato laced with sharp metallic anvil accents. Piercing staccato brass stabs and frantic tremolo violins trade menacing calls over a raw buzzing hurdy-gurdy drone. Tight punchy transient clarity, menacing forward momentum, dynamic mid-section brief breath before surging back into the relentless groove for a seamless combat loop.
- **`bgm_boss_overgrowth`**: Colossal primal dark-fantasy boss battle theme in an ancient cursed forest clearing, 126 BPM in D Phrygian Dominant, seamless loopable instrumental, no vocals. Earth-shaking taiko drums and cracking wooden timber hits underpin growling contrabass tuba riffs and heavy low-brass power chords. A jagged, feral nyckelharpa leads an aggressive ritualistic melody against swirling string ostinatos and cavernous pipe-organ pedal bass. Fierce theatrical intensity, huge wide dynamics controlled cleanly for gameplay legibility, resolves tightly back to bar one for continuous boss looping.
- **`bgm_boss_underdocks`**: Thunderous gothic-industrial dark-fantasy boss theme set in a flooded ironworks vault, 130 BPM in C Minor, seamless loopable instrumental, no vocals. Monumental deep brass foghorn blasts carve through relentless foundry hammer percussion, piston steam hisses, and ferocious snare marches. Sawing distorted cello riffs lock tightly with sliding bass trombones and eerie bowed-cymbal shrieks. Thick oil-slick low end tempered by razor-sharp metallic percussion, epic theatrical pressure that loops cleanly with zero silence.
- **`bgm_boss_hive`**: Frenetic dark-fantasy gothic boss theme for an eldritch hive sovereign, 138 BPM in F Minor, seamless loopable instrumental, no vocals. Blistering virtuosic harpsichord arpeggios duel with frantic unison violin runs and snarling muted trumpet stabs over hammering double war drums and dry chattering chitinous percussion. A subterranean undulating bass growl shakes the floor while abrupt rhythmic breaks spike dread before exploding back into the full swarm motif. Razor-crisp transients, dense yet cleanly sculpted mix, seamless looping cadence.
- **`bgm_boss_glory`**: Final apocalyptic dark-fantasy cathedral boss symphony at 140 BPM in G# Harmonic Minor, seamless loopable instrumental, no vocals. Majestic full pipe organ chords blaze over hammering timpani, cymbal crashes, and relentless sixteenth-note string ostinatos. Tragically noble brass themes soar like shattered gilded wings, punctuated by tolling bronze carillon bells and furious baroque harpsichord continuo. Monumental climax weaving gothic grandeur with desperate urgency, clean wide orchestral depth, resolves smoothly into an uninterrupted final-battle loop.
- **`bgm_ancient`**: Otherworldly ambient sacred dark-fantasy theme for an ancient primordial shrine, 60 BPM in F Lydian, seamless loopable instrumental, no vocals. Vast sub-octave warm brass pedal grounds crystalline bowed singing bowls and shimmering glass harmonica fifths. Sparse plucked concert-harp harmonics ring out like constellations over slow distant bronze gong washes and silky subterranean air. Zero drums or harsh transients—pure floating awe, monumental stereo cathedral decay, seamless ethereal crossfade loop.
- **`bgm_shop`**: Sly charming dark-fantasy merchant shop theme at 96 BPM in G Dorian, seamless loopable instrumental, no vocals. Playful fingerpicked mandolin and jaunty pizzicato bassoon trade mischievous melodies over a warm walking upright bass. Subtle brushed tambourine, dry wooden marimba counter-rhythms, and occasional tiny brass scale-bells evoke curious trinkets under dim amber lanterns. Cozy, witty, slightly mysterious without turning dark or scary, crystal-clear mix that leaves plenty of room for coin SFX, seamless bouncy loop.
- **`bgm_rest`**: Gentle restorative dark-fantasy campfire rest-site loop at 66 BPM in C Lydian, instrumental only, no vocals. Warm intimate fingerpicked acoustic guitar and soft muted felt-piano voicings weave a tired yet hopeful lullaby above a very subtle organic crackling ember bed. A tender solo viola sighs a brief comforting counter-melody before dissolving back into the stillness. Close, cozy, unhurried acoustics offering emotional relief between brutal battles, clean seamless loop transition.
- **`bgm_event`**: Enigmatic dark-fantasy narrative event theme at 76 BPM drifting between A Harmonic Minor and shadowy diminished colors, seamless loopable instrumental, no vocals. An antique slightly detuned music box plucks an odd waltz-like curiosity motif over cautious pizzicato cello steps and breathy bass-flute sighs. Ghostly bowed-saw harmonics bend gently at phrase ends like a raised eyebrow from the fog. Sparse, theatrical, whimsical-eeriness that invites moral choices without drowning out reading focus, seamless loop.
- **`bgm_treasure`**: Luminous dark-fantasy treasure vault loop at 88 BPM in E Lydian, instrumental only, no vocals. Cascading concert harp arpeggios and delicate celesta sparkles illuminate shimmering soft-motor vibraphone chords. A gentle warm flute drifts across lush pillowy high strings with occasional tiny golden triangle glints. Feels like discovering an ornate cursed-yet-beautiful relic inside a quiet stone chamber. Pure sparkling high-mid clarity, inviting warmth, seamless gentle loop.
- **`bgm_victory`**: Cathartic dark-fantasy orchestral victory fanfare (one-shot ending cue, NOT looping) at 98 BPM in D Major, instrumental only, no vocals. Opens with a resolute timpani roll into a noble brass-and-French-horn resolution transforming a gloomy minor spire motif into radiant D Major dawn light. Soaring warm strings and bright bronze tubular chimes peak magnificently, then decay gracefully into a serene lone harp harmonic chord fading naturally to silence over 18 seconds.
- **`bgm_defeat`**: Somber dark-fantasy defeat stinger (one-shot ending cue, NOT looping) at 54 BPM in D Minor, instrumental only, no vocals. A single deep bronze funeral bell tolls with a low hollow sub-bass thud as a frail solo cello drags downward across a broken lament. Dying pipe-organ reeds deflate slowly into cold wind and cavernous reverb tail, fading cleanly to complete silence over 16 seconds. Dignified, poetic tragedy rather than harsh jump-scare noise.

---

## 六、55 个 SFX 完整清单与设计关键词

完整机器可读清单见：[sfx_prompts.json](file:///e:/testspire2/Resources/audio/sfx_prompts.json)。数量构成：**UI 8 + 卡牌 9 + 战斗 15 + 职业专属 16 + 房型/道具 7 = 55 个**（全部已覆盖原需求枚举的每一条 ID）。

### 6.1 UI 界面音效（8）
| ID | 中文名称 | 时长 | 声道 | 关键词 |拟音 / 合成设计要点 |
|---|---|---|---|---|---|
| `ui_click` | 按钮确认点击 | 75 ms | 1ch | tactile, obsidian, crisp, dry | 黑曜石嵌黄铜卡扣的干脆模态敲击 |
| `ui_hover` | 控件悬停微音 | 45 ms | 1ch | whisper, feather, subtle | 极轻丝绒掠过烫金羊皮纸的高频呼吸 |
| `ui_open` | 面板展开 | 260 ms | 2ch | scroll, brass-hinge, unfold | 上行羊皮卷展开扫频 + 五度黄铜微鸣 |
| `ui_close` | 面板收起 | 210 ms | 2ch | shut, tuck, muted | 下行收卷 + 135 Hz 柔和橡木扣合 |
| `ui_error` | 操作受阻/无效 | 240 ms | 1ch | denied, dull, minor-second | 两下暗铁闷响（196/208 Hz 小二度拍频） |
| `ui_gold` | 金币获取 | 420 ms | 2ch | coins, clink, metallic | 四枚错落金币模态振铃与立体声散落 |
| `ui_map_step` | 地图节点步进 | 220 ms | 1ch | footstep, quill, stone | 石板靴踏 + 羽毛笔落墨划痕 |
| `ui_achievement` | 成就达成 | 1450 ms | 2ch | triumphant, chime, radiant | 上行镀金编钟琶音（D5–F#5–A5–D6）+ 圣殿混响 |

### 6.2 卡牌交互音效（9）
| ID | 中文名称 | 时长 | 声道 | 关键词 | 拟音 / 合成设计要点 |
|---|---|---|---|---|---|
| `card_draw` | 抽牌 | 150 ms | 1ch | vellum, snap, glide | 厚磅塔罗牛皮纸疾滑与边缘弹响 |
| `card_hover` | 卡牌悬停/抬起 | 85 ms | 1ch | lift, rustle, linen | 轻盈亚麻牌面微抬沙响，长时间不疲劳 |
| `card_play` | 打出卡牌 | 220 ms | 1ch | cast, snap, table-slap | 下行破风呼啸 + 石桌拍击与微弱奥术火花 |
| `card_shuffle` | 洗牌 | 580 ms | 2ch | riffle, cascade, tactile | 18 张左右立体声加减速叠弹 + 墩齐牌堆轻拍 |
| `card_exhaust` | 消耗/焚毁 | 620 ms | 2ch | ash, singe, crumble | 燃烬颗粒爆裂 + 下行滤波化灰扫频 |
| `card_upgrade` | 卡牌强化/升级 | 720 ms | 2ch | gild, shimmer, tempered | 淬火精钢鸣响 + 上行晶莹三和弦 |
| `card_transform` | 卡牌变形/重塑 | 680 ms | 2ch | morph, phase, swirl | 双向共振峰相位旋涡 + 棱镜重组脆鸣 |
| `card_enchant` | 卡牌附魔 | 760 ms | 2ch | rune, ink, ethereal | 玻璃琴泛音床 + 刻写符文沙响 |
| `card_sly` | 狡诈触发（Sly） | 360 ms | 2ch | mischievous, flick, zip | 丝袖轻抖 + 上行俏皮三连拨音与银针微闪 |

### 6.3 通用战斗音效（15）
| ID | 中文名称 | 时长 | 声道 | 关键词 | 拟音 / 合成设计要点 |
|---|---|---|---|---|---|
| `atk_slash` | 利刃斩击 | 280 ms | 1ch | blade, slice, razor | 高 Q 值带通切风撕裂 + 钢刃高频泛音 |
| `atk_heavy` | 重击劈砍 | 460 ms | 2ch | colossal, cleave, sub-drop | 蓄势风压 + 170→38 Hz 胸腔震荡重击与钢鸣 |
| `atk_blunt` | 钝器重锤 | 340 ms | 1ch | crush, maul, thud | 饱和低中频闷锤与护盾骨甲受压碎响 |
| `atk_magic` | 奥术飞弹 | 450 ms | 2ch | arcane, bolt, crystalline | 锯齿 FM 奥术轨迹扫频 + 晶裂爆点 |
| `atk_multi` | 多段连击 | 520 ms | 2ch | flurry, rapid, combo | 左→右→左→中四连提速递增音高斩击 |
| `hit_player` | 玩家受击 | 320 ms | 1ch | pain, heavy-thump, jarring | 深沉闷撞 + 三全音微刺警报 |
| `hit_enemy` | 敌人受击 | 220 ms | 1ch | smack, crisp, punch | 紧实爽快的甲壳命中确认音 |
| `block_gain` | 获得格挡 | 300 ms | 2ch | shield, brace, iron | 铁盾立防共鸣 + 稳固低频支撑 |
| `block_break` | 格挡击碎 | 540 ms | 2ch | shatter, crack, burst | 脆裂瞬态 + 14 片立体声金属玻璃飞溅 |
| `buff_apply` | 施加增益 | 420 ms | 2ch | empower, ascending, warm | D–A–D 暖金上行五度辉光 |
| `debuff_apply` | 施加减益 | 460 ms | 2ch | curse, wither, descending | F4→B3 减五度萎靡 FM 叹息 |
| `heal` | 生命回复 | 680 ms | 2ch | soothing, bloom, emerald | 大九和弦竖琴bell上行绽放 |
| `death_enemy` | 敌人阵亡 | 780 ms | 2ch | collapse, dissolve, spectral | 重物倒地闷响 + 下坠灵体消散烟尘 |
| `turn_start` | 回合开始 | 520 ms | 2ch | gong, ready, focus | 沉稳青铜钟击 + 轻盈吸气呼啸 |
| `turn_end` | 回合结束 | 420 ms | 2ch | hourglass, sand, settle | 沙漏细沙滑动 + 下行木钟收束（A3→E3） |

### 6.4 六大职业专属音效（16）
| 职业 | ID | 中文名称 | 时长 | 声道 | 核心特征 |
|---|---|---|---|---|---|
| Ironclad | `ironclad_rage` | 怒火沸腾 | 640 ms | 2ch | 失真低铜管嘶吼 + 炼炉烈焰 + 铁砧重敲 |
| Silent | `silent_shiv` | 小刀飞刺 | 190 ms | 1ch | 极细剃刀尖啸 + 短促针鸣（防高频连发听觉疲劳） |
| Silent | `silent_poison` | 剧毒侵蚀 | 540 ms | 2ch | 9 个酸液气泡上滑音 + 腐蚀嘶嘶白噪 |
| Necrobinder | `necro_osty` | 骸骨手仆 Osty | 480 ms | 2ch | 五声干脆空心指骨叩击 + 幽冷阴风 |
| Necrobinder | `necro_doom` | 厄运降临 | 860 ms | 2ch | 110 Hz 带三全音墓园铁钟 + 极寒次低频坠落 |
| Regent | `regent_star` | 星辰律动 | 620 ms | 2ch | F#m/M9 高亮水晶星辰铃和弦 + 星尘泛音 |
| Regent | `regent_forge` | 圣锻铸造 | 660 ms | 2ch | 华丽大理石镀金铁砧锤音 + 淬火金蒸汽 |
| Defect | `defect_channel` | 引导充能球 | 420 ms | 2ch | 220→1320 Hz 电容上扫 + 磁力继电器咔嗒锁定 |
| Defect | `defect_evoke` | 激发充能球 | 480 ms | 2ch | 短暂反抽吸 + 聚焦奥术脉冲释放 |
| Defect | `defect_lightning` | 闪电球 | 390 ms | 2ch | 不规则高压抖动电弧 + 紧凑雷芯 |
| Defect | `defect_frost` | 冰霜球 | 480 ms | 2ch | 五组高频冰晶模态折射 + 霜气脆响 |
| Defect | `defect_dark` | 黑暗球 | 620 ms | 2ch | 55/58.5 Hz 引力拍频脉冲 + 真空收拢扫频 |
| Defect | `defect_plasma` | 等离子球 | 580 ms | 2ch | 明亮合唱 FM 和弦 + 聚变堆高能嗡鸣 |
| Fool | `fool_shoot` | 机括飞镖 | 230 ms | 1ch | 弹簧扳机弹响 + 气阀爆冲 + 多普勒飞镖啸声 |
| Fool | `fool_impale` | 钉刺穿刺 | 310 ms | 1ch | 尖锐铁刺破入 + 实木闷桩 + 金属杆颤鸣 |
| Fool | `fool_dislodge` | 拔刺弹脱 | 340 ms | 2ch | 拔塞啵响 + 剧烈卷簧回弹颤音 + 甩鞭尾音 |

### 6.5 房型与道具音效（7）
| ID | 中文名称 | 时长 | 声道 | 核心特征 |
|---|---|---|---|---|
| `potion_use` | 饮用药水 | 580 ms | 2ch | 拔木塞啵响 + 三声液体咕嘟 + 气泡余韵 |
| `relic_obtain` | 获得遗物 | 920 ms | 2ch | 古典青铜发现四音阶 + 丝绒滑音 |
| `ancient_blessing` | 古神赐福 | 1480 ms | 2ch | 巨石次低频嗡鸣 + 颂钵五度 + 圣殿玻璃光环 |
| `campfire_rest` | 营火休息 | 1250 ms | 2ch | 炉火呼呼暖流 + 38 颗松木爆裂 + C Lydian 柔垫 |
| `campfire_smith` | 营火锻造 | 980 ms | 2ch | 间隔 340 ms 双锤铁砧 + 淬火白汽 |
| `chest_open` | 开启宝箱 | 920 ms | 2ch | 铁锁弹开 + 橡木箱盖吱呀 + 金辉渐现 |
| `shop_buy` | 商店购买成交 | 540 ms | 2ch | 三枚金币坠袋 + 黄铜天平清脆叮音 |

---

## 七、工具链工作流

1. **生成全套 SFX + 18 首 DSP 兜底 BGM**：
   ```powershell
   python e:\testspire2\tools\generate_sfx_dsp.py
   ```
   输出目录：`Resources/audio/sfx/*.ogg`（55 个）与 `Resources/audio/bgm/*.ogg`（18 个），临时 `.wav` 仅创建于系统临时目录并自动销毁。

2. **将 Google Flow Music (Lyria) 正式曲目导入游戏**：
   ```powershell
   # 查看全部 18 首曲目当前状态（时长、采样率、体积）
   python e:\testspire2\tools\import_flow_bgm.py --list

   # 预览批量自动匹配导入（不写入文件）
   python e:\testspire2\tools\import_flow_bgm.py --scan-dir D:\LyriaBGM --dry-run

   # 正式批量导入（-14 LUFS 双遍响度归一化 + 1.5s 等功率无缝循环交叉淡化）
   python e:\testspire2\tools\import_flow_bgm.py --scan-dir D:\LyriaBGM --crossfade 1.5

   # 单曲精确覆盖
   python e:\testspire2\tools\import_flow_bgm.py --id bgm_boss_glory --file D:\LyriaBGM\final_boss.mp3
   ```

3. **质量验收标准（ffprobe 自动校验）**：
   - `codec_name == vorbis`
   - `sample_rate == 44100`
   - `duration > 0` 且文件体积非零
   - `Resources/audio/` 下 **0 个 `.wav` 文件**
