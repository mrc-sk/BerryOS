# BerryOS 功能请求清单

> 状态：**待实现**（2026-11-26 由 `tools/feature_wizard.py` 50 问问卷生成，开发者勾选 48/50）
> 机器可读原文：[feature_request.h](feature_request.h) ｜ 校验和 `248ee177`（复制时勿改动）

优先级：高=先做，中=常规，低=有余力。依赖列只是提示，不是硬性前置。
每项的实现提示是基于当前内核代码写的，落点函数名都真实存在。

## 总览

| 分类 | 数量 | 编号 |
|---|---|---|
| 桌面 / 窗口 | 11 | 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 |
| Shell | 9 | 13, 14, 15, 16, 17, 18, 19, 20, 21 |
| 文件系统 | 8 | 23, 24, 25, 26, 27, 28, 29, 30 |
| 图形 / 渲染 | 8 | 31, 32, 33, 34, 35, 36, 37, 38 |
| 系统核心 | 6 | 39, 40, 41, 42, 43, 44 |
| 输入设备 | 3 | 45, 46, 47 |
| 应用 | 3 | 48, 49, 50 |
| **合计** | **48** | — |

## 桌面 / 窗口

| # | 功能 | 优先级 | 依赖 | 现状 / 说明 | 实现提示 |
|---|---|---|---|---|---|
| 02 ✅ | 窗口平铺布局预设 | 中 | desktop_wm | 已实现 pane tile c/v/g/m 四种布局（等分列/垂直栈/网格/主次）。 | win_tile(layout)；烟测 tile_smoke.py。 |
| 03 ✅ | 窗口吸附半屏 (Snap) | 中 | desktop_wm | 已实现：拖动后松开在左/右 8px 内占半屏。 | win_snap() + g_drag_moved；烟测 snap_smoke.py。 |
| 04 ✅ | 任务栏按钮分组 | 中 | desktop_wm | 已实现：同 kind+bppgi 窗口合成一个按钮（显示 `(N)`），点击轮转焦点。`pane newterm` 可开多个 Terminal。**弹出列表未做（用轮转代替）**。 | taskbar_key/group_next；烟测 group_smoke.py。 |
| 05 ✅ | 桌面图标拖放重排 | 中 | desktop_wm | 已实现：按住图标拖 >8px 落到任意网格 cell，存 BerryFS `icons.pos`，重启恢复；拖拽不误触发打开。 | gx/gy + icons_load/save；烟测 icon_smoke.py。 |
| 06 ✅ | 右键上下文菜单 | 中 | desktop_wm | 已实现：右键弹 3 项菜单（Open/Close/Properties），左键命中执行。**图标/标题栏专属菜单未做**。 | ctx_menu_draw/hit + g_down_prev 存完整按钮位；烟测 menu_smoke.py。 |
| 07 ✅ | 窗口视觉特效 | 中 | framebuffer | 已实现：bui_fill_alpha 逐像素混合；半透明窗口时阴影/标题栏走 blend，实心走快路径。默认外观不变。 | pane alpha；fx_smoke.py。 |
| 08 ✅ | 窗口淡入动画 | 中 | desktop_wm,timer | 已实现：窗口 anim 状态机（5%/100ms），pane anim 重放淡入。**默认关闭动画**（避免拖慢首帧），用命令触发。 | DESK_CTL_ANIM=15；fx_smoke.py。 |
| 09 ❌ | 多显示器支持 | 中 | framebuffer | 未实现：QEMU -vga std 只有单 scanout，需要 virtio-gpu 多 scanout 驱动层重构。3 个工作区是虚拟桌面，不是多屏。 | — |
| 10 ✅ | 窗口全屏模式 (F11) | 中 | desktop_wm | 已实现：F11 切换，占满至任务栏上沿（标题栏保留）。 | w->fullscreen + 原几何保存；烟测 snap_smoke.py。 |
| 11 ✅ | 窗口透明度调节 | 中 | framebuffer | 已实现：每个窗口 alpha 0..255，整窗 alpha blend。pane alpha <n> 调节聚焦窗口。 | DESK_CTL_ALPHA=12；fx_smoke.py。 |
| 12 ✅ | 屏保 + 锁屏密码 | 中 | desktop_wm,timer,syscfg | pane ss <秒> 设空闲阈值（0=关）；设密码后空闲进入全屏锁屏（渐变背景+PIN 圆点+计时），键盘 ISR 层拦截 PIN 不进 shell，只存 FNV-1a 哈希。`passwd <PIN>` 设置 / `passwd off` 清除，重启保持。未设密码时仍为黑屏字标+任意键唤醒。 | DESK_CTL_SS=9 + SYS_CONFIG 7/8/9/10；sys/lock.c + sys/syscfg.c；烟测 ss_smoke.py + lock_smoke.py（6项）。 |

