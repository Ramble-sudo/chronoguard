# ChronoGuard 2.0.2 变更说明

发布日期：2026-12-11
上一版本：2.0.1

这次修的是**两个"看起来没保存"**和**一个"信息说错了"**。前两个是同一类问题的两种表现：设置改了但没落盘；第三个是界面把 A 的信息显示给了 B。

---

## 一、配置重启就没了：XfceRc 的"当前分组"没有复位

这是本次最根本的一个缺陷，也是"界面语言怎么都存不下来"的直接原因。

### 现象

改界面语言、改休息时长、改各种开关，关掉对话框再重启面板，设置全回到默认。界面语言尤其明显：选了「简体中文」，重启后又变成「跟随系统」。

更迷惑的是：用文本编辑器打开 `~/.config/xfce4/panel/chronoguard-6.rc`，**明明能看到 `chronoguard-ui-language=2`**，可程序读出来就是 0。

### 原因

`xfce_rc_simple_open()` 打开文件后，"当前分组"指针**停在文件里的最后一个分组**，而不是复位于顶层。这个行为很容易被忽略，用最小实验就能看出来：

```c
/* 文件内容：
 *   toplevelkey=root
 *
 *   [somegroup]
 *   gk=gv
 */
rc = xfce_rc_simple_open (p, FALSE);
xfce_rc_write_entry (rc, "brandnew", "value");   /* 想写顶层 */
xfce_rc_close (rc);
```

结果 `brandnew=value` **被写进了 `[somegroup]`**：

```
toplevelkey=root

[somegroup]
gk=gv
brandnew=value      ← 本应在顶层
```

读取同理，`xfce_rc_read_entry()` 只在当前分组里找，找不到就返回默认值。

本插件的 rc 文件里，定时提醒是按分组存的（`[chronoguard-alarm-0]`、`[chronoguard-alarm-1]`…），而 `chronoguard_alarm_engine_save()` 在保存结束时把当前分组停在了 `[chronoguard-alarm-options]` 或更靠后的提醒分组上。于是下一次 `time_out_save_settings()` 里所有的 `xfce_rc_write_*_entry()` 全部落进了那个分组。

用真实文件观察到的污染形态：

```
[chronoguard-alarm-1]
name=午睡
...
running=false
chronoguard-break-countdown-seconds=1800    ← 从这里开始全是插件的键
chronoguard-ui-language=0
chronoguard-display-seconds=true
...
```

而顶层保留的是**上一次**写进去的旧值，或者干脆没有。读取时同样进了那个分组，读到的是另一批值，于是每次重启都像"设置丢了"。

### 修复

所有 rc 操作前先把分组指针复位到顶层：

```c
/* XfceRc keeps a "current group" pointer that lands on the LAST group
 * in the file when the handle is opened. Writing a top-level key
 * without clearing it therefore appends that key to whatever group
 * happens to be last -- the reminders are saved into groups, so the
 * last one was "[chronoguard-alarm-1]" and every plain setting ended
 * up inside it. The file then held the real values in the wrong
 * place and the defaults at the top, so settings "did not save". */
xfce_rc_set_group (rc, NULL);
```

一共补了 **6 处**，覆盖全部打开 rc 句柄的地方：

| 位置 | 用途 |
|---|---|
| `time_out_save_settings()` | 写全部配置项 |
| `time_out_load_settings()` | 读全部配置项 |
| `time_out_persist_runtime_state()` | 写休息倒计时断点 |
| `chronoguard_apply_saved_ui_language()` | 读界面语言（这一处最要命：语言在开关任何对话框之前就要用） |
| `construct()` 里的状态恢复 | 读休息倒计时断点 |
| `chronoguard_alarm_engine_save()` 结尾 | 复位，避免污染调用方后续写入 |

另外同步修了「已污染的旧配置文件」：本机被污染的 rc 已用一次性脚本清理（把误入分组的键搬回顶层、删除分组内残留），原始文件备份在 `~/chronoguard-6.rc.polluted.bak`。

