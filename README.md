# ChronoGuard

**护眼定时休息 + 事件定时提醒** —— 一个轻量级的 XFCE 面板插件。

当前版本：**2.1.0**（变更历史见 [`NEWS`](NEWS)）

ChronoGuard 在工作时定期提醒你休息、保护眼睛，同时也能作为定时器在指定时刻提醒你处理事件。它占用资源极小，原生集成到 XFCE 面板，不依赖 Electron 等重型运行时。

## 来源与授权

本项目 **派生自 [xfce4-time-out-plugin](https://gitlab.xfce.org/panel-plugins/xfce4-time-out-plugin)**（XFCE 官方面板插件），在其基础上进行了大量功能增强和独立化改造。

- 原作者：Jannis Pohlmann、Florian Rivoal 及 XFCE 开发团队 —— 保留其原始版权声明（见 `AUTHORS`）。
- 新增功能与维护：ramble（2025–2026）。
- 授权：**GPL-2.0-or-later**，与上游一致。完整许可证见 `COPYING`。依据 GPL 第 5(a) 条，被修改的源文件头部保留了原始版权声明，并标注了改动。

本项目已独立命名（模块名、gettext 域、图标、配置文件键均加 `chronoguard-` 前缀），可与原始 `xfce4-time-out-plugin` **同时安装、互不冲突**。

## 功能

### 配置界面（4 个标签页）
点击插件属性后，配置界面分为 4 个标签页：
1. **显示（Display）**：图标/剩余时间/时/秒的显示开关、**界面语言**与**休息窗口语言**（各自可选 跟随系统 / English / 简体中文）、**面板时间显示**（休息时间、提醒时间各有一个「显示为倒计时」开关，不勾选则显示具体时刻 HH:MM）、以及「在面板上显示下一个提醒」开关。
2. **眼睛保护（Eye protection）**：休息时间设置（工作间隔/休息时长/推迟时长）、行为（允许推迟/取消/自动恢复/严格模式）、智能休息（空闲检测、预告、跳过禁用期、随机提示、状态持久化、取消/推迟窗口、**休息结束时若仍空闲则启动屏保**及空闲判定秒数）。
3. **定时提醒（Timed reminders）**：完整移植 xfce4-timer-plugin 的闹钟引擎（见下），每个提醒可自定义**通知内容**。
4. **杂项（Miscellaneous）**：休息动作（锁屏窗口 / 屏保 / 图片）、图片文件、淡入动画与时长。

### 定时休息 / 护眼
- 工作定时与休息定时，到点自动进入休息窗口。
- **空闲检测**：检测用户离开（基于 XScreenSaver），空闲期间暂停计时。
- **休息预告**：休息开始前弹出提示，可临时取消或推迟。
- **严格模式 / 宽松模式**：宽松模式允许提前结束休息。
- **屏保 / 图片背景**：休息窗口可显示屏保动画或自定义图片；多显示器下每屏各显示一张完整图片。
- **淡入动画**：可设置淡入时长。
- **随机提示语**：休息时随机显示护眼 / 活动提示。
- **休息窗口文本**：使用「休息窗口语言」，该设置独立于界面语言，内置双语文本，无需系统语言包。
- **仍空闲则启动屏保**：开启自动恢复后，休息结束的那一刻若用户仍离开（超过设定秒数无鼠标/键盘），不直接解锁回工作状态，而是启动屏保继续遮屏。

### 定时提醒（闹钟引擎，参照 xfce4-timer-plugin）
- 可添加**多个提醒**，每个提醒有三种触发方式：
  1. **倒计时时长**（时:分:秒）——一次性，到点即停。
  2. **指定时刻**（24 小时制 / UTC）——每天在该时刻触发。设定时刻落在**当前这一分钟**内时会立即触发（剩余秒数为本分钟剩余时间），不会被推到明天；触发后自动排到明天的同一时刻。
  3. **按固定间隔重复**——`每 N 分钟 / 小时 / 天 / 周 / 个月 / 年`，到点自动进入下一轮。
- 间隔型的对齐规则：分钟/小时/天/周按**固定网格**计算（`每 30 分钟` 会在 :00 和 :30 触发，不会因计时误差逐次漂移）；月/年按**日历**推进（`每 1 个月` 从 1 月 31 日走到 2 月 28 日，而不是滑到 3 月 3 日），闰年也已正确处理。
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
- **面板显示**：灰度咖啡杯（休息）+ 提醒日历图标 + 最近一个活跃提醒的倒计时或具体时刻。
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

## 安装

依赖：GTK3、libxfce4panel-2.0、libxfce4ui-2、libxfce4util-1.0，以及可选的 X11 / libxscrnsaver。

```bash
meson setup build
ninja -C build
sudo ninja -C build install
xfce4-panel -r
```

之后在 XFCE 面板 →「添加新项」→ 搜索 **ChronoGuard** 即可添加。

## 配置

所有设置保存在 XFCE 面板插件配置中，键名以 `chronoguard-` 开头。主要项：

| 配置键 | 说明 |
|---|---|
| `chronoguard-break-countdown-seconds` | 工作间隔（秒） |
| `chronoguard-lock-countdown-seconds` | 休息时长（秒） |
| `chronoguard-idle-detection` | 是否启用空闲检测 |
| `chronoguard-idle-threshold-seconds` | 空闲判定阈值（秒） |
| `chronoguard-prebreak-seconds` | 休息预告提前量（秒） |
| `chronoguard-strict-mode` | 严格模式 |
| `chronoguard-break-action` | 休息动作（屏保 / 图片 / 普通窗口） |
| `chronoguard-break-image-path` | 自定义图片路径 |
| `chronoguard-fade-in` / `chronoguard-fade-in-duration-ms` | 淡入及持续时间 |
| `chronoguard-random-messages` | 随机提示语 |
| `chronoguard-allow-cancel` / `chronoguard-cancel-window-seconds` | 允许取消及可点击时间窗 |
| `chronoguard-allow-postpone` / `chronoguard-postpone-window-seconds` | 允许推迟及可点击时间窗 |
| `chronoguard-ui-language` | 界面语言（0 跟随系统 / 1 英文 / 2 简体中文） |
| `chronoguard-break-window-language` | 休息窗口语言（0 跟随系统 / 1 英文 / 2 简体中文），独立于界面语言 |
| `chronoguard-break-countdown-mode` | 面板休息时间显示为倒计时（true）或具体时刻（false） |
| `chronoguard-reminder-countdown-mode` | 面板提醒时间显示为倒计时（true）或具体时刻（false） |
| `chronoguard-display-reminder` | 面板是否显示下一个提醒 |
| `chronoguard-resume-screensaver` | 休息结束时若仍空闲则启动屏保 |
| `chronoguard-resume-idle-seconds` | 判定"仍空闲"所需的空闲秒数 |
| `chronoguard-skip-disable-seconds` | 跳过休息后的禁用期 |
| `chronoguard-persist-state` | 持久化运行状态 |
| `chronoguard-display-time` | 面板是否显示时间文字（true 显示 h:mm:ss，false 只留图标）。2.1.0 起取代旧的 display-seconds / display-hours |
| `chronoguard-focus-detection` | 忙碌屏幕检测总开关 |
| `chronoguard-focus-detect-fullscreen` / `-apps` / `-lock` | 分别检测全屏窗口 / 名单中的应用 / 屏保锁屏 |
| `chronoguard-focus-app-list` | 忙碌应用名单（WM_CLASS 关键字，逗号分隔，可编辑） |

定时提醒保存在独立 rc 分组 `chronoguard-alarm-N`（每个提醒一项：name/command/info/message/time/mode/interval-unit/is_countdown/is_utc/autostart/repeat/running/stopped/remaining/next）与 `chronoguard-alarm-options`（全局命令与重复设置）。`mode` 与 `interval-unit` 为 2.0.0 新增，同时保留 `is_countdown` 供旧版读取。

2.1.0 新增日程模式（`mode=3`，`CHRONOGUARD_ALARM_SCHEDULE`）及其字段：`schedule-kind`（0 单次 / 1 每天 / 2 每周 / 3 每月 / 4 每年）、`weekdays`（星期位掩码，bit 0 = 周日）、`start-date` / `end-date`（YYYYMMDD，0 表示未设/永久）、`end-count`（触发次数上限，0 无限）、`fired-count`（已触发次数）。这些字段对所有提醒都写入，旧提醒按默认值读取，行为不变。

`running`、`stopped`、`remaining` 为 2.0.2 新增，三者描述"重启后这个提醒该不该继续跑"：

| 键 | 含义 |
| --- | --- |
| `running` | 会话结束时它是否在运行。为 `true` 时重启后直接恢复（countdown 从 `remaining` 处继续），无需勾选"加载时自动启动" |
| `stopped` | 用户显式按过 Stop。为 `true` 时即使勾了"加载时自动启动"也保持停止；再次按 Start 会清除 |
| `remaining` | 仅 countdown 模式写盘：停下的那一刻还剩多少秒。时刻型与间隔型自己重算目标，不写这个键以免留下过期数字 |

配置项全部即时写盘：每个选项回调改完值立刻保存，同时插件响应面板的 `save` 信号（注销、保存会话、重启面板时触发），所以中途断电或崩溃不会丢掉刚改的设置。

## 反馈

问题与建议请提交到：<https://github.com/Ramble-sudo/chronoguard/issues>（如仓库地址变更，以实际地址为准）。
