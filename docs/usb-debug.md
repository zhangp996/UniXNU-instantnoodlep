# IN2020 USB 调试串口（QcomXnuUsbDebug）接入方案

状态：**内核侧已接入并构建出镜像；固件侧按“不加 DXE”交付；实机未验证。**
本轮不刷机，产物 `boot-usbdbg.img` 交给维护者。

证据分层，互不替代：

| 层级 | 状态 |
| --- | --- |
| 模块 5 个单元按内核真实编译记录编译 | 通过（`build/qcom-usb-debug/`） |
| 6 个被补丁的 XNU 单元在 8796.121.2 上编译（开关开/关） | 通过 |
| 补丁应用到实际打补丁后的树（`git apply --check`） | 通过，无 rebase 改动 |
| 完整内核链接 + prelink | 通过（30 组件，slide `-0xdcc000` 不变） |
| 主机采集器自检 | 通过（见第 9 节） |
| USB 枚举、日志完整性、双向控制 | **未做**（需上机） |

## 1. 模块来源与接入位置

- 上游：`https://github.com/FFT-infra/QcomXnuUsbDebug`，提交 `ab6e3635c4b915c248e04fc042ffaea28026b207`
  （`usb: make a DWC3 failure recoverable instead of fatal`）。
- 只读参考克隆：`/opt/in2020/vendor/QcomXnuUsbDebug`。
- 接入方式：**vendored**，整棵树作为普通文件提交到核心仓 `drivers/QcomXnuUsbDebug/`
  （不含 `.git`）。上游仓库尚未发布可锁定的子模块 URL，`unixnu.lock` 因此不记录它；
  发布后应改成子模块并把 `components.toml` 的 `revision` 换成发布提交。
- 新增 SoC 配置：`drivers/QcomXnuUsbDebug/soc/Sm8250.h`，`QUD_SOC_NAME "sm8250-instantnoodlep"`。
  上游同一文件里的 alioth（Redmi K40，同为 kona）取值作为交叉核对保留在注释里。

## 2. SM8250 资源核实（本机 device tree）

证据来自本机正在运行的 Android 交出的 device tree，已解包到 `data/dt`（每个节点一个目录，
属性为大端 u32）。补充证据：`data/collect2/collect2/udc.txt`、
`data/collect2/collect2/dmesg.txt`。

| 资源 | 值 | 依据 |
| --- | --- | --- |
| GCC | `0x00100000` + `0x1f0000`，`qcom,gcc-kona` | `data/dt/soc/qcom,gcc@100000` `reg` |
| DWC3 外层（wrapper） | `0x0a600000` + `0x100000`，`qcom,dwc-usb3-msm` | `data/dt/soc/ssusb@a600000` `reg` |
| DWC3 core | `0x0a600000` + `0xd93c`，`snps,dwc3`，`dr_mode = "drd"`，`maximum-speed = "super-speed"` | `data/dt/soc/ssusb@a600000/dwc3@a600000` |
| 运行态控制器 | `a600000.dwc3`，configured high-speed | `data/collect2/collect2/udc.txt` |
| apps SMMU | `0x15000000` + `0x100000`，TCU `0x15182000`，`qcom,qsmmu-v500`，3 级页表 | `data/dt/soc/apps-smmu@15000000` |
| USB stream ID | `0x0`，`iommus = <0x47 0x0 0x0>` | `ssusb@a600000` `iommus`（`0x47` = apps_smmu phandle） |
| 私有 DMA IOVA 池 | `0x90000000` + `0x60000000` | `ssusb@a600000` `qcom,iommu-dma-addr-pool` |
| USB3 GDSC | `USB3_GDSC-supply = <0x180>` | `ssusb@a600000` |
| USB3 core 复位 | GCC reset index 34（`resets = <0x16 0x22>`，`core_reset`） | `ssusb@a600000` |
| USB 时钟 | `core_clk`(182) `iface_clk`(15) `bus_aggr_clk`(8) `utmi_clk`(184) `sleep_clk`(187) `xo` | `ssusb@a600000` `clocks`/`clock-names` |
| HS PHY（QUSB2，femto） | `0x88e3000` + `0x110`，`qcom,usb-hsphy-snps-femto`，`qcom,param-override-seq` 0x67/0x6c、0x0b/0x70、0x28/0x74 | `data/dt/soc/hsphy@88e3000` |
| SS PHY（QMP） | `0x88e8000` + `0x3000`，`qcom,usb-ssphy-qmp-dp-combo`，带 `qmp-phy-init-seq` | `data/dt/soc/ssphy@88e8000` |
| 第二个控制器 | `ssusb@a800000`，`status = "disabled"` | `data/dt/soc/ssusb@a800000` |

