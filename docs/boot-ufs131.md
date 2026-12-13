# boot-ufs131：官方 UI stack trace + 未捕获异常原因（串口优先移植）

按官方 `/guide/debugging` 的 **UI stack trace** 一节，把 UniXNU 参考实现里的
radix-64 UI trace 编码器和 **uncaught-exception reason** 扫描移植到我们的
`bsd/kern/kona_exc_diag.c`，并挂到已有的 `kona exit` 探针上。所有诊断输出走
**串口**（`printf`，`qcom-usb-debug=1 serial=3`），不依赖 fb 页拍照。
本轮只本地构建，**未刷机**，`hardware_tested=false`。

## 0. 参考来源

- `docs/guide/debugging.md`（UI stack trace / 异常原因段）；
- `package/BootUiTraceCore.h`（`bt_address`/`bt_format`/`bt_walk` 编码器）；
- `package/BootUiTraceProbe.c`（focus 参数、按线程采样 PC/LR/FP/栈切片）；
- `package/BootProcessProbe.c`（`boot-ui-focus…focus4` / `boot-ui-chrono` 解析）；
- `package/BootFaultProbe.c`（REASON-SCAN：在退出进程可写 malloc 区域里找
  `*** Terminating app due to uncaught exception … reason: …`）；
- `scripts/decode-boot-ui-trace.py`（行格式与解码）。

## 1. 实现

新增 `patches/xnu/zzz-uitrace.patch`（排在 series 末尾），做三件事：

### 1.1 `bsd/kern/kona_exc_diag.c` 追加 UI trace + reason scan

- **编码器**：与 `BootUiTraceCore.h` 完全相同——每个 39 位用户地址编成 7 位
  radix-64（`0-9A-Za-z-_`），一行格式
  `<role><index>x<count> <pc> <lr> <f0> <f1> <f2> <f3> !<error>`
  （`role` 为 `B/S/T/U`，`index` 1..4）；
- **focus 解析**：`boot-ui-focus`、`boot-ui-focus2/3/4`、`boot-ui-chrono`
  （chrono=1 时 slot1→chronod、slot3→backboardd），启动时打印一行
  `kona uitrace: focus=… focus2=… focus3=… focus4=… chrono=…` 确认生效；
- **采样线程**：`kona_ui_trace_start()` 起一个内核线程，每 **8 秒**
  `proc_iterate(PROC_ALLPROCLIST|PROC_NOWAITTRANS)` 找到 focus 进程，用公开
  in-kernel MIG 入口 `task_threads` 取线程端口，`convert_port_to_thread` 转回
  `thread_t`，`thread_get_state(ARM_THREAD_STATE64)` 取 PC/LR/FP，再用
  `get_task_map_reference` + `vm_map_read_user` 沿 FP 走 18 帧，编码后打印
  `kona uitrace: <row>`；
- **异常原因扫描**：`kona_crashreason_scan(pid, signal, comm)` 是
  `BootFaultProbe.c` REASON-SCAN 的移植——`vm_map_region_recurse_64` 遍历当前
  进程 **可读+可写、user_tag 1..11** 的区域，`copyin` 按 64 KiB 分块（上限
  160 MiB），找长度 ≥24 的连续可打印 run，按
  `Terminating app due to uncaught exception`(4) /
  `uncaught exception`(3) / `reason: `、`Fatal error`(2) /
  `assertion failed`、`SHENGTHROW `(1) 排序，打印
  `kona crashreason: pid=… comm=… sig=… rank=… reason="…"`（reason 截断到
  400 字节并过滤不可打印字符）。

> 说明：`kona_exc_diag.c` 是 BSD 内核源，编译时只有 `BSD_KERNEL_PRIVATE`，
> 没有 `MACH_KERNEL_PRIVATE`，无法直接访问 `task->threads` 等私有结构；因此
> 采样走公开 MIG 入口 + `convert_port_to_thread`，功能与官方
> `BootUiTraceProbe.c` 的按线程采样一致，只是线程枚举路径不同。

### 1.2 `bsd/kern/kern_exit.c` 退出路径挂 reason scan

在 `proc_prepareexit()` 的 `kona_exit_probe(p, rv)` 之后增加：

```c
if (p == current_proc() && WIFSIGNALED(rv) &&
    kona_exit_watched(p->p_comm)) {
        kona_crashreason_scan(proc_getpid(p), (unsigned)WTERMSIG(rv),
            p->p_comm);
}
```

只在“当前进程自己收到致命信号”（SIGABRT/SIGTRAP/SIGSEGV 等；被别的进程
kill 时 `p != current_proc()`）时扫描，所以能读到 SpringBoard 自己的 malloc
堆里的异常文本，且不会在普通 exit 上做重扫描。

### 1.3 `scripts/LegacyDisplayProbe.cpp` 启动采样

在 `native_legacy_display_probe()`（SystemOS/Data 挂载之后运行）里用 weak
引用调用 `kona_ui_trace_start()`，打印 focus 确认行并起 8 s 采样线程；没有
该补丁的内核也能正常链接。

### 1.4 串口优先

所有行都用 `printf`（内核串口控制台）；没有写 fb 诊断页，因此上机只需抓
串口，不用拍照。

## 2. 启动参数（payload 内 kernel args，关键项最前）

