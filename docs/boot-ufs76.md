# boot-ufs76：停写 +0x108/+0x110，反汇编真实 8796 swap 偏移

ufs73/75 写 `+0x108/+0x110` 与 ufs73 同样崩在 audit 之后，说明是写字段本身
（不是 boolean）。ufs76 停止写内存，只保留计数/打印，并离线从本机 family
反汇编出真实偏移。未刷机。

## 1. 停止写字段

- swap 线程不再访问 `display+0x108/0x110`；
- 只做：`pending=mach_absolute_time()`、画帧、`done=mach_absolute_time()`；
- 打印：
  `kona display: swapinfo n=… words0=0x… pending=0x… (not written; 8796 layout)`；
- 恢复到 ufs71 的稳定状态（无 panic，FB OPEN/userland 正常）。

## 2. 本机真实偏移（反汇编证据）

`IOMobileFramebufferLegacy::completeCurrentSwap` @ `0xfffffff004e4f480`：

```
0xfffffff004e4f4c8  ldr x9,[x8,#0xd10]      ; this+0xD10
0xfffffff004e4f4d0  add x10,x10,#0x7f8
0xfffffff004e4f4d8  str x9,[x10,x11,lsl #3] ; request+0x7f8[idx]
0xfffffff004e4f4dc  ldr x8,[x8,#0xc48]      ; this+0xC48
0xfffffff004e4f4e4  add x9,x9,#0x258
0xfffffff004e4f4ec  str x8,[x9,x10,lsl #3]  ; request+0x258[idx]
0xfffffff004e4f4b0  ldr x9,[x9,#0x13c0]     ; this+0x13C0 (default surface)
```

- 本机 8796 的 swap 时间/计数在 **+0xD10 / +0xC48**；
- `NativeLegacyDisplay::collectCompletionReports` @ `0xfffffff0079d9f90` 是
  stub（`str wzr,[x3]` + 返回 `0xe00002c7`），macOS 的 SwapInfo 块未编进
  iOS；真正的完成路径是 family `completeCurrentSwap`。

## 3. 偏移对照

| 来源 | swap 时间偏移 | 说明 |
| --- | --- | --- |
| LLM-Docs（0x18a0/iPadOS） | `+0x108` | 本机类大小 0x1660，不是这个布局 |
| 本机 8796 family | `+0xD10` / `+0xC48` | `completeCurrentSwap` 实测 |
| 本机 `this+0x13C0` | default surface | 不是时间字段 |

`+0x108` 在本机布局里是别的数据（甚至函数指针）；写时间值导致后续
pc=0（x8 非 canonical）。**不能混用 LLM-Docs 的偏移**。

## 4. 保留

IOFramebuffer=OSNumber 0、IOFB 几何、isMainDisplay、registerService、
user client 拦截、swap、gc、/vram、8 核 SMP、安全闸、HID/端口/caller/
bootstrap 诊断。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs76.img`** | **`81ea2b31f9caa4234c7411852c843b38`** | `9110c48beeac427b450a03f16721eae34bc42a57fde03aaf49bb9a7743e5763a` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `a81d70b0ea66abe20092f24b0e525ee1` | `8c46d7fa2d8a94373470dfa2f4ae3a816747890a74a8f09b28f9dd059c12fe24` | 56123392 |
| `out-ufs52y/…/payload/payload.img` | `559cf89ddb92436a73153b19e7e9981f` | `8421861f70aad71684e9a95e2eabadba5e1619b004a30be44834e6072f49b793` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`7deec8271582b5da6bcf5af011206ae911803b622f568880b4ff84bd38a8dc9a`；ADT sha256：
`fbf833ff821d5649f07956868d9215bc39f53586dfc87bc5e7b360b34bd6d7eb`；显示 archive sha256：`789fdb5f59763943596b4076b1fa0a9f287e146979f20acb48dcec766976c408`；probe 源 sha256：
`76c0a70e726671ea74a2740ab4f7591ad062b08b195a99fba28a824f4eaec8e8`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`e6d3d60c8763aa4ec8bdb2cc8b145422d9ce73942e48dbc0c96acf67f261946a`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 build-tag=ufs76 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据 / 边界

- ufs76 不再 panic（回到 ufs71 稳定），FB OPEN 正常；
- 真实 swap 字段偏移为 **+0xD10/+0xC48**（不是 LLM-Docs 的 +0x108/+0x110）；
- 下一步：用真实偏移 + 编译 `collectCompletionReports` 的 iOS 实现（或改
  family 的 completeCurrentSwap 调用），而不是继续写 +0x108；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