CBCR/BCR/GDSCR 的**寄存器偏移不在 device tree 里**：DT 只给时钟/复位编号，且下游编号与
上游不同（例如下游 `sleep_clk` = 187，上游 187 是 PHY COM AUX）。因此偏移取自上游 kona
时钟驱动 `gcc-sm8250.c`，并标注为“非板级读取、未经实机确认”。唯一能做交叉核对的是复位
编号 34 = `GCC_USB30_PRIM_BCR` = `0xf000`，与 DT 的 `resets` 一致。

## 3. SM8250 vs SM8550 差异表

| 项 | SM8550（`soc/Sm8550.h`，socrates） | SM8250（`soc/Sm8250.h`，IN2020） | 是否改共享代码 |
| --- | --- | --- | --- |
| GCC 窗口 | `0x00100000` + `0x40000` | `0x00100000` + `0x1f0000` | 否，纯配置 |
| DWC3 窗口 | `0x0a600000` + 1 MiB | `0x0a600000` + 1 MiB | 否 |
| DWC3 core `reg` | — | `0xa600000` + `0xd93c` | 否，落在同一 1 MiB 窗口 |
| apps SMMU | `0x15000000` + 1 MiB | `0x15000000` + 1 MiB | 否（同为 QSMMUv500 / SMMUv2 编程模型） |
| USB stream ID | `0x40` | `0x0` | 否，扫描按 ID 驱动 |
| 五个 CBCR | `0x39018/0x39088/0x3908c/0x39028/0x39024`（Kalama） | `0xf010/0xf018/0xf01c/0xf054/0xf058`（kona PRIM） | 否 |
| CBCR 必需个数 | 5 | 3（HS 必需；SS PHY aux 可合法停） | 否，新宏 `QUD_GCC_CBCR_REQUIRED` |
| USB3 块复位 BCR | `0x39000` | `0xf000` | 否 |
| GDSC / CFG_GDSCR | `0x39004` / `0x39008` | `0xf004` / `0xf008` | 否 |
| GDSC 判据 | `CFG_GDSCR` bit16 `POWER_UP_COMPLETE` | 旧式 `GDSCR.PWR_ON` bit31（kona 的 `usb30_prim_gdsc` 无 flags，驱动从不置 `POLL_CFG_GDSCR`） | 否，`QUD_GDSC_POWER_BIT_LEGACY` |
| QSCRATCH HS PHY CTRL | wrapper 相对 `0xf8810` | `0xa6f8810`，即相对 `0xf8810` | 否 |
| VBUS 位 | bit20 `UTMI_OTG_VBUS_VALID`、bit28 `SW_SESSVLD_SEL` | 同 | 否 |
| DMA IOVA | `0x90000000` | `0x90000000`（且等于本机 iommu DMA 池首页） | 否 |
| PHY 所有权 | 固件已就绪 | 固件已就绪（ABL fastboot gadget，HS） | 否 |
| 复位通道 | SMC | SMC（`psci_method = "smc"`） | 否 |

结论：SM8250 只改数据配置，`usb/Dwc3.c`、`soc/QcomUsbDmaDomain.c`、
`kernel/QcomXnuUsbDebug.c` 一行未改。

## 4. 补丁 rebase 结果（8796.121.2 vs 8796.141.3）

上游 `patches/darwin22/` 锁定 `xnu-8796.141.3`（revision `1b191cb5`）。本 port 的 XNU 源是
`xnu-8796.121.2`（`c54f35ca`，iOS 16.5 / Darwin 22.5.0）。

结果：**两份补丁一行未改即通过**。

| 检查 | 结果 |
| --- | --- |
| `git apply --check` 两份补丁（在打完 8796 系列之后的树上） | rc=0 |
| 六单元 `-DXNU_QCOM_USB_DEBUG=1` 按真实记录编译 | 6/6 通过 |
| 六单元 `-DXNU_QCOM_USB_DEBUG=0` 编译 | 6/6 通过 |
| 反向应用恢复原字节 | 通过 |