## Shell

| # | 功能 | 优先级 | 依赖 | 现状 / 说明 | 实现提示 |
|---|---|---|---|---|---|
| 13 ✅ | 管道 `\|` | 中 | shell | 已实现：左段输出到 `.pipe.buf`，右段把文件作为末参数（适配 grep/find）。**\< 输入重定向已实现**（g_in_fd + shell_read，EOF=保存退出；烟测 redir_in_smoke.py）。 | exec_line 拆 \|；烟测 io_smoke.py（pipetest）。 |
| 14 ⚠️ | 输出重定向 | 中 | shell,berryfs | `>` / `>>` **已实现**（全局 g_out_fd + O_APPEND=8）；**`<` 输入重定向已实现**（g_in_fd + shell_read，EOF=保存退出；烟测 redir_in_smoke.py）。 | exec_redirect()；烟测 io_smoke.py。 |
| 15 ✅ | 通配符与 Tab 补全 | 中 | shell,berryfs | 已实现 `*.txt` 前后缀展开 + Tab 补全命令名/文件名（唯一替换、多匹配列候选）。 | tab_complete/expand_glob；烟测 glob_smoke.py。 |
| 16 ⚠️ | 命令历史（替代实现） | 中 | shell | 已实现 `history` 列出 + `!N` 重放。**↑/↓ 箭头未做**：QEMU `sendkey up` 的 E0 扩展码回显不稳定，内核行编辑改动风险高，故改用稳定的 shell 方案。 | exec_line 记录原始行；烟测 history_smoke.py。 |
| 17 ✅ | 后台任务 jobs | 中 | scheduler | 已实现 bg <命令> / jobs / fg <pid>（fork+exit），**行尾 `&` 语法已补齐**（fork 子进程执行 + job_add 登记，jobs/fg 可见；终端归属仍未做，输出共享控制台）。 | sys_fork/sys_tasks/sys_wait；exec_line 拆 run_line；烟测 jobs_smoke.py + amp_smoke.py。 |
| 18 ✅ | 环境变量 $VAR | 中 | shell | 已实现 set/unset + $NAME 展开（**内存态，重启丢失**）。 | exec_line 在 tokenize 前 expand_vars；烟测 cli_smoke.py。 |
| 19 ✅ | 脚本控制流 | 中 | shell | 已实现 repeat N / ifexists / **unless**（反向）+ **else 分支**（独立 token 拆分）+ **for VAR A B** 数值循环（body 用 `#VAR#` 占位符，循环内替换）。find_cmd 改为完整名优先于前缀，解决 for/unless 与 f/u 开头命令冲突。多行 while/块语法未做。 | 复用 exec_line；烟测 flow_smoke.py + flow2_smoke.py。 |
| 20 ✅ | 命令别名 alias | 中 | shell | 已实现 alias/unalias，**持久化到 BerryFS `aliases.txt`，重启恢复**。 | exec_line 查 g_aliases 替换 argv[0]；alias_load/save；烟测 alias_smoke.py + alias_persist_smoke.py。 |
| 21 ✅ | 全局快捷键绑定 | 中 | keyboard,shell | 已实现 bind/unbind Ctrl+字母 → 注入 shell 命令。**内存态，重启丢失**。 | keyboard_bind + SYS_KEYBIND=25；烟测 bind_smoke.py。 |

## 文件系统

| # | 功能 | 优先级 | 依赖 | 现状 / 说明 | 实现提示 |
|---|---|---|---|---|---|
| 23 ✅ | 多级子目录（路径式） | 中 | berryfs | 已实现：`mkdir`、`ls <dir>`，name[24] 存完整路径（`work/note`），`plant`/`taste` 直接支持带 `/` 路径。**不是真正的树形 inode**，是扁平 inode + 路径前缀。 | used 字段编码类型(1文件/2目录/3链接)；SYS_MKDIR/SYS_LS_DIR；烟测 link_smoke.py。 |
| 24 ✅ | 文件权限（部分） | 中 | berryfs | 已实现 inode `_pad`(偏移29) 存 rw 位（2=写/4=读），`chmod <file> rw|ro|wo`（SYS_CHMOD=28），open 时检查、返回 EACCES；检查在 TRUNC **之前**，拒绝写入不毁文件。**uid/gid 未做**（单用户系统）。 | 烟测 perm_smoke.py。 |
| 25 ✅ | 符号链接 | 中 | berryfs | 已实现：`ln -s <target> <link>`，目标路径存链接 inode 的数据块；open/taste 跟随（最多 4 层）；`file` 显示类型。 | inode.used=3 标记；inode_find_depth 递归；烟测 link_smoke.py。 |
| 26 ✅ | 磁盘用量统计 | 中 | berryfs | df + du **都已实现**：df 读 bitmap，du 累加 bfs_ls 的 size。 | SYS_FSSTAT=22；烟测 df_smoke.py + cli_smoke.py。 |
| 27 ✅ | 文件搜索 find/grep | 中 | berryfs,shell | 已实现：find 按名（大小写不敏感子串），grep 按行（带行号）。 | cmd_find/cmd_grep 用 sys_ls/sys_fread；烟测 cli_smoke.py。 |
| 28 ✅ | 文本编辑器 edit | 中 | berryfs,shell | 已实现：edit &lt;file&gt; 逐行编辑，Ctrl+X 保存/Ctrl+C 丢弃，显示已有内容。 | 复用 weave 控制键；烟测 edit_smoke.py。 |
| 29 ✅ | 回收站与恢复 | 中 | berryfs | 已实现：uproot 改名到 `tr.` 前缀、restore 反向、trash 列出。内容保留。 | bfs_rename + SYS_RENAME=23；烟测 trash_smoke.py。 |
| 30 ⚠️ | 文件系统检查（轻量） | 中 | berryfs | 已实现 fsck 对比文件大小和与 bitmap 分配量，报告泄漏/截断。**不修复、不逐 inode 扫描**。 | sys_ls + bfs_statfs；烟测 fsck_smoke.py。 |

