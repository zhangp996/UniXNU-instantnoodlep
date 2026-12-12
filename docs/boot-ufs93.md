# boot-ufs93：backboardd dump 提速 + usbonly

ufs92 dump 已开始但约 685 B/s，1–2 MB 太慢。ufs93 同一 dump 提速：
256 B/行、无 sleep、32 KB 进度、max 分段、usbonly 关 vc。未刷机。

## 1. 提速

- 每行 **256 字节**（512 hex），前缀/换行开销减少；
- 块间**不再 IOSleep**；
- 每 32 KB：
  `kona bbdump: progress off=0x… ms=…`（`absolutetime_to_nanoseconds`）；
- `kona-bbdump-max=<n>` 限制单次字节数，默认 0=全量；
- `kona-bbdump-off=<n>` 续传不变；
- 只读、静态块/行缓冲、路径回退不变。

## 2. kprintf 通道评估

`kprintf` 走内核 console 列表：

- **vc/GOP console**：逐字符写 framebuffer，速度慢；
- **串口 console**：USB CDC-ACM 或 UART。

实测 685 B/s 与 vc 重绘路径吻合。`kona-bbdump-usbonly=1` 在 dump
前调用 `vc_disable_output()`（关 vc/GOP，静态帧不再重绘），只让串口收
hex；若串口是 USB CDC-ACM，这是快路径。不加 usbonly 时 vc 仍会拖慢。

## 3. 保留

- ufs92 的 `kona-bbdump` 默认 0、off 续传、路径回退、只读；
- 显示保持 ufs91 官方对照（`kona-custom=0`）、官方 archive、
  ADT `/vram`、GOP `0x9C000000`、`offline-legacy-*`、8 核、`-v`。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs93.img`** | **`ccda8e8016759f90ed999878da54562d`** | `916bdf8cf40af853ea28de44f6cc29c3627d1ed0edf8b55290258fc4883c150f` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `e5f978702979ccbd11ead37d129a5af8` | `d2411a74394e5ec64780b4e5c78a70e895abc8e7d9530b3744be91eb21efe9ca` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `e17407c4a7611e93fcd8e32ba69efcd5` | `bf4fd8a59ed305ce3a5f7be1f6d271424fc5661644284fd7b724e824b349a73c` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`cf2567ca55ca42898973be8a2d1cb8dfa9fbb66c3a6119a0cf9686256f3ded13`；ADT sha256：
`c66edf1ce83eb6b407043580151ce8a01a9fa2b7e4e9e0d5ba75d7e23b6f9416`；显示 archive sha256：`15378d283daefcb73f8cd8b01e9ccc0df1890b66f20cb355b719c71a0dc59126`；probe 源 sha256：
`9dc87c288ff4c40c0f7eb55b1d27ef7b3e5f916e84ab0222faab91d65c8c4b45`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-bbdump=1 kona-bbdump-off=0 kona-bbdump-max=0 kona-bbdump-usbonly=1 smp=1 cpumask=0xff kona-completion=0 kona-exec-sym=0 build-tag=ufs93 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 串口出现 256 B/行、32 KB progress、end crc；
- usbonly=1 时 vc 关闭，串口应更快；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
