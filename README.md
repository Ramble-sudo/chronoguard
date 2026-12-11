# ChronoGuard

**护眼定时休息 + 事件定时提醒** —— 一个轻量级的 XFCE 面板插件。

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
1. **显示（Display）**：图标/剩余时间/时/秒的显示开关、**界面语言**（跟随系统 / English / 简体中文）、休息窗口语言、以及「在面板显示最近提醒倒计时」开关。
2. **眼睛保护（Eye protection）**：休息时间设置（工作间隔/休息时长/推迟时长）、行为（允许推迟/取消/自动恢复/严格模式）、智能休息（空闲检测、预告、跳过禁用期、随机提示、状态持久化、取消/推迟窗口、屏保动作、图片、淡入）。
3. **定时提醒（Timed reminders）**：完整移植 xfce4-timer-plugin 的闹钟引擎（见下）。
4. **屏幕保护（Screen saver）**：占位标签，后续版本规划（当前屏保/图片/淡入配置在第二页）。

### 定时休息 / 护眼
- 工作定时与休息定时，到点自动进入休息窗口。
- **空闲检测**：检测用户离开（基于 XScreenSaver），空闲期间暂停计时。
- **休息预告**：休息开始前弹出提示，可临时取消或推迟。
- **严格模式 / 宽松模式**：宽松模式允许提前结束休息。
- **屏保 / 图片背景**：休息窗口可显示屏保动画或自定义图片；多显示器下每屏各显示一张完整图片。
- **淡入动画**：可设置淡入时长。
- **随机提示语**：休息时随机显示护眼 / 活动提示。
- **休息窗口语言**：可独立设置休息窗口为「跟随系统 / English / 简体中文」，内置双语文本，无需系统语言包。

### 定时提醒（闹钟引擎，参照 xfce4-timer-plugin）
- 可添加**多个提醒**，各有名称、倒计时时长或**指定时刻（24 小时制 / UTC）**。
- 每个提醒可独立设置：启动命令、面板加载时自动启动、**链式启动下一个提醒**。
- 全局选项：设置了命令时不弹窗、默认命令、**重复执行命令**（次数 + 间隔秒）。
- 通过面板右键菜单「添加提醒...」或配置界面第三页的「添加/编辑/删除/启动-停止」管理。
- **面板显示**：图标（沿用 ChronoGuard 眼睛图标）+ 最近一个活跃提醒的倒计时。
- 所有提醒配置持久化到 rc 文件。

### 全局语言
- 界面语言开关统一切换配置界面、面板提示、通知文本；内置双语，切换 LANGUAGE 环境变量 + setlocale，立即对新界面生效。
- 休息窗口语言保持独立开关，与界面语言互不干扰。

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
| `chronoguard-break-window-language` | 休息窗口语言（0 跟随系统 / 1 英文 / 2 简体中文） |
| `chronoguard-ui-language` | 界面语言（0 跟随系统 / 1 英文 / 2 简体中文） |
| `chronoguard-display-reminder` | 面板是否显示最近提醒倒计时 |
| `chronoguard-skip-disable-seconds` | 跳过休息后的禁用期 |
| `chronoguard-persist-state` | 持久化运行状态 |

定时提醒保存在独立 rc 分组 `chronoguard-alarm-N`（每个提醒一项：name/command/info/time/is_countdown/is_utc/autostart/next）与 `chronoguard-alarm-options`（全局命令与重复设置）。

## 反馈

问题与建议请提交到：<https://github.com/Ramble-sudo/chronoguard/issues>（如仓库地址变更，以实际地址为准）。
