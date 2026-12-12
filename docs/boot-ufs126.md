# boot-ufs126：运行时 dump IOHIDDevice vptr/槽（16.5 ABI 第 1 步）

按办法 1：`kona-hidabi=1` 在 probe 里按名分配 IOHIDDevice（abstract 则回退
IOHIDEventDriver/AppleUserHIDEventService/IOHIDEventDummyService），读对象
vptr 并 dump 前 64 个 vtable 槽，同时打印 metaclass 链。未刷机。

## 1. 输出

```
kona hidabi: class=… meta=… alloc=… chain=IOHIDDevice->…->IOService->…
kona hidabi: class=… vptr=0x…
kona hidabi: slots[0..3]=… … … …
…（64 槽）
```

vtable 地址/槽内容来自运行中的预链接 IOHIDFamily，不是硬编码 iOS 17 的
207 槽/0xfffffff005d045c0。上机拿到 vptr/槽后，下一步生成
`OriginalHidDeviceABI.h` 并编译 `NativeHidInput.cpp`。

## 2. IOHIDFamily 头

已 clone Apple OSS `IOHIDFamily` 到 `/opt/in2020/refs/IOHIDFamily`，包含
`IOHIDDevice.h`、`IOHIDEventService.h`、`AppleUserHIDEventService.h` 等；
默认分支是新版，需按 iOS 16.5（xnu-8796）选对应 tag 后再用于
`-fsyntax-only`/编译。

## 3. 显示

ufs107 基线、`kona-custom=0`（不启 swap/logo）、8 核、安全闸、
completion=0；关键参数最前。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs126.img`** | **`787e3ce7c8703badf4dd2c9c0a4e98b1`** | `934c31b0e89c92c4751ca7af07af5811b97dba93d8f261a5498da1288a027ae2` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `f098d1992f9905ee2085777c10f63b22` | `80c146a47830bc873bdacf9b2da1470ce8e6280ace75a9b9e9cf5aa851aae25f` | 56184832 |
| `out-ufs52y/…/payload/payload.img` | `99332b578d31d8f0d64fb6e750cd4208` | `03cc62a1edc38a77896f4cabf6bd32950f13d8638c3790f64c3e4fdf22a2c19b` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`26da36ecfeb174a401814970860f742fc0748e68c3dce3c2dceaa6047a05c1d6`；ADT sha256：
`c9a77634581c79bc3afeb2c02fdc163751c4d7a2fa7d2d50ac411000fd7e7c5a`；payload 内 kernel args：

```
boot-progress=2 qcom-usb-debug=1 serial=3 -v debug=0x14e native-ufs-root=1 pmgr=2 kona-skip-ignition=1 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-clcd=H1 kona-custom=0 kona-completion=0 kona-touch=1 touch=3 kona-hidabi=1 kona-exec-sym=0 smp=1 cpumask=0xff build-tag=ufs126 -no_slto_panic kextlog=0xfff kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 上机串口出现 `kona hidabi: class=… vptr=0x…` 与 64 槽；
- 无 panic、用户态正常；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
