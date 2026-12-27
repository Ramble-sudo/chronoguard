# ChronoGuard

**护眼定时休息 + 事件定时提醒** —— 轻量级，既能作为 XFCE 面板插件，也能作为独立托盘程序。

当前版本：**2.2.7**（变更历史见 [`NEWS`](NEWS)，中文详细说明见 [`CHANGELOG-2.2.7.zh_CN.md`](CHANGELOG-2.2.7.zh_CN.md)，上一版见 [`CHANGELOG-2.2.6.zh_CN.md`](CHANGELOG-2.2.6.zh_CN.md)）

ChronoGuard 在工作时定期提醒你休息、保护眼睛，同时也能作为定时器在指定时刻提醒你处理事件。它占用资源极小，不依赖 Electron 等重型运行时。

从 2.2.3 起提供**两种运行形态**，共用同一套核心代码：

- **XFCE 面板插件**（`libchronoguard.so`）：原生集成到面板，右键菜单操作。
- **独立托盘程序**（`chronoguard` 可执行文件）：不依赖 XFCE 面板，通过系统托盘图标运行，可用于任何提供 AppIndicator / StatusNotifier 的 Linux 桌面（XFCE、GNOME、KDE、MATE 等）。

两者可同时安装、互不影响，各自使用独立的配置文件。详见[独立程序](#独立托盘程序)。

## 来源与授权

本项目 **派生自 [xfce4-time-out-plugin](https://gitlab.xfce.org/panel-plugins/xfce4-time-out-plugin)**（XFCE 官方面板插件），在其基础上进行了大量功能增强和独立化改造。

- 原作者：Jannis Pohlmann、Florian Rivoal 及 XFCE 开发团队 —— 保留其原始版权声明（见 `AUTHORS`）。
- 新增功能与维护：ramble（2025–2026）。
- 授权：**GPL-2.0-or-later**，与上游一致。完整许可证见 `COPYING`。依据 GPL 第 5(a) 条，被修改的源文件头部保留了原始版权声明，并标注了改动。

本项目已独立命名（模块名、gettext 域、图标、配置文件键均加 `chronoguard-` 前缀），可与原始 `xfce4-time-out-plugin` **同时安装、互不冲突**。

## 功能

### 配置界面（5 个标签页）
点击插件属性后，配置界面分为 5 个标签页：
1. **显示（Display）**：外观（图标 / 时间文字，两者不能同时隐藏）、**界面语言**与**休息窗口语言**（各自可选 跟随系统 / English / 简体中文）、以及**面板时间显示**（休息时间、提醒时间各有一个「显示为倒计时」开关，不勾选则显示具体时刻 HH:MM，以及「在面板上显示下一个提醒」开关）。
2. **眼睛保护（Eye protection）**：休息时间设置（工作间隔/休息时长/推迟时长）、行为（允许推迟/取消休息/自动恢复/严格模式）、智能休息（空闲检测、预告、**推迟/取消禁用期**（休息开始后的前几秒内「推迟」与「取消休息」都不可点）、状态持久化、取消/推迟窗口、**休息结束时若仍空闲则启动屏保**及空闲判定秒数）。
3. **定时提醒（Timed reminders）**：完整移植 xfce4-timer-plugin 的闹钟引擎（见下），每个提醒可自定义**通知内容**。
4. **休息动作（Break action）**：休息时显示或执行什么。
   - 动作选择：锁屏窗口 / 屏保 / 显示图片 / 播放视频 / 不显示内容（仅执行命令）。
   - **隐藏休息窗口**：与动作并行的开关。勾选后不显示提示语、倒计时和按钮面板，只保留所选动作：显示图片时仅全屏显示图片（照常轮播）、屏保照常启动、锁屏窗口仅显示全屏遮罩；没有按钮，休息到点自动结束。
   - 「显示图片」可选**单张图片、一个目录（扫描其中所有图片），或额外的图片文件列表**，
     三者**不是三选一，而是合并使用**：单张图片 + 目录顶层（不递归子目录）中所有
     受支持的图片 + 额外列表里的路径，去重后按完整路径排序，休息时从第一张开始
     显示；配置了多张时，通过「图片切换间隔」每 N 秒自动换一张（0 = 不切换）。
     切换时默认有 500 毫秒的**交叉淡入淡出**过渡，可用「图片交叉淡入淡出（毫秒，0 表示关闭）」
     调整（0 = 立即切换，不做过渡）；本次休息的第一张图总是立即显示。
     若目录顶层没有受支持的图片，该目录不贡献图片，其余来源照常生效。
     「额外图片文件」是一个带边框的文本框，一行一个路径；右侧的**「添加…」**按钮可以
     一次多选图片、批量追加路径（已存在的行会被跳过，只接受 GdkPixbuf 能读的格式）。
   - 休息开始时执行命令（可与上述动作叠加）、淡入动画与时长。
   - **「预览」按钮**：按当前的休息动作、内容、位置、大小和字体，把这次休息
     **真实地**演一遍（图片真全屏并轮播、视频真播放），见下「预览休息窗口」。
5. **休息内容（Break content）**：休息窗口上说什么、以及何时不该打扰。
   - **休息提示**：随机提示语开关、内置默认提示语开关、隐藏休息窗口倒计时、提示语字体、**以屏幕中心为原点的窗口位置**（X/Y 百分比），以及**多组自定义提示**。
   - **忙碌屏幕检测**（全屏窗口 / 正在使用的名单应用 / 音视频播放中）。

> 2.2.0 把原来臃肿的「杂项」页拆成了 4 和 5 两个标签页：休息**做什么**（动作、图片、视频、命令、淡入）在前一页，窗口上**说什么**、以及什么时候**不该打扰**在后一页。2.2.0 本身没有改动任何既有 rc 键；2.2.1 把窗口位置改成以屏幕中心为原点的偏移，2.2.2 进一步把单位从像素换成百分比（并向上升 Y 为正），每一次都换了新键名并自动迁移旧值（见下）。

> 「播放视频」动作会用全屏视频播放器（优先 mpv，其次 vlc / ffplay）循环播放所选视频，替代锁屏遮罩，可用于眼保健操等跟练视频；休息结束时自动关闭播放器。若未选择视频文件，则回退为普通锁屏窗口。
>
> **执行命令**是一个独立的开关，与上面选的动作**并行**生效：勾选「休息开始时执行命令」并填入命令行后，每次休息开始都会通过 shell 运行它（例如在播放眼保健操视频的同时，用脚本调暗台灯或记录一次休息）。命令不会被等待，输出也会被丢弃，因此既可以写 `notify-send '该休息了'` 这类瞬间命令，也可以写常驻脚本。若想**只执行命令、屏幕上什么都不显示**，把休息动作选成「不显示内容（仅执行命令）」即可。

### 定时休息 / 护眼
- 工作定时与休息定时，到点自动进入休息窗口。
- **空闲检测**：检测用户离开，空闲达到阈值后暂停计时，回来（产生鼠标/键盘事件）后自动继续。
  - 阈值的单位是**分钟**，但 rc 里存的是**秒**（如 15 分钟 = `chronoguard-idle-threshold-seconds=900`）。若怀疑阈值没生效，先看调试日志 `settings loaded: ... idle=on/900s` 里的秒数是否与界面一致。
  - 排查时还要区分「计时被暂停」和「屏保被启动」两件事：如果休息时长本身很短（如 5 分钟），休息结束时又勾选了「仍空闲则启动屏保」，那么离开一段时间后看到的是屏保亮起，而不是空闲阈值在起作用。
- **休息预告**：休息开始前弹出提示，可临时取消或推迟。
- **严格模式 / 宽松模式**：宽松模式允许提前结束休息。
- **屏保 / 图片背景**：休息窗口可显示屏保动画或自定义图片；多显示器下每屏各显示一张完整图片。
- **启动屏保 / 锁屏检测走 D-Bus**：屏幕保护程序与锁屏状态通过 `org.xfce.ScreenSaver`（回退 `org.gnome.ScreenSaver`）的 `Lock` / `SetActive` / `GetActive` 交互，X11 的 ScreenSaver 状态只作最后回退。这样「启动屏保」动作真的会拉起屏保守护进程，真实锁屏期间也能被检测到。
- **淡入动画**：可设置淡入时长。
- **随机提示语**：休息时随机显示护眼 / 活动提示。
- **休息窗口文本**：使用「休息窗口语言」，该设置独立于界面语言，内置双语文本，无需系统语言包。休息窗口不再显示闹钟图标，只保留时间、提示语和按钮。
- **仍空闲则启动屏保**：开启自动恢复后，休息结束的那一刻若用户仍离开（超过设定秒数无鼠标/键盘），不直接解锁回工作状态，而是启动屏保继续遮屏。

### 图标与深色主题
面板与托盘上显示的是同一个咖啡杯图标：

| 文件 | 外观 | 使用场景 |
|---|---|---|
| `icons/scalable/chronoguard-break.svg` | 黑色描边咖啡杯（略加粗） | 浅色桌面主题 / 浅色面板（眼睛保护） |
| `icons/scalable/chronoguard-break-symbolic.svg` | GTK symbolic 图标，默认填充白色 | 深色桌面主题（眼睛保护，自动切换） |
| `icons/scalable/chronoguard-reminder.svg` | 黑色描边圆形时钟（沿用原 `appointment-new` 的时钟样式，同线宽重绘） | 浅色桌面主题 / 浅色面板（定时提醒） |
| `icons/scalable/chronoguard-reminder-symbolic.svg` | GTK symbolic 图标，默认填充白色 | 深色桌面主题（定时提醒，自动切换） |
| `icons/scalable/chronoguard.svg`、`icons/48x48/chronoguard.png` | 彩色时钟 | 设置/关于窗口与桌面条目图标 |

眼睛保护的咖啡杯与定时提醒的圆形时钟采用同一套画风（黑色单色描边、同样线宽，且不取代系统图标主题里的 `appointment-new`）。
程序启动时会按当前主题的背景亮度判断明暗：浅色主题用黑色 `chronoguard-break` /
`chronoguard-reminder`，深色主题（含 `gtk-application-prefer-dark-theme` 或
`Adwaita-dark` 等）自动改用 `chronoguard-break-symbolic` /
`chronoguard-reminder-symbolic`。这两个 symbolic 图标由 GTK 按当前前景色重着色
（深色主题下为白色，浅色主题下为深色），因此任何配色都能看清；运行中切换主题或
勾选「深色首选项」也会即时更新面板（含托盘图标），无需重启。

### 休息提示（多组自定义）

内置的 6 条默认提示语仍然保留，并作为**可选来源**与自定义组一起参与随机。
组的配置在**独立窗口**里完成，「休息内容」页只保留来源开关、字体、位置和
组列表，避免内容过多显得凌乱：

- 「休息内容」→「**使用内置默认提示语**」开关控制内置的 6 条是否参与随机：
  - 只保留这一项勾选、不勾任何自定义组 → **只用默认提示语**；
  - 关掉这一项、只勾自定义组 → 只用你自己的提示语；
  - 两项都开 → 内置与自定义按条数加权混合随机（内置 6 条 vs 你自己 20 条，
    大致是 6:20 的比例，而不是简单地对半开）。
- 「提示语组」列表中**勾选**要使用的组（可多选），点「编辑组」或「新建组」
  打开配置窗口；可以按主题分组（「格言」「诗词」「名言」），休息时统一随机。
- 在配置窗口里给组取名，在下方多行文本框里写一条提示后点「添加」。
  **整个文本框内容算一条**，因此一首诗可以整段粘进去，中间的换行会保留；
  新增的提示会立刻出现在上方列表里，列表最左侧带从 1 开始的编号、右上角显示
  本组提示条数，点选列表项可载回文本框继续修改。
- 批量导入时点「从文件导入...」，选一个纯文本文件：
  - 文件中**没有分隔符**时，保持旧行为——每行一条，空行跳过，首尾空白去除；
  - 文件中有单独一行 `---`（或 `===`）时，分隔符之间**所有行合成一条**，
    诗、一段话不会被拆散；块首尾空行去掉，块内空行保留。文件开头和结尾的
    分隔符可以省略。
  - UTF-8 与非 UTF-8（按当前 locale）文件都能读，UTF-8 BOM 会被剥掉。
- **所有勾选的组与内置默认一起参与随机抽取**。若把所有来源都关掉，则回落到
  内置的 6 条，保证不会显示空白。

> 提示语按「每个条目一个 rc 键」（`text0=`、`text1=`…）保存，而不是拼成一个
> 带分隔符的长字符串。提示语里合法地包含逗号、分号、换行，把转义塞进一个字段
> 正是「提示语被截断了」的来源。

「休息内容」页还可以设置：

- **提示语字体**：字体、字形和字号一次设定（Pango 描述，如 `Sans Bold 16`），
  作用于内置与自定义提示；留空则用内置的粗体 12pt。
- **休息窗口位置**：以**屏幕中心为原点**、窗口中心为目标点的**百分比**，见下。

#### 座位怎么填：X / Y 百分比

`X` 向右为正、`Y` **向上**为正，量的是**屏幕中心到窗口中心**的距离，
`100%` 等于半块屏幕。所以 `0, 0` 就是正中：

| 想放在 | X | Y | 说明 |
|---|---|---|---|
| 正中 | `0` | `0` | 默认值 |
| 左半屏、垂直居中 | `-50` | `0` | 左半屏的中心 |
| 右半屏、垂直居中 | `+50` | `0` | 右半屏的中心 |
| **右上区域中央** | `+50` | `+50` | 右半屏中心再往上半屏中心 |
| 右下区域中央 | `+50` | `-50` | 右半屏中心再往下半屏中心 |
| 左上区域中央 | `-50` | `+50` | 左半屏中心再往上半屏中心 |
| 左下区域中央 | `-50` | `-50` | 左半屏中心再往下半屏中心 |

因为 `100%` 就是半个屏幕，`50%` 恰好是一个区域的中心——不管你用 1920×1080
还是 3840×2160，填 `+50, +50` 都是右上区域的中央，不用换算像素，也不用换算
分辨率。

> **为什么改用百分比**：像素值换台机器就不对了。同一个 `+480` 在 1920 宽的
> 屏幕上是「右半屏正中」，在 3840 宽的屏幕上只到四分之一处；而 `+50` 在任何
> 屏幕上都是右半屏正中。
>
> **Y 的方向和直觉相反是正常的**：屏幕上「往上」在坐标里是负方向，但人描述
> 位置时说「右上」，「上」是正的。所以这里 Y 取正表示上移，与 X 的正方向
> （右移）在心理上一致。
>
> **窗口永远不会跑出屏幕**：`-100` / `+100` 是「推到最边上」，此时窗口会被
> 夹紧、贴着边停住，而不是让一半露到屏幕外。中间任何数值都按字面生效。
> 多显示器下以窗口所在的那块显示器为基准。**全屏图片模式下位置依然生效**，
> 只是移动的对象变成浮在图片上的提示面板（窗口本身必须铺满屏幕）。

休息窗口会按文案长度自动调整宽度（不小于三个按钮所需的宽度，最大取
720 px 与屏幕宽度 45% 中较小者）和高度，**宽、高均不会超过所在屏幕的
45%**。文案较长或字体较大时，提示语会在剩余空间内滚动，时间与按钮行
始终完整可见，也不会在提示语和按钮之间留下多余空白。窗口上**不再显示
闹钟图标**，只保留时间、提示语和按钮。

> 2.2.0 起休息窗口的倒计时文字可以单独隐藏（「休息内容」页的开关）。窗口
> 仍会到点自动关闭，所以不会漏掉休息——这个开关只是为了不让你盯着数字。

### 预览休息窗口

「休息动作」页右上角有一个**「预览」**按钮。按下它会按**当前的**休息动作、
休息内容和位置字体，把这次休息**真实地**演一遍，让你直接看效果，而不是靠数字猜。

位置填了 `+50 / +50`、字体选了大号、提示语是四行诗、动作是显示图片——这四件事
组合起来会变成什么样子，只有窗口真的摆到那个位置、按那个字体排完版、图片真的
铺满屏幕之后才看得出来。预览用的就是**真实的休息窗口对象、真实的控件和真实的
动作实现**，所以看到的就是休息时会得到的。

| 休息动作 | 预览里看到的 |
|---|---|
| 显示消息窗口 | 真实窗口，按配置的位置、大小、字体和按钮 |
| 显示图片 | **真的全屏铺满**（每块显示器各一份），并按设置的间隔**真的轮播**；提示面板按配置的位置浮在图片上 |
| 播放视频 | **真的启动全屏播放器**播放那个文件 |
| 锁定屏幕 | 显示休息窗口本身；**不会真的锁定会话**（见下） |
| 不显示内容 | 弹提示说明这个动作在屏幕上没有内容，而不是假装显示窗口 |

> 勾选「隐藏休息窗口」时，预览也只显示对应动作本身：图片全屏但没有提示面板，锁屏/屏保只显示遮罩层，不会出现休息窗口。

| 预览会做的事 | 预览刻意不做的事 |
|---|---|
| 用配置的位置摆放窗口，并按内容测量宽高 | 不启动倒计时，面板的工作计时不受影响 |
| 显示图片时，把提示面板按配置的位置浮在图片上 | 不抓取键盘，不会把设置窗口挡在外面 |
| 用配置的字体渲染提示语，随机抽一条真实的 | **不真的锁屏**：锁上无法靠 5 秒超时解除 |
| 图片全屏铺满并按间隔轮播（切换时有交叉淡入淡出） | 不执行「休息命令」（它会活过预览） |
| 视频真的全屏播放 | 不做淡入动画（否则头几秒看不出位置） |
| 显示取消休息 / 推迟 / 锁定按钮 | |

> **图片模式下的「位置」指的是提示面板，不是窗口**。全屏图片的动作里，
> 窗口必须铺满整块屏幕才有意义，能移动的只有上面那块提示面板。所以在
> 「显示图片」下把 X/Y 设成 `+50,+50`，图片仍然铺满、诗句和按钮出现在
> 右上区域的中央——和「显示消息窗口」用小窗时的落点完全一致。

- 窗口会在 **5 秒**后自动关闭；**点一下**它就立刻关闭。
- 关闭时（超时、点击、切换页面都算）会把预览启动的东西**一并收掉**：
  图片轮播的定时器、视频播放器进程、全屏背景。
- 想换一条提示语看看效果？再按一次「预览」即可，每次都会重新随机。
- 预览开着的时候改字体或位置，窗口会**即时更新**，不必关掉重开。
- 若休息动作选的是「不显示内容（仅执行命令）」，会提示这个动作在屏幕上
  不显示内容，而不是弹一个真实休息时根本不会出现的窗口。

> **为什么锁屏不真锁**：`Lock()` 是不可逆的，一旦锁上就必须输密码才能回来，
> 而预览的 5 秒自动关闭救不回来。所以锁屏动作只预览屏幕上能看到的那部分，
> 真正的锁定留到休息时执行。

> 窗口高度严格贴合内容：提示语一行、两行还是四行，窗口就多高，按钮紧跟在
> 进度条下面。2.2.0 之前这里会多出约 66px 的空白带（原因是最小宽度下的
> 排版高度被当成了最终高度），预览功能上线后才发现并修掉了。

> 按钮看着能按、但按了只会关掉预览，这是刻意的：如果把它们画成灰色的，
> 预览就没法告诉你按钮排不排得下、需不需要换行。

### 定时提醒（闹钟引擎，参照 xfce4-timer-plugin）
- 可添加**多个提醒**，每个提醒有四种触发方式：
  1. **倒计时时长**（时:分:秒）——一次性，到点即停。
  2. **指定时刻**（24 小时制 / UTC）——每天在该时刻触发。设定时刻落在**当前这一分钟**内时会立即触发（剩余秒数为本分钟剩余时间），不会被推到明天；触发后自动排到明天的同一时刻。
  3. **按固定间隔重复**——`每 N 分钟 / 小时 / 天 / 周 / 个月 / 年`，到点自动进入下一轮。
  4. **按日程（日期 / 星期）**——日历式规则，见下。
- 间隔型的对齐规则：分钟/小时/天/周按**固定网格**计算（`每 30 分钟` 会在 :00 和 :30 触发，不会因计时误差逐次漂移）；月/年按**日历**推进（`每 1 个月` 从 1 月 31 日走到 2 月 28 日，而不是滑到 3 月 3 日），闰年也已正确处理。
- **按日程**这一档对应「发生」下拉框的五种频率：**单次**（指定日期时刻，触发一次即结束）、**每天**、**每周**（下面会展开 7 个星期按钮，可多选）、**每月**（按开始日期的「日」）、**每年**（按开始日期的「月-日」）。此外还有：
  - **开始日期**——单次是触发日期；重复规则里是起始日，早于今天的日期不会补触发。
  - **结束日期**（留空 = 永久）与**结束后次数**（0 = 不限）两道刹车，任一到达即停。
  - **时间**——所有日程规则共用的触发时刻（时:分）。
  - 新建提醒切到日程时，开始日期会默认填**今天**；选「每周」时默认勾选**今天对应的星期几**，这样刚建好的规则就是可用的，不会因为字段空白而永不触发。
  - 日程提醒触发后**自动排下一次**；「单次」不会重排，次数或结束日期用尽后状态显示为**已完成**。
  - 若规则本身无解（开始日期已过、结束日期已过、每周却没勾任何一天），该提醒会保持**未武装**状态、显示为「永久」，不会到点乱弹——补齐字段后重新启动即可。
- 每个提醒可独立设置：启动命令、面板加载时自动启动、**链式启动下一个提醒**。设了命令的提醒到点仍会弹通知；只有勾选「有命令时不显示对话框」才会静默执行。
- 全局选项：「有命令时不显示对话框」、默认命令、**重复执行命令**（次数 + 间隔秒）。
- 通过面板右键菜单「添加提醒...」或配置界面第三页的「添加/编辑/删除/启动-停止」管理。
- **列表首列显示状态**，每行开头即可看出该提醒是否在计时：

  | 状态 | 颜色 | 含义 |
  |---|---|---|
  | 运行中 | 绿 | 正在倒计时 |
  | 已暂停 | 橙 | 已启动但时钟被按住 |
  | 已停止 | 灰 | 未启动或被手动停止 |
  | 已完成 | 紫 | 一次性提醒已触发完毕 |

- **「类型」列区分重复性**：`每天`（时刻型）、`循环`（间隔型）、`重复`/`一次性`/`仅一次`（倒计时型）。在添加/编辑对话框里可勾选「重复」，勾选框后面的浅色提示说明该类型下"重复"的含义（`每天 14:00` / `结束后再次开始`），时间随输入实时更新；间隔型本身就是循环，该行自动隐藏。
- **列表实时显示**：运行中的时刻型提醒在「时间」列显示 `设定值 → 剩余`（例如 `14:00 → 22:21:42`），间隔型显示 `每 30 分钟 → 10:22`，每秒刷新。倒计时型只显示剩余时间，避免与设定时长重复。超过 24 小时的剩余时间以 `5d 15:40` 形式显示。
- 时刻型提醒到达后会自动指向**次日同一时刻**，相当于每日提醒；倒计时型到达后停止。
- 每个提醒可自定义**通知内容**（留空则使用默认文案）。
- **面板显示**：黑色加粗咖啡杯（休息）+ 黑色描边圆形时钟（提醒）+ 最近一个活跃提醒的倒计时或具体时刻；深色桌面主题下两者都自动改用白色 symbolic 版本（见「图标与深色主题」）。
- 所有提醒配置持久化到 rc 文件。

### 语言
- **界面语言**：控制配置界面、右键菜单、面板提示与通知文本。
- **休息窗口语言**：单独设置，因为休息窗口是全屏遮罩，可能面向不同的阅读者。
- 两者都支持「跟随系统 / English / 简体中文」，内置双语，切换 LANGUAGE 环境变量 + setlocale，并即时重建已打开的配置窗口。

### 面板时间显示
- 休息时间与提醒时间各有一个「显示为倒计时」开关：勾选显示剩余时间（如 `29:58`），不勾选显示该事件发生的具体时刻（如 `14:30`）。
- 剩余时间**满 1 小时自动切换为 `h:mm:ss`**（如 `23:59:39`），不会出现 `1439:39` 这种四位数分钟；不足 1 小时仍用紧凑的 `mm:ss`，不占用额外宽度。
- 提醒组的「在面板上显示下一个提醒」总开关仍单独控制该组的可见性。

### 健壮性
- 屏保 / 锁屏占用键盘时不抢占输入、不弹错误框，静默跳过该次休息，解锁后系统输入正常。
- 提示语组的释放逻辑分两条路径：`_group_clear()` 只释放内容（用于 `GArray` 里的元素，
  结构体内存在数组自己的内存块里），`_group_free()` 额外释放结构体本身（只用于
  `_group_new()` 分配的堆指针）。混用两者会让 glibc 以 `free(): invalid pointer` 中止，
  表现是插件带着「unexpectedly left the panel」从面板上消失——2.2.0 修掉了这个问题。

## 安装

ChronoGuard 既可以下载现成的二进制包用系统包管理器本地安装，也可以从源码构建。
安装后都会同时准备两种形态：XFCE 面板插件 `libchronoguard.so`，以及独立托盘
程序 `chronoguard`（仅当系统装了 AppIndicator 开发包时才会编译）。两者可以只装
其中一种，也可以同时装。

### 0. 二进制包本地安装（推荐，不用编译）

`dist/` 与 [GitHub Release](https://github.com/Ramble-sudo/chronoguard/releases/tag/v2.2.7)
提供按发行版构建好的包，用系统包管理器直接安装（Release 里同时附有各包的
`SHA256SUMS.*`，可用于校验下载）：

| 发行版 | 文件 | 安装命令 |
|---|---|---|
| Arch Linux | `dist/arch/chronoguard-2.2.7-1-x86_64.pkg.tar.zst` | `sudo pacman -U chronoguard-2.2.7-1-x86_64.pkg.tar.zst` |
| Debian 12 bookworm | `dist/deb/chronoguard_2.2.7-1_debian12_bookworm_amd64.deb` | `sudo apt install ./chronoguard_2.2.7-1_debian12_bookworm_amd64.deb` |
| Debian 13 trixie | `dist/deb/chronoguard_2.2.7-1_debian13_trixie_amd64.deb` | `sudo apt install ./chronoguard_2.2.7-1_debian13_trixie_amd64.deb` |
| Ubuntu 24.04 noble | `chronoguard_2.2.7-1_ubuntu2404_noble_amd64.deb`（Release 附件） | `sudo apt install ./chronoguard_2.2.7-1_ubuntu2404_noble_amd64.deb` |

`apt install ./xxx.deb` 会自动从软件源补齐运行依赖；`pacman -U` 不会自动装
依赖，缺少的库需先 `sudo pacman -S --needed glib2 gtk3 xfce4-panel libxfce4ui
libxfce4util libayatana-appindicator libnotify libpulse libx11 libxss
hicolor-icon-theme`。只有 x86_64 的预编译包，arm64 请按下面的「系统安装」自建。

> Ubuntu 22.04 自带 XFCE 4.16，低于项目要求的 `libxfce4panel ≥ 4.18`，无法
> 直接安装本包；需要先升级 XFCE 组件，或改用源码自行构建。

安装后重载面板即可在「添加新项」里找到 ChronoGuard：

```bash
xfce4-panel -r
```

卸载：`sudo pacman -R chronoguard` 或 `sudo apt remove chronoguard`。

### 1. 安装依赖

| 依赖 | pkg-config 名称 | 用途 |
|---|---|---|
| GLib ≥ 2.66 | `glib-2.0` | 基础数据结构、主循环 |
| GTK3 ≥ 3.24 | `gtk+-3.0` | 配置窗口、休息窗口 |
| libxfce4panel ≥ 4.18 | `libxfce4panel-2.0` | 面板插件 ABI（**构建必装**，独立程序运行时不链接） |
| libxfce4ui ≥ 4.18 | `libxfce4ui-2` | 对话框控件（两种形态都用到） |
| libxfce4util ≥ 4.18 | `libxfce4util-1.0` | rc 配置读写（两种形态都用到） |
| meson ≥ 0.54 / ninja / gettext | — | 构建系统与翻译编译 |

可选依赖（缺了仍能编译，只是少对应能力）：

| 依赖 | 缺失后的影响 |
|---|---|
| `x11` | 无法扫描窗口，「全屏窗口 / 名单应用」忙碌检测失效；可用 `-Dx11=disabled` 显式关闭 |
| `xscrnsaver` | 锁屏检测只剩 D-Bus 通道，没有 X11 兜底 |
| `libnotify` | 提醒到点不弹系统通知（自有对话框仍会弹） |
| `libpulse` | 无法判断「是否正在出声」 |
| `ayatana-appindicator3-0.1` 或 `appindicator3-0.1` | **不编译独立托盘程序**；面板插件不受影响 |
| `mpv` / `vlc` / `ffplay` | 「播放视频」休息动作运行时需要，不是编译依赖 |

各发行版的一条命令（按你的发行版选一条）：

```bash
# Arch Linux / Manjaro
sudo pacman -S --needed base-devel meson ninja gettext gtk3 xfce4-panel \
    libnotify libpulse libx11 libxscrnsaver libayatana-appindicator

# Debian / Ubuntu / Linux Mint（旧系统若没有 Ayatana 包，把最后一项换成 libappindicator3-dev）
sudo apt install build-essential meson ninja-build gettext \
    libgtk-3-dev libxfce4panel-2.0-dev libxfce4ui-2-dev libxfce4util-dev \
    libnotify-dev libpulse-dev libx11-dev libxss-dev libayatana-appindicator3-dev

# Fedora
sudo dnf install gcc meson ninja-build gettext gtk3-devel xfce4-panel-devel \
    libxfce4ui-devel libxfce4util-devel libnotify-devel pulseaudio-libs-devel \
    libX11-devel libXScrnSaver-devel libayatana-appindicator-gtk3-devel

# openSUSE（AppIndicator 开发包名随版本变化，用 zypper se ayatana/appindicator 查；
# 判定标准是 pkg-config 能找到 ayatana-appindicator3-0.1 或 appindicator3-0.1）
sudo zypper install gcc meson ninja gettext-tools gtk3-devel xfce4-panel-devel \
    libxfce4ui-devel libxfce4util-devel libnotify-devel libpulse-devel \
    libX11-devel libXss-devel
```

确认 AppIndicator 是否就绪：

```bash
pkg-config --exists ayatana-appindicator3-0.1 && echo "Ayatana AppIndicator: OK"
pkg-config --exists appindicator3-0.1 && echo "AppIndicator: OK"
```

### 2. 系统安装（所有用户）

```bash
git clone https://github.com/Ramble-sudo/chronoguard.git
cd chronoguard
meson setup build
ninja -C build
sudo ninja -C build install
xfce4-panel -r
```

装完在 XFCE 面板 →「添加新项」→ 搜索 **ChronoGuard** 即可添加。

> `xfce4-panel -r` 只是在原进程里重载插件，不会改你的面板布局。
> **不要用 `xfce4-panel -q`**：那会退出面板，若之后启动失败，面板会整个消失。

### 3. 仅当前用户安装（不需要 sudo，推荐）

用单独的 `build-user` 目录，避免和系统安装的 prefix 混在一起：

```bash
meson setup --prefix="$HOME/.local" build-user
ninja -C build-user
ninja -C build-user install
xfce4-panel -r
```

安装后的位置：

```
~/.local/bin/chronoguard
~/.local/lib/xfce4/panel/plugins/libchronoguard.so
~/.local/share/xfce4/panel/plugins/chronoguard.desktop
~/.local/share/locale/<lang>/LC_MESSAGES/chronoguard.mo
~/.local/share/icons/hicolor/{48x48,scalable}/apps/chronoguard*
```

`~/.local` 本身就在 XFCE 的默认搜索路径中，一般无需设置 `XDG_DATA_DIRS`。
如果「添加新项」里搜不到，先确认上面两个 `.so` / `.desktop` 文件都在；
仍搜不到就退回系统安装（极少数环境只扫系统目录）。

### 4. 验证安装

在折腾配置之前，先用这几条确认两个目标都到位：

```bash
# 面板插件与独立程序（用户安装的路径）
ls ~/.local/lib/xfce4/panel/plugins/libchronoguard.so
ls ~/.local/bin/chronoguard

# 独立程序不应链接 libxfce4panel，插件则应链接
ldd ~/.local/bin/chronoguard | grep libxfce4panel || echo "独立程序：未链接面板库（预期）"

# 构件目录里也能直接看到两个产物
ls build-user/panel-plugin/libchronoguard.so build-user/panel-plugin/chronoguard
```

如果 `chronoguard` 不存在，说明 `meson setup` 时没找到 AppIndicator 开发包。
装好包后需要重建配置目录：`meson setup --wipe build-user && ninja -C build-user`。

### 5. 运行独立托盘程序

```bash
chronoguard &                       # 系统安装
~/.local/bin/chronoguard &          # 用户安装（PATH 里没有 ~/.local/bin 时用绝对路径）
```

托盘图标显示咖啡杯和到下一次休息的倒计时。要开机自启，在会话的「自启应用」
里加一条指向 `chronoguard` 的项，或写入 `~/.config/autostart/chronoguard.desktop`：

```ini
[Desktop Entry]
Type=Application
Name=ChronoGuard
Comment=Eye-friendly break reminders
Exec=/home/你的用户名/.local/bin/chronoguard
Icon=chronoguard
Terminal=false
X-GNOME-Autostart-enabled=true
```

系统安装时把 `Exec` 写成 `Exec=chronoguard` 即可。GNOME 需要安装
AppIndicator/GNOME Shell 扩展才会显示托盘图标；XFCE 原生支持，KDE / MATE /
Budgie 大多原生支持。Wayland 会话下程序可以运行，但依赖 X11 的忙碌检测
（全屏窗口、名单应用）会失效，建议构建时加 `-Dx11=disabled`。

两种形态的配置文件互相隔离，可以同时运行：

| 形态 | 配置文件 |
|---|---|
| 面板插件 | `~/.config/xfce4/panel/chronoguard-N.rc` |
| 独立程序 | `~/.config/chronoguard/chronoguard.rc` |

更完整的运行形态说明见[独立托盘程序](#独立托盘程序)。

### 6. 构建选项与更新

```bash
meson configure build                # 列出全部选项
meson setup build --buildtype=release  # 发布构建（默认 debugoptimized）
meson setup build -Dx11=disabled     # Wayland 环境显式关闭 X11 扫描
```

项目自定义选项只有 `-Dx11`（`auto` / `enabled` / `disabled`）；AppIndicator
是自动探测的，没有开关。更新代码后不必重新 `meson setup`：

```bash
git pull
ninja -C build && sudo ninja -C build install
xfce4-panel -r                       # 面板版必须重启面板才会加载到新 .so
pkill -x chronoguard && chronoguard &  # 独立版重启进程才会用到新二进制
```

用户安装去掉 `sudo`，并把 `build` 换成 `build-user`。

### 7. 卸载

```bash
sudo ninja -C build uninstall        # 系统安装；卸载前先 xfce4-panel -r
ninja -C build-user uninstall        # 用户安装
```

两种形态都**不会**随卸载删除配置。要彻底清理，手动删除上表中的 rc 文件。
如果只想要面板插件、不想要独立程序，删掉 `chronoguard` 可执行文件即可，
反之亦然；两者没有运行时依赖。

也可以直接用发行版包管理器安装。仓库附带了打包脚手架：

- **Arch Linux**：`packaging/aur/` 里是可直接提交到 AUR 的 `PKGBUILD`、`.SRCINFO`
  与补丁；发布后用 `yay -S chronoguard` 或 `paru -S chronoguard` 安装。
- **Debian / Ubuntu**：根目录的 `debian/` 是标准 debhelper 配置，装好
  `Build-Depends` 后执行 `dpkg-buildpackage -us -uc -b` 即可得到包含插件与独立
  程序的 `.deb`。

详细的依赖说明、逐项排错、共存说明和两种打包方式的构建步骤见
**[INSTALL.zh_CN.md](INSTALL.zh_CN.md)**。

## 独立托盘程序

`ninja` 会同时构建两个目标：面板插件 `libchronoguard.so` 和独立可执行程序
`chronoguard`（安装到 `~/.local/bin/chronoguard` 或系统的 `bindir`）。

```bash
# 开机自启：把下面这行加进会话自启，或用你的桌面提供的「自启应用」设置
chronoguard &
```

独立程序不依赖 XFCE 面板，只要桌面提供 **AppIndicator / StatusNotifierItem**
协议即可（XFCE、GNOME 需装 appindicator 扩展、KDE、MATE、Budgie 等大多数现代
Linux 桌面都支持）。构建时需要 `ayatana-appindicator3-0.1` 或 `appindicator3-0.1`；
若两者都没有，meson 会跳过独立程序，只构建面板插件，不影响面板版。

**运行形态**

- 托盘图标显示咖啡杯，并在标签上实时显示到下一次休息的倒计时。
- 右键菜单与面板插件一致：启用开关、立即休息、添加提醒、重置计时，外加
  「设置 / 关于 / 退出」。
- 休息动作、图片轮播、视频播放、锁屏、忙碌检测等**全部与面板版共用同一份
  代码**，行为完全相同。

**与面板插件并存且互不干扰**

| | 面板插件 | 独立程序 |
|---|---|---|
| 可执行文件 | `libchronoguard.so`（面板加载） | `chronoguard` |
| 配置文件 | `~/.config/xfce4/panel/chronoguard-N.rc` | `~/.config/chronoguard/chronoguard.rc` |
| 宿主 | XFCE 面板 | 系统托盘 |

两者各自读写自己的配置，可以同时运行。若你从面板版迁移到独立版，需要在
独立版的「设置」里重新填一遍（或从面板 rc 复制对应键值到 `~/.config/chronoguard/chronoguard.rc`）。

**架构**：`chronoguard.c` 及所有业务模块（计时、休息、提醒、图片、视频、检测）
是两个目标共用的同一份源码。差异只在「宿主适配层」：
`chronoguard-host-xfce.c` 把调用转发给 `xfce_panel_plugin_*`，
`chronoguard-host-tray.c` 则用 AppIndicator 实现同样的接口。未来要支持新的
桌面或操作系统，只需再写一个宿主适配文件，业务逻辑一行都不用改。

## 配置

两种形态使用各自的配置文件（见上表），键名相同，以 `chronoguard-` 开头。主要项：

| 配置键 | 说明 |
|---|---|
| `chronoguard-break-countdown-seconds` | 工作间隔（秒） |
| `chronoguard-lock-countdown-seconds` | 休息时长（秒） |
| `chronoguard-idle-detection` | 是否启用空闲检测 |
| `chronoguard-idle-threshold-seconds` | 空闲判定阈值（秒）。注意：界面上以**分钟**填写，写入 rc 时会换算成秒；改完立刻用日志里的 `settings loaded: ... idle=on/900s` 核对是否已生效 |
| `chronoguard-prebreak-seconds` | 休息预告提前量（秒） |
| `chronoguard-strict-mode` | 严格模式 |
| `chronoguard-break-action` | 休息动作（0 普通窗口 / 1 屏保 / 2 图片 / 3 播放视频 / 4 不显示内容，仅执行命令） |
| `break-video-path` | 「播放视频」休息动作的视频文件路径 |
| `chronoguard-break-command-enabled` | 是否在休息开始时执行命令（独立于休息动作，可叠加） |
| `break-command` | 休息开始时执行的命令行（经 shell 运行，不等待、不收集输出） |
| `chronoguard-break-image-path` | 单张图片路径（与 `break-image-dir`、`break-image-list` 合并使用） |
| `chronoguard-fade-in` / `chronoguard-fade-in-duration-ms` | 淡入及持续时间 |
| `chronoguard-random-messages` | 随机提示语总开关 |
| `chronoguard-use-default-messages` | 内置的 6 条默认提示语是否参与随机（默认 `true`；关掉则只用自定义组） |
| `chronoguard-hide-break-countdown` | 隐藏休息窗口上的倒计时文字（窗口仍会自动关闭，所以不会漏掉休息） |
| `chronoguard-hide-break-window` | 隐藏整个休息窗口面板（不显示提示/倒计时/按钮，保留所选动作；休息到点自动结束） |
| `chronoguard-message-font` | 提示语字体（Pango 字体描述，如 `Sans Bold 16`；空串 = 内置粗体 12pt） |
| `chronoguard-break-position-x` / `chronoguard-break-position-y` | 休息窗口中心相对屏幕中心的**百分比**，`100%` = 半屏宽/半屏高；`0,0` = 居中，X 右正、**Y 上正** |
| `chronoguard-break-offset-x` / `chronoguard-break-offset-y` | **2.2.1 的旧键**，像素偏移，X 右正、Y 下正。只读一次换算成百分比，新写入不再使用 |
| `chronoguard-break-window-x` / `chronoguard-break-window-y` | **2.2.0 的旧键**，绝对左上角坐标，`-1` = 居中。只读一次用于迁移，新写入不再使用 |
| `chronoguard-allow-cancel` / `chronoguard-cancel-window-seconds` | 允许取消休息及可点击时间窗 |
| `chronoguard-allow-postpone` / `chronoguard-postpone-window-seconds` | 允许推迟及可点击时间窗 |
| `chronoguard-ui-language` | 界面语言（0 跟随系统 / 1 英文 / 2 简体中文） |
| `chronoguard-break-window-language` | 休息窗口语言（0 跟随系统 / 1 英文 / 2 简体中文），独立于界面语言 |
| `chronoguard-break-countdown-mode` | 面板休息时间显示为倒计时（true）或具体时刻（false） |
| `chronoguard-reminder-countdown-mode` | 面板提醒时间显示为倒计时（true）或具体时刻（false） |
| `chronoguard-display-reminder` | 面板是否显示下一个提醒 |
| `chronoguard-resume-screensaver` | 休息结束时若仍空闲则启动屏保 |
| `chronoguard-resume-idle-seconds` | 判定"仍空闲"所需的空闲秒数 |
| `chronoguard-skip-disable-seconds` | 休息开始后「推迟」和「取消休息」按钮的禁用期（秒）；期内两个按钮都变灰，到期后一起恢复 |
| `chronoguard-persist-state` | 持久化运行状态 |
| `break-image-dir` | 休息图片目录：扫描顶层（不递归）受支持的图片，并与单张图片、文件列表合并、去重、按路径排序 |
| `break-image-list` | 额外图片文件，一行一个路径 |
| `chronoguard-image-rotate-seconds` | 图片切换间隔（秒），0 表示只显示第一张 |
| `chronoguard-image-fade-ms` | 图片切换淡入淡出时长（毫秒，0 表示立即切换，默认 500；上限 10000），多屏同步过渡 |
| `chronoguard-display-time` | 面板是否显示时间文字（true 显示 h:mm:ss，false 只留图标）。2.1.0 起取代旧的 display-seconds / display-hours |
| `chronoguard-focus-detection` | 忙碌屏幕检测总开关 |
| `chronoguard-focus-detect-fullscreen` / `-apps` / `-lock` / `-audio` | 分别检测全屏窗口 / 名单中的应用 / 屏保锁屏 / 音视频播放中 |
| `chronoguard-focus-app-list` | 忙碌应用名单（WM_CLASS 词元，逗号分隔，按词元边界匹配；配置界面中以列表+添加/编辑/删除按钮维护） |

定时提醒保存在独立 rc 分组 `chronoguard-alarm-N`（每个提醒一项：name/command/info/message/time/mode/interval-unit/is_countdown/is_utc/autostart/repeat/running/stopped/remaining/next；日程规则另有 schedule-kind/weekdays/start-date/end-date/end-count/fired-count）与 `chronoguard-alarm-options`（全局命令与重复设置）。`mode` 与 `interval-unit` 为 2.0.0 新增，同时保留 `is_countdown` 供旧版读取。日程字段中 `weekdays` 是位掩码（bit 0 = 周日 … bit 6 = 周六），`start-date` / `end-date` 为 `YYYYMMDD` 整数、0 表示未设置。

自定义提示语组保存在独立 rc 分组 `message-group-N`（2.2.0 起）：

| 键 | 含义 |
| --- | --- |
| `name` | 组名，用户可改（如「格言」「诗词」） |
| `enabled` | 该组是否参与随机抽取 |
| `text0`、`text1`… | 该组的提示语，**一条一个键**。多行提示语里的换行在 rc 中以 `\n` 转义保存 |

序号 `N` 在每次保存时按数组顺序重排（保存前先清空整个 `message-group-*` 命名空间），所以删掉一个组不会留下复活用的陈旧键。这些键与 `chronoguard-*` 主键分开存放，因此手动编辑 rc 时互不干扰。

2.1.0 新增日程模式（`mode=3`，`CHRONOGUARD_ALARM_SCHEDULE`）及其字段：`schedule-kind`（0 单次 / 1 每天 / 2 每周 / 3 每月 / 4 每年）、`weekdays`（星期位掩码，bit 0 = 周日）、`start-date` / `end-date`（YYYYMMDD，0 表示未设/永久）、`end-count`（触发次数上限，0 无限）、`fired-count`（已触发次数）。这些字段对所有提醒都写入，旧提醒按默认值读取，行为不变。

`running`、`stopped`、`remaining` 为 2.0.2 新增，三者描述"重启后这个提醒该不该继续跑"：

| 键 | 含义 |
| --- | --- |
| `running` | 会话结束时它是否在运行。为 `true` 时重启后直接恢复（countdown 从 `remaining` 处继续），无需勾选"加载时自动启动" |
| `stopped` | 用户显式按过 Stop。为 `true` 时即使勾了"加载时自动启动"也保持停止；再次按 Start 会清除 |
| `remaining` | 仅 countdown 模式写盘：停下的那一刻还剩多少秒。时刻型与间隔型自己重算目标，不写这个键以免留下过期数字 |

配置项全部即时写盘：每个选项回调改完值立刻保存，同时插件响应面板的 `save` 信号（注销、保存会话、重启面板时触发），所以中途断电或崩溃不会丢掉刚改的设置。

## 排查：倒计时为什么暂停

插件暂停倒计时有两类原因，界面上都表现为「数字不动了」，但根因完全不同：

| 暂停原因 | 判定条件 | 面板提示 |
|---|---|---|
| 空闲 | `idle >= chronoguard-idle-threshold-seconds` | 「已暂停（空闲）」 |
| 忙碌屏幕 | 全屏窗口 / 音视频播放中 / 名单应用**且正在使用** | 「已暂停（忙碌屏幕）」 |

**屏保和锁屏不算「忙碌屏幕」。** 它们只会在你停止操作之后出现，本质是空闲的结果，
因此统一由上面的空闲阈值判定。早期版本把「屏幕已被覆盖」也当成忙碌，导致系统屏保
（XFCE 默认 5 分钟）一启动就暂停倒计时，完全绕过你设的阈值——现在不会了：
屏保在第 5 分钟亮起时倒计时照常走，直到空闲真正达到你设的 15 分钟才暂停。
「忙碌屏幕检测」里的「屏保 / 锁屏」开关因此只保留为兼容项，不再单独构成暂停理由。

**文档阅读器是一个例外。** 全屏的 PDF 阅读器不拦——Evince、Okular、Xpdf、Zathura、MuPDF、qpdfview、Foliate、Calibre 等按 WM_CLASS 识别，内置清单而非另开输入框（这不是偏好问题，而是「这个程序是什么」的问题）。同一类里如果放的是幻灯片（Impress）或视频，仍然照常暂停。

**「在运行」不等于「在忙」。** 三条判定规则的边界是刻意这样划的：

| 情况 | 判定 | 理由 |
|---|---|---|
| 任何窗口全屏 | 暂停 | 演讲、放映、在线学习、看视频，屏幕被完全占用 |
| **全屏的文档阅读器**（Evince / Okular / Xpdf / Zathura 等） | **继续** | 全屏看 PDF 仍然是在阅读，中途打断比休息晚一点更糟 |
| 正在出声（未静音/未暂停的播放流） | 暂停 | 会议、网课、视频，说明此刻真的在看/在听 |
| 名单应用在前台，且一分钟内点过/敲过键盘 | 暂停 | 静音会议、看着共享屏幕的情况 |
| 名单应用在前台，但人不在（一分钟无操作） | **继续** | 开着会议软件挂机、切窗口去做别的，不算被打断 |
| 名单应用在后台运行 | **继续** | 只启动不打扰 |
| 浏览器普通窗口查文档、写代码 | **继续** | 不是全屏也不出声 |
| 全屏看 PPT 放映（Impress / LibreOffice） | 暂停 | 正在演讲，不是阅读 |

早期版本把「名单里的应用成为前台窗口」直接当作忙碌，导致开着 Zoom 或浏览器就停止倒计时。现在名单应用还必须证明自己正被使用（一分钟内有过输入），否则不拦。

`tools/` 下有一个诊断程序，直接复用插件自己的检测代码，每秒打印全部输入和最终判定：

```sh
sh tools/diagnose-pause.sh
```

输出示例（`->` 后面就是插件此刻会不会暂停）：

```
config: idle=on/900s focus=on full=1 apps=1 lock=1 audio=1
t=  0s idle=  80/ 900 fullscreen=0 apps=0 lock=0 audio=0  ->  (running)
t=120s idle= 200/ 900 fullscreen=0 apps=0 lock=0 audio=0  ->  (running)
t=300s idle= 380/ 900 fullscreen=1 apps=0 covered=0 audio=1  ->  PAUSE(busy-screen)
```

`covered` 只表示「屏幕被屏保或锁屏覆盖」，仅供参考，不参与暂停判定；
真正决定暂停的是 `idle` 是否达到阈值，以及 `fullscreen` / `apps` / `audio`。

看到 `PAUSE(busy-screen)` 就知道是忙碌屏幕检测误判（例如某个全屏窗口或后台音乐），
看到 `PAUSE(idle)` 才是空闲阈值。先跑这个比翻日志快得多；也可以用
`G_MESSAGES_DEBUG=chronoguard xfce4-panel` 看插件自己的 `pause reasons changed` 日志，
两者结论一致。

## 反馈

问题与建议请提交到：<https://github.com/Ramble-sudo/chronoguard/issues>（如仓库地址变更，以实际地址为准）。
