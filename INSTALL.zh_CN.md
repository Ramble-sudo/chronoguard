# ChronoGuard 编译与安装说明

本文档说明如何从源码构建并安装 ChronoGuard 2.2.0。
适用于 XFCE 4.18 及以上版本的面板。

如果你只想用，不打算改代码，可以直接跳到 [第 2 节](#2-快速安装三行命令)。

---

## 1. 依赖

### 1.1 必需依赖

| 依赖 | 最低版本 | 用途 |
|---|---|---|
| `glib-2.0` | 2.66.0 | 主干数据结构、GArray / GPtrArray / GHashTable |
| `gtk+-3.0` | 3.24.0 | 全部界面（配置对话框、休息窗口） |
| `libxfce4panel-2.0` | 4.18.0 | 面板插件 ABI |
| `libxfce4ui-2` | 4.18.0 | `xfce_gtk_frame_box_new` 等界面辅助 |
| `libxfce4util-1.0` | 4.18.0 | rc 配置文件读写 |
| `meson` | 0.54.0 | 构建系统 |
| `ninja` | — | 构建后端 |
| `gettext` | — | 生成 `.mo` 翻译文件（`msgfmt`） |

版本下限写在 `meson.build` 的 `dependency_versions` 里，低于这个版本 `meson setup`
会直接报错并指出缺哪一项。

### 1.2 可选依赖

这些库缺失时**不会**导致构建失败，对应的功能会自动降级：

| 依赖 | 缺失后的影响 |
|---|---|
| `x11` | 无法读取窗口列表，忙碌屏幕检测里的「全屏窗口」和「应用名单」失效；可用 `-Dx11=disabled` 显式关掉 |
| `xscrnsaver` | 锁屏检测只剩 D-Bus 一条路，没有 X11 兜底 |
| `libnotify` | 定时提醒到点不弹桌面通知（仍会弹插件自己的对话框） |
| `libpulse` | 无法通过 PulseAudio 判断「是否正在出声」，音视频播放检测失效 |

是否启用由 `meson.build` 里的 `feature_cflags` 自动探测，编译时会定义
`HAVE_LIBX11` / `HAVE_XSCRNSAVER` / `HAVE_LIBNOTIFY` / `HAVE_LIBPULSE`。

### 1.3 各发行版的包名

**Arch Linux / Manjaro**

```bash
sudo pacman -S --needed base-devel meson ninja gettext \
    gtk3 xfce4-panel libnotify libpulse libx11 libxscrnsaver
```

**Debian / Ubuntu / Linux Mint**

```bash
sudo apt install build-essential meson ninja-build gettext \
    libgtk-3-dev libxfce4panel-2.0-dev libxfce4ui-2-dev libxfce4util-dev \
    libnotify-dev libpulse-dev libx11-dev libxss-dev
```

**Fedora**

```bash
sudo dnf install gcc meson ninja-build gettext \
    gtk3-devel xfce4-panel-devel libxfce4ui-devel libxfce4util-devel \
    libnotify-devel pulseaudio-libs-devel libX11-devel libXScrnSaver-devel
```

**openSUSE**

```bash
sudo zypper install gcc meson ninja gettext-tools \
    gtk3-devel xfce4-panel-devel libxfce4ui-devel libxfce4util-devel \
    libnotify-devel libpulse-devel libX11-devel libXss-devel
```

---

## 2. 快速安装（三行命令）

```bash
meson setup build
ninja -C build
sudo ninja -C build install
```

然后重启面板让新插件被加载：

```bash
xfce4-panel -r
```

最后在面板上右键 →「面板」→「添加新项」→ 搜索 **ChronoGuard** 添加。

> `xfce4-panel -r` 只是在原进程内重新加载插件，不会关掉你的面板布局。
> 不要用 `xfce4-panel -q`（退出）——如果之后启动失败，面板会整个消失。

---

## 3. 只装给当前用户（不需要 sudo，推荐）

装到 `~/.local` 不会污染系统目录，也不需要 root，卸载时删目录即可：

```bash
meson setup --prefix="$HOME/.local" build-user
ninja -C build-user
ninja -C build-user install
xfce4-panel -r
```

安装位置如下（都在 `~/.local` 下）：

```
~/.local/lib/xfce4/panel/plugins/libchronoguard.so
~/.local/share/xfce4/panel/plugins/chronoguard.desktop
~/.local/share/locale/<lang>/LC_MESSAGES/chronoguard.mo
~/.local/share/icons/hicolor/{48x48,scalable}/apps/chronoguard*.{png,svg}
```

`~/.local` 本来就在 XFCE 的默认搜索路径里，不需要改 `XDG_DATA_DIRS`。

### 3.1 如果面板找不到插件

极少数环境下 XFCE 只在系统目录里找插件。检查：

```bash
# 插件 .so 是否就位
ls ~/.local/lib/xfce4/panel/plugins/libchronoguard.so

# 桌面入口是否就位
ls ~/.local/share/xfce4/panel/plugins/chronoguard.desktop
```

如果两个文件都在但「添加新项」里还是没有 ChronoGuard，说明面板没扫到用户目录。
这时退回系统安装（第 2 节）。

---

## 4. 构建选项

```bash
meson configure build      # 列出全部选项
```

与 ChronoGuard 有关的只有一项：

| 选项 | 默认 | 说明 |
|---|---|---|
| `-Dx11` | `auto` | X11 支持。`auto` = 有就编进去，`enabled` = 必须有，`disabled` = 明确不要 |

例如在 Wayland 环境里不需要 X11：

```bash
meson setup build -Dx11=disabled
```

其余是标准的 meson 选项，常用的是 `--buildtype=release`（去掉调试符号、体积更小）：

```bash
meson setup build --buildtype=release
```

默认 `buildtype=debugoptimized`，即带优化但保留调试信息，适合日常使用也方便报 bug 时回溯。

---

## 5. 更新已安装的版本

拉取新代码后不需要重新 `meson setup`，直接重编重装：

```bash
git pull
ninja -C build
sudo ninja -C build install     # 用户安装则去掉 sudo
xfce4-panel -r
```

**务必执行最后一步。** 面板会把 `.so` 加载到自己的进程里并一直持有，不重启面板
就换库，你看到的还是旧界面——这是「我明明改了设置项却没变化」最常见的原因。

---

## 6. 卸载

**用户安装（第 3 节）：**

```bash
ninja -C build-user uninstall
```

或直接删掉对应文件（`~/.local` 下的 4 个位置见 3 节）。

**系统安装（第 2 节）：**

```bash
sudo ninja -C build uninstall
```

卸载前后请先 `xfce4-panel -r`，否则面板还持有已删除的库文件，下次启动才会报错。

插件自身的配置不会被卸载删除，它保存在面板插件的 rc 文件里
（`~/.config/xfce4/panel/chronoguard-<数字>.rc`）。彻底清理时手动删掉这个文件即可。

---

## 7. 常见问题

### 面板上出现「ChronoGuard 意外退出面板」

一般是插件进程里发生了非法内存访问。先确认你装的是最新代码：

```bash
ninja -C build && ninja -C build install && xfce4-panel -r
```

2.2.0 修掉了一个 `free(): invalid pointer`（提示语组的释放路径用错了函数，
把数组内的元素当成堆对象释放了）。如果你在 2.1.1 及更早版本遇到这个问题，升级即可。

若升级后仍复现，用下面的命令拿到回溯：

```bash
G_MESSAGES_DEBUG=chronoguard gdb --args xfce4-panel -r 2>&1 | tee /tmp/cg.log
# 崩溃后输入 bt 回车
```

### 「添加新项」里搜不到 ChronoGuard

见 [3.1](#31-如果面板找不到插件)。

### 编译时报缺少某个 `-dev` / `-devel` 包

`meson setup` 的报错会直接给出 pkg-config 名称，例如：

```
Dependency libxfce4panel-2.0 found: NO
```

按 1.3 节装对应包。注意 Arch 上开发文件通常和运行库在同一个包里，不需要单独的
`-dev` 包。

### 中文界面没生效

`.mo` 文件需要装到正确位置，并且 `LANGUAGE` / `LANG` 是中文环境：

```bash
ls ~/.local/share/locale/zh_CN/LC_MESSAGES/chronoguard.mo   # 用户安装
ls /usr/share/locale/zh_CN/LC_MESSAGES/chronoguard.mo       # 系统安装
```

ChronoGuard 的界面语言也可以在「显示」标签页里强制指定为简体中文，
不依赖系统 locale。

### 想要调试日志

```bash
G_MESSAGES_DEBUG=chronoguard xfce4-panel -r
```

会输出加载到的设置、每次暂停状态的变化、休息命令的执行等。
排查「倒计时为什么暂停」时，`tools/diagnose-pause.sh` 比翻日志更快，见 README 对应章节。

---

## 8. 与 xfce4-time-out-plugin 共存

ChronoGuard 派生自 `xfce4-time-out-plugin`，但已经完全独立：模块名、gettext 域、
图标、rc 键全都有自己的前缀（`chronoguard-`）。两者可以**同时安装、互不冲突**，
也可以同时添加到面板上。

如果确认不再需要原版，可以卸掉：

```bash
sudo pacman -R xfce4-time-out-plugin      # Arch
sudo apt remove xfce4-time-out-plugin     # Debian/Ubuntu
```

卸载原版**不会**影响 ChronoGuard 的已有配置。