## 图形 / 渲染

| # | 功能 | 优先级 | 依赖 | 现状 / 说明 | 实现提示 |
|---|---|---|---|---|---|
| 31 ✅ | 中文点阵字库 | 中 | font,berryfs | 已实现：67 字 12x12 点阵（tools/gen_cjkfont.py 从 simhei 生成），bui_text 和 Canvas 文本路径 UTF-8 解码。hanzi 命令显示。 | cjkfont.c + bui.c；cjk_smoke.py。 |
| 32 ✅ | 中文输入法 | 中 | graphics,shell | pinyin 表 300+ 音节 + 高频拼音多候选（约 130 条候选串）；键盘 ISR 捕获拼音、数字 1-9 选候选、空格上屏选中字；桌面底部画 2.5D 候选框（拼音+编号候选+高亮）。ime 命令开关。无组词/智能联想。 | ime.c/h + keyboard.c + desktop.c + SYS_IME=35；cjk_smoke.py + ime_cand_smoke.py。 |
| 33 ✅ | 图片查看器 | 中 | png,desktop | 已实现：view [0..3] 解码磁盘 BWPX 槽 PNG + 最近邻缩放 blit 到 Canvas。配合 shot 形成截图→查看闭环。**翻页=换槽，非目录浏览**。 | SYS_VIEW=36；view_smoke.py。 |
| 34 ✅ | 壁纸幻灯片 | 中 | png,desktop | 已实现：`pane slide <秒>`，4 个 BWPX 槽（每槽 512 扇区=256KB）轮播，slot 1-3 为三张新壁纸。slot 0 原壁纸解码失败时 fallback 纯色。 | png_load_disk_slot + build.ps1 调 install_slideshow.py；烟测 slide_smoke.py。 |
| 35 ✅ | 终端透明背景 | 中 | framebuffer | 已实现：pane talpha <n> 调终端客户区透明度，alpha blend 显示壁纸。默认 255 实心。 | DESK_CTL_TALPHA=13；fx_smoke.py。 |
| 36 ✅ | 高 DPI / 界面缩放 | 中 | bui | 已实现：TEXT_SCALE/CELL_SCALE 改变量，按 framebuffer 宽度自动选（>=1600 用 3，否则 2），pane scale <n> 运行时改 1..4。 | DESK_CTL_SCALE=14；fx_smoke.py。 |
| 37 ✅ | 截图工具 | 中 | framebuffer,png | 已实现内核 PNG 编码器（stored DEFLATE + CRC32）+ SYS_SHOT=27；`shot [x y w h]` 写 PNG 到磁盘壁纸槽（BerryFS 单文件 4KB 装不下），`pane wall` 查看。**不存 BerryFS 文件**。 | 烟测 shot_smoke.py（PIL 从 disk.img 提取验证）。 |
| 38 ✅ | 主题导入导出 | 中 | desktop,berryfs | 已实现 theme show/save/load，8 行 6 位十六进制。 | DESK_CTL_THEME_GET=8；烟测 theme_smoke.py。 |

## 系统核心

