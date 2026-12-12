# boot-ufs96：kona-bbdump-ranges 一次补齐 11 段缺口

ufs95 后 backboardd.bin 已 99.74% 可解析，只差 11 段。ufs96 加
`kona-bbdump-ranges=off:len,...` 一次导出多段。未刷机。

## 1. 实现

- 新参数 `kona-bbdump-ranges=<off:len,off:len,...>`：
  - off 十六进制（`0x` 或裸 hex），len 十进制或 `0x`；
  - 每段开始：`kona bbdump: range start=0x… len=0x…`；
  - 每行仍是 256B：`kona bbdump: off=0x… len=… crc=0x… <512 hex>`；
- 无 ranges 时仍走 off/max 单段模式；
- delay/quiet/usbonly、32KB progress、end CRC 不变；
- 显示保持 ufs91 官方对照（`kona-custom=0`）、completion=0。

## 2. ufs96 的 11 段

```
0x400:256,0x2900:512,0xba00:256,0xe700:256,0x35000:256,
0x3bf00:256,0x3f900:256,0x48300:256,0x63100:256,
0x66700:256,0x88e00:256
```

payload：`kona-bbdump=1 kona-bbdump-delay=60 kona-bbdump-usbonly=1`
+ 上述 ranges，`serial=3`、`-v`。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs96.img`** | **`4439bb6061c08d5301769cea6a1308d3`** | `e7b6252a69b0aa83bcb8b5306de488ca48098c4cee85afeffff3be36ab4354c2` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `104af75f829dfb8f6a6792713d637a89` | `85c9cc0c563a8c0c59f07b406d3f4ac92c5a4332bbad24bcac868b77643e9a83` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `6f3dabdffc587e2fdcbf60e2a25c435c` | `a66add2f997b7179e4b4122ff64004214e5394cc99239b4eb8c5aeb904e08688` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`31a93ef869737100ecdc0b784a3993e9228e90c60df941bd32515c12fd6e8a03`；ADT sha256：
`f5d1613b89e876328d699dd2d84ad01711fddc98e1678be41dc8137c5d87e67e`；显示 archive sha256：`8cb2d3de75f16392a3920b528f48e370a8178bc2bf634294b39987ee96001146`；probe 源 sha256：
`b59a8963562c4a92e719d30ae9ba3c7c6e59f97f2d5d08b03d28b4e2b0975592`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`17b2ef105848f8798fbaf3d17446af1bf53ad7615e8379dcc17389dddf1fce3f`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-completion=0 kona-bbdump=1 kona-bbdump-off=0 kona-bbdump-max=0 kona-bbdump-delay=60 kona-bbdump-usbonly=1 kona-bbdump-ranges=0x400:256,0x2900:512,0xba00:256,0xe700:256,0x35000:256,0x3bf00:256,0x3f900:256,0x48300:256,0x63100:256,0x66700:256,0x88e00:256 smp=1 cpumask=0xff kona-exec-sym=0 build-tag=ufs96 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- 一次启动内 11 段全部导出且 CRC 有效；
- 合并后 `llvm-objdump -h` 能完整列出 63 个 load command 与全部 section；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
