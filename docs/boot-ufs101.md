# boot-ufs101（备份）：usbonly 保留 vc，delay 60

ufs100 的 `usbonly=1` 调 `vc_disable_output()`，风险是串口 0 输出。ufs101 备份
路径改为：`kona-bbdump-usbonly=1` 时**不关 vc**，只打印
`usbonly=1 (vc kept; TEST FRAME skipped)`；custom=0 本来就不画 TEST FRAME。
其余同 ufs100：delay=60、begin/range 早打、11 段 ranges、256B、CRC、quiet、
serial=3。未刷机。

## 1. 顺序

1. `kona bbdump: quiet=1 delay=60`
2. IOSleep(60)
3. **立即** `begin path=… delay=60 ranges=…` + 11 条
   `range start=0x… len=0x…` + `ranges end count=11`
4. `usbonly=1 (vc kept; TEST FRAME skipped)`（不调 vc_disable_output）
5. 打开文件、`size=0x…`
6. 256B hex（off/len/crc），32KB progress
7. `end path=… size=… crc=…`

## 2. 参数

`kona-bbdump=1`、`kona-bbdump-delay=60`、`kona-bbdump-usbonly=1`、
11 段 ranges、`serial=3`、`-v`；显示保持 ufs91 官方对照
（`kona-custom=0`）、completion=0。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs101.img`** | **`573d984baa1eede58ffa4c2098fff8f8`** | `33a315a2cc919429987679111b75b616fc17122ee3910343f042f049c6ecb929` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `2deba3c897c13e0caa414efcd395855f` | `92aeb41f1b7dad413f3297169ba2546e368a9407a2f70fbc3836f0c2c5713e59` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `5d3e017fd0024d561de2a5e8e4e2ecf1` | `80054e306c5dfe90b78a69b20bd00cd59dd1fbeb4d7c34167d95572b47b7b7ba` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`557de5c2885cd0f04650583cd5d1a0bcd3de000c61d89d5adb20af1d9a04cd81`；ADT sha256：
`ba3485a3db285694c4b406fb08b998e242daabb39e52ffa79ecdd554a3621f70`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-completion=0 kona-bbdump=1 kona-bbdump-off=0 kona-bbdump-max=0 kona-bbdump-delay=60 kona-bbdump-usbonly=1 kona-bbdump-ranges=0x400:256,0x2900:512,0xba00:256,0xe700:256,0x35000:256,0x3bf00:256,0x3f900:256,0x48300:256,0x63100:256,0x66700:256,0x88e00:256 smp=1 cpumask=0xff kona-exec-sym=0 build-tag=ufs101 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- ufs100 上机 65 秒内没有 begin 行时换本镜像；
- 本镜像 usbonly 不关 vc，串口应持续有输出；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