原因：这两份补丁只依赖 Darwin22 时代 `pe_kprintf.c` / `printf.c` / `debug.c` /
`serial_console.c` / `serial_general.c` / `bsd_init.c` 的形状，8796.121.2 与 8796.141.3 在这
六处的相关上下文一致；本 port 也没有选 `zzz-boot-progress.patch`（它会把 `PE_kputc` 换成
`boot_progress_putc`，正是上游 darwin23 port 必须处理的第三种 owner）。一旦以后选上
boot-progress，`qcom_usb_debug_init()` 的安装点与 `_cnputs` tee 的去重规则要按
`docs/port-sm8250.md` 第 3.2 节重做。

补丁内容（与上游一致，未改）：

- `0001-qcom-usb-debug-console.patch`：`_cnputs` 之前 tee 原始字节（16 KiB 分块）、PE
  `kprintf` 走 `qcom_usb_tee`（避免与 fallback console 重复）、`consdebug_putc*` 保留原行只加
  去重 guard、`panic_prepare` / `panic_drain`、`serial_general` 的 `SERIALMODE_SYNCDRAIN`
  强制逐字节刷新以不再截断无换行长消息。
- `0002-qcom-usb-debug-worker.patch`：`bsd_autoconf()` 的 `kminit()` 之后起 worker 线程，
  绑定 `master_cpu`，5 ms 调度等待后轮询，`qcom-usb-ctl=1` 时启动控制通道，panic 时退出并以
  panic drain 收尾。

## 5. 构建开关与链接

| 位置 | 改动 |
| --- | --- |
| `components.toml`（核心仓） | 新增 `QcomXnuUsbDebug` 组件：5 个源文件、`build = ["build-qcom-usb-debug.py"]`、输出 `build/qcom-usb-debug/libQcomXnuUsbDebug.a` |
| `scripts/build-qcom-usb-debug.py`（核心仓，新增） | 按目标树自己的 `pe_kprintf.o.json` 记录重放编译命令行，加 `-DQUD_SOC_HEADER="soc/Sm8250.h"` 与模块 include，归档并输出 `build-report.json`（含源 sha256、导出、外部导入） |
| `scripts/build-xnu-4k-baseline.sh`（核心仓） | `XNU_QCOM_USB_DEBUG` 开关：给 6 个单元逐个加 `<unit>.o_CFLAGS_ADD="-DXNU_QCOM_USB_DEBUG=$X ..."`（=1 时再加 `-I<tree>/drivers/QcomXnuUsbDebug/include`；`bsd_init` 保留脚本原本给它设的 flag）；内核 make 读的是 per-file `_CFLAGS_ADD`，不是全局 `CFLAGS_EXTRA`；模式变化时删 6 个目标文件与未 strip 内核；非 bootstrap 时 `-Wl,-force_load` 归档，并把归档纳入重链接 identity |
| `configs/instantnoodlep_defconfig`（设备仓） | `CONFIG_XNU_QCOM_USB_DEBUG=y` |
| `board.toml`（设备仓） | `[components] include` 加 `QcomXnuUsbDebug`；`[os_overrides."ios-16.5-20F66".kernel] archives` 加 `component:QcomXnuUsbDebug`（arch profile 的 archives 列表是被替换而不是追加的） |
| `patches/xnu/series`（设备仓） | 末尾追加 `component:QcomXnuUsbDebug/patches/darwin22/0001-…`、`0002-…`（补丁只有一份，随组件走；必须排在最后） |

关闭开关时六个单元的 `XNU_QCOM_USB_DEBUG=0`，不导入任何 USB hook；归档不参与链接。

prelink 不变量：本次仍为 **30 个组件**、collection slide **`-0xdcc000`**。模块是内建
（force_load 进 mach-o），不是 kext，因此不改变 prelink 组件集合。

## 6. 固件侧：为什么本轮不加 DXE

