# boot-ufs67：backboardd verdict + 官方 boot-ui-focus=backboardd

ufs66 已查清 open 者（IOMFB_FDR_Loader/MobileGestaltHelper/thermalmonitord），
唯独 backboardd 不来。ufs67 重新启用 backboardd 等待/syscall/mach 追踪，并
加入官方 `boot-ui-focus=backboardd`。未刷机。

## 1. backboardd 追踪

复用 `zzz-bbtrace`（exec 设置 `kona_bb_pid`；unix_syscall/mach_trap/mach_msg
钩子），并按请求补充：

- 最近 8 条 syscall：`kona bb: sc[i] name(code) a0/a1/a2 pc`；
- 当前 mach trap：`mach_call=%d %s`（名字来自 mach_syscall_name_table）；
- mach_msg：`kind/valid/bits/rcv/timeout/obj/kotype`；
- 线程：`th_state/th_wait/lastpc/lr/mach_pc`；
- 进程：`p_stat/threads`；
- **一条 verdict**：
  - `IOSERVICE_OPEN_ATTEMPTED`：出现 `io_connect_trap`（syscall 或 mach trap）；
  - `MACH_WAIT_OR_MSG`：有有效 mach_msg 等待；
  - `OTHER_NO_OPEN`：其它；
  - 若 `kona_bb_pid` 一直为 0：`no backboardd exec seen (launchd job not
    started or exec path differs; check disable-jobs)`。

## 2. boot-ui-focus

payload 增加 `boot-ui-focus=backboardd`（官方 boot-args 诊断参数）；probe
打印 `kona display: boot-ui-focus=backboardd` 确认参数到达内核。若该内核
没有 process-capture 解析器，它只是 unknown，不影响启动。

## 3. 保留

ufs66 的 `OPEN pid/comm/type/rv/client` 与 `sel=N pid/comm` 日志、
selector 拦截、FB OPEN<n>、swap、gc_enable(FALSE)、/vram、原厂槽
285/320/332、applyStateRequest surface、IOFramebuffer=0、IOFB 几何、
isMainDisplay、registerService、8 核 SMP、安全闸。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs67.img`** | **`fec9f13c78bb36a553f8f526d1713370`** | `46b8ce81181a99958aa98062692515b116ca191c7c0f9ed0b1ada6b162fdfe46` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `cce4ae797d81c9935c03482023148cfc` | `eb0d84dddd7fb6a1f802c4bc2f5b59e1d51104dd46e021d23cd962bfa9a03385` | 56090624 |
| `out-ufs52y/…/payload/payload.img` | `fbfffd1c28ef682905772b778489b554` | `e0cccbd98b97e46f44c97b6e941b995126538350c4b41e144ba382cc3cf39627` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`09274dfdf67fa4fdb7268d5aa28f8e7f922f1e9f967d972a5b2e0f363201581a`；ADT sha256：
`fbddf75ece2497e16718ae88ccd9d3c285f943649cab61969a54e490987e9c8a`；显示 archive sha256：`3d8254ea164ec6f506acb545a1300e7d0262d28aa3c65b1e20300ab80e4ae6fb`；probe 源 sha256：
`748551bb61c5de88b216ba5230ab7caccb804df19bf94db90269ce5fdc7ede47`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd build-tag=ufs67 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 一条日志判断 backboardd：`verdict=IOSERVICE_OPEN_ATTEMPTED`（尝试过
  open）、`verdict=MACH_WAIT_OR_MSG`（卡在 mach 等待）、`no backboardd
  exec seen`（没走到显示初始化）；
- `OPEN pid=<非 0> comm=backboardd` 出现即证明它确实 open 了；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