| # | 功能 | 优先级 | 依赖 | 现状 / 说明 | 实现提示 |
|---|---|---|---|---|---|
| 39 ⚠️ | 多核 SMP 调度 | 中 | smp,scheduler | 部分实现：CPUID 检测逻辑处理器数（cpu 命令），**AP 启动 + per-CPU 调度队列未做**（需 APIC/自旋锁重构）。 | SYS_CPUINFO=38。 |
| 40 ❌ | 用户态驱动模型 | 中 | syscall | 未实现：架构级重构（ATA/鼠标移用户态 + IPC），风险最高，本轮不动。 | — |
| 41 ❌ | 动态链接库 .so | 中 | elf,user | 未实现：现有 elf_load 仅支持静态 PT_LOAD，缺 PT_DYNAMIC 重定位 + 工具链产出 .so。 | — |
| 42 ⚠️ | 内存保护与 COW | 中 | pmm,scheduler | 部分实现：paging.c 有 cow_user_space/cow_fault（PTE_COW bit9 + #PF 复制），**已写但默认禁用**——启用后破坏 fork 启动，需继续调试缺页路径。fork 仍用全拷贝。 | cow 代码在 src/kernel/mm/paging.c。 |
| 43 ✅ | 系统调用跟踪/调试 | 中 | syscall | 已实现 strace on/off/show，32 条环形日志，默认关闭。 | SYS_TRACE=24；烟测 strace_smoke.py。 |
| 44 ❌ | 休眠与电源管理 | 中 | acpi | 未实现：ACPI S3 需实模式跳转 + 寄存器保存，风险高。本轮不动。 | — |

## 输入设备

| # | 功能 | 优先级 | 依赖 | 现状 / 说明 | 实现提示 |
|---|---|---|---|---|---|
| 45 ⚠️ | USB HID 键鼠驱动 | 中 | usb | 部分实现：设备无关的 HID 报告解析器（键盘/鼠标），usbtest 自检。**xHCI 控制器驱动未做**，QEMU 无真 USB 设备可测。 | hid.c + SYS_HID=37；hid_smoke.py。 |
| 46 ⚠️ | 触摸板手势 | 中 | input | 部分实现：双指报告解析 + 距离/中心变化判 pinching zoom 与 scroll。**真实触摸板 HID 报告采集未做**。 | hid.c；hid_smoke.py。 |
| 47 ⚠️ | 游戏手柄 | 中 | usb | 部分实现：HID 手柄报告解析（双摇杆 + 16 键 + hat）。**USB 采集未做**，未接贪吃蛇。 | hid.c；hid_smoke.py。 |

## 应用

| # | 功能 | 优先级 | 依赖 | 现状 / 说明 | 实现提示 |
|---|---|---|---|---|---|
| 48 ✅ | 时钟应用 | 中 | rtc,desktop | 已实现 `date` 读 CMOS RTC（SYS_RTC=26）+ clock.bppg 窗口（刷新/uptime/关闭）。**日历视图未做**。 | 烟测 clock_calc_smoke.py。 |
| 49 ✅ | 计算器 | 中 | app,shell | 已实现 `calc <a> <op> <b>` 整数四则 + calc.bppg 按钮窗口。 | 烟测 clock_calc_smoke.py。 |
| 50 ✅ | 贪吃蛇 | 中 | app,canvas,keyboard | 已实现：`play` 命令在 Canvas 上跑贪吃蛇，WASD 转向、Q 退出，吃食物增长、撞墙/撞身结束，分数用小金块显示。**俄罗斯方块未做**。 | 键盘钩子 k_game_on 捕获 WASD/Q 不进 shell；SYS_GAME=33 + SYS_YIELD=34；烟测 snake_smoke.py。 |

## 实施约定

1. 按优先级分组做：高 → 中 → 低；同组内按依赖顺序。
2. 每实现一个功能：加烟测脚本、更新 `README.md`、在本文该行勾选标记。
3. 需要真机硬件（USB xHCI / ACPI / SMP / 多显示器）且 QEMU 无法验证的，
   明确标注「未在真机验证」，不要假称通过。
4. 保持现有 desktop / shell / BerryFS 接口兼容，不破坏已通过的 7 个烟测。
5. 实现后把功能编号记入 `docs/FEATURE_REQUESTS.md` 的「已完成」段。

## 明确不做

- **#22 彩色文件列表**：开发者 2026-11-26 明确排除，不要实现（该文件也不在本次 48 项勾选清单内）。

## 已完成

| 编号 | 功能 | 烟测 | 备注 |
|---|---|---|---|
| 02 | 平铺布局 c/v/g/m | `tools/tile_smoke.py` | 四种布局，非法值回退 c |
| 24 | 文件权限 chmod | `tools/perm_smoke.py` | rw/ro/wo；uid/gid 未做 |
| 37 | 截图 shot + pane wall | `tools/shot_smoke.py` | 内核 PNG 编码器；存壁纸槽非 BerryFS |
| 23/25 | 目录 + 符号链接 | `tools/link_smoke.py` | mkdir/ls/ln -s/file；路径式目录，跟随链接 |
| 50 | 贪吃蛇 | `tools/snake_smoke.py` | play 启动；WASD/Q 由内核捕获；Q 退出 |
| 07/08/11/35/36 | 显示特效 | `tools/fx_smoke.py` | alpha/动画/talpha/scale；默认外观不变 |
| 31/32 | 中文显示+输入法 | `tools/cjk_smoke.py` | 67 字 12x12；拼音→UTF-8 上屏 |
| 33 | 图片查看器 | `tools/view_smoke.py` | shot→view 闭环，BWPX 槽 |
| 45/46/47 | HID 解析 | `tools/hid_smoke.py` | 键鼠/触摸板/手柄报告解析 |
  calc truncation            ok
