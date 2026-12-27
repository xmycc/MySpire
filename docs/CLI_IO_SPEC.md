# `spire_cli` 纯命令行输入输出规范

本文档逐项对应 [CliApp.h](file:///e:/testspire2/cli/CliApp.h)、[CliApp.cpp](file:///e:/testspire2/cli/CliApp.cpp) 与 [cli_main.cpp](file:///e:/testspire2/cli/cli_main.cpp) 的实际实现。`spire_cli` 是无 Cocos2d-x 依赖的纯 C++17 独立入口，与图形版共用同一套 `spire_core` 底层逻辑、存档格式与联机协议 v3。

---

## 1. 入口与启动参数

### 1.1 可执行文件与构建选项
- Windows Release 路径：`E:\testspire2\build-win32\Release\spire_cli.exe`
- CMake 选项：`BUILD_SPIRE_CLI`（桌面端默认 `ON`，Android/iOS 默认 `OFF`）
- 编码：Windows 启动时自动调用 `SetConsoleOutputCP(CP_UTF8)` 与 `SetConsoleCP(CP_UTF8)`，全程 UTF-8 输入输出。

### 1.2 命令行参数

```text
spire_cli [--data <dir>] [--save <path>] [--new <hero> [seed]]
          [--act <overgrowth|underdocks|auto>] [--asc <0..10>] [--god]
          [--load [path]] [--exec "<cmds>"] [-q|--quiet]
          [--no-prompt] [--auto-poll] [-h|--help]
```

| 参数 | 说明 | 默认行为 |
| --- | --- | --- |
| `--data <dir>` | 指定数据目录（含 `cards.json`） | 按顺序自动探测（见 1.3） |
| `--save <path>` | 覆盖默认存档路径（供 `l` / `w` 指令缺省使用） | `save_run.json` |
| `--new [hero] [seed]` | 启动后立刻执行 `n [hero] [seed]`；仅消费非 `-` 开头的后续参数（最多 2 个） | 不自动开局（处于 `MENU`） |
| `--act <overgrowth\|underdocks\|auto>` | 指定第一幕分支（配合 `--new` 传入 `n ... --act ...`） | `auto`（按种子随机） |
| `--asc <0..10>` | 指定进阶等级 `0..10`（配合 `--new` 传入 `n ... --asc ...`） | `0` |
| `--god` | 启动时直接开启上帝模式（等价于首行执行 `god on`，仅限单机） | `false` |
| `--load [path]` | 启动后立刻执行 `l [path]`；仅消费非 `-` 开头的后续参数（最多 1 个）；与 `--new` 同时指定时 `--new` 优先 | 不自动读档 |
| `--exec "<cmds>"` | 执行单行指令串（支持 `;` 串联）后直接退出 | 进入交互循环 |
| `-q` / `--quiet` | 静默模式：关闭行尾自动 `S ...` 状态快照，并关闭进入交互模式时的首帧状态/欢迎行输出 | `false` |
| `--no-prompt` | 关闭交互提示符 `> ` | 仅在 `stdin` 为 TTY 时显示 `> ` |
| `--auto-poll` | 开启后台联机自动轮询线程（每 40ms 调用 `pollMultiplayer`，检测到 `stateVersion` / `lobbyVersion` 变化或事件立即输出并 flush，适合实时联机与管道驱动） | `false`（默认仅在输入或空行回车时轮询） |
| `-h` / `--help` | 打印 usage 到 `stdout` 并返回 `0` | — |

### 1.3 数据目录查找顺序与 Mod 加载
1. `--data <dir>`（若指定）
2. `./Resources/data`
3. `<exe_dir>/Resources/data`
4. `<exe_dir>/../Resources/data`
5. `<exe_dir>/../../Resources/data`
6. 编译期宏 `SPIRE_DATA_DIR`

选中首个存在 `cards.json` 的目录后，若 `<dataDir>/../mods` 为目录，会自动调用 `loadModsFromDirectory` 加载 Mod 覆盖层。

### 1.4 交互模式、管道模式与退出码
- **交互模式**（未传 `--exec`）：
  - 非静默时：若已在局内先输出一次 `dumpState`；否则在有提示符时输出 `SPIRE_CLI h=help q=quit`。
  - 每轮循环在已联机时先执行一次 `pollMultiplayer(&out)`；若 `showPrompt=true` 则输出 `> ` 并 flush。
  - `stdin` 遇 EOF 或执行 `q` / `quit` / `exit` 时返回 `0`。
- **非 TTY 管道模式**：`isatty` / `_isatty` 为假时自动关闭 `> ` 提示符，适合脚本、测试或 AI Agent 驱动。
- **退出码**：
  - `0`：正常退出、`--help`、或 `--exec` 全部指令返回 `true`。
  - `1`：未知参数、数据加载失败、`--new`/`--load` 失败，或 `--exec` 中存在任意失败指令。

---

## 2. 输入词法与寻址规范

### 2.1 行解析规则
- **指令动词大小写不敏感**（如 `P` 等价于 `p`），参数中的 `defId` / `choiceId` / 文件路径保持原样（英雄代码、`ls` 子项、`c` 关键词、`mp` 子命令等内部会转小写）。
- **串联**：支持用 `;` 在一行内串联多条指令（双引号 `"` 内的 `;` 不拆分）。若中途执行 `q`，立即停止后续指令。
- **引号**：支持双引号 `"..."` 包裹含空格的参数（如文件路径或昵称）。
- **注释**：仅当 `#` 位于行首或前面为空白、且**紧随字符不是数字**时视为行尾注释；例如 `# 备注`、`p 0 0 # 打第一只` 会剥离注释，而 `g #7`、`p #1001`、`k #12` 等 `#<uid>` 引用完整保留。
- **空行 / 纯注释行**：单机忽略；若已联机，触发一次 `pollMultiplayer(&out)` 以拉取最新网络事件或快照。

### 2.2 英雄代码（用于 `n` 与 `mp hero`）

| 角色 | 可用代码 | 枚举名 |
| --- | --- | --- |
| 铁甲战士 | `0` / `i` / `ironclad` | `Ironclad` |
| 静谧猎手 | `1` / `s` / `silent` | `Silent` |
| 亡灵契约师 | `2` / `n` / `necro` / `necrobinder` | `Necrobinder` |
| 储君 | `3` / `r` / `regent` | `Regent` |
| 故障机器人 | `4` / `d` / `defect` | `Defect` |
| 弄臣 | `5` / `f` / `fool` | `Fool` |

### 2.3 实体寻址规则

| 对象 | 语法 | 说明 |
| --- | --- | --- |
| 手牌 `<c>` | `<idx>` 或 `#<uid>` | `<idx>` 为 `handOf(localId)` 的 0-based 下标；`#<uid>` 为 `CardInstanceId` |
| 怪物 `[t]` | `<idx>` 或 `#<uid>` | `<idx>` 为 `ce->monsters()` 的**稳定 0-based 下标**（死亡怪物不占输出行，但存活怪物下标不变，避免因前排死亡导致索引漂移）；当目标类型为 `SingleEnemy` 且**仅剩 1 个存活怪物**时可省略 `[t]` 自动锁定 |
| 牌组 `[deckIdx]` | `<idx>` 或 `#<uid>` | `<idx>` 为 `run_.localDeck()` 的 0-based 下标；`#<uid>` 为 `CardInstanceId` |
| 战斗选牌 `<i...>` | `<idx>` 或 `#<uid>` | `<idx>` 为 `pendingCardChoiceOf(localId).candidates` 的 0-based 下标 |
| 地图节点 `<idx\|#id\|->` | `<idx>` / `#<id>` / `-` | `<idx>` 为 `reachableNextNodes(currentNodeId())` 的 0-based 下标；`#<id>` 为 `MapNodeId`；`-` 仅联机用于撤销投票 |
| 队友目标 `-a <pid>` / `<pid>` | 正整数 UID | 对应状态行 `P<id>` 中的数字 `<id>` |
| 药水 `<slot>` | 0-based 整数 | 对应 `localPlayer().potions` 的下标 |

---

## 3. 全部输入指令规范

> “变更状态”列标 `是` 的指令在所属输入行结束时可能自动追加一次 `S ...` 状态快照（具体触发条件见 4.1）。

### 3.1 局与存档

| 指令与别名 | 参数 | 上下文约束与行为 | 变更状态 |
| --- | --- | --- | --- |
| `n` / `new` | `[hero] [seed] [--act overgrowth\|underdocks\|auto] [--asc 0-10]` | 关闭已有联机连接，清空挂起选牌，开新单机局（默认 `Ironclad` + `steady_clock` 派生 48 位种子；`seed` 支持纯数字及字母数字字符串，与图形版 `SeedCodec::parseSeedString` 完全一致）。输出 `OK new <Class> seed=<seed> act=<actId> asc=<asc>` | 是 |
| `l` / `load` | `[path]` | 关闭已有联机连接，读取存档（缺省 `opt_.savePath`），调用 `prepareLoadedRoom()` 与 `flushSoloCombat()`。输出 `OK load <path>` | 是 |
| `w` / `save` | `[path]` | 保存当前局到 `<path>`（缺省 `opt_.savePath`）。输出 `OK save <path>` | 否 |
| `x` / `abandon` | 无 | 通过 `CommandDispatcher` / 联机通道发送 `AbandonRun`，进入 `Defeat` | 是 |
| `h` / `help` / `?` | 无 | 输出精简指令速查表 | 否（读指令） |
| `q` / `quit` / `exit` | 无 | 置位 `quitRequested_`，立即终止当前串联行与交互循环 | 否 |

### 3.2 战斗

| 指令与别名 | 参数 | 上下文约束与行为 | 变更状态 |
| --- | --- | --- | --- |
| `p` / `play` | `<c> [t] [-a <pid>]` | 须在战斗中。打出指定手牌；若为 `SingleEnemy` 且省略 `[t]`，仅当场上恰有 1 只活怪时自动选中；`-a <pid>` 用于指定队友目标 | 是 |
| `u` / `pot` | `<slot> [t] [-a <pid>]` | 战内或战外使用药水；战内 `SingleEnemy` 药水在仅剩 1 只活怪时同样可省略 `[t]` | 是 |
| `u` / `pot` | `-d <slot>`（或 `--discard <slot>`） | 丢弃指定槽位药水 | 是 |
| `rm` | `<slot>` | `u -d <slot>` 的简写别名 | 是 |
| `k` / `pick` | `<i...>` 或 `-` | ① 若存在 `pendingDeckPick_`：`-` 取消并输出 `OK cancel`；否则按牌组索引提交 `RestSmith` / `ShopAction(remove_card)` / `CompleteNeow` / `VoteEventChoice`。② 否则若战斗中存在 `hasPendingCardChoice(localId)`：支持一次传入多个候选索引提交 `ResolveCardChoice` | 是 |
| `e` / `end` | `[0\|1]` | 须在战斗中。单机固定发送 `SetTurnReady(true)` 结束回合；联机缺省为**切换**当前准备状态，`0` 取消结束、`1` 结束回合 | 是 |

### 3.3 地图与房间

| 指令与别名 | 参数 | 上下文约束与行为 | 变更状态 |
| --- | --- | --- | --- |
| `g` / `go` | `<idx\|#id\|->` | 须在 `MapScreen`。单机发送 `EnterMapNode`；联机发送 `VoteMapNode`（`-` 传无效 ID 撤销投票） | 是 |
| `c` / `ch` | `<arg> [deckIdx]` | 随当前房间阶段分发（详表见下方 3.3.1） | 是 |
| `f` / `next` | `[0\|1]` | 仅在 `RWD` / `RST` / `SHP` / `TRS` / `EVT` / `NEOW` 有效，并清空 `pendingDeckPick_`。单机直接完成房间并返回地图（`NEOW` 调用 `completeNeowAndOpenMap()`，其余调用 `completeNonCombatRoomAndOpenMap()`）；联机切换或显式设置 `RoomReady` | 是 |

#### 3.3.1 `c` 指令分阶段语义

| 阶段 | 用法 | 说明 |
| --- | --- | --- |
| `NEOW` / `EVT` | `c <idx\|choiceId> [deckIdx]` | 按 0-based 序号或 `choiceId` 匹配选项，并校验 `isChoiceAvailableForPlayer`。若选项效果前缀为 `upgrade_card`（`upg`）、`remove_card` / `pay_gold_remove`（`rm`）、`transform_card`（`tr`）：**内联一步**传入 `deckIdx` 直接结算；省略 `deckIdx` 则进入**两步模式**，置位 `pendingDeckPick_` 并打印 `PICK_DECK ...`，等待下一条 `k <deckIdx>` 或 `k -` |
| `RWD` / 单人 `TRS` | `c o`（仅未开箱单人 `TRS`） | 打开宝箱并输出 `OK opened`；若直接执行下列领取指令也会自动开箱 |
| `RWD` / 单人 `TRS` | `c g\|gold` / `c r\|relic` / `c x\|extra` / `c p\|pot\|potion` | 分别领取金币、遗物、黑星额外遗物、药水 |
| `RWD` / 单人 `TRS` | `c <cardIdx>` / `c -` | 领取指定下标的卡牌奖励，或 `-` 跳过卡牌奖励（`slotIndex=-1`） |
| `RWD` / 单人 `TRS` | `c *` | 一键领取所有可领的非卡牌奖励（依次尝试 `gold`、`relic`、`extra_relic`，若药水栏未满再尝试 `potion`）；若无可领项输出 `OK none` |
| 联机 `TRS` | `c <slotIdx>` / `c g\|gold` | `<slotIdx>` 从共享遗物池锁定认领（`TreasurePickRelic`）；`g` 领取金币 |
| `RST` | `c h\|heal` | 休息回复生命（`RestHeal`） |
| `RST` | `c s\|smith [deckIdx]` | 锻造升级卡牌（`RestSmith`）；省略 `deckIdx` 时进入两步 `PICK_DECK op=upg` |
| `RST` | `c m\|mend <pid>` | 联机照料队友回复生命（`RestMendAlly`） |
| `SHP` | `c c<i>` / `c r<i>` / `c p<i>` | 分别购买第 `i` 张卡牌 / 件遗物 / 瓶药水（如 `c c0`、`c r1`、`c p2`） |
| `SHP` | `c d\|del\|rm [deckIdx]` | 删牌服务（`ShopAction(remove_card)`）；省略 `deckIdx` 时进入两步 `PICK_DECK op=rm` |

### 3.4 查询与字典

| 指令 | 参数 | 说明 | 变更状态 |
| --- | --- | --- | --- |
| `s` / `st` / `state` | 无 | 若已联机先 `pollMultiplayer(&out)`，再输出完整压缩状态（`dumpState`） | 否（读指令） |
| `ls` | `[d\|c\|dr\|ds\|ex\|r\|p\|m\|ach]` | 列出明细：缺省时战斗中为 `c`（手牌含描述），其余阶段为 `d`（牌组含描述）。各键含义：`d`/`deck` 牌组、`c`/`h`/`hand` 手牌、`dr`/`draw` 抽牌堆、`ds`/`discard` 弃牌堆、`ex`/`exhaust` 消耗堆、`r`/`relic` 遗物、`p`/`pot` 药水、`m`/`map` 全地图拓扑、`ach`/`achievements` 成就解锁进度（`ACH unlocked/total`） | 否（读指令） |
| `cat` | `<defId>` | 按优先级在 `ContentDatabase` 中依次检索卡牌 → 怪物 → 遗物 → 药水 → 事件，输出 1 行紧凑定义 | 否（读指令） |

### 3.5 联机（协议 v3 / 房主权威）

| 指令 | 参数与默认值 | 说明 |
| --- | --- | --- |
| `mp host` | `[name=CLIHost] [port=27555] [seed=随机]` | 创建局域网直连房间（禁用 UDP 广播扫描口 `lanDiscoveryPort=0`），成功输出 `OK host port=<actual> seed=<seed>` |
| `mp join` | `<ip[:port]> [name=CLIClient]` | 直连房主（缺省端口 `27555`），成功输出 `OK join P<id>` |
| `mp cloud ls` | `[host:port=47.111.227.221:27555]` | 拉取云端公开房间列表；无房间输出 `EMPTY` |
| `mp cloud create` | `[name=CLIHost] [host:port=47.111.227.221:27555] [seed=随机]` | 创建云端公开房间，成功输出 `OK cloud code=<6位码> seed=<seed>` |
| `mp cloud join` | `<code> [name=CLIClient] [host:port=47.111.227.221:27555]` | 按房间号加入云端房间，成功输出 `OK cloud_join code=<6位码> P<id>` |
| `mp char` | 无 | 房主从等待房间进入选角阶段（需连接人数 > 1） |
| `mp hero` | `<0-5\|i\|s\|n\|r\|d\|f\|...>` | 选择本地角色（未确认前有效） |
| `mp rdy` | `[0\|1]`（缺省 `1`） | 设置选角确认状态 |
| `mp start` | `[seed=0]` | 房主开局（`seed=0` 使用大厅种子）并立即 `pollMultiplayer` 广播初始全量快照 |
| `mp poll` | 无 | 执行一次网络轮询（处理事件/快照/拒绝回执）并打印当前状态或大厅状态 |
| `mp sync` | 无 | 客户端主动发送 `sync_request` 请求全量状态快照 |
| `mp dc` | 无 | 断开联机、清理队友列表、重置为单机 `MainMenu`，输出 `OK dc` |

### 3.6 上帝模式（`god` / `gm`，仅单机）

开启方式：启动参数 `--god`，或局内执行 `god on`（别名 `gm`）。联机模式下所有变更性上帝指令返回 `ERR god_solo_only`。

| 指令 | 参数 | 说明 |
| --- | --- | --- |
| `god` | 无 / `on\|1` / `off\|0` | 查询或开关上帝模式（`GOD on\|off custom=<0\|1>`） |
| `god ls` | `<card\|mon\|rel\|pot\|evt\|pw> [substr]` | 按子串检索 `ContentDatabase` ID 与中文名（最多显示 40 条） |
| `god rel` / `relic` / `r` | `<relicId\|*random\|clear> [-rm]` | 直接获得、移除或清空遗物；战内获得时立即触发该遗物 `onCombatStart` 效果 |
| `god card` / `c` | `<cardId>[+] [count=1] [hand\|draw\|top\|discard\|deck]` | 直接获取任意牌（`+` 为升级，`count` 1~20）；战外固定入牌组，战内默认入 `hand` |
| `god pot` / `p` | `<potionId\|clear> [-f]` | 直接获得或清空药水（`-f` 在槽满时自动扩容） |
| `god gold` / `g` | `<val\|+delta\|-delta>` | 设定或增减金币 |
| `god hp` | `<val> [maxHp]` | 设定当前生命（可选同时修改最大生命） |
| `god stars` / `st` | `<val\|+delta\|-delta>` | 设定或增减星辰 |
| `god osty` | `<hp> [maxHp]` | 设定奥斯提生命与上限（`hp <= 0` 时清空为 `0/0`） |
| `god arrow` / `arr` | `<cur> [max]` | 设定弄臣箭矢数量与上限 |
| `god evt` / `event` | `[eventId\|rand] [choiceIdx\|choiceId] [deckIdx]` | **仅战外**：省略选项进入指定/随机事件（或先古 ID）；传入选项时原地直接结算该选项效果（需选牌时支持内联 `deckIdx` 或两步 `k`） |
| `god eff` / `effect` | `"<effectExpr>" [deckIdx]` | **仅战外**：直接执行任意 `EventModel` 效果串（含 `;` 的复合表达式请用双引号包裹，如 `god eff "gain_gold:100;grant_specific_relic:vajra"`） |
| `god arena` / `combat` / `custom` | `<monId[@hp]> [...] [--elite] [--boss]` | 进入自定义战斗关卡（可选指定 HP）；胜后无奖励并返回进入前阶段 |
| `god exit` / `leave` | 无 | 立即退出自定义关卡并返回进入前阶段 |
| `god e` / `en` / `energy` | `<val\|+delta\|-delta \| max <val>>` | **战内**：设定/增减当前能量，或修改能量上限 |
| `god buff` / `debuff` | `<power> <amt\|=amt>` | **战内**：对玩家增减/设定（`=amt` 绕过人工制品直设，`0` 移除）任意内置 `PowerId`（含缩写 `str`/`dex`/`vuln`/`wk`/`psn` 等）或 STS2 自定义能力 |
| `god pw` | `<p\|idx\|#uid\|all> <power> <amt\|=amt>` | **战内**：统一能力控制入口（`p` 玩家、`idx`/`#uid`/`all` 怪物） |
| `god mpw` / `mbuff` / `mdebuff` | `<idx\|#uid\|all> <power> <amt\|=amt>` | **战内**：对指定或全部存活怪物增减/设定 buff/debuff |
| `god spawn` / `sp` | `<monsterId> [hp]` | **战内**：动态生成任意敌人并初始化其 AI 与意图 |
| `god kill` / `k` | `<idx\|#uid\|all>` | **战内**：瞬间击杀指定或全部敌人（穿透不灭/唤醒并正常结算） |
| `god intent` / `int` | `<idx\|#uid> <kind> ... [--lock]` | **战内**：强制覆盖怪物意图（`atk <dmg> [hits]`、`atkdef <dmg> <blk> [hits]`、`atkdeb <dmg> <pw> <amt> [hits]`、`atkbuf <dmg> <pw> <amt> [hits]`、`def <blk>`、`defbuf <blk> <pw> <amt>`、`buf <pw> <amt>`、`deb <pw> <amt>`、`sdeb <pw> <amt>`、`status <cardId> [cnt] [dmg]`、`slp`、`stun`、`unk`、`esc`、`move <idx>`、`lock`、`unlock`、`roll`）；`--lock` 锁定跨回合不重掷 |
| `god orb` | `<lightning\|frost\|dark\|plasma\|glass\|clear> [count=1]` | **战内**：清空充能球或直接引导指定充能球（槽位为 0 时自动扩容至 3） |
| `god orbslot` | `<n>` | **战内**：直接设定充能球槽位上限（`0..10`） |
| `god blk` / `block` | `<p\|idx\|#uid\|all> <val>` | **战内**：直接设定玩家或怪物当前格挡 |
| `god mhp` | `<idx\|#uid\|all> <hp> [maxHp]` | **战内**：直接设定存活怪物当前生命（可选同时修改上限） |
| `god clear` | `<hand\|draw\|discard\|exhaust\|all>` | **战内**：清空指定牌堆 |

---

## 4. 全部输出协议与编码表

### 4.1 响应行与自动状态快照规则
- **指令反馈行**：
  - 成功：`OK`、`OK new ...`、`OK load ...`、`OK save ...`、`OK cancel`、`OK opened`、`OK none`、`OK req=<clientReqId>`（联机指令已提交）、`OK host ...` 等。
  - 失败：`ERR <reason_or_code>`（单机由 `CommandDispatcher` 提供本地化中文或简短英文码；联机断线为 `ERR dc <reason>`；房主定向拒绝回执为 `ERR <rejectReason>`）。
- **自动 `dumpState` 触发条件**（在 `executeLine` 末尾判定）：
  - 当 **本行至少有一条指令标记了变更状态**，且 **未启用 `-q`/`--quiet`**，且 **未执行 `q`**，且 **最后一条指令不是读指令**（`s`/`st`/`state`/`h`/`help`/`?`/`ls`/`cat`/`mp poll`），且 **当前没有挂起的 `pendingDeckPick_`** 时，自动输出一次完整状态块。
  - 注意：`mp cloud ls`、`w`/`save`、`mp poll` 不会触发额外重复的末尾状态块；`mp poll` 自身直接打印一次状态。

### 4.2 同步事件增量行 `EV`

若单机指令或联机轮询期间产生了战斗事件，会在 `OK`（或联机 `poll`）之前输出一行 `EV`（无事件时不输出）：

```text
EV <tok1> <tok2> ...
```

| Token | 含义 | 来源 |
| --- | --- | --- |
| `turn=<n>` / `eturn=<n>` | 玩家第 `n` 回合开始 / 敌人回合开始 | 单机 & 联机 |
| `dmg:P<id>:-<amt>(b<blk>)` | 玩家 `P<id>` 受到 `<amt>` 实伤（被格挡 `<blk>`） | 单机 & 联机 |
| `dmg:E<idx>:-<amt>(b<blk>)[!]` | 敌人 `E<idx>` 受到 `<amt>` 实伤（被格挡 `<blk>`）；单机击杀时后缀 `!` | 单机 & 联机 |
| `blk:<P<id>\|E<idx>>:+<amt>` | 获得 `<amt>` 格挡 | 单机 & 联机 |
| `heal:P<id>:+<amt>` | 玩家回复 `<amt>` 生命 | 单机 & 联机 |
| `pw:<P<id>\|E<idx>>:<力量/易伤/...><+\|-><delta>` | 能力/状态层数变化（带正负增量） | 单机 & 联机 |
| `die:E<idx>:<monsterId>` | 敌人死亡 | 单机 & 联机 |
| `spawn:E<idx>` | 新敌人生成（如史莱姆分裂） | 单机 |
| `dr:<cardId>[+]` | 本地玩家抽牌（`+` 表示已升级） | 单机 |
| `rdy:P<id>:<0\|1>` | 联机队友结束回合标记变化 | 联机 |
| `down:P<id>` / `rev:P<id>:<hp>` | 玩家倒地 / 战后复活至 `<hp>` | 单机 & 联机 |
| `pick=<req>` | 触发本地战斗选牌，需选 `<req>` 张 | 单机 & 联机 |
| `rel:<relicId>` | 遗物触发 | 单机 |
| `orb_ch:<type>` / `orb_evk:<type>` | 充能球引导 / 激发 | 单机 & 联机 |
| `shot:<cur>/<max>` / `dislodge:<cur>/<max>` | 箭矢射出 / 拔出 | 单机 & 联机 |
| `end=<WIN\|LOSE>` | 联机战斗结算结果 | 联机 |

### 4.3 `dumpState` 状态行逐字段定义

#### A. 首行全局摘要 `S`（局内任意阶段均输出）

```text
S ph=<CODE> a=<act> act=<actId> f=<floor>/16 [asc=<n>] [anc=<id>] [v=<stateVersion>] [god=1] [custom=1] | P<id> <Class> hp=<hp>/<max> b=<blk> [e=<e>/<maxE>] [st=<stars>] [osty=<hp>/<max>] [forge=<n>] [orbs=<n>/<max>[L,F,D(v),P,G(v)]] [arr=<cur>/<max> [aim=<v>]] g=<gold> pot=<n>/<max> rel=<id1,id2(cnt),...>
```

- `ph` 阶段码：`MENU`、`NEOW`、`MAP`、`CMB`、`RWD`、`RST`、`SHP`、`TRS`、`EVT`、`WIN`、`LOSE`。
- `act=<actId>`：`overgrowth` / `underdocks` / `hive` / `glory`。
- `asc=<n>`：仅 `ascensionLevel > 0` 时输出。
- `anc=<id>`：当前先古 ID（如 `neow`）。
- `v=<stateVersion>`：仅联机模式输出，单调递增。
- `god=1` / `custom=1`：分别在开启上帝模式、处于自定义战斗关卡时输出。
- `e=<e>/<maxE>`：仅 `CMB` 输出。
- `st=<stars>`：仅 `Regent` 或 `stars > 0` 时输出。
- `osty=<hp>/<max>`：仅 `ostyHp > 0 || ostyMaxHp > 0` 时输出。
- `orbs=<n>/<max>[...]`：仅 `Defect` 或存在充能球槽时输出（`L` 闪电、`F` 冰霜、`D(v)` 黑暗、`P` 等离子、`G(v)` 琉璃）。
- `arr=<cur>/<max>` / `aim=<v>`：仅 `Fool` 或持有箭矢时输出；怪物行在 `impaledArrows > 0` 时附加 `imp=<n>`。
- `rel=`：逗号分隔遗物 `defId`；有计数器的遗物附加 `(counter)`，无遗物时为空。

#### B. 联机队伍行 `PT`（仅联机局内输出）

```text
PT P1:<hp>/<max>b<blk>:<R|W|D|-> P2:<hp>/<max>b<blk>:<R|W|D|-> ...
```

- 状态码：`D` 已倒地、`W` 战斗选牌中、`R` 已结束回合/已准备进入下一房间、`-` 操作中。

#### C. 大厅状态行 `MP`（仅已连接但尚未开局时取代 `S` 输出）

```text
MP ph=<DC|WAIT|CHAR|GAME> lv=<lobbyVersion> me=P<id> seed=<seed> <code=<6位码>|port=<端口>> | P1:<name>(<Class>,<R|DC|->) ...
```

#### D. 战斗阶段（`ph=CMB`）

```text
T=<turn> st=<PI|WC|V|D|EX> pile=<draw>/<discard>/<exhaust> played=<n> [pw=<k:v,...>] [lim=<forced|choker|ringing>]
E <i>:<defId> hp=<hp>/<max> b=<blk> int=<intent>[L] [imp=<n>] [pw=<k:v,...>]
H 0:<defId>[+](<cost>[+<stars>*],<tgt>[,d<dmg>][,b<blk>])[!] ...
[POT 0:<defId>(<tgt>) ...]
[PICK n=<req> p=<disc|exh|upg|h2top|d2top> | 0:<defId>[+](<cost>) ...]
```

- **`st` 战斗子状态**：`PI`（`PlayerInput`）、`WC`（`WaitingForCardChoice`）、`V`（`Victory`）、`D`（`Defeat`）、`EX`（其他过渡态）。
- **`lim` 出牌限制**：`forced`（时间扭曲强制结束）、`choker`（丝绒项圈 6 张上限）、`ringing`（耳鸣 1 张上限）。
- **`pw` 状态格式**：按 `PowerId` 排序，以 `<中文名>:<层数>` 逗号分隔（注意与 `EV` 中带正负增量的 `+/-` 区分）。
- **`int` 怪物意图码**（攻击伤害已按 `DamageCalculator::computeMonsterAttackDamage` 对当前本地玩家实时折算）：
  - `ATK<d>[x<h>]`
  - `ATK<d>[x<h>]+DEF<blk>`
  - `ATK<d>[x<h>]+DEB(<power><amt>)`
  - `ATK<d>[x<h>]+BUF(<power><amt>)`
  - `DEF<blk>`
  - `DEF<blk>+BUF`
  - `BUF(<power><amt>)`
  - `DEB(<power><amt>)`
  - `SDEB(<power><amt>)`
  - `SLP` / `ESC` / `?`
- **手牌 `H` 字段**：
  - `<cost>`：X 费牌显示 `X`；含星辰消耗时紧跟 `+<starCost>*`。
  - `<tgt>` 目标码：`N` 无、`E` 单敌、`AE` 全敌、`S` 自身、`A` 单友、`AA` 全友。
  - 实时预览：`d<dmg>`（对首个存活敌人计算，仅 `>0` 时输出）、`b<blk>`（仅 `>0` 时输出）。
  - 不可选/不可打出时在括号后追加 `!`。
- **战斗选牌 `PICK`**：`p=` 用途码为 `disc`（手牌弃牌）、`exh`（手牌消耗）、`upg`（手牌升级）、`h2top`（手牌放抽牌堆顶）、`d2top`（弃牌堆放抽牌堆顶）。

#### E. 非战斗阶段

| 阶段 | 输出格式 | 说明 |
| --- | --- | --- |
| `MAP` | `MAP a=<act> act=<actId> boss=<bossId> cur=F<floor> \| NEXT 0:#<id>(<room>,c<col>) ...`<br>（联机附加）`VOTES P1:#<id> P2:- ...` | 房间码：`M` 普通怪、`E` 精英、`R` 篝火、`$` 商店、`T` 宝箱、`?` 事件、`B` 首领 |
| `NEOW` / `EVT` | `EVT id=<id> t=<title>`<br>未完成：`<i>:<choiceId>[!]:<label>`（逐行，`!` 表示条件不满足）<br>已完成：`DONE <summary>`<br>挂起选牌时附加：`PICK_DECK op=<upg\|rm\|tr> \| 0:<defId>[+](<cost>) ...` | — |
| `RWD` | `RWD [g=<gold>] [r=<relic>] [x=<extra>] [p=<pot>] [cards=0:<id>[+],...] [rdy=<n>/<req>]` | 仅输出未领取且存在的奖励项 |
| `RST` | `RST done=<0\|1> heal=+<amt> [sum=<summary>]`（挂起锻造时附加 `PICK_DECK`） | — |
| `SHP` | `SHP g=<gold> rem=<cost\|used>`<br>`SC c0:<id>[+]@<price>[*] ...`<br>`SR r0:<id>@<price> ...`<br>`SP p0:<id>@<price> ...` | `*` 表示五折促销；已售商品自动跳过；挂起删牌时附加 `PICK_DECK` |
| `TRS`（单人） | `TRS opened=<0\|1>`（已开箱时追加 `RWD [g=..] [r=..] [p=..]`） | — |
| `TRS`（联机） | `TRS pool=0:<relic>(free\|P<id>) ... [g=<gold>] rdy=<n>/<req>` | 共享遗物池先选先得并锁定 |
| `WIN` / `LOSE` | `END res=<WIN\|LOSE> a=<act> f=<floor> kill=<monsters>/<elites> dmg=<dmg> cards=<cards> g=<gold>` | — |
| `MENU` | `MENU n [i\|s\|n\|r] [seed] \| l [path] \| mp host\|join\|cloud` | — |

### 4.4 `ls` 明细格式
- **牌组 / 手牌**（`d` / `c`，含描述）：
  ```text
  <i>:#<uid> <defId>[+] <A|S|P|ST|C> <cost>[+<stars>*] <中文名> | <描述>
  ```
- **抽牌堆 / 弃牌堆 / 消耗堆**（`dr` / `ds` / `ex`，不含描述）：
  ```text
  <i>:#<uid> <defId>[+] <A|S|P|ST|C> <cost>[+<stars>*] <中文名>
  ```
- **遗物**（`r`）：`<i>:<defId>[(<counter>)] <中文名> | <描述>`
- **药水**（`p`）：`<i>:<defId> <中文名> | <描述>`
- **全地图拓扑**（`m`，从 16 层倒序至 1 层）：`F<floor>: #<id><room>[*][@]-><next1>,<next2> ...`（`*` 已访问，`@` 当前所在节点）

### 4.5 `cat <defId>` 输出格式
- 卡牌：`CARD <id> <name> cls=<cls> t=<type> tgt=<tgt> cost=<c>/<uc> d=<d>/<ud> b=<b>/<ub> m=<m>/<um> | <desc>`
- 怪物：`MON <id> <name> act=<act> hp=<min>-<max> moves=<count>`
- 遗物：`REL <id> <name> cls=<cls> | <desc>`
- 药水：`POT <id> <name> tgt=<tgt> val=<val> | <desc>`
- 事件：`EVT <id> <title> act=<act> ch=<choiceCount>`
- 未命中：`ERR not_found <defId>`

---

## 5. 实战示例

### 5.1 单机批处理（实机冒烟输出）

```powershell
E:\testspire2\build-win32\Release\spire_cli.exe --new i 20261224 --exec "c 0; g 0; p 0 0; e; ls d; cat bash; q"
```

```text
OK new Ironclad seed=20261224
S ph=NEOW a=1 f=0/16 | P1 Ironclad hp=80/80 b=0 g=99 pot=0/3 rel=burning_blood
EVT id=neow t=涅奥的赐福
0:neow_maxhp:[生命滋养] 最大生命值 +8
1:neow_gold:[丰厚赏金] 获得 100 金币
2:neow_relic:[随机遗物] 获得 1 件普通遗物
3:neow_colorless:[异界秘典] 获得 1 张稀有随机无色牌
4:neow_upgrade:[铁匠之魂] 升级牌组中的 1 张牌
OK
EV turn=1 dr:bash dr:strike_r dr:strike_r dr:strike_r dr:defend_r
OK
EV dmg:E0:-8(b0) blk:E0:+3 pw:E0:易伤+2
OK
EV eturn=1 pw:E0:易伤-1 pw:E0:力量+3 dmg:P1:-6(b0) turn=2 dr:strike_r dr:defend_r dr:defend_r dr:strike_r dr:defend_r
OK
0:#1 strike_r A 1 打击 | 造成 6 点伤害。
...
9:#10 bash A 2 痛击 | 造成 8 点伤害。给予 2 层易伤。
CARD bash 痛击 cls=Ironclad t=A tgt=E cost=2/2 d=8/10 b=0/0 m=2/3 | 造成 {D} 点伤害。给予 {M} 层易伤。
```

### 5.2 两步选牌与内联一步选牌

```text
# 战斗中打出需弃牌的卡牌（如幸存者）
p 2
EV blk:P1:+8 pick=1
OK
S ph=CMB ...
T=1 st=WC ...
PICK n=1 p=disc | 0:strike_g(1) 1:defend_g(1) ...
k 0

# 篝火锻造 / 商店删牌 / 事件升级：既可一步内联，也可两步选牌
c s 9          # 一步：直接升级牌组下标 9 的牌
c d            # 两步：打印 PICK_DECK op=rm | 0:...，随后输入 k 0 完成或 k - 取消
```

### 5.3 奖励、存读档与双端联机

```text
# 战利品一键领非卡奖励 + 选第 0 张牌 + 返回地图
c *; c 0; f

# 存档与读档（也可通过 --save 指定固定路径）
w run1.json
l run1.json

# 双端云端联机示例
# 房主：
mp cloud create Host1
# 客户端：
mp cloud join <6位房间号> P2
# 房主确认人数 >1 后：
mp char; mp hero i; mp rdy 1
# 客户端：
mp poll; mp hero s; mp rdy 1
# 房主全员就绪后开局：
mp start 20261224
# 客户端拉取最新快照与事件：
mp poll
# 局内主动全量重同步：
mp sync
```

### 5.4 本机多进程通过云服务器联机（支持跨端混排）

同一台电脑上可以同时启动 **2～4 个 `spire_cli` 进程**，通过阿里云中继服务器（默认 `47.111.227.221:27555`，协议 v3）直接联机，也可以与桌面图形版 `SlayTheSpireCpp.exe` 或 Android `v3.0.x` 客户端混排游玩。

- **无本机端口冲突**：云端中继模式下，房主与客户端均为向 `47.111.227.221:27555` 发起的**出站 TCP 连接**，由操作系统自动分配不同的本地临时端口。
- **协议与数据完全一致**：CLI 与图形版共用 `spire_core`、`protocolVersion: 3` 以及 `contentFingerprint()`（`contentHash`）校验。

#### 双终端实操示例
```text
# 终端 1（房主 P1）
mp cloud create Host1
# 记下输出的 6 位房间号，如：OK cloud code=ABC123 seed=...

# 终端 2（客户端 P2）
mp cloud join ABC123 P2

# 选角与开局
# 终端 1：
mp char; mp hero i; mp rdy 1
# 终端 2：
mp poll; mp hero s; mp rdy 1
# 终端 1（全员就绪后）：
mp start 20261224
# 终端 2（拉取开局全量快照，进入 NEOW）：
mp poll

# 局内同步示例（如涅奥 -> 地图）
# 终端 1：
c 0
# 终端 2：
c 0
# 终端 1（敲空行回车或 mp poll，结算双方选择并广播快照，进入 MAP）：
mp poll
# 终端 2（敲空行回车或 mp poll，同步看到 MAP）：
mp poll
```

#### CLI 联机注意事项
1. **实时轮询与默认手动模式**：传入 `--auto-poll` 后，CLI 会启动后台轮询线程每 `40ms` 调用 `pollMultiplayer` 并在 `stateVersion` / `lobbyVersion` 变化或收到事件时立即输出并 flush，无需手动回车即可完成房主权威结算与状态推送。未传 `--auto-poll` 时，为了避免异步覆盖交互输入行，不会自动刷屏，需通过 `mp poll`、`s` 或**空行回车**消费收包队列（后台网络线程仍会每 `5s` 发送 `ping` 保活）。
2. **房主权威结算触发点**：未开启 `--auto-poll` 时，客户端发出 `p` / `e` / `g` / `c` / `f` 指令后，**房主终端需触发一次 `mp poll`、空行回车或执行任意指令**才会实际计算并广播最新 `StateSnapshotEnvelope`；开启 `--auto-poll` 后由后台线程自动完成结算与广播。
3. **数据与 Mod 一致性**：所有本机进程必须加载同一套 `Resources/data` 与 `mods`（从同一目录启动即自动一致），否则会因 `contentHash` 不一致被服务端拒绝加入。

### 5.5 脚本 / AI Agent 接入建议
- 实时联机或管道驱动时推荐传入 `--no-prompt --auto-poll`（每条更新输出后均会立即 `flush` `stdout`），以行（`\n`）为单位收发指令。
- 需要极致吞吐时可传 `-q`，仅在需要查看全量状态时主动发送 `s`；常规交互建议保留自动 `S ...` 快照以便每步直接解析最新状态。
- 在战斗内优先使用 `#<uid>` 或稳定怪物槽位 `E <idx>` 寻址，避免误触因前排击杀引起的目标错位；单敌时直接省略 `[t]`。
- 若未启用 `--auto-poll`，脚本侧在等待队友操作时需按合适间隔发送 `mp poll`（或空行）驱动状态同步。
