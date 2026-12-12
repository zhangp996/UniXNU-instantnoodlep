# boot-ufs102：early alive + 完全不碰 vc/console

ufs101 上机日志 0 字节、USB CDC 未枚举。ufs102 在 probe 很早阶段先打
`kona bbdump: early alive`；dump 期间完全不调用
`vc_disable_output()`/`gc_enable(FALSE)`，不跳过任何 console 初始化，
只跳过 TEST FRAME；delay=30。未刷机。

## 1. 早期心跳

`native_legacy_display_probe` 在 `done=true` 后立即：
```
kona bbdump: early alive
```
（仅当 `kona-bbdump` 非 0），在任何 dump 逻辑/文件 I/O 之前。

## 2. dump 期间

- 线程里没有 `vc_disable_output()`；
- `kona-bbdump-usbonly=1` 只打印
  `usbonly=1 (vc kept; TEST FRAME skipped)`；
- `kona-custom=0` 的 bring-up 在 gc tail 之前返回，不调
  `gc_enable(FALSE)`；
- 不跳过 console 初始化；屏幕无 TEST FRAME（黑），vc console 与串口保留；
- delay=30，delay 后立即 transport/begin/11 range/ranges end；
- 之后 size、256B hex、CRC、quiet、end；
- 11 段 ranges、serial=3、-v、completion=0。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs102.img`** | **`689d83e8ed8512461c4600552f41b816`** | `88f06a23c109a570047f1cf571d0b782c3963ba562cdcde9a7b2efa59b0b21ba` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `ee750919ec0efa444c4d883afbfd981e` | `a7a07fe8140f106b9fce5cc6d4c7f424ac313e26c8d93d44ecfcf57736e02872` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `85dd5346a816399f7cf883ea4f86e7b1` | `de580302e1d488ea5c08ac576ed861f56007ee8b3d2ada64b23604a1dd419c4b` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`65d30f9e14916f8060d4d3b3fbe8ed71424e12d0b73aa28646ed6fbc53bb1ab4`；ADT sha256：
`977573301590267ecb6c85c2d1e6008818714b17c38205a1eea003f0e7c024f1`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-completion=0 kona-bbdump=1 kona-bbdump-off=0 kona-bbdump-max=0 kona-bbdump-delay=30 kona-bbdump-usbonly=1 kona-bbdump-ranges=0x400:256,0x2900:512,0xba00:256,0xe700:256,0x35000:256,0x3bf00:256,0x3f900:256,0x48300:256,0x63100:256,0x66700:256,0x88e00:256 smp=1 cpumask=0xff kona-exec-sym=0 build-tag=ufs102 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- 刷机后应能更早看到 `kona bbdump: early alive` 与 transport 行；
- 串口全程不被 vc/console 操作静音；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
