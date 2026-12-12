# boot-ufs116：boot-args 重排 + 长度/尾部审计

ufs115 仍无串口，且已排除 vc 静音。ufs116 把关键参数前置，并在 probe 最早期
打印 boot-args 长度/尾部与 has usbdbg/serial，判断是否长度截断。未刷机。

## 1. 重排

顺序改为：`qcom-usb-debug=1 serial=3 -v debug=0x14e` 最前，随后
kona/offline 参数，`kona-ls=` 三条放在末尾。

## 2. 审计

probe 最早期打印：

```
kona bootargs: len=… tail=<最后 96 字符>
kona bootargs: has usbdbg=… has serial=…
```

`has usbdbg`/`serial` 用 `PE_parse_boot_argn` 判断。

## 3. 长度压缩

builder 的 `--kernel-arg` **不接受分号**（unsupported kernel argument），
所以单参数 `kona-ls=a;b;c` 不可用；改用三条独立 `kona-ls=` 放末尾。
若 `len` 接近上限，后续可再删减（例如只列 CoreServices）。

## 4. 其余

usbonly=0、不调用 vc/gc、delay 60、quiet、256B/行+CRC32；
显示 ufs111 纯官方 + AppleH1CLCD、custom=0、completion=0。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs116.img`** | **`d394d17db3ef8a795cb4747352736d5c`** | `3c65332fd35e2ed5c97eb12d35971896cdd780075745791c1019a1f3530e1057` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `6e10c7c6641ba99f60e843a544fa2f89` | `f731a368e17c13218f1960870fea14080cd0123a71bbf537c667b2c8bb0df51d` | 56152064 |
| `out-ufs52y/…/payload/payload.img` | `d5e4182a91306de6caceaa5121bf8214` | `d41c1abd7376431882f4ed53ea502b09bc459f19140903448f21e4ae7be1bd1e` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`56c7b30d7c5624f039d312440d9eb599fb8077b5f2fcdecf733100c402401b44`；ADT sha256：
`8e5c0552b41f60557e4d2e023c51576ed61940c7fc83cc50d711b82faa5135bb`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 qcom-usb-debug=1 serial=3 -v debug=0x14e kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-completion=0 kona-exec-sym=0 kona-bbdump=1 kona-bbdump-delay=60 kona-bbdump-usbonly=0 kona-bbdump-quiet=1 smp=1 cpumask=0xff kona-ls=/System/Library/CoreServices kona-ls=/System/Library/CoreServices/SpringBoard.app kona-ls=/System/Library/PrivateFrameworks build-tag=ufs116 -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据 / 边界

- Windows 出现 `1209:316D`/COM 口；
- `kona bootargs: has usbdbg=1`；
- 随后 `kona ls:` 行；若 len 接近上限，报告会给出具体值；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
