/* =======================================================================
 * BERRYOS FEATURE REQUEST PACK  v1.0
 * Generated : 2026-11-26 19:51
 * Selected  : 48 / 50 features
 * Checksum  : 248ee177   (do NOT edit the numbers: a truncated copy fails)
 *
 * HOW TO USE -- copy this ENTIRE block and paste it to the AI, then say:
 *     'build these'.  The AI reads this as a wish list, picks what is
 *     feasible in the current kernel, and implements it.  Priority is
 *     FE_HIGH=3 / FE_MED=2 / FE_LOW=1; dependencies are advisory.
 *
 * This is a SPECIFICATION, not compiled source: struct fields are text
 * hints for the AI, not linked into the kernel.
 * =================================================================== */
#ifndef BERRYOS_FEATURE_PACK_H
#define BERRYOS_FEATURE_PACK_H

enum fe_priority { FE_LOW = 1, FE_MED = 2, FE_HIGH = 3 };

struct feature_request {
    int          id;          /* 1..50, matches the wizard question */
    const char*  category;    /* desktop/shell/fs/graphics/system/input/app */
    const char*  name;        /* short feature name */
    enum fe_priority priority;/* 3=highest */
    const char*  depends;     /* comma-separated prerequisites */
    const char*  hint;        /* implementation hint for the AI */
};

#define PRIO(x) ((enum fe_priority)(x))