现状（`uefi-instantnoodlep` `Platforms/OnePlus/instantnoodlepPkg/Include/DXE.inc`）：全部
vendor USB DXE（`UsbPwrCtrlDxe`、`UsbfnDwc3Dxe`、`UsbInitDxe`、`UsbConfigDxe`、
`UsbDeviceDxe`、`UsbMsdDxe`、`XhciPciEmulationDxe`、`XhciDxe`）**都是注释掉的**；打开的只有
host 侧 `UsbBusDxe`/`UsbKbDxe`/`UsbMassStorageDxe`（没有 XhciDxe，等于空转）。二进制本体都在
`Binaries/instantnoodlep/QcomPkg/Drivers/`，所以“挑最小 USB DXE”在技术上只是取消注释。

但 vendor 的 `UsbfnDwc3Dxe` 不是自包含的：它和 `UsbConfigDxe`/`UsbDeviceDxe`/`UsbInitDxe`
依赖 `ClockDxe`、`NpaDxe`、`CmdDbDxe`、`RpmhDxe`、`PmicDxe`、`SmemDxe`、`DALSYSDxe`、
`TLMMDxe` 等一整套目前也未启用的 DXE（以及它们的 APRIORI 顺序）。这是一个零 vendor 驱动的
FD 上第一次引入能力依赖，任何一处失败都表现为 900E 重启，且面板上不一定有原因行。

两个方案：

| | a) 引入最小 USB DXE（vendor 二进制） | b) 不加 DXE，交接在 DarwinBoot/内核侧完成 |
| --- | --- | --- |
| 做什么 | 取消注释 `UsbPwrCtrlDxe` + `UsbfnDwc3Dxe` + `UsbInitDxe` + `UsbConfigDxe` + `UsbDeviceDxe` 及其依赖闭包 | FD 不动；依赖 ABL fastboot gadget 留下的 DWC3 DEVICE 角色 + HS PHY + 时钟/GDSC，内核模块先校验再接管 |
| 供电/时钟/PHY | vendor DXE 完整做（PWR/Clock/Npa + QUSB2 初始化） | ABL 已做，`fastboot boot` 之后是否保留未知；模块拒绝时在 panic 屏幕给出 `phase=REFUSED error=… qcom_result=…` |
| 900E 风险 | 首次启用整条 DXE 闭包，风险集中在 FV/堆/DXE 依赖 | 零固件改动 = 零新增 900E 风险 |
| 镜像/内存 | FV 变大（当前内层 FV ~2.75 MB，4 MiB FD），DXE 堆 `0x9E800000..0x9F000000` 不变 | 不变 |
| 与模块的关系 | vendor gadget 在 ExitBootServices 前一直跑，模块接管前必须先证明 DMA 停止（`DSTS.DEVCTRLHLT`）；vendor 的 `UsbConfigDxe` 会按自己的 config 选 composition | 无第二个 owner，正是模块 `QcomUsbInspectInherited()` 设计的前提 |
| 失败可见性 | DXE 内部失败 → 900E | 模块拒绝 → 一行 status + `kprintf` |

**本轮选择 (b)**：不改固件。理由：900E 是当前最贵的失败模式（每次上机只能得到“重启”），
而 (b) 的一次 flash 就能回答“ABL 的 USB 是否活到 XNU”，答案写在 panic 屏幕或串口上：

- 若枚举出 `1209:316d` / `QcomXnuUsbDebug` → 前提成立，直接可采日志。
- 若屏幕出现 `QCOM USB WORKER unavailable phase=REFUSED error=6 qcom_result=…`
  （`INHERITED_STATE_REFUSED`）→ ABL 已拆掉 USB；下一轮才启用方案 a，或在内核补
  SM8250 冷启动（GCC GDSC 上电 + 五个 CBCR 使能 + BCR 释放 + QSCRATCH/QUSB2 PHY PLL 编程，
  寄存器见第 2 节；PHY 部分最难，QUSB2 的 PLL/TUNE 序列要按 `qcom,param-override-seq` 与
  `phy-qcom-qusb2` 实现，属于第二轮工作）。
- 其余 `qcom_result`：3 = 时钟停、9/… = 角色不是 DEVICE、`qcom_usb_debug_error` 枚举可查。

`qcom-usb-ctl=1`（双向控制/重启/截图）**本轮不加**到 `kernel_args`：先只验证日志通道，
一条命令只回答一个问题。

## 7. 产物 boot-usbdbg.img

组成（全部沿用已通过实机的配置，只多了一个模块与一个启动参数）：