---

## 二、配置项只改内存、不落盘：34 个回调里只有 1 个真的保存

### 现象

改界面语言、改休息时长、改各种开关，关掉对话框再重启面板，设置全回到默认。界面语言尤其明显：选了「简体中文」，重启后又变成「跟随系统」。

### 原因

`panel-plugin/chronoguard.c` 里每个选项都有独立的回调（`time_out_xxx_toggled` / `time_out_xxx_changed`）。这些回调只做一件事——把新值写进内存里的 `TimeOutPlugin` 结构体。

真正的写盘动作只有一处：对话框的 `response` 回调 `time_out_end_configure()`，它在**对话框关闭时**才调 `time_out_save_settings()`。

于是有三个漏洞同时存在：

1. **脚本统计的结果**：文件里 34 个选项回调，改动前只有 `time_out_enabled_toggled` 一个会主动保存。
2. **关闭对话框前的任何结束方式**（注销、断电、崩溃、面板崩溃）都会丢掉全部改动——因为它们从来没进过磁盘。
3. **插件从未连接面板的 `save` 信号**。这个信号是面板在注销、"保存会话"、重启面板时发出的正式保存请求，插件不理它，面板就当无事发生。

### 修复

**两层保障都补上：**

第一层，每个回调改完值立刻保存：

```c
/* Every settings handler persists right away. Relying on the dialog's own
 * response handler is not enough: the value lives in memory only until then,
 * so closing the panel or a crash silently discarded it. */
time_out_save_settings (time_out);
```

34 个回调全部覆盖（用脚本逐个核对，`grep -c` 计数从 5 增至 34）。

第二层，响应面板的保存请求：

```c
g_signal_connect (G_OBJECT (plugin), "save", G_CALLBACK (time_out_save_cb), time_out);
```

`time_out_save_cb()` 除了写配置，还会写运行状态（见下节）。

---

## 三、定时器的 Start/Stop 也没保存

### 现象

手动按「Start」把一个提醒跑起来，重启后它回到「Stopped」。

### 原因

两个独立原因：

1. **提醒的运行状态从来没写盘**。`chronoguard_alarm_engine_save()` 只写 `autostart`（"加载时自动启动"这个**偏好**），不写 `timer_on`（**当前是否在跑**这个**事实**）。两者不是一回事：用户手动按 Start 的提醒，`autostart` 仍然是 `false`。
2. **提醒页的 Start/Stop 按钮改完状态后不保存**。`on_start_stop_clicked()` 里只有 `refresh_alarm_store (td)`，没有任何保存调用。

### 修复

**运行状态写盘并恢复：**

```c
/* Whether the user had this reminder running. auto_start only records the
 * "start when the panel loads" preference; without this a reminder the
 * user started by hand came back Stopped after a reboot. */
xfce_rc_write_bool_entry (rc, "running", alarm->timer_on);
if (alarm->timer_on && alarm->mode == CHRONOGUARD_ALARM_COUNTDOWN)
  {
    gint left = chronoguard_alarm_get_remaining (alarm);
    xfce_rc_write_int_entry (rc, "remaining", left > 0 ? left : 0);
  }
```

加载时读回，`start_auto()` 优先按它恢复：

```c
if (alarm->resume_on_load)
  {
    chronoguard_alarm_engine_start_alarm (engine, alarm);
    /* A countdown continues from where it stopped instead of restarting
     * from the top. */
    if (alarm->mode == CHRONOGUARD_ALARM_COUNTDOWN && alarm->resume_remaining > 0)
      alarm->timeout_period_in_sec = alarm->resume_remaining;
    continue;
  }
```

注意 `remaining` **只在 countdown 模式写**。时刻型和间隔型自己会重算目标时刻，存一个数字只会变成过期数据——第一版实现里就写出了 `remaining=37146` 这种毫无意义的值，已修正。

**UI 层补保存能力。** 提醒页在 `chronoguard-alarm-ui.c` 里，它不知道 rc 文件在哪（那是插件对象的知识），所以新增一个保存回调参数：