static const struct feature_request berryos_feature_pack[] = {

    /* ---- DESKTOP --------------------------------------------------- */
    /* [02] pane tile 现在是等分列；增加左右/四宫格/主次等预设。 */
    {  2, "desktop", "窗口平铺布局预设", PRIO(2), "desktop_wm", "win_tile() 加 layout 参数，DESK_CTL_TILE 传布局枚举。" },
    /* [03] 拖窗口到屏幕左右边缘自动占半屏，类似 Windows Snap。 */
    {  3, "desktop", "窗口吸附半屏 (Snap)", PRIO(2), "desktop_wm", "do_drag() 松开时检测 mx<16 或 mx>scr_w-16，重设 w->x/y/w/h。" },
    /* [04] 同一应用的多个窗口合并成一个任务栏按钮，点击弹出列表。 */
    {  4, "desktop", "任务栏按钮分组/合并", PRIO(2), "desktop_wm", "draw_taskbar() 按 kind 聚合；需要新的弹出菜单绘制。" },
    /* [05] 现在图标列优先自动排布；允许拖到任意网格位置并持久化。 */
    {  5, "desktop", "桌面图标拖放重排", PRIO(2), "desktop_wm", "icon_box() 改为读 g_app[i].gx/gy，存进 desk.bde 或 BerryFS。" },
    /* [06] 在桌面/图标/窗口标题栏右键弹出菜单（打开/关闭/属性）。 */
    {  6, "desktop", "右键上下文菜单", PRIO(2), "desktop_wm", "mouse_get_buttons() 需暴露右键状态；新增菜单绘制与命中。" },
    /* [07] 阴影/圆角/半透明标题栏，需要 per-pixel alpha 混合。 */
    {  7, "desktop", "窗口视觉特效", PRIO(2), "framebuffer", "fb 目前直接写 RGB；半透明要加 blend 版本 fill/frame。" },
    /* [08] 打开/最小化/关闭时缩放或淡入淡出（需要定时器驱动的动画帧）。 */
    {  8, "desktop", "窗口过渡动画", PRIO(2), "desktop_wm,timer", "desk 主循环加动画状态机，避免阻塞 shell。" },
    /* [09] VBE 只给一块 framebuffer；多屏需要驱动层重构。 */
    {  9, "desktop", "多显示器支持", PRIO(2), "framebuffer", "先做 virtio-gpu 多 scanout，改动很大。" },
    /* [10] 选中窗口占满屏幕（无标题栏/任务栏），再按 F11 恢复。 */
    { 10, "desktop", "窗口全屏模式 (F11)", PRIO(2), "desktop_wm", "w->fullscreen 标志；draw_window 与 client_of 走分支。" },
    /* [11] 每个窗口独立 alpha，Alt+滚轮调节。 */
    { 11, "desktop", "窗口透明度调节", PRIO(2), "framebuffer", "需要整窗 blit 时做 alpha 混合，性能敏感。" },
    /* [12] 空闲 N 分钟黑屏/显示 BerryOS 字标，任意键唤醒。 */
    { 12, "desktop", "屏保 / 锁屏", PRIO(2), "desktop_wm,timer", "用 timer_ticks() 计时，空闲时切 g_screensaver 状态。" },

    /* ---- SHELL --------------------------------------------------- */
    /* [13] 把前一个命令的输出接到后一个命令的输入。 */
    { 13, "shell", "管道 `|`", PRIO(2), "shell", "exec_line() 拆分 |，用内存环形缓冲替代 stdin/stdout。" },
    /* [14] 支持 `>`, `>>`, `<` 接 BerryFS 文件。 */
    { 14, "shell", "输入输出重定向", PRIO(2), "shell,berryfs", "exec_line() 解析重定向符，dup 语义用 sys_dup2。" },
    /* [15] `*.txt` 展开；Tab 补全命令与文件路径。 */
    { 15, "shell", "通配符与文件名补全", PRIO(2), "shell,berryfs", "read_line() 里处理 Tab；用 bfs_ls 匹配前缀。" },
    /* [16] ↑/↓ 翻历史命令，history 列出。 */
    { 16, "shell", "命令历史上下箭头", PRIO(2), "shell,keyboard", "keyboard 需把 ↑/↓ 扫描码映射成特殊键并暴露给 read_line。" },
    /* [17] `cmd &` 后台运行，jobs/fg/bg 管理。 */
    { 17, "shell", "后台任务与 jobs", PRIO(2), "scheduler", "sched_fork 已有；需要任务组与前台终端归属。" },
    /* [18] set/show/展开 $HOME 之类变量。 */
    { 18, "shell", "环境变量 $VAR", PRIO(2), "shell", "exec_line() 展开 $name，CMDS 加 set/unset。" },
    /* [19] if/else/for/while 的 shell 级脚本语法。 */
    { 19, "shell", "脚本控制流", PRIO(2), "shell", "扩展 .bppg 的 def/end 语法，加块解析。" },
    /* [20] alias ll='bas' 之类快捷方式，持久化到 BerryFS。 */
    { 20, "shell", "命令别名 alias", PRIO(2), "shell", "find_cmd() 查别名表；别名表存 al.bfs。" },
    /* [21] bind Ctrl+K=某命令，配合已有的 keyboard 热键钩子。 */
    { 21, "shell", "全局快捷键绑定", PRIO(2), "keyboard,shell", "keyboard_set_hotkey 扩成表；绑定写 BerryFS。" },

    /* ---- FS --------------------------------------------------- */
    /* [23] 现在 BerryFS 是扁平的 64 inode；加目录层级。 */
    { 23, "fs", "多级子目录", PRIO(2), "berryfs", "inode 加 parent/type 字段，路径解析支持 '/'。" },
    /* [24] rw 位 + uid/gid，open 时检查。 */
    { 24, "fs", "文件权限与用户", PRIO(2), "berryfs", "inode 加 mode/uid，sys_open 返回 EACCES。" },
    /* [25] ln -s，路径解析时跟随链接。 */
    { 25, "fs", "符号链接", PRIO(2), "berryfs", "inode type=SYMLINK，存目标路径字符串。" },
    /* [26] df 显示已用/剩余块数，du 显示文件占用。 */
    { 26, "fs", "磁盘用量统计", PRIO(2), "berryfs", "已有 pmm 统计思路；bfs_statfs() 读 bitmap。" },
    /* [27] 按名字找文件、按内容找行。 */
    { 27, "fs", "文件搜索 find/grep", PRIO(2), "berryfs,shell", "遍历 bfs_ls + bfs_read，正则先用 Simple 前缀/子串匹配。" },
    /* [28] 在 shell 里创建/修改 BerryFS 文本文件（行编辑）。 */
    { 28, "fs", "文本编辑器 edit", PRIO(2), "berryfs,shell", "复用 weave 的行编辑器，加文件路径参数。" },
    /* [29] uproot 改成移到 .trash 而非直接删除，加 restore。 */
    { 29, "fs", "回收站与恢复", PRIO(2), "berryfs", "uproot 重写名到 .trash/，restore 反向。" },
    /* [30] fsck 扫描 inode/bitmap 不一致并修复。 */
    { 30, "fs", "文件系统检查修复", PRIO(2), "berryfs", "离线扫描工具，校验 bitmap 与 inode blocks 引用。" },

    /* ---- GRAPHICS --------------------------------------------------- */
    /* [31] tcon/bui 目前只有 8x8 ASCII；加 12x12/16x16 中文字模。 */
    { 31, "graphics", "中文点阵字库显示", PRIO(2), "font,berryfs", "字库存盘，按需加载；UTF-8 解码到码点再查字模。" },
    /* [32] 拼音输入；需要输入法的候选字 UI 与 UTF-8 落地。 */
    { 32, "graphics", "中文输入法", PRIO(2), "graphics,shell", "先做显示，再做输入法；候选框用 Bui 绘制。" },
    /* [33] PNG 解码器已有；加一个 .bppg 图片浏览器（缩放/翻页）。 */
    { 33, "graphics", "图片查看器", PRIO(2), "png,desktop", "png_load_disk/bfs 读图，画进窗口 Canvas。" },
    /* [34] 多张 .pngx 轮播，间隔可设。 */
    { 34, "graphics", "壁纸幻灯片", PRIO(2), "png,desktop", "磁盘上多留几个 BWPX 扇区，定时器切换 + prescale。" },
    /* [35] Terminal 窗口客户区半透明显示壁纸。 */
    { 35, "graphics", "终端透明背景", PRIO(2), "framebuffer", "需要 alpha-blended tcon blit。" },
    /* [36] UI 元素按缩放系数放大，适配 4K。 */
    { 36, "graphics", "高 DPI / 界面缩放", PRIO(2), "bui", "bui_cell/TEXT_SCALE 改为全局 scale 乘数。" },
    /* [37] 把当前 framebuffer 存成 PNG 到 BerryFS。 */
    { 37, "graphics", "截图工具", PRIO(2), "framebuffer,png", "已有 screendump（QEMU 侧）；内核侧需 PNG 编码器。" },
    /* [38] control.bppg 的配色存成 .theme 文件，可分享。 */
    { 38, "graphics", "主题导入导出", PRIO(2), "desktop,berryfs", "序列化 g_desk.th 到文本，theme 命令加载。" },

    /* ---- SYSTEM --------------------------------------------------- */
    /* [39] AP 启动 + per-CPU 调度队列；锁与临界区要重新审。 */
    { 39, "system", "多核 SMP 调度", PRIO(2), "smp,scheduler", "先 PIC/APIC 初始化，cli/sti 换成自旋锁。" },
    /* [40] 把 ATA/鼠标等移到用户态，内核只留 IPC。 */
    { 40, "system", "用户态驱动模型", PRIO(2), "syscall", "架构级重构，风险最高。" },
    /* [41] 用户程序共享代码，减小镜像。 */
    { 41, "system", "动态链接库 .so", PRIO(2), "elf,user", "需要 ELF 动态段解析与重定位。" },
    /* [42] fork 后共享页，写时复制；现在 fork 是全拷贝。 */
    { 42, "system", "内存保护与 COW", PRIO(2), "pmm,scheduler", "PTE 标只读 + 缺页异常处理时复制。" },
    /* [43] strace 类工具，记录 syscall 参数与返回值。 */
    { 43, "system", "系统调用跟踪/调试", PRIO(2), "syscall", "syscall_dispatch 加环形日志缓冲。" },
    /* [44] ACPI S3 挂起到内存，定时唤醒。 */
    { 44, "system", "休眠与电源管理", PRIO(2), "acpi", "需要实模式跳转与寄存器保存，风险高。" },

    /* ---- INPUT --------------------------------------------------- */
    /* [45] 摆脱 PS/2 依赖；真机 USB Legacy 关闭时也能用。 */
    { 45, "input", "USB HID 键鼠驱动", PRIO(2), "usb", "实现 xHCI + HID 报告解析，功能大但价值高。" },
    /* [46] 双指滚动/缩放，需要 I2C/PS2 触摸板协议。 */
    { 46, "input", "触摸板手势", PRIO(2), "input", "先收 USB HID 触摸板报告。" },
    /* [47] USB 手柄输入，配小游戏用。 */
    { 47, "input", "游戏手柄", PRIO(2), "usb", "HID 游戏杆报告解析。" },

    /* ---- APP --------------------------------------------------- */
    /* [48] 桌面时钟窗口，显示 CMOS RTC 时间与日历。 */
    { 48, "app", "时钟/日历应用", PRIO(2), "rtc,desktop", "读 CMOS 寄存器，bui 画数字钟。" },
    /* [49] 四则运算 .bppg，按钮 + 显示。 */
    { 49, "app", "计算器", PRIO(2), "app", "纯 .bppg + :say，练手项目。" },
    /* [50] Canvas 窗口 + 键盘钩子驱动的经典小游戏。 */
    { 50, "app", "小游戏（贪吃蛇/俄罗斯方块）", PRIO(2), "app,canvas,keyboard", "用 SYS_GFX_* 画网格，方向键改 keyboard 钩子。" },
};

#define FEATURE_PACK_COUNT  48
#define FEATURE_PACK_SIG    0x248ee177u

/* AI-side instruction (plain text, ignore while compiling):
 *   1. Read every entry above; group by dependency.
 *   2. Implement FE_HIGH first, then FE_MED, then FE_LOW.
 *   3. For each implemented feature, add a smoke test and update README.
 *   4. Skip entries that need a hardware driver you cannot test in QEMU;
 *      say so explicitly instead of faking it.
 *   5. Keep the existing desktop / shell / BerryFS interfaces intact.
 */
#endif /* BERRYOS_FEATURE_PACK_H */