```
qcom-usb-debug=1 serial=3 boot-ui-focus=launchd boot-ui-focus2=SpringBoard
boot-ui-focus3=backboardd boot-ui-focus4=Setup boot-ui-chrono=1
-v debug=0x14e native-ufs-root=1 pmgr=2 kona-skip-ignition=1
amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1
cs_debug=1 offline-legacy-register=1 offline-legacy-gop=1
offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4
artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1
kona-clcd=ACLCD kona-custom=0 kona-completion=0 kona-appleclcd=1
kona-exec-sym=0 smp=1 cpumask=0xff build-tag=ufs131
```

- 显示沿用 ufs107/ufs130 基线：`kona-clcd=ACLCD`（AppleCLCD 主类）、
  `kona-custom=0`（不启 swap/logo）；
- 8 核：`smp=1 cpumask=0xff`；
- 安全闸原样：`amfi_get_out_of_my_way=1 kona-allow-unverified=1
  kona-cs-attach-nocheck=1 cs_debug=1`；
- `kona-completion=0`。

## 3. 预期串口日志

```
kona uitrace: focus=launchd focus2=SpringBoard focus3=backboardd focus4=Setup chrono=1
kona uitrace: B01x1 <pc> <lr> <f0> <f1> <f2> <f3> !0
kona uitrace: S02x1 <pc> <lr> <f0> <f1> <f2> <f3> !0
kona uitrace: T03x1 <pc> <lr> <f0> <f1> <f2> <f3> !0
kona uitrace: U04x1 <pc> <lr> <f0> <f1> <f2> <f3> !0
…
kona crashreason: pid=… comm=SpringBoard sig=6 rank=… reason="*** Terminating app due to uncaught exception '…', reason: '…'"
```

把 `kona uitrace:` 后面的行（或整段串口文本）交给官方解码器：

```sh
python3 scripts/decode-boot-ui-trace.py trace.txt
```

（已用样例行验证：`B01x1 … !0` / `S02x1 … !1` 均能解出 `pc`/`lr`/
`frames_1_4`/`error`。）

**上机判据**：出现 `kona crashreason:` 的 SpringBoard 异常原因，以及至少一个
进程的 `kona uitrace:` 行；据此决定显示线下一步。

## 4. 构建与四个 md5

构建走 `/opt/in2020/build.lock`（flock 全程持有）、`JOBS=6`、
`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`、
`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`、`KONA_APPLE_CLCD=1`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs131.img`** | **`3ba63744f1286ea861b72c9b91e68777`** | `32e6e5e87ae5029c4ff411d16916841fc1da8ac3ff4511b54f097df6b803b3e0` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `3df95767e1a4d2d7e8f366ff0a402764` | `c7ba0412a8aeeea98f3c6a8bbfa420857205b5b53542e47e1afcd45680ed2812` | 56188928 |
| `out-ufs52y/…/payload/payload.img` | `8508eb66ffebc99bfbc3222f54b73e3a` | `cadb413eaacfc9a49811ae43e287cd0161cd6a715d96dae160e6ce40bf087cda` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`b48f44f363910eed909d537852f597bc4a78395aaad05e71742c9d3c95ea60c6`；
ADT sha256：`9905b31a2883aad26c68f19c304df0cd2772d7c34339610e41a3dee35d9c659d`；
trust cache fileset sha256：`6f52615eb782110cfd8b08b0be51c2ffa84dbd21d0d869cb3e8baec09f144d3a`。

### 4.1 构建后离线核验（已做）

- `kernel.macho` 内 `kona uitrace:` **5** 处、`kona crashreason:` **2** 处、
  `boot-ui-focus` **2** 处、`boot-ui-chrono` **1** 处、
  `Terminating app due to uncaught exception` **1** 处（reason 排序串）；
- `LegacyDisplayProbe.o` 有 `U _kona_ui_trace_start`（挂载后 weak 调用）；
  `kona_exc_diag.o` 定义 `_kona_ui_trace_start` / `_kona_crashreason_scan`，
  未 strip 内核里两者都在（`_kona_ui_trace_start` @
  `0xfffffff00771adb8`，`_kona_crashreason_scan` @ `0xfffffff00771b014`），
  确认链接成功；
- `payload.json` 的 `kernel_args` 含 `boot-ui-focus=launchd
  boot-ui-focus2=SpringBoard boot-ui-focus3=backboardd boot-ui-focus4=Setup
  boot-ui-chrono=1`，且保留 `kona-clcd=ACLCD kona-custom=0
  kona-completion=0 kona-appleclcd=1 smp=1 cpumask=0xff` 与安全闸；
- 用样例行 `B01x1 … !0` / `S02x1 … !1` 跑官方
  `scripts/decode-boot-ui-trace.py`，正确解出 `pc`/`lr`/`frames_1_4`/`error`。

## 5. 边界与风险

- UI trace 每 8 s 一次 `proc_iterate` + 线程状态读取；采样线程独立，不在
  trap/IRQ 路径，不做任何写操作，失败只打印；
- reason scan 只在当前进程自己收到致命信号时执行，`copyin` 失败按 errno
  跳过；最多扫 160 MiB，reason 截断 400 字节；不会 panic；
- 没有移植官方的 fb 诊断页 / HOT-CPU / 详细 STK 行，只保留串口 PC/LR/FP +
  8 帧的 `kona uitrace:` 行（解码器可识别的那部分）；
- 显示基线仍是 ufs107/ufs130（AppleCLCD 主类、custom=0），本轮不改显示；
- 本轮只本地构建，未刷机，`hardware_tested=false`。
