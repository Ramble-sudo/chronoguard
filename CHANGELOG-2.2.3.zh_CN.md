# ChronoGuard 2.2.3 发布说明

2026-12-16

一个改动：**新增独立托盘可执行程序，与 XFCE 面板插件并存**。

---

## 1. 为什么要做独立程序

此前 ChronoGuard 只能是 XFCE 面板插件——它被编译成 `.so`，由 `xfce4-panel`
加载，离开面板就无法运行。这带来三个限制：

- 只能用 XFCE，GNOME / KDE / MATE 用户装不了；
- 必须跑 XFCE 面板，精简桌面（i3、openbox）没有面板就没法用；
- 无法开机自启成后台守护，它的生命周期绑在面板进程上。

2.2.3 把「休息提醒」这件事本身和「显示在哪里」分开：业务逻辑不动，只换外壳。
现在同一个程序可以以两种形态运行。

## 2. 两种形态，一份核心代码

| | 面板插件 | 独立程序 |
|---|---|---|
| 产物 | `libchronoguard.so` | `chronoguard` 可执行文件 |
| 安装位置 | 面板插件目录 | `~/.local/bin` / `bindir` |
| 宿主 | XFCE 面板 | 系统托盘（AppIndicator） |
| 配置 | `~/.config/xfce4/panel/chronoguard-N.rc` | `~/.config/chronoguard/chronoguard.rc` |

关键点是**共用同一份源码**。`chronoguard.c`（6306 行）及所有业务模块——计时、
休息动作、图片轮播、视频、锁屏、忙碌检测、提醒引擎——两个目标编译的是同一个
文件，行为完全一致。独立版只是多加一个 `-DCHRONOGUARD_STANDALONE` 编译宏。

差异被隔离在一层「宿主适配接口」（`chronoguard-host.h`）后面：

- `chronoguard-host-xfce.c`：把接口调用转发给 `xfce_panel_plugin_*`；
- `chronoguard-host-tray.c`：用 AppIndicator 实现同样的接口，配置改走 XDG 路径。

宿主需要提供的能力很少：配置文件路径、图标尺寸、方向、挂载倒计时控件、插入
菜单项、以及发出 6 个标准信号（free-data / save / configure / about /
size-changed / mode-changed）。业务代码只认这套接口，不认面板。

**这意味着将来支持新平台，只需再写一个宿主适配文件**，业务逻辑一行都不用改。
这正是后续做 Wayland 后端、乃至 Windows 后端的地基。

## 3. 独立程序的界面

- 托盘图标显示咖啡杯，标签实时显示到下一次休息的倒计时（复用面板上的同一个
  时间格式函数，所以显示口径一致）。
- 右键菜单与面板版同源：启用开关、立即休息、添加提醒、重置计时，由核心代码
  插入；主程序只补上「设置 / 关于 / 退出」三项。
- 「设置」打开的还是原来那个多标签对话框，改完存进独立版自己的配置文件。

## 4. 安装与运行

构建系统现在同时产出两个目标：

```bash
meson setup build
ninja -C build
sudo ninja -C build install   # 或 --prefix=$HOME/.local 做用户级安装
```

独立程序依赖 `ayatana-appindicator3-0.1`（或旧的 `appindicator3-0.1`）。若系统
两者都没有，meson 会**跳过独立程序**，只构建面板插件——面板版用户完全不受影响。

启动即用：

```bash
chronoguard &
```

放进会话自启即可每次登录自动运行。托盘图标在支持 StatusNotifierItem 的桌面上
显示（XFCE 原生；GNOME 装 AppIndicator 扩展；KDE / MATE / Budgie 大多原生支持）。

## 5. 并存与配置隔离

两种形态可以同时运行，配置文件完全独立，互不覆盖。实测：面板插件的位置为
`-50/0` 时，独立程序仍是自己的 `0/0`。从面板版迁移到独立版需要在独立版的设置里
重新填写，或把面板 rc 的键值复制过去（键名相同）。

## 6. 验证

| 项目 | 方法 | 结果 |
|---|---|---|
| 双目标构建 | `ninja` | 0 error；1 个无害的 appindicator deprecation 警告 |
| 依赖隔离 | `ldd` | 独立程序不链接 libxfce4panel；插件链接 |
| 共用核心 | 检查 compile_commands | 两个目标的 `chronoguard.c` 指向同一文件，仅编译宏不同 |
| 独立程序稳定性 | 前台运行 15 秒 | 无崩溃、无断言，配置正确生成 |
| 托盘注册 | DBus StatusNotifierWatcher | `org/ayatana/NotificationItem/chronoguard` 成功注册 |
| 配置隔离 | 同时运行两版后读 rc | 面板 `-50/0`、独立版 `0/0`，互不干扰 |
| 面板插件无退化 | 重启面板 | 10 个面板窗口正常，日志无异常 |
| 翻译 | `msgfmt --check` | 通过，0 条未翻译（249 条） |

## 7. 已知限制

- 独立版仍依赖 libxfce4ui / libxfce4util（仅用于对话框控件与 INI 读写，不需要
  运行 XFCE 会话）。彻底去掉 XFCE 库依赖、以及 Windows 支持，是后续阶段的工作。
- 忙碌检测在 X11 下用 XQueryTree 扫描窗口；Wayland 下这部分能力受协议限制，
  需要另外的 portal 后端。