[clock_calc_smoke] PASS | cpu 命令（附在综合烟测） |
| 04 | 任务栏分组 | `tools/group_smoke.py` | pane newterm 多开 Terminal，点击轮转焦点 |
| 05 | 图标拖放重排 | `tools/icon_smoke.py` | 8px 阈值，icons.pos 持久化，不误触发打开 |
| 34 | 壁纸幻灯片 | `tools/slide_smoke.py` | pane slide N；4 槽×256KB；slot 0 解码失败时纯色 |
| 06 | 右键上下文菜单 | `tools/menu_smoke.py` | Open/Close/Properties；图标专属菜单未做 |
| 48 | 时钟应用 date + clock.bppg | `tools/clock_calc_smoke.py` | CMOS RTC；QEMU 世纪寄存器 14→20 修正 |
| 49 | 计算器 calc + calc.bppg | `tools/clock_calc_smoke.py` | 整数四则；裸 `*` token 不当通配符 |
| 12 | 屏保 + 锁屏 pane ss / passwd | `tools/ss_smoke.py`, `tools/lock_smoke.py` | 空闲锁屏+PIN 验证（仅存哈希），重启保持 |
| 15 | 通配符 + Tab 补全 | `tools/glob_smoke.py` | *.ext 前后缀展开；Tab 补全命令/文件名 |
| 17 | 后台任务 bg/jobs/fg | `tools/jobs_smoke.py`, `tools/amp_smoke.py` | fork+exit；行尾 `&` 已实现（fork + job_add），终端归属未做 |
| 21 | 全局快捷键 bind/unbind | `tools/bind_smoke.py` | Ctrl+字母注入命令，内存态；Ctrl+X/C 保留编辑器 |
| 30 | 轻量 fsck | `tools/fsck_smoke.py` | 文件大小和 vs bitmap 分配量；不修复 |
| 43 | strace | `tools/strace_smoke.py` | 32 条环形日志，默认关闭；SYS_TRACE=24 |
| 03 | 窗口吸附 Snap | `tools/snap_smoke.py` | 拖到左/右 8px 内占半屏，g_drag_moved 防误触 |
| 10 | 窗口全屏 F11 | `tools/snap_smoke.py` | 占满至任务栏上沿，标题栏保留，原几何保存恢复 |
| 19 | 简化控制流 repeat/ifexists | `tools/flow_smoke.py` | if/else/for/while 块语法未做 |
| 28 | 文本编辑器 edit | `tools/edit_smoke.py` | Ctrl+X 保存/Ctrl+C 丢弃，已有内容先显示 |
| 38 | 主题导入导出 theme | `tools/theme_smoke.py` | DESK_CTL_THEME_GET=8；show/save/load 往返 |
| 13 | 管道 `\|` | `tools/io_smoke.py` | 左段→.pipe.buf→右段末参数；用隐藏 pipetest 命令绕过 QEMU 的 \| 键注入 |
| 14 | 输出重定向 `>` / `>>` / `<` | `tools/io_smoke.py`, `tools/redir_in_smoke.py` | g_out_fd 汇聚 out()；g_in_fd 包装 stdin（EOF=Ctrl+X）；O_APPEND=8 |
| 16 | 命令历史 `history`/`!N`（**箭头未做**） | `tools/history_smoke.py` | 16 条内存历史，跳过连续重复；原 ↑/↓ 方案因 QEMU 扩展码回显不稳已回滚 |
| 18 | 环境变量 `set`/`unset`/`$VAR` | `tools/cli_smoke.py` | 内存态 8 槽，重启丢失；expand_vars 在 tokenize 前展开 |
| 20 | 命令别名 `alias`/`unalias` | `tools/alias_smoke.py` | 内存态 8 槽，重启丢失；exec_line 查表替换 argv[0]；5 断言全过 |
| 26 | 磁盘用量统计 `df` + `du` | `tools/df_smoke.py` | `bfs_statfs()` 读 bitmap；SYS_FSSTAT=22；du 累加 bfs_ls 的 size |
| 27 | 文件搜索 `find`/`grep` | `tools/cli_smoke.py` | 大小写不敏感子串；grep 带行号；find 复用 bfs_ls 行格式 |
| 29 | 回收站 `uproot`/`restore`/`trash` | `tools/trash_smoke.py` | bfs_rename + SYS_RENAME=23；tr. 前缀；restore 后内容不变，6 断言全过 |