| 项 | 值 |
| --- | --- |
| 内核 | `xnu-8796.121.2` + 8796 系列 + 两份 USB 补丁 + `libQcomXnuUsbDebug.a`（prelink 30 组件、slide `-0xdcc000`） |
| `kernel_args` | 原样保留，新增 `qcom-usb-debug=1`，`build-tag=usbdbg1` |
| 内存表 | 参考 10-27 sheng `MemoryMapLib` 46 条（33 DDR + 13 MMIO） |
| DarwinBoot 窗口 | 4 GiB（`owned_memory_size = 0x100000000`） |
| Data | `PackedRAMDisk`（`packed_data_ramdisk = true`，`data.dbr` 1,032,320 B） |
| trust cache | fileset（66,248 B） |
| panic 屏幕 | 保留（`panic_screen = true`，DT panic region `0x9F400000:0x800000`） |
| 固件 | 未改动（沿用 `b5ed8475…` FD） |

## 8. 主机侧

串口名 `QcomXnuUsbDebug`（VID:PID `1209:316d`）。启用参数：

```sh
# 单向日志
qcom-usb-debug=1
# 再加双向控制（status / reboot / screenshot）
qcom-usb-debug=1 qcom-usb-ctl=1
```

采集（macOS 主机；采集器独占串口，控制客户端走本地 Unix socket）：

```sh
python3 -B drivers/QcomXnuUsbDebug/scripts/collect-xnu-usb.py \
  --serial QcomXnuUsbDebug --output <新目录> --wait 120 --seconds 0 --no-marker --control-socket
python3 -B drivers/QcomXnuUsbDebug/scripts/xnu_usb_control.py --socket <新目录>/usb-control.sock status
```

## 9. 主机采集器自检

模块自带的主机检查跑在 vendored 副本上（`/opt/UniXNU/drivers/QcomXnuUsbDebug`）：

```
python3 -B <gen>/check_nosan.py --output /opt/in2020/tmp/qud-model-check-nosan --target-clang /usr/bin/clang
Passed 38 checks: /opt/in2020/tmp/qud-model-check-nosan/check-report.json
```

覆盖到与本任务直接相关的路径：

| 检查 | 结果 |
| --- | --- |
| `generic-dwc3` | CDC ACM 单功能、描述符、端点大小、serial 字符串 |
| `sm8250-inspect` / `sm8250-domain` / `sm8250-buffer` | 用本板 `Sm8250.h` 驱动假寄存器总线：五个 CBCR、GDSC 旧式 PWR_ON、SID 0、IOVA、私有 SMMUv2 页表 |
| `sm8250-control` | 控制帧 CRC、分片、多帧预算（`--control-socket` 的协议层） |
| `sm8250-screenshot` / `fixed-framebuffer` | 快照、回压、peek/commit、固定 BGRA 适配器 |
| `native-screenshot-control` | 真实 C 控制处理器的回压、过期序号、截图失败、reboot 闸门 |
| `screenshot-host-cli` | 真实 C 应答 → 分片 Unix socket → `screenshot.py` → CRC 校验 PNG（含负例） |
| `sm8550-inspect` / `sm8550-qualify` / `relocated-*` | SM8550 与人工重定位配置回归 |
| `missing-profile` / `overlap` | 缺 profile、窗口重叠在编译期被拒绝 |

与上游相比的两处适配（都记在第 4 节）：`tests/check.py` 的矩阵新增 `sm8250`；
`tests/test_inspect.c` 按 profile 选择电源位（kona 用 `GDSCR.PWR_ON`，不是
`CFG_GDSCR` bit16）。这两处是上游 SM8250 profile 从未进过矩阵的后果。

注意：这台 Linux 宿主没有 clang 的 compiler-rt，ASan/UBSan 不可用，自检是去掉
`-fsanitize=address,undefined`、并用 `-std=gnu11`（glibc 的 `posix_memalign` 声明）跑的；
上游的 sanitizer 覆盖本身没有执行。采集器 `collect-xnu-usb.py` 只能在 macOS 上跑
（它用 `ioreg` 找设备），本轮没有在真实主机上启动它，`list/collect` 的枚举部分因此未验证；
协议、控制 socket、PNG 三段由上面的 `native-screenshot-control` 与 `screenshot-host-cli` 覆盖。

## 10. 未验证项

