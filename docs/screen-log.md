# 屏幕内核日志（boot-progress / framebuffer console）

本板（OnePlus 8 Pro / IN2020，SM8250）没有可用的内核 UART，USB CDC-ACM
只能看到内核早期到 `Kext com.apple.kpi.unsupported is already loaded.` 之后的
一段；APFS/AppleEffaceableStorage 之后是黑盒。这个补丁把 XNU 的 `kprintf`
输出和启动阶段直接写到 DarwinBoot 已经交给内核的 scanout framebuffer 上，
并每秒刷新一行心跳，用来区分「卡住」和「崩溃循环」。

## 1. 开关

`configs/instantnoodlep_defconfig`：

```
CONFIG_XNU_BOOT_PROGRESS=y
CONFIG_XNU_FB_CONSOLE=y
```

`CONFIG_XNU_BOOT_PROGRESS` 编译出 `osfmk/kern/boot_progress.c` 的钩子层并解析
启动参数；`CONFIG_XNU_FB_CONSOLE` 打开 framebuffer 绘制。两者都通过
`build-xnu-4k-baseline.sh` 的 `CFLAGS_EXTRA` 变成 `-DXNU_BOOT_PROGRESS=1
-DXNU_FB_CONSOLE=1`。关闭 `CONFIG_XNU_BOOT_PROGRESS` 时所有钩子都编译成
no-op，内核行为与没有补丁时一致。

启动参数（`[payload] kernel_args` 已含 `boot-progress=2`）：

| 参数 | 行为 |
| --- | --- |
| `boot-progress=1` | 监视模式。30 秒没有新的 stage 或 kprintf 行就冻结画面；120 秒总观察上限。 |
| `boot-progress=2` | 连续模式。心跳和日志一直刷新，不冻结（当前镜像使用这个）。 |
| `build-tag=<text>` | 标题栏显示 `[text]`，用来确认刷的是哪个镜像。 |

## 2. framebuffer 来源

不依赖 iOS 显示驱动，也不使用 `GopFramebuffer`（它的 `os_abi` 是
`ipados-17.7.11-21H461` / `ipados-27.0.1-24A446`，不适用于 8796）。
`boot_progress_start()` 在 `clock_service_create()` 之后读取
`PE_state.bootArgs->Video`（即 `DARWIN_BOOT_ARGS` 偏移 `0x28` 的六个 64 位值），
并用 `bp_io_map()` 映射（从 `kernel_map` 取 VA + `pmap_map()` 建 device 映射），
不再走 `ml_io_map()`：

| 字段 | 本板实测值（DarwinBoot 日志） |
| --- | --- |
| base | `0x9C000000` |
| display | `1` |
| rowBytes | `4320` |
| width | `1080` |
| height | `2376` |
| depth | `32`（`Video.v_depth` 低 8 位；旋转位单独解析） |

本板一帧 scanout 是 `rowBytes*height = 4320*2376 = 9.79 MiB`（`round_page`
`0x9CC000`）。原来的 `io_submap` 只有 8 MiB（`osfmk/arm/io_map.c` 的
`IO_MAP_SIZE`），而 `ml_io_map()`/`io_map()` 从它分配且带 `KMA_NOFAIL`，放不下
就在 `vm_kern.c:178` 直接 panic（`kmem_alloc(map, size, 0x100021): failed with 3`）
——boot-fblog.img 就是在画第一行之前这样 panic 的（panic 里的 `free=0xf68ce`
是物理页，和 VA 无关）。现在两条路一起兜：

- 核心仓 `patches/xnu/native-io-map-size.patch`（arch `xnu-8796` series 第 34 行）
  把 `IO_MAP_SIZE` 提到 **32 MiB**：满屏 9.79 MiB 加 USB/UFS/GIC 等窗口的余量，
  这是本板型正确的上限，不是绕过；
- `bp_io_map()` 仍然用内核自己的 pageable 分配方式（`KMA_PAGEABLE|KMA_DATA`，
  与 `kmem_alloc_pageable_external()` 相同）从 `kernel_map` 取 VA，再
  `pmap_map()` 指向 scanout 物理地址；不带 `KMA_NOFAIL`，VM 拒绝时返回 0，
  控制台保持黑屏但绝不 panic。`boot_progress` 因此不占 `io_submap`，
  32 MiB 全部留给设备窗口。

所以文字单元是 6x14 像素、缩放 2 倍（`scale = (w>=2160 && h>=1400) ? 3 : 2`），
本板得到 90 列 × 84 行；前两行固定，下面 82 行是环形日志行。

## 3. 屏幕布局

```
row 0   UniXNU screen log [boot-ufs] boot-progress=2 continuous
row 1   T123 P vfs_mountroot L4567
row 2   [2s] PE initialized; ...
row 3   ...
...     kprintf 行、stage 行、进程 exit 行
row 83  最新一行
```

- 心跳行固定为 `T<秒> P<阶段> L<kprintf 行号>`：
  - `T`：从 `boot_progress_init()` 起的秒数，由 `CNTPCT_EL0/CNTFRQ_EL0` 计算。
  - `P`：最近一次 `boot_progress_stage()` 的阶段名（例如 `bsd_init`,
    `vfs_mountroot enter`, `root authentication decision recorded`,
    `load_init_program enter`, `SystemOS mount enter`）。
  - `L`：`kprintf` 已经收到的换行数；`P` 不变而 `L` 增长表示内核还在打印，
    `P`、`L` 都不变但 `T` 增长表示线程还在跑但内核没有新进展。