## BerryOS 1.0 新增（2026-12-05）

| 功能 | 命令 | 说明 |
|---|---|---|
| 全中文 BZT 语言包 | 自动 | `src/kernel/drivers/bui/BZT/zh-CN.bzt`，`tools/gen_bzt.py` 生成内嵌表；桌面图标/菜单/任务栏已中文化；`bui_text()` UTF-8 解码 + 12x12 点阵（178 字） |
| 安装器 | `wizard`/`install` | 三版本 S/正常/专业；S 纯英文仅任务管理器；正常版无更新/包管理；专业版全功能；专业版需 `license`+`agree` |
| 版本与语言 | `ver`/`lang` | BerryFS 持久化，重启生效 |
| 任务管理器 | `taskmgr` | 进程列表 |
| 设备管理器 | `devmgr` | 已注册硬件列表 |
| 性能管理器 | `perfmon` | 内存占用条 + 运行时间 |
| Office 写字板 | `doc new/read/append` | 文档存 BerryFS |
| Office 表格 | `sheet set/get/list` | A1 式单元格，值持久化 |
| Office 演示 | `slide add/show` | 多页文稿，逐页显示 |
| 软件中心 | `pkg list/install/remove` | `.bppg` 桌面应用包，重启进桌面 |
| BUP 更新 | `update check/get/install/rollback/backup` | `.bup` 更新包下载/安装/撤回；撤回默认保留 `sysbackup.bak`，`--no-backup` 关闭 |
| 电源管理 | `power off/reboot/sleep` | ACPI 关机 / KBC 重启 / 屏保休眠 |
| ISO 安装入口 | — | ISO 启动后进系统运行 `wizard` 开始安装步骤 |

烟测：`tools/v10_smoke.py`（12 项）、`tools/install_smoke.py`（9 项）、`tools/bzt_smoke.py`（如存在）。

**已补齐**：ISO 启动直接进纯图形安装界面（渐变背景、分区表展示、五步进度），鼠标点击端到端已验证；命令行向导保留为 `wizard`，`gui` 可在日常系统打开图形向导。

**仍未做**：Microsoft Office 完整功能复刻（当前为可用的文档/表格/演示核心）。

## 1.0 完整版补齐（2026-12-12）

| 补齐项 | 说明 |
|---|---|
| ISO 开机自动进安装向导 | installer kernel（编译期 `BERRY_INSTALLER`）使 `SYS_ISINSTALL` 返回 1；ISO 用 `kernel-installer.bin` 生成，启动自动打开图形安装向导 |
| 图形化安装界面 | 新 `AK_SETUP` 内置应用：三张版本卡片（选中高亮+侧边条）、中英文按钮、EULA 勾选框、安装按钮、状态行；桌面有"安装器"图标；`gui` 命令随时打开 |
| Writer 完整 | `doc open <file>` 行编辑器（Ctrl+X 保存 / Ctrl+C 放弃），`doc new/read/append` |
| Sheets 公式 | `sheet eval <file> add A1 A2` / `sum A1 A3` / `A1+A2`；同单元格重复 `set` 现在覆盖而非追加（修了测试暴露的 bug） |
| Slides 管理 | `slide add/show/list/delete/clear` |
| 字库全覆盖 | gen_cjkfont.py 扫描 src/ + user/ 所有 C 源中文，298 字，杜绝 `??` |

烟测：`tools/v10full_smoke.py`（9 项，含 ISO 自动进向导 + 图形窗口渲染 + Office）；原 36 项 + v10/install/uefi 全绿。

**已补齐**：图形安装器鼠标点击安装端到端已验证（`tools/setup_click_smoke.py`，ISO+硬盘双盘 → 点击 → 重启读回版本）。

**仍未做**：Microsoft Office 完整功能复刻。

## 1.0 收尾（2026-12-12 下午）

- **图形安装器端到端点击验证**：`tools/setup_click_smoke.py`（7 项）。ISO+硬盘双盘启动 → 串口读窗口客户区坐标 → 鼠标点 S 卡/协议/安装 → 内核日志确认 edition=1、rc=0 → 从硬盘重启读到 `Edition: S (light)`。这补上了上一轮"绘制有、点击未验"的缺口。
  - 关键前提：ISO 单独启动无硬盘 → BerryFS 不可写；真实安装是 ISO+目标硬盘双盘启动。