```c
typedef void (*ChronoGuardSaveFunc) (gpointer user_data);

GtkWidget *chronoguard_alarm_ui_build_tab (ChronoGuardAlarmEngine *engine,
                                           GtkWindow              *parent,
                                           ChronoGuardSaveFunc     save_func,
                                           gpointer                save_data);
```

Start/Stop、新增、编辑、删除、以及页面底部的全局选项，改完都通过 `tab_save()` 触发保存。

---

## 四、按了 Stop 却还会自己跑起来

### 现象

（修完第二节后暴露出来的）

提醒勾了「加载时自动启动」，用户手动按了 Stop。重启后它又跑起来了。

### 原因

`autostart` 和"用户刚按了 Stop"是两条互相矛盾的指令，代码里没有记录后者的地方，于是 `autostart` 每次开机都赢。

### 修复

新增 `stopped_explicitly` 三态语义：

| 状态 | `running` | `stopped` | 重启后 |
|---|---|---|---|
| 从未启动，勾了自动启动 | false | false | **运行** |
| 正在运行 | true | false | **运行**（countdown 从剩余处继续） |
| 用户显式 Stop | false | true | **保持停止** |
| 用户显式 Stop 后又按 Start | true | false | **运行** |

`start_alarm()` 清除该标记，`stop_alarm()` 设置它（这样内部的 stop→start 组合不会留下痕迹）。另外，重新勾选「加载时自动启动」也会清除它——用户勾这个框就是在表达"我要它跑"。

---

## 五、鼠标悬停在定时器上，显示的是眼睛保护的倒计时

### 现象

面板上有两个分组：左边是眼睛保护的休息倒计时（眼睛图标 + 时间），右边是下一个定时提醒（日历图标 + 时间）。鼠标悬停在任何一处，都显示 `Time left: xx minutes xx seconds`——**都是休息倒计时**。

### 原因

GTK 的 tooltip 是**按控件**的，但本插件把 4 个子控件全塞进**同一个 `ebox`**：

```
ebox  ← tooltip 设在这里
└── hvbox
    ├── panel_icon   （眼睛图标）
    ├── time_label   （休息倒计时）
    ├── reminder_icon（日历图标）
    └── reminder_label（提醒时间）
```

tooltip 设在 `ebox` 上，它覆盖整个插件区域，4 个子控件都没有自己的 tooltip，所以鼠标落在哪个子控件上都冒泡到 `ebox` 的那一个。

用对照实验复现了这个机制：

```
ebox            own tooltip = Next break: 0:24:59
panel_icon      own tooltip = (none)
time_label      own tooltip = (none)
reminder_icon   own tooltip = (none)
reminder_label  own tooltip = (none)
```

### 修复

**给每个分组各自设 tooltip，`ebox` 上不留任何 tooltip**（否则它仍会遮住子控件）：

```c
static void
time_out_set_reminder_tooltip (TimeOutPlugin *time_out, const gchar *text)
{
  if (time_out->reminder_icon != NULL)
    gtk_widget_set_tooltip_text (time_out->reminder_icon, text);
  if (time_out->reminder_label != NULL)
    gtk_widget_set_tooltip_text (time_out->reminder_label, text);
}

static void
time_out_set_break_tooltip (TimeOutPlugin *time_out, const gchar *text)
{
  if (time_out->panel_icon != NULL)
    gtk_widget_set_tooltip_text (time_out->panel_icon, text);
  if (time_out->time_label != NULL)
    gtk_widget_set_tooltip_text (time_out->time_label, text);
}
```

**文案也说清是谁的倒计时。** 原来两处都只写 `Time left: ...`，即使分开也没法分辨：

| 场景 | 修复后 |
|---|---|
| 休息倒计时（工作中） | `Next break: 0:24:59` |
| 休息进行中 | `Break: 0:05:12 left` |
| 提醒（面板显示倒计时） | `Lunch - 0:08:12 left` |
| 提醒（面板显示时刻） | `Lunch - 13:00` |

