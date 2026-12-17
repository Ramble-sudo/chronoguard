# ChronoGuard 编译与安装说明

本文档说明如何从源码构建并安装 **ChronoGuard 2.2.4**。一次构建会同时准备两种形态：

- **XFCE 面板插件** `libchronoguard.so`：需要 XFCE 面板加载，适用于 XFCE 4.18 及以上版本。
- **独立托盘程序** `chronoguard`：不依赖面板，可在任何提供 AppIndicator / StatusNotifierItem 的 Linux 桌面上运行（XFCE、GNOME、KDE、MATE、Budgie 等）。

两种形态共用核心代码，可以同时安装、互不干扰。若只想按最短路径装好，直接跳到 [第 2 节](#2-快速安装三行命令)。

---

## 1. 依赖

### 1.1 必需依赖

| 依赖 | 最低版本 | pkg-config 名称 | 用途 |
|---|---|---|---|
| `glib-2.0` | 2.66.0 | `glib-2.0` | 主干数据结构、GArray / GPtrArray / GHashTable |
| `gtk+-3.0` | 3.24.0 | `gtk+-3.0` | 全部界面（配置对话框、休息窗口） |
| `libxfce4panel-2.0` | 4.18.0 | `libxfce4panel-2.0` | 面板插件 ABI |
| `libxfce4ui-2` | 4.18.0 | `libxfce4ui-2` | `xfce_titled_dialog` 等界面辅助 |
| `libxfce4util-1.0` | 4.18.0 | `libxfce4util-1.0` | rc 配置文件读写 |
| `meson` | 0.54.0 | — | 构建系统 |
| `ninja` | — | — | 构建后端 |
| `gettext` | — | — | 生成 `.mo` 翻译文件（`msgfmt`） |

注意：

- `libxfce4panel` 是**构建时必需**的，因为 meson 无条件检测它；但独立程序**运行时不链接**这个库。
- `libxfce4ui` / `libxfce4util` 两种形态都要用：前者提供对话框控件，后者提供 INI 风格的 rc 读写。独立程序不需要运行 XFCE 会话，仍需要这两个库。
- 版本下限写在 `meson.build` 的 `dependency_versions` 里，低于这个版本 `meson setup` 会直接报错并指出缺哪一项。

### 1.2 可选依赖

这些库缺失时**不会**导致构建失败，对应的功能会自动降级：

| 依赖 | 缺失后的影响 |
|---|---|
| `x11` | 无法读取窗口列表，忙碌屏幕检测里的「全屏窗口」和「应用名单」失效；可用 `-Dx11=disabled` 显式关掉 |
| `xscrnsaver` | 锁屏检测只剩 D-Bus 一条路，没有 X11 兜底 |
| `libnotify` | 定时提醒到点不弹桌面通知（仍会弹插件自己的对话框） |
| `libpulse` | 无法通过 PulseAudio 判断「是否正在出声」，音视频播放检测失效 |
| `ayatana-appindicator3-0.1`（优先）或 `appindicator3-0.1` | **不编译独立托盘程序**；面板插件完全不受影响 |

是否启用由 `meson.build` 自动探测，编译时会定义 `HAVE_LIBX11` / `HAVE_XSCRNSAVER` /
`HAVE_LIBNOTIFY` / `HAVE_LIBPULSE`；AppIndicator 找到 Ayatana 版本时额外定义
`HAVE_AYATANA_APPINDICATOR`。

另外，休息动作里的「播放视频」在**运行时**需要全屏播放器，优先 `mpv`，其次
`vlc` / `ffplay`。它们不是编译依赖，没装的话该动作会回退成普通锁屏窗口。

### 1.3 各发行版的包名

**Arch Linux / Manjaro**

```bash
sudo pacman -S --needed base-devel meson ninja gettext gtk3 xfce4-panel \
    libnotify libpulse libx11 libxscrnsaver libayatana-appindicator
```

`libayatana-appindicator` 在 Arch 的 `extra` 仓库中，头文件与 `.pc` 文件都在同一个包里。

**Debian / Ubuntu / Linux Mint**

```bash
sudo apt install build-essential meson ninja-build gettext \
    libgtk-3-dev libxfce4panel-2.0-dev libxfce4ui-2-dev libxfce4util-dev \
    libnotify-dev libpulse-dev libx11-dev libxss-dev \
    libayatana-appindicator3-dev
```

较旧的系统若没有 `libayatana-appindicator3-dev`，把最后一项换成 `libappindicator3-dev`
（meson 会回退检测 `appindicator3-0.1`）。

**Fedora**

```bash
sudo dnf install gcc meson ninja-build gettext gtk3-devel xfce4-panel-devel \
    libxfce4ui-devel libxfce4util-devel libnotify-devel pulseaudio-libs-devel \
    libX11-devel libXScrnSaver-devel libayatana-appindicator-gtk3-devel
```

**openSUSE**

```bash
sudo zypper install gcc meson ninja gettext-tools gtk3-devel xfce4-panel-devel \
    libxfce4ui-devel libxfce4util-devel libnotify-devel libpulse-devel \
    libX11-devel libXss-devel
```

AppIndicator 开发包在 openSUSE 上随版本改名，请用 `zypper se ayatana` 或
`zypper se appindicator` 搜索；判定标准见下。

### 1.4 确认依赖是否被找到

```bash
# 必需依赖（每条都应打印 OK）
for pc in glib-2.0 gtk+-3.0 libxfce4panel-2.0 libxfce4ui-2 libxfce4util-1.0; do
    pkg-config --exists "$pc" && echo "$pc: OK" || echo "$pc: MISSING"
done

# 独立程序的依赖，二选一即可
pkg-config --exists ayatana-appindicator3-0.1 && echo "Ayatana: OK"
pkg-config --exists appindicator3-0.1 && echo "AppIndicator: OK"
```

若 AppIndicator 两项都 MISSING，仍能正常使用面板插件，只是不会生成
`chronoguard` 可执行文件。

---

## 2. 快速安装（三行命令）

### 2.0 直接装二进制包（不编译）

如果不想自己编译，可以用仓库 `dist/` 或 GitHub Release 里按发行版构建好的包，
通过系统包管理器本地安装：

```bash
# Arch Linux
sudo pacman -U chronoguard-2.2.4-1-x86_64.pkg.tar.zst

# Debian 12 / 13（按发行版选对应的文件名）
sudo apt install ./chronoguard_2.2.4-1_debian12_bookworm_amd64.deb
sudo apt install ./chronoguard_2.2.4-1_debian13_trixie_amd64.deb
```

`apt install ./xxx.deb` 会自动补齐运行依赖；`pacman -U` 不自动装依赖，缺少的库
先用 `sudo pacman -S --needed glib2 gtk3 xfce4-panel libxfce4ui libxfce4util
libayatana-appindicator libnotify libpulse libx11 libxss hicolor-icon-theme` 装好。
装完执行 `xfce4-panel -r` 重载面板即可。

目前仓库内提供 x86_64 的 Arch / Debian 12 / Debian 13 预编译包（Ubuntu 24.04 由
CI 构建）。Ubuntu 22.04（jammy）自带 XFCE 4.16，低于项目
要求的 `libxfce4panel ≥ 4.18`，无法直接使用；arm64 或其它发行版请按下文从源码
构建（`packaging/` 与 `debian/` 可复用，`.github/workflows/packages.yml` 会在
打 tag 时自动重新出包并挂到 Release）。

卸载：`sudo pacman -R chronoguard`（Arch）或 `sudo apt remove chronoguard`（Debian 系）。

后续三行命令是源码安装：

```bash
meson setup build
ninja -C build
sudo ninja -C build install
```

首次构建若还没有源码：

```bash
git clone https://github.com/Ramble-sudo/chronoguard.git
cd chronoguard
```

然后重启面板让新插件被加载：

```bash
xfce4-panel -r
```

最后在面板上右键 →「面板」→「添加新项」→ 搜索 **ChronoGuard** 添加。

> `xfce4-panel -r` 只是在原进程内重新加载插件，不会关掉你的面板布局。
> 不要用 `xfce4-panel -q`（退出）——如果之后启动失败，面板会整个消失。

系统安装的目标位置：

```
/usr/bin/chronoguard                       # 独立程序（若编译时找到了 AppIndicator）
/usr/lib/xfce4/panel/plugins/libchronoguard.so
/usr/share/xfce4/panel/plugins/chronoguard.desktop
/usr/share/locale/<lang>/LC_MESSAGES/chronoguard.mo
/usr/share/icons/hicolor/{48x48,scalable}/apps/chronoguard*   # 含 chronoguard-break/reminder 及各自的 -symbolic.svg
```

`libdir` / `bindir` 的确切值取决于发行版（例如 Fedora 上可能是 `/usr/lib64`），
以 `meson configure build | grep -E '^(prefix|bindir|libdir)'` 的为准。

---

## 3. 只装给当前用户（不需要 sudo，推荐）

装到 `~/.local` 不会污染系统目录，也不需要 root，卸载时删目录即可：

```bash
meson setup --prefix="$HOME/.local" build-user
ninja -C build-user
ninja -C build-user install
xfce4-panel -r
```

建议用单独的 `build-user` 目录，避免和系统安装的 `build` 共用 prefix。
安装位置如下（都在 `~/.local` 下）：

```
~/.local/bin/chronoguard
~/.local/lib/xfce4/panel/plugins/libchronoguard.so
~/.local/share/xfce4/panel/plugins/chronoguard.desktop
~/.local/share/locale/<lang>/LC_MESSAGES/chronoguard.mo
~/.local/share/icons/hicolor/{48x48,scalable}/apps/chronoguard*   # 含 chronoguard-break/reminder 及各自的 -symbolic.svg（深色主题白色图标）
```

`~/.local` 本来就在 XFCE 的默认搜索路径里，通常不需要改 `XDG_DATA_DIRS`。
但部分发行版没有把 `~/.local/bin` 放进 `PATH`，启动独立程序时用绝对路径
`~/.local/bin/chronoguard` 最稳妥。

### 3.1 如果面板找不到插件

```bash
# 插件 .so 是否就位
ls ~/.local/lib/xfce4/panel/plugins/libchronoguard.so

# 桌面入口是否就位
ls ~/.local/share/xfce4/panel/plugins/chronoguard.desktop
```

如果两个文件都在但「添加新项」里还是没有 ChronoGuard，说明面板没扫到用户目录。
这时退回系统安装（第 2 节）。

### 3.2 如果 `chronoguard` 可执行文件不存在

说明 `meson setup` 时没有找到 AppIndicator 开发包。装好包后需要**重建配置目录**：

```bash
pkg-config --exists ayatana-appindicator3-0.1 || pkg-config --exists appindicator3-0.1
meson setup --wipe build-user
ninja -C build-user
ninja -C build-user install
```

也可以直接检查构建产物：`ls build-user/panel-plugin/chronoguard`。

---

## 4. 运行独立托盘程序

```bash
chronoguard &                       # 系统安装
~/.local/bin/chronoguard &          # 用户安装
```

托盘图标显示咖啡杯，标签实时显示到下一次休息的倒计时；右键菜单可以
启用/停用、立即休息、添加提醒、重置计时，以及打开「设置 / 关于 / 退出」。

### 4.1 开机自启

用桌面环境的「自启应用」设置添加 `chronoguard`，或写 desktop 文件：

```bash
mkdir -p ~/.config/autostart
cat > ~/.config/autostart/chronoguard.desktop <<'EOF'
[Desktop Entry]
Type=Application
Name=ChronoGuard
Comment=Eye-friendly break reminders
Exec=/home/你的用户名/.local/bin/chronoguard
Icon=chronoguard
Terminal=false
X-GNOME-Autostart-enabled=true
EOF
```

把 `Exec` 换成你机器上的实际路径；系统安装时写 `Exec=chronoguard` 即可。

### 4.2 桌面支持情况

- **XFCE**：原生显示 AppIndicator 图标。
- **GNOME**：需要安装 AppIndicator / GNOME Shell 扩展，否则托盘图标不出现。
- **KDE / MATE / Budgie**：大多原生支持 StatusNotifierItem。
- **Wayland**：程序可以运行，但依赖 X11 的忙碌检测（全屏窗口、名单应用）失效；
  建议构建时加 `-Dx11=disabled`，不要指望这部分能力在 Wayland 下工作。

### 4.3 与面板插件并存

| | 面板插件 | 独立程序 |
|---|---|---|
| 产物 | `libchronoguard.so`（由面板加载） | `chronoguard` 可执行文件 |
| 配置文件 | `~/.config/xfce4/panel/chronoguard-N.rc` | `~/.config/chronoguard/chronoguard.rc` |
| 宿主 | XFCE 面板 | 系统托盘 |

两者各自读写自己的配置，可以同时运行。从面板版迁移到独立版需要在独立版的
「设置」里重新填一遍，或把面板 rc 的键值复制过去（键名相同）。

---

## 5. 构建选项

```bash
meson configure build      # 列出全部选项
```

项目自定义选项只有一项：

| 选项 | 默认 | 说明 |
|---|---|---|
| `-Dx11` | `auto` | X11 支持。`auto` = 有就编进去，`enabled` = 必须有，`disabled` = 明确不要 |

AppIndicator 是自动探测的，没有开关。例如在 Wayland 环境里不需要 X11：

```bash
meson setup build -Dx11=disabled
```

其余是标准的 meson 选项，常用的是 `--buildtype=release`（去掉调试符号、体积更小）：

```bash
meson setup build --buildtype=release
```

默认 `buildtype=debugoptimized`，即带优化但保留调试信息，适合日常使用也方便报 bug 时回溯。
切换 prefix 或安装缺失的可选依赖后，用 `meson setup --wipe build` 重新生成配置目录。

---

## 6. 更新已安装的版本

拉取新代码后不需要重新 `meson setup`，直接重编重装：

```bash
git pull
ninja -C build
sudo ninja -C build install     # 用户安装则去掉 sudo
xfce4-panel -r                  # 面板版：重启面板才会加载新 .so
pkill -x chronoguard && chronoguard &   # 独立版：重启进程才会用到新二进制
```

**面板那一步务必执行。** 面板会把 `.so` 加载到自己的进程里并一直持有，不重启面板
就换库，你看到的还是旧界面——这是「我明明改了设置项却没变化」最常见的原因。
独立程序则必须重启进程，旧进程不会热加载新二进制。

用户安装时把 `build` 换成 `build-user`，并用 `~/.local/bin/chronoguard` 启动。

---

## 7. 卸载

**用户安装（第 3 节）：**

```bash
ninja -C build-user uninstall
```

**系统安装（第 2 节）：**

```bash
sudo ninja -C build uninstall
```

卸载面板插件前后请先 `xfce4-panel -r`，否则面板还持有已删除的库文件，
下次启动才会报错。独立程序卸载前先结束进程：

```bash
pkill -x chronoguard
```

卸载不会删除配置。要彻底清理，手动删除：

```
~/.config/xfce4/panel/chronoguard-<数字>.rc   # 面板版
~/.config/chronoguard/chronoguard.rc          # 独立版
~/.config/autostart/chronoguard.desktop       # 如果加过自启
```

只想留一种形态时，直接删掉不需要的那个文件即可：删 `chronoguard` 可执行文件
只留面板插件，删 `libchronoguard.so` 和 `chronoguard.desktop` 只留独立程序。

---

## 8. 常见问题

### 面板上出现「ChronoGuard 意外退出面板」

一般是插件进程里发生了非法内存访问。先确认你装的是最新代码：

```bash
ninja -C build && sudo ninja -C build install && xfce4-panel -r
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

### 没有 `chronoguard` 可执行文件

见 [3.2](#32-如果-chronoguard-可执行文件不存在)。根因几乎总是 `meson setup` 时
没找到 AppIndicator 开发包；装好包后记得 `meson setup --wipe build` 重建配置目录。

### GNOME 上托盘图标不显示

GNOME 默认不显示 AppIndicator，需要安装对应的 GNOME Shell 扩展。XFCE 则原生支持，
不需要额外组件。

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

面板版：

```bash
G_MESSAGES_DEBUG=chronoguard xfce4-panel -r
```

独立版：

```bash
G_MESSAGES_DEBUG=chronoguard chronoguard
```

会输出加载到的设置、每次暂停状态的变化、休息命令的执行等。
排查「倒计时为什么暂停」时，`tools/diagnose-pause.sh` 比翻日志更快，见 README 对应章节。

---

## 9. 与 xfce4-time-out-plugin 共存

ChronoGuard 派生自 `xfce4-time-out-plugin`，但已经完全独立：模块名、gettext 域、
图标、rc 键全都有自己的前缀（`chronoguard-`）。两者可以**同时安装、互不冲突**，
也可以同时添加到面板上。

如果确认不再需要原版，可以卸掉：

```bash
sudo pacman -R xfce4-time-out-plugin      # Arch
sudo apt remove xfce4-time-out-plugin     # Debian/Ubuntu
```

卸载原版**不会**影响 ChronoGuard 的已有配置。

---

## 10. 打包（Arch AUR / Debian）

仓库里附了一套可以直接用的发行版打包脚手架，目标是把「安装」从编译依赖 + 三条
命令压缩成一条包管理命令。

### 10.1 Arch Linux（AUR）

`packaging/aur/` 里是提交到 AUR 所需的全部文件：

```
packaging/aur/PKGBUILD
packaging/aur/.SRCINFO
packaging/aur/0001-include-locale-h-for-setlocale-and-LC_ALL.patch
```

这些文件可以由维护者复制到独立的 `chronoguard` AUR 仓库：

```bash
git clone ssh://aur@aur.archlinux.org/chronoguard.git
cp packaging/aur/PKGBUILD packaging/aur/.SRCINFO packaging/aur/*.patch chronoguard/
cd chronoguard
git add PKGBUILD .SRCINFO 0001-*.patch
git commit -m "2.2.4-1"
git push
```

发布后用户只需：

```bash
yay -S chronoguard      # 或 paru -S chronoguard
```

PKGBUILD 的要点：

- 从 GitHub 的发布提交下载源码压缩包，并校验 `sha256sums`；
- `arch=('x86_64' 'aarch64')`，依赖覆盖面板插件与独立程序两个目标；
- 通过 `arch-meson` 构建，并显式 `-Dx11=enabled`；
- 装 `COPYING` 到 `/usr/share/licenses/chronoguard/`，README 与 NEWS 到 `/usr/share/doc/chronoguard/`；
- 附带的补丁只对旧提交（2.2.3 及以前）有意义：`arch-meson` 使用
  `--buildtype=plain`（不定义 `__OPTIMIZE__`），会暴露 `chronoguard.c` 少写
  `#include <locale.h>` 的问题。2.2.4 源码已自带该头文件，`prepare()` 会检测到
  并自动跳过补丁；`source` 仍指向发布提交，也可按需改成 `refs/tags/v2.2.4`。

### 10.2 Debian / Ubuntu（`debian/`）

仓库根目录的 `debian/` 是标准 debhelper 结构：

```
debian/control      # 源码包与 chronoguard 二进制包，含 Build-Depends / Depends
debian/rules        # dh $@，configure 时传 -Dx11=enabled
debian/install      # 安装文件清单（含 multiarch 插件路径）
debian/changelog
debian/copyright
debian/source/format
```

在 Debian 或 Ubuntu 上装好 `devscripts`、`debhelper`、`lintian` 后：

```bash
sudo apt install build-essential devscripts debhelper lintian pkg-config \
    libgtk-3-dev libxfce4panel-2.0-dev libxfce4ui-2-dev libxfce4util-dev \
    libnotify-dev libpulse-dev libx11-dev libxss-dev \
    libayatana-appindicator3-dev
dpkg-buildpackage -us -uc -b
```

生成的 `../chronoguard_2.2.4-1_*.deb` 可直接 `sudo apt install ./chronoguard_*.deb`
安装；独立程序与面板插件都在同一个包里。`debian/control` 已声明
`libayatana-appindicator3-dev | libappindicator3-dev` 的候选依赖，同时兼容新旧
Debian 系的 AppIndicator 包名。

说明：

- debhelper 的 meson 构建系统会自动以 `--libdir=lib/<multiarch>` 配置，
  插件因此落在 `/usr/lib/<multiarch>/xfce4/panel/plugins/libchronoguard.so`，
  与 Debian 的 `xfce4-panel` 查找路径一致；`debian/install` 里用的是
  `usr/lib/*/...` 通配，可覆盖 amd64 / arm64 等架构。
- debhelper 同样以 `--buildtype=plain` 构建，所以本仓库源码里补上的
  `#include <locale.h>` 对这里也是必需的；`debian/` 直接对当前源码树打包，
  不需要额外补丁。若改用 2.2.3 及更早的提交（不含该修复），请把
  `packaging/aur/0001-*.patch` 一并放进 `debian/patches/` 并写入 `series`。
- 若要把脚手架用于 Debian 官方仓库，还需按 Debian Policy 补 `debian/watch`、
  调整 `Maintainer` 字段并运行 `lintian`；这里提供的是自建 `.deb` 所需的最小集。
- `debian/rules` 里有 `override_dh_auto_install`，强制装到 `debian/tmp`：compat 13
  且只有一个二进制包时 `dh_auto_install` 默认装进 `debian/chronoguard/`，而
  `dh_install` 只查 `.` 和 `debian/tmp`，不指定会报 `missing files`。

### 10.3 预编译包与自动出包

仓库 `dist/` 里已经放好按发行版构建好的二进制包：

```
dist/arch/chronoguard-2.2.4-1-x86_64.pkg.tar.zst
dist/arch/chronoguard-debug-2.2.4-1-x86_64.pkg.tar.zst
dist/deb/chronoguard_2.2.4-1_debian12_bookworm_amd64.deb
dist/deb/chronoguard_2.2.4-1_debian13_trixie_amd64.deb
```

Ubuntu 24.04 的包由 CI（`.github/workflows/packages.yml`）按同样流程构建并附到
[v2.2.4 Release](https://github.com/Ramble-sudo/chronoguard/releases/tag/v2.2.4)：

```
chronoguard_2.2.4-1_ubuntu2404_noble_amd64.deb
SHA256SUMS.arch / SHA256SUMS.debian12_bookworm / SHA256SUMS.debian13_trixie / SHA256SUMS.ubuntu2404_noble
```

`.deb` 依赖的包名会随发行版变化（例如 trixie 用 `libgtk-3-0t64`），所以必须在
各自发行版里分别构建，不能把 bookworm 的包直接装到 trixie/Ubuntu 上。没有
AUR 提交权限时，用户在本地下载包后执行 `sudo pacman -U <包>` 或
`sudo apt install ./<包>.deb` 即可完成安装，等价于从源里装。

`.github/workflows/packages.yml` 会在推送 `v*` tag（或手动触发）时，分别在
`archlinux:base-devel`、`debian:12`、`debian:13`、`ubuntu:24.04` 容器里重新构建
并在 GitHub Release 里提供下载；这样发版后不必手工维护 `dist/`。
