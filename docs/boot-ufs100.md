# boot-ufs100：dump begin/size 提前打印

ufs96 实机黑屏是预期（usbonly 关 vc + custom=0），不是崩溃。ufs100 只把
dump 的控制行提前，便于先确认串口通道活着。未刷机。

## 1. 提前的控制行

- delay 之后、打开文件之前：
  `kona bbdump: begin path=… delay=… ranges=…`
- 打开文件后：
  `kona bbdump: size=0x… path=… off=… max=…`
- 每段读取前仍有 `kona bbdump: range start=0x… len=0x…`；
- 最后 `kona bbdump: end path=… size=… crc=…`。

## 2. 参数

与 ufs96 相同：`kona-bbdump=1 kona-bbdump-delay=60
kona-bbdump-usbonly=1` + 11 段 ranges，`serial=3`、`-v`；
显示保持 ufs91 官方对照（`kona-custom=0`）、completion=0。
黑屏是预期（vc 被关）。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs100.img`** | **`9f667cdaa77bcb0d48fc03ef799740b7`** | `be4aeafbd62a67248c7818dd4871a803dfb79c0cca949c1af8d8176472bda039` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `efff60f77220dd45d143aae6ac7dae65` | `6c3bbb3e29a4c3a332893f4fab590e79040770b895ba1d6d8eeaaec7d3a2148e` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `7e32316161c23d10e0f75ffe90f996b3` | `0d967cbe7f285270088f17b075f01a2862340b191578aef5d6cc3545768bd3d7` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`6eb6e7950f1ea78c067fdb860990ad773ef45c99fb0ff60f1a99021bd01af197`；ADT sha256：
`03543ff112054b90f2203c42691f92125a91d7ddae83a9d3c9ccd6503a63736b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-completion=0 kona-bbdump=1 kona-bbdump-off=0 kona-bbdump-max=0 kona-bbdump-delay=60 kona-bbdump-usbonly=1 kona-bbdump-ranges=0x400:256,0x2900:512,0xba00:256,0xe700:256,0x35000:256,0x3bf00:256,0x3f900:256,0x48300:256,0x63100:256,0x66700:256,0x88e00:256 smp=1 cpumask=0xff kona-exec-sym=0 build-tag=ufs100 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- 串口在 delay=60 后立即出现 `kona bbdump: begin …`（通道活着）；
- 随后 size/range/hex/end；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
