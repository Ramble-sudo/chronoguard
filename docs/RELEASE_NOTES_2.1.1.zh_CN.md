## ChronoGuard 2.1.1

修 bug 为主。「空闲阈值设成 15 分钟却在 5 分钟就暂停」的问题已修复，`启用屏保` 和 `锁屏检测` 也真正生效了。

rc 键无删除、无重命名，旧配置直接可用。

---

### 1. 空闲阈值被屏保绕过（严重）

设置 15 分钟，实际 5 分钟就停。阈值本身没坏——真正的原因是**忙碌屏幕检测把「屏幕被屏保覆盖」当成了忙碌**，而这条路径没有阈值，一旦命中立刻暂停。屏保按系统自己的空闲时间启动（XFCE 默认 5 分钟），所以它总是先到，你设的值永远轮不到。

诊断证据：

```
t=298s idle=299/900 covered=0  ->  (running)
t=299s idle=300/900 covered=1  ->  PAUSE(busy-screen)
```

**修复**：屏幕被覆盖不参与忙碌判定。它只可能是「人离开」的结果，本质是空闲，应由你设的阈值决定。全屏视频、会议应用、播放音频仍保留独立理由——这些必须有人在场。

**验证**：屏保激活时 `covered=1` 但判定仍为 `(running)`；`idle=899` 不暂停，`idle=900` 才暂停。

### 2. 「启动屏保」动作什么都没做

原实现调用 `xset s activate`，这只改 X 的 blanking 状态位，不会拉起守护进程（实测 `GetActive` 仍为 `false`）。改为优先通过 D-Bus `Lock()`，实测 `GetActive` 由 `false` → `true`。

### 3. 真实锁屏检测不到

原实现只读 X11 `state`，实测真实锁屏后该值仍为 `0`，而守护进程 `GetActive` 已是 `true`。改为 D-Bus 优先，X11 仅作兜底。

### 4. 新增：休息开始时执行命令

独立的开关，与所选动作**并行**——可以一边播放眼保健操视频，一边在后台跑脚本。命令经 shell 运行，不等待、不收集输出，失败也不影响休息。下拉框新增「不显示内容（仅执行命令）」，此时屏幕上什么都不显示，休息到点自行结束。

新增 rc 键：`chronoguard-break-command-enabled`、`break-command`。

### 5. 新增：暂停原因诊断工具

`tools/diag-pause.c`（`sh tools/diagnose-pause.sh` 一键运行），复用插件自身检测代码与真实配置，每秒打印：

```
t=300s idle=380/900 fullscreen=1 apps=0 covered=0 audio=1  ->  PAUSE(busy-screen)
```

四列对应四个检测来源，`->` 后就是插件此刻的真实判定。做这个工具是因为「数字不动了」这一现象无法从面板上区分原因。

### 6. 其它

- **调试日志全部被编译掉**：`DBG` 来自 `libxfce4util`，未定义 `DEBUG` 时为空操作；`g_debug` 在结构化日志下也被折掉。20 多条日志一条都看不到。改为自有 `CG_DEBUG`，现可用 `G_MESSAGES_DEBUG=chronoguard xfce4-panel` 查看。
- **网格行号冲突**：执行命令的控件曾与淡入选项重叠，已分离。
- **中文翻译**：补齐新增字符串。

---

### 升级

```bash
meson setup build
ninja -C build
sudo ninja -C build install
xfce4-panel -r
```

完整变更见 [`CHANGELOG-2.1.1.zh_CN.md`](CHANGELOG-2.1.1.zh_CN.md)，英文摘要见 [`NEWS`](NEWS)。