- USB 枚举、CDC 吞吐、日志完整性、panic drain 结束标记 `QCOM PANIC END`：需上机。
- `Sm8250.h` 里五个 CBCR 偏移、QSCRATCH 偏移来自上游 kona 驱动，不是板级读取。
- ABL 的 USB 状态是否活到 XNU：本轮 flash 的目的就是回答它。
- 双向控制、重启、截图：本轮未启用（`qcom-usb-ctl` 未加，且没有显示 provider）。
- 休眠/唤醒后的 USB 恢复：模块本身不支持，不在本轮范围。

## 11. panic 同步 flush（2026-12-10，boot-usbdbg2）

**问题**：上机日志在 panic 之后为 0 字节（采集循环仍在重连）。

**核实结论**：模块确实挂在 XNU 的 panic 流程上，但两处 hook 都可能静默失效：

| hook | 位置 | 行为 | 问题 |
| --- | --- | --- | --- |
| `qcom_usb_debug_panic_prepare()` | `osfmk/kern/debug.c:1077`（`panic_trap_to_debugger` 入口） | 只做诊断延迟 | 不发送任何字节 |
| `qcom_usb_debug_panic_drain()` | `osfmk/kern/debug.c:1163`（`panic_spin_forever`） | 排空 FIFO + `QCOM PANIC END` | `acquire()` 要求 `cpu_number()==master_cpu` 且 `usb_busy` 为空；panic 发生在别的 CPU、或打断了持守卫的线程时直接 return，一个字节都不发；且从 FIFO 头开始发，2 s 预算可能到不了崩溃前的尾部 |

两者之间也没有任何 flush：panic 文本和寄存器 dump 只进 4 MiB 环形缓冲，靠 worker
或最终 drain 才可能出去。

**修法**：

- 模块新增 `qcom_usb_debug_panic_flush(int forced)`（`drivers/QcomXnuUsbDebug/kernel/QcomXnuUsbDebug.c:1556`）：
  `forced=1`（停核之后）**强制接管**控制器（不要求 master CPU、不等被停核 owner 释放守卫，
  不清不属于自己的守卫）；`forced=0`（panic 入口，其他 CPU 可能还在跑）仍走正常守卫，抢不到
  就跳过。发送状态行 + **最后 16 KiB** 环形缓冲（`QCOM USB PANIC TAIL … QCOM USB PANIC
  TAIL END`），250 ms 上限。
- `qcom_usb_debug_panic_drain()`（同文件 1596 行）改为同样强制接管：先发尾部快照，再排空
  FIFO，最后 `QCOM PANIC END`，2 s 上限。尾部快照最多发 3 次（panic 入口 / 打印后 / 最终）。
- **补丁新增两处同步写**（用户要求的“panic 打印路径”）：`DebuggerTrapWithState` 中，panic
  文本与寄存器 dump 之后、`PEHaltRestart(kPEPanicDiagnosticsDone)` 之前
  （`osfmk/kern/debug.c:1413`）调用 `qcom_usb_debug_panic_flush(1)`；`panic_trap_to_debugger`
  入口在 `panic_prepare()` 之后调用 `qcom_usb_debug_panic_flush(0)`（`debug.c:1078`）。
  `panic_spin_forever` 的 `panic_drain()`（`debug.c:1163`）保留。

这样 panic 发生在任意 CPU 都能发；不依赖 worker 线程；panic 文本/寄存器在平台 panic
callout、KDP、watchdog 之前就已同步送出；尾部快照保证最后 16 KiB 一定在主机侧，即使
FIFO 排不完。

**产物**：`boot-usbdbg2.img`，md5 `fb0db18564ef352ae2a8b3cecadb3cac`，139,321,344 B；
kernel.macho md5 `dcd09c82f677386c8b6af38e07fba287`。其余配置不变（同一 FD `b5ed8475…`、
stock fdt `d4d09598…`、同 kernel args、PackedRAMDisk、fileset trustcache、panic 屏幕、
30 组件 / slide `-0xdcc000`）。本轮按 refpre16 的设定关闭 `CONFIG_XNU_NATIVE_AES`
（内核里不再有 NativeAES 类/符号；UFS 仍关闭，这是旁路验证镜像）。`build-tag` 仍是
`usbdbg1`（严格“其余不变”）；用镜像 md5 和 `QCOM USB PANIC FLUSH` / `QCOM USB PANIC
TAIL` 行区分。