- **Writer**：`doc open` 现在加载已有内容作编辑起点（回车保留原行、输入替换、`Ctrl+X` 保存 / `Ctrl+C` 放弃）；补 `doc append <file> <text>`（之前 `doc append` 会把 "append" 当文件名）和 `doc wc`（行/词/字符统计）。
- **Sheets**：`sheet grid <file>` 按行号分组对齐显示；`sheet set` 重复写同一单元格已覆盖而非追加（修了旧值遮蔽 bug）。
- **Slides**：`slide present <file> <secs>` 自动播放（按键停止）、`slide list/delete/clear` 多页管理。
- **诊断日志**：图形安装器绘制时打印 `[SETUP] client at x,y`，点击安装时打印 edition/lang/agree 与 `syscfg_install rc`，便于烟测精确定位与验证。

## 1.0 纯安装器体验（2026-12-12 续）

- **版本号统一**：VMX 头部/displayName 和 start-qemu.bat 的 0.0.2 → 1.0。
- **纯安装界面**：新增 `sys/installer.c` 编译期标志 `g_installer_build`；ISO 的 installer kernel 设为 1，桌面任务不再打开终端，redraw 跳过桌面图标/壁纸/任务栏，改画深蓝垂直渐变背景 + 安装窗口。双击 VMX（ISO 启动）直接进入安装界面，不再是"带安装窗的半成品桌面"。
- **安装进度页**：点开始安装后切到 phase 1，展示真实磁盘分区表（MBR/stage2/kernel/BerryFS/wallpaper/BDE 六个 LBA 区域）和五步安装进度（检测磁盘→读取分区表→写入系统→配置版本语言→完成），按 tick 每 0.4 秒推进一步，带总进度条。
- **中文字库**：gen_cjkfont.py 补中文标点（，。：；？！等），扫描 src/+user/ 所有 C 源；328 字。**坑**：改完源码必须先跑 gen_cjkfont.py 再 build，否则新增汉字显示 `?`。
- **烟测**：v10full_smoke 断言改为匹配 `pure installer screen`（纯安装器不再打印"已打开图形安装向导"）。全套 37 项 + setup_click/v10full/v10/install/uefi 全 PASS。

## 1.0 安装闭环（2026-12-13）

- **完成页重启按钮**：此前五步进度走完后只显示"请重启系统以生效"静态文字，鼠标点击无任何反应——安装流程在最后一步断掉。完成页底部新增可点击的"重启系统"按钮：仅当进度到 5 且 `syscfg_install()` 成功（`g_su_ok`）时点亮，点击走 KBC 复位（`outb 0xFE,0x64`，与 `SYS_POWER(1)` 同路径）真正重开机。
- **顺带修复**：完成页与选择页的按钮坐标重叠，原来装完后再点会重复触发安装；phase 1 现在只响应重启按钮，吞掉其余点击。
- **布局压缩**：分区表行距 30→24、进度步行距 34→30，在 SU_H 内腾出 44px 按钮区；状态文字改为引导文案。诊断日志加 `[SETUP] progress complete, reboot ready=<0|1>` 和 `[SETUP] Reboot clicked`。
- **烟测**：`tools/reboot_button_smoke.py`（5 项：窗口打开/安装提交/进度完成/按钮触发/机器真复位——检测第二次内核启动横幅）PASS；setup_click/v10full/install/desktop/lock 关键回归全 PASS。

## 1.0 BUPZ 更新 + 2.5D 界面（2026-12-16）

- **BUPZ 格式**：`.bup` 明文文本升级为 `.bupz` 二进制包——`BUPZ` 魔数 + 版本 + 地区 + 条目数 + 头 CRC32 + N 个文件条目(name[16]/size/crc32/data)。manifest / notes.txt / syscfg / feature.lst / changelog 由系统自识别，用户看到的是乱码；手改任一字节 CRC 即失败，`update install` 拒绝。CRC 覆盖 offset 12..end（不含 CRC 字段自身，避免鸡生蛋）。
- **更新流程**：`update check|get|install|source|reboot|later|rollback`。install 校验通过后写 `reboot.pending`（含更新内容）和 updates.cat，打印"本次更新内容"。地区源：默认中国(cn.berryos.update)，`update source cn|intl` 切换。
- **2.5D（二渲三）UI**：bui.c 新增 `bui_mix / bui_gradient_v / bui_roundrect / bui_card`（纯 CPU 按行 fill + 圆角内缩查表 + 顶部高光/底部暗边/内边缘），不依赖 GPU。桌面主循环每帧轮询 `reboot.pending`，出现即弹**模态更新对话框**：暗渐变遮罩 + 半3D 卡片 + 更新内容 + 15 秒倒计时进度条 + "立即重启/稍后重启"按钮（UPD_COUNTDOWN=1500 ticks 可改）。点稍后删 pending 关窗；点立即或倒计时到 0 走 KBC 复位。
- **烟测**：`tools/bupz_smoke.py`（9 项：源/列表/下载/CRC 校验/更新内容/pending/篡改拒绝/重启控制）、`tools/update_ui_smoke.py`（4 项：弹窗检测/无 panic/2.5D 卡片像素/稍后点击）全 PASS；amp/v10full/setup_click/install/io/lock/desktop/vmx_check 全过。
- **VMware**：日常 VMX 补 `svga.vramSize=134217728` + `svga.autodetect=FALSE`（避免 SVGA 自动协商给小 framebuffer 导致高分辨率黑屏/花屏），两个 VMX 都加 autodetect；vmx_check 7 项 PASS。
- **仓库**：初始化本地 git（官方 Git for Windows，core.autocrlf=false），首次提交 c2a30fc；`tools/sync_repos.py` 提供 --setup-github <URL> / --setup-bare <DIR> / --commit 双仓同步。GitHub 远程地址待开发者提供。