最后一行是有意为之：面板上显示 `13:00` 时，如果 tooltip 给出一个倒计时，屏幕上两个数字会互相矛盾。

对照实验（新布局）：

```
break icon    : Next break: 0:24:59
break label   : Next break: 0:24:59
remind icon   : Lunch - 0:08:12 left
remind label  : Lunch - 0:08:12 left
shared ebox   : (none)
```

---

## 六、rc 文件每次保存都被重排

### 现象

（排查过程中的附带发现）

每次保存后面板配置文件里的 `[chronoguard-alarm-0]`、`[chronoguard-alarm-1]` 顺序会变。加载逻辑按组名解析、不依赖顺序，所以**功能上没出错**，但文件看起来像提醒被移动过，而且每次保存都整块重写。

### 原因

保存时先删掉所有 `chronoguard-alarm-*` 组再重建：

```c
for (...) xfce_rc_delete_group (rc, groups[n], TRUE);
```

XfceRc 把新建的组**追加到内部链表末尾**，删完重建就等于把文件重排了一遍。

### 修复

改为**原地覆写**，只删除数量变少后多余出来的尾部组：

```c
/* The groups are rewritten in place rather than deleted and recreated:
 * XfceRc appends a recreated group at the end of its internal list, so a
 * delete-all-then-write pass shuffled the file on every single save. */
```

验证：连续两次保存，文件**逐字节相同**；连续 3 次重启面板，文件**完全不变**。

---

## 七、验证方式

以上修复都用独立测试程序驱动**真实引擎/真实 rc 文件**验证，不是只读代码：

- **配置持久化**：脚本逐个扫描 34 个选项回调，确认每个函数体内都含 `time_out_save_settings()`（从 1 个增至 34 个）。
- **分组指针复位**：用最小复现程序确认 `xfce_rc_simple_open()` 的当前分组落在末组（写 `brandnew` 进了 `[somegroup]`），修复后同样程序写入落在顶层。
- **运行状态恢复**：构造「勾自动启动但从未启动」「手动 Start」「手动 Stop」「Start 后再 Stop」四种场景，各自写盘、销毁引擎、重新加载，四次结果的 `timer_on` 全部符合预期。
- **countdown 断点续跑**：保存时剩余 600 秒，重启后 `get_remaining()` 仍是 600。
- **文件稳定性**：连续两次保存逐字节比对；连续 3 次 `xfce4-panel -r` 后 rc 文件 diff 为空。
- **tooltip 分组**：按插件的真实控件层级搭出两套布局（旧：tooltip 在 ebox；新：各组独立），用 `g_object_get(w, "tooltip-text")` 逐个读取 5 个控件的实际 tooltip 值。
- **面板实机**：完整「退出面板 → 启动 → 连续 `-r` 重启」流程后，用脚本解析 rc 结构，确认顶层 31 个键齐全、`[chronoguard-alarm-*]` 组内无任何 `chronoguard-` 前缀的污染键、且前后两次 diff 为空。

---

## 八、配置文件新增键

均向后兼容，旧文件缺少这些键时按原行为处理。

| 键 | 位置 | 含义 |
|---|---|---|
| `running` | `[chronoguard-alarm-N]` | 会话结束时该提醒是否在运行 |
| `stopped` | `[chronoguard-alarm-N]` | 用户显式按过 Stop（优先级高于 `autostart`） |
| `remaining` | `[chronoguard-alarm-N]` | 仅 countdown：停下时剩余秒数 |

---

## 九、兼容性

- **配置文件格式向后兼容**，无需迁移；旧文件没有新键时，`running` 视为 `false`、`stopped` 视为 `false`，即维持 2.0.1 的行为。
- **升级后第一次重启**：所有配置会被完整写入一次，此后逐次增量更新。
- **面板显示行为不变**：只改了 tooltip 文字与归属，面板上的时间/图标排版没有变化。