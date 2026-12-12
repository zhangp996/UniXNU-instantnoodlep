# boot-ufs103：ufs94 payload 逐字 + 11 段 ranges

更正：serial=3 不是杀串口原因（ufs94/95 都有且成功）。ufs103 以 **ufs94 的
payload 参数逐字复制**为基线，唯一改动是加 `kona-bbdump-ranges`；内核 dump
行为也回到 ufs94 的 vc_disable_output 调用时机。未刷机。

## 1. payload

ufs94 参数逐字（含 `-v serial=3`、`delay=150`、`usbonly=1`、
`kona-custom=0`、`off=0/max=0`、`debug=0x14e`、`kextlog`、
`qcom-usb-debug` 等默认），只在 `usbonly` 后插入：
```
kona-bbdump-ranges=0x400:256,0x2900:512,0xba00:256,0xe700:256,
0x35000:256,0x3bf00:256,0x3f900:256,0x48300:256,0x63100:256,
0x66700:256,0x88e00:256
```
其余一字不差。

## 2. 内核 dump 行为回到 ufs94

- `usbonly=1` 时在 delay 后调用 `vc_disable_output()`（与 ufs94 同时机）；
- 打开文件后打印 `begin path=… size=… delay=… ranges=…`；
- 每段读取前打印 `range start=…`；
- 无 early alive/transport（这两个是 ufs102 新增，本对照镜像去掉）。

## 3. ufs94 vs ufs102 payload diff

| 参数 | ufs94 | ufs102 |
| --- | --- | --- |
| `kona-bbdump-delay` | 150 | 30 |
| `kona-bbdump-ranges` | 无 | 11 段 |
| `build-tag` | ufs94 | ufs102 |
| 其余（`-v serial=3`、`usbonly=1`、`custom=0`、`off/max=0`、debug/kextlog/qcom-usb-debug 等） | 相同 | 相同 |

内核差异：ufs102 去掉了 `vc_disable_output` 并加了 early alive/transport；
ufs103 已恢复 ufs94 行为。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs103.img`** | **`809902b3da7ad78ac414af5e9f24fb02`** | `6b7a6deb02fc7a5f601e71ea31385150156a5ee7cfae4b718b183ff715b25b31` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `29b01a025658fb6e229fba5fae3a9538` | `113a5e1468db226a6d393e76c1e971a521649fbc7429bc0ddd0ac9bc839aad76` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `b4808932ab2b345e0eb61f0955e2b59a` | `8d695b3782b77e4659587f11fbd6215b2718cdab47545c841d46905826781b3a` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`2d1b3c7280cb3eb42fd15fab66448ac7cf5cf018f6653755d5b374f68c0326f7`；ADT sha256：
`ae0835ab2c5ea27e5e7472bf706eb4d0e2af0408c1f44fc98715105a4ee96291`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-bbdump=1 kona-bbdump-off=0 kona-bbdump-max=0 kona-bbdump-delay=150 kona-bbdump-usbonly=1 kona-bbdump-ranges=0x400:256,0x2900:512,0xba00:256,0xe700:256,0x35000:256,0x3bf00:256,0x3f900:256,0x48300:256,0x63100:256,0x66700:256,0x88e00:256 smp=1 cpumask=0xff kona-completion=0 kona-exec-sym=0 build-tag=ufs94 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 与 ufs94 相比唯一变化是 ranges；用于判断 0 字节是否由 ufs100-102 的
  console 改动引入；
- 静默/CRC/256B/ranges 仍保留；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
