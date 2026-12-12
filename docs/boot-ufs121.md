# boot-ufs121：probe 直接启动延迟 swap 线程

ufs120 用户态正常但 swap 线程没启动：deferred 依赖的 watchdog 路径没跑。
ufs121 改为 probe 直接 `kernel_thread_start`，线程入口先睡 30 秒再进原
swap/logo 循环。未刷机。

## 1. 改动

- `kona_bring_up` 自定义路径在设置 `kona-swap-start` 后**直接调用**
  `kona_start_swap_thread()`，不再依赖 watchdog tick；
- `kona_swap_thread` 入口 `IOSleep(30000)`，打印
  `kona display: swap thread delayed-start (sleep 30s)`；
- 30 秒后进入原循环：映射 `0x9c000000`、写 family ring、
  `kona_draw_static_frame()` 画黑底 + 居中 2x 白色 Apple logo；
- 保留 AppleH1CLCD、官方属性、`IOFramebuffer=boolean`、gc、8 核、
  安全闸、`completion=0`；
- payload 顺序不变（关键参数最前）。

## 2. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs121.img`** | **`8b74d6e753263b17a2299ea8da5ac0af`** | `e6be1b1fa1a79c7796db87f68293a8709105a42ea0c3dc97562c9dfb6c4fb1d1` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `3fe938852e452ebaf5b8ae2408e033d7` | `73d1d13dc1767f8dc542e0448b7280d1b6d593aa7b824c21e0794399314b4bef` | 56184832 |
| `out-ufs52y/…/payload/payload.img` | `5c03d2c8d48e385d9149e88bffb39639` | `a4422acd9abe4109725fb9c0a310f5db39eab479f3d1094cae3ec613225a1cef` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`bc4d4e61dfaa00a384a416385382213e2a157675476b5db7f1382d453a381545`；ADT sha256：
`6261200fb21c6cee4ef4b42c6522d71b496e24b23f482d477ef7cf653c245288`；payload 内 kernel args：

```
boot-progress=2 qcom-usb-debug=1 serial=3 -v debug=0x14e native-ufs-root=1 pmgr=2 kona-skip-ignition=1 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-clcd=H1 kona-custom=1 kona-swap-start=20 kona-logo=1 kona-completion=0 kona-exec-sym=0 smp=1 cpumask=0xff build-tag=ufs121 -no_slto_panic kextlog=0xfff kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 3. 判据 / 边界

- `kona display: swap thread delayed-start (sleep 30s)` 出现；
- 30 秒后 `kona logo: draw w=960 h=1180 at=60,598` 与 `swap n=1..`；
- 屏幕黑底白色 Apple logo；无 panic、用户态正常；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