- 日志按行写入，写到底部后回到第 2 行覆盖最旧行（环形行缓冲），
  每行只在完整换行时重绘，避免逐字符刷新整个 1080x2376 面板。
- 每次映射成功会打印一行
  `FB base=9c000000 1080x2376 stride=4320 depth=32 rotate=0 scale=2`，
  拍照即可确认实际 framebuffer 参数。

## 4. 怎么判断状态

| 现象 | 含义 |
| --- | --- |
| 心跳 `T` 每秒 +1，`P`/`L` 偶尔变化 | 内核还活着，正在推进。 |
| 心跳 `T` 停住，画面不变 | 监视线程没有运行：硬卡死（IRQ 关闭、页表/调度器停住）或 CPU 停核。 |
| 心跳 `T` 增长，`L` 不变，`P` 停在某一阶段 | 内核线程还能跑，但该阶段内部没有进展（例如存储请求超时）。 |
| 画面标题变红 `STOP ... no progress` | `boot-progress=1` 的 30 秒/120 秒冻结；屏幕保留现场，可拍照。 |
| 每轮重启都能看到短画面后黑屏/重启 | 崩溃循环；记录每轮最后一行 `P`/`L` 即可定位。 |
| 出现 panic 文本 + 寄存器 | panic 屏幕接管；`boot_progress` 在 `panic_active()` 后停止写 framebuffer。 |

## 5. panic：完整转储（屏幕 + 串口同一段文本）

`panic()` 和 `panic_trap_to_debugger` 仍由 `scripts/xnu-panic-screen.c` 注入的
cave 接管，但 cave 现在只是一段约 128 B 的 trampoline：保存 `x0..x30`，把
`fmt`、变参槽位、调用者 `fp` 和寄存器块交给**正常内核代码**里的
`boot_progress_panic_dump()`（本补丁新增，`osfmk/kern/boot_progress.c`），
不再受 cave 那 2.4 KiB 的容量限制（上一版就是因为放不下才裁掉 frames）。

输出顺序：

```
PANIC
<panic() 格式化后的完整 message>
frames <最多 20 个返回地址>
registers
x0: .. .. ..  x4: .. .. ..
...
pages=0x................
free=0x................
--- pre-panic kprintf tail: last 32 of N lines ---
<ring 里最后 32 行 kprintf>
QCOM: phase=.. err=.. failed=.. flush=.. bytes=..
```

- 每行都以 `\n` 结尾；`QCOM:` 单独一行，不再粘在 panic 标题后面；
- 文本先写进 6 KiB 静态缓冲，再从屏幕顶部逐行画（按 90 列折行），并把
  **同一段文本** enqueue 给 `QcomXnuUsbDebug`、强制 flush 一次；
- 画之前先把 `bp_frozen` 置 1，心跳线程和 kprintf 钩子立刻停手，画面冻结；
- ring 为空或控制台没映射时不画屏，但格式化后的 message 仍在缓冲里、仍发串口；
- 典型长度：message+frames+registers+pages/free 约 1.0–1.3 KiB，加 ring 尾巴
  约 2.5–4.5 KiB（缓冲上限 6144 B；USB 一次发完，屏幕能画多少画多少）。

## 6. 与 USB 串口：同一条 kprintf tee

`pexpert/arm/pe_kprintf.c` 的 boot-progress 分支现在先调用
`qcom_usb_debug_init()`，再把 `PE_kputc` 换成 `boot_progress_putc`，所以屏幕和
CDC-ACM 共用同一条 kprintf 通道：屏幕日志里的行，串口也有。panic 时
`boot_progress_panic_dump()` 把同一段 panic 文本 enqueue 后调用
`qcom_usb_debug_panic_flush(1)` 同步发完，模块自己再追加一行
`QCOM USB PANIC FLUSH pending=.. dropped=..`；屏幕上的 `QCOM:` 行由
`qcom_usb_debug_panic_report()` 格式化，和串口上的那行是同一组计数器。

## 7. 刷新率

- 心跳线程 1 Hz（`assert_wait_timeout(..., 1000, NSEC_PER_MSEC)`），
  只重绘第 0/1 行；
- 日志行在 `kprintf` 换行时重绘一行（约 90 个字符单元，~30k 像素）；
- 没有 vsync/display driver 参与，CPU 直接写 scanout 映射；
  UEFI/ABL 的 scanout 继续按面板时序扫描同一块 framebuffer。

## 8. 构建

见 `board.toml` 的 `[payload] kernel_args`。镜像生产命令与
`boot-refpre16` 相同，只多了上面的两个 defconfig 行：

```sh
cd /opt/in2020/UniXNU-instantnoodlep
UNIXNU_UNIQUE_CHIP_ID=a6cefefc python3 /opt/UniXNU/unixnu defconfig \
  instantnoodlep_defconfig -D . --os ios-16.5-20F66 --out /opt/in2020/out-fblog
UNIXNU_UNIQUE_CHIP_ID=a6cefefc python3 /opt/UniXNU/unixnu build kernel \
  -D . --os ios-16.5-20F66 --out /opt/in2020/out-fblog \
  --data-ramdisk /opt/in2020/payload/data.dbr -j 6
# build payload / bootimg 同 boot-refpre16.report.md
```
