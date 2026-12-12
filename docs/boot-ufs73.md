# boot-ufs73：模拟 VBL（+0x108/+0x110）+ IOFramebuffer boolean true

官方 LLM-Docs：`IOMobileFramebufferLegacy` 的 `+0x108`/`+0x110` **只由
`note_vbl_ISR()` 写**，`swap_notify_dispatch_*` 从不写。我们没有真实 VBL/ISR，
所以 swap 完成信息永远不更新。ufs73 在 30 Hz swap 线程里每 tick 直接按布局
写这两个字段。未刷机。

## 1. VBL 模拟

- swap 线程每 tick：
  - `now = mach_absolute_time()`；
  - `*(uint64_t *)(display + 0x108) = now`；
  - `*(uint64_t *)(display + 0x110) = now`；
  - 在画静态帧之前执行，保证 userland 下一次查询看到新值；
- 打印（n<=5、每 30 tick）：
  `kona display: vbl n=… t=0x… (+0x108)=0x… (+0x110)=0x…`；
- 没有可调用的 `note_vbl_ISR` 符号/槽（family 方法未导出到晚归档），
  因此按官方布局直接写；如果后续能从 vtable/符号拿到地址，再改为调用。

## 2. IOFramebuffer boolean true（并入 ufs72）

- `IOFramebuffer` 从 OSNumber 0 改为 **OSBoolean true**；
- 保留 `IOFBWidth/Height/RowBytes/Size` 与
  `IOUserClientClass=IOMobileFramebufferUserClient`；
- probe 打印 `IOFramebuffer=<boolean true>`；audit 对 boolean 打印
  `<boolean true/false>`，不再 `<non-number>`；
- 若 pgz/registry 枚举 panic 复发，说明该路径仍要求数字，回退并记录；
  当前 ufs54i backtrace 兜底 + 安全闸仍在。

## 3. 观察

- 现有 client 拦截会打印 `sel=N pid/comm`；若 VBL 解锁 swap/wait，
  应出现 **selector 3/4/5/6** 的调用；
- backboardd 若开始 open，会出现 `comm=backboardd` 的 OPEN。

## 4. 保留

/vram、IOFB、isMainDisplay、registerService、user client 拦截、swap、
gc、8 核 SMP、安全闸、HID/端口/caller/bootstrap 诊断全部保留。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs73.img`** | **`ed1faa77ca6d16987cfb1301dd62afce`** | `5a7d248aac331c10042351bc0b53ff2ad9f20b23e7d97e44e77e3046031df6fd` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `dd6267d83ef0212d55de1cd4d980e865` | `0c8a2498fec75a4e14695adfffb41962bf3e6441a1e510036ea95e91cee31f1b` | 56123392 |
| `out-ufs52y/…/payload/payload.img` | `d97e45042a9c81943ba966fd42ffbe38` | `857145ded74dcf3fdbc8702d182dac25456dadcc4d8ed8449b897f6939b1517f` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`76d82865e7c334872e08ff440390077ca49b372b2ec728f80252dbbb047769a7`；ADT sha256：
`f2f57ca14cb8d9f15d94203ea1a353c7b914da2dbc1cb461f0f922a6bc6333a3`；显示 archive sha256：`e7e852e599574849cddad69d4d0aa7fcbd1521c7a79892b446e55c5f5f865aca`；probe 源 sha256：
`3c78179995f8d23c6ce1d14808778265c4230297d92a2a7ab8ff03b7d5263435`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 build-tag=ufs73 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据 / 边界

- `+0x108/+0x110` 在递增（日志里两值不同/持续增长）；
- 出现 `sel=3/4/5/6` 或其 rv 不再是 unsupported；
- 出现 `comm=backboardd` 的 OPEN；
- 若仍无 selector 3/4/5/6，VBL 字段不是唯一阻塞，回到 bootstrap reply/服务层；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
