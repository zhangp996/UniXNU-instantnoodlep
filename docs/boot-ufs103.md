# boot-ufs103：去掉 serial=3，回到默认可抓取 console

照片证明内核在跑、fb console 正常，只有 USB CDC 没输出；最可能是
`serial=3` 把 console 指到不存在的 UART。ufs103 去掉 `serial=3`，
回到之前能抓到 3.3MB 的默认配置。未刷机。

## 1. 变更

- payload **去掉 `serial=3`**（保留 `-v`）；
- dump 期间完全不碰 vc/console（无 `vc_disable_output`/`gc_enable`）；
- `kona-bbdump=1`、delay=60、11 段 ranges、256B + CRC、quiet；
- probe 早期打印 `kona bbdump: early alive`（delay 之前）；
- `kona-custom=0`：不画 TEST FRAME，fb console 保持。

## 2. payload 参数对比

| 镜像 | serial | tty | debug | 备注 |
| --- | --- | --- | --- | --- |
| ufs91 | 无 | 无 | 无 | 官方对照 |
| ufs94 | `serial=3` | 无 | 无 | 加 serial 后首次 dump |
| ufs103 | 无 | 无 | 无 | 回到默认 console |

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs103.img`** | **`34e6858659b9efbf724da9d8e97533f5`** | `f1ddf18fbaad9a26d5fc65f75262ee2848f0f1c655daeb4a5d37575957e08e82` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `ee750919ec0efa444c4d883afbfd981e` | `a7a07fe8140f106b9fce5cc6d4c7f424ac313e26c8d93d44ecfcf57736e02872` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `5f5ac59e4e33c148b5d4419630318df7` | `d03f57cc506bc26abf9d0babc696c36afe0f5861e6f80b4f81123a1448b98d0b` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`65d30f9e14916f8060d4d3b3fbe8ed71424e12d0b73aa28646ed6fbc53bb1ab4`；ADT sha256：
`06fc0e627287b79957020fb77fa68749f402ada1d8323ac08debf52cde5ee5b8`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-completion=0 kona-bbdump=1 kona-bbdump-off=0 kona-bbdump-max=0 kona-bbdump-delay=60 kona-bbdump-usbonly=1 kona-bbdump-ranges=0x400:256,0x2900:512,0xba00:256,0xe700:256,0x35000:256,0x3bf00:256,0x3f900:256,0x48300:256,0x63100:256,0x66700:256,0x88e00:256 smp=1 cpumask=0xff kona-exec-sym=0 build-tag=ufs103 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- 刷机后 Windows 出现 1209:316D CDC 口，日志出现 early alive/begin；
- 若仍无 CDC，按上表对比 ufs91/ufs94 的 serial/tty/debug；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
