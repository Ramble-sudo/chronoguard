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

### 定时休息 / 护眼
- 工作定时与休息定时，到点自动进入休息窗口。
- **空闲检测**：检测用户离开（基于 XScreenSaver），空闲期间暂停计时。
- **休息预告**：休息开始前弹出提示，可临时取消或推迟。
- **严格模式 / 宽松模式**：宽松模式允许提前结束休息。
- **屏保 / 图片背景**：休息窗口可显示屏保动画或自定义图片；多显示器下每屏各显示一张完整图片。
- **淡入动画**：可设置淡入时长。
- **随机提示语**：休息时随机显示护眼 / 活动提示。
- **休息窗口语言**：可独立设置休息窗口为「跟随系统 / English / 简体中文」，内置双语文本，无需系统语言包。

### 定时器 / 事件提醒
- 可设定倒计时并在结束时提醒（事件定时）。
- 休息前、休息中可按需取消（Cancel break）或推迟（Postpone），且各自有独立的可点击时间窗口设置。
- 休息状态可持久化（重启后恢复计时）。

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
| `chronoguard-skip-disable-seconds` | 跳过休息后的禁用期 |
| `chronoguard-persist-state` | 持久化运行状态 |

## 反馈

问题与建议请提交到：<https://github.com/Ramble-sudo/chronoguard/issues>（如仓库地址变更，以实际地址为准）。