## Gitee 双仓同步（2026-12-16）

- **远端**：`Berrywing/BerryOS`（公开，Gitee）。只读用 SSH DeployKey（`~/.ssh/id_ed25519`，pull/fetch only），写用 Gitee 私人令牌（32 位 hex，经 `GITEE_TOKEN` 环境变量注入，不入库、不硬编码）。
- **历史处理**：远端 main 原是 0.0.2 早期版（94 文件，commit 19faac6），与本地 1.0（189 文件）无共同祖先。按开发者决定，**旧 main 已清空，本地 1.0 强推覆盖 main**（现 main = 本地最新）。旧历史在本地留 tag `gitee-main-old`（19faac6）可回退；临时分支 v1.0-local 已删。
- **三个 remote**：`gitee`（HTTPS 写）、`gitee-ro`（SSH 只读）、`mirror`（本地 bare `../BerryOS-mirror.git`）。
- **工具**：`tools/sync_repos.py`（--setup / --commit "msg" / --branch <name>），用官方 Git for Windows，凭证只从 env 读，push URL 一次性注入 token。

## #19 控制流补齐：else / unless / for（2026-12-16）

- **else 分支**：`ifexists <f> <cmd...> else <cmd...>`、`unless <f> <cmd...> else <cmd...>`。`split_else()` 在 body 里找独立 `else` token（前后空格）拆成两段，条件假时跑 else 段。`unless` 是 ifexists 的反向。
- **for 循环**：`for VAR START END <cmd...>`，body 里用 `#VAR#` 占位符循环替换为当前值。坑：shell 在 tokenize 前就展开 `$NAME`，所以 `$VAR` 会被外层提前吃掉——改用 `#VAR#`，由 cmd_for 内部 `for_subst()` 替换。范围限 0..100 步，g_flow_depth 限嵌套 4 层。
- **命令解析修复**：`find_cmd()` 原来纯最小唯一前缀匹配，`for`/`unless` 会和 features/file/find/fsck/fg、uproot/update/unset 等冲突导致 ambiguous。改为**完整命令名精确匹配优先**，唯一短前缀仍可用（bas/roo 不受影响）。这也根治了历史上 edition/setup 那类前缀冲突。
- **烟测**：`tools/flow2_smoke.py`（6 项：for 三次迭代/ifexists then+else/unless body+else/无 panic）PASS；cli/flow/io/history/glob/jobs/amp/v10full 全部回归 PASS。QEMU 打不出 `#`，用隐藏自测命令 `flowtest2` 走 C 内 exec_line。

## #32 中文输入法候选框（2026-12-16）

- **多候选表**：ime.c 加 `cand_table[]`（约 130 个高频拼音，每个 2-9 个同音字，UTF-8 3 字节/字）；首个候选与原单字表一致，保持原行为。`ime_cand_count/ime_cand_at/ime_cand_glyph/ime_select/ime_selected` 新 API；`ime_match()` 改为返回选中候选码点。
- **键盘 ISR**：IME active 时数字 1-9 (`sc 0x02..0x0A`) 选候选，空格(sc 0x39)提交选中字，Esc 取消、退格删拼音字母。回车不参与 IME（会落到 shell 提交空行）——提交必须用空格。
- **候选框 UI**：desktop.c 主循环（非 ISR）在屏幕底部画 2.5D 卡片：拼音行 + "1是 2时 3事..." 编号候选，选中项高亮。宽度随候选数伸缩。纯 CPU，安全。
- **坑**：① `ime_cand_at` 返回指向候选串中某字的指针，直接喂 `bui_text` 会画出该字起到串尾的所有字导致重叠——加 `ime_cand_glyph()` 拷贝单字+`\0` 修复；② 字库从 366→772 字（候选汉字多），必须重跑 gen_cjkfont.py；③ 烟测提交用空格不是回车。
- **烟测**：`tools/ime_cand_smoke.py`（4 项：IME 开启/候选框渲染/数字2选中第二候选"时"/无 panic）PASS；cjk/cli/shell/ss/lock/desktop/flow2 全过。snake_smoke 全套连跑偶发 FAIL、单跑 PASS（已知 flaky，非回退）。
