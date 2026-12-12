# boot-ufs102：dump 绝不关 vc/gc，串口全程活着

ufs101 的 usbonly 仍让人担心 vc off 会连串口一起静音。ufs102 明确：`kona-bbdump=1`
时**不调用 `vc_disable_output()`，也不调用 `gc_enable(FALSE)`**（一行都没有），
只跳过 TEST FRAME 绘制；delay=30。未刷机。

## 1. 实现

- dump 线程里没有 `vc_disable_output()` 调用；
  `kona-bbdump-usbonly=1` 只打印 `usbonly=1 (vc kept; TEST FRAME skipped)`；
- `kona-custom=0` 的 `kona_bring_up` 在 custom 分支前返回，不执行
  `vc_disable_output`/`gc_enable(FALSE)`；不画静态 TEST FRAME；
- 屏幕无帧（黑），vc console 与串口保持；
- delay=30，delay 后立即 begin + 11 range + ranges end，之后 size/256B hex/CRC；
- 11 段 ranges、quiet、serial=3、-v、completion=0。

## 2. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs102.img`** | **`c5eed623c11c937542832970429a7650`** | `e2ddaaf3fb6ae02ea15dbe42cad480d0eb2b58d3a42b03434bcc9fbd24c05ed5` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `2deba3c897c13e0caa414efcd395855f` | `92aeb41f1b7dad413f3297169ba2546e368a9407a2f70fbc3836f0c2c5713e59` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `5c213062d0349023ced3b63412494524` | `8a1817a09eefaa0f882f94bf6d56352d7f5605863f6a5dbd300f751a0024d683` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`557de5c2885cd0f04650583cd5d1a0bcd3de000c61d89d5adb20af1d9a04cd81`；ADT sha256：
`142502ea5692d8c89f875bd6c0c17e4005571de4c9ead3320ed68580664a8c17`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-completion=0 kona-bbdump=1 kona-bbdump-off=0 kona-bbdump-max=0 kona-bbdump-delay=30 kona-bbdump-usbonly=1 kona-bbdump-ranges=0x400:256,0x2900:512,0xba00:256,0xe700:256,0x35000:256,0x3bf00:256,0x3f900:256,0x48300:256,0x63100:256,0x66700:256,0x88e00:256 smp=1 cpumask=0xff kona-exec-sym=0 build-tag=ufs102 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 3. 判据 / 边界

- 刷机后约 30 秒出现 begin + 11 range + ranges end，串口全程活着；
- 屏幕黑（不画帧）但不是 vc 关闭导致的静音；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
