# boot-ufs101：delay 后立即打印 begin/range

ufs96 上次串口数据丢失；ufs101 把 begin 与全部 range 行在 delay 到期后
**立即**打印，之前不做任何 usbonly/vc/open 操作；delay 降到 30 秒。未刷机。

## 1. 顺序

1. `kona bbdump: quiet=1 delay=30`
2. IOSleep(30)
3. **立即**：
   - `kona bbdump: begin path=/usr/libexec/backboardd delay=30 ranges=…`
   - 每段 `kona bbdump: range start=0x… len=0x…`
   - `kona bbdump: ranges end count=11`
4. 然后 `usbonly=1`（vc off）
5. 打开文件、`kona bbdump: size=0x…`
6. 256B hex 行（`off/len/crc`）
7. `kona bbdump: end … crc=…`

## 2. 参数

- `kona-bbdump=1`、`kona-bbdump-delay=30`、`kona-bbdump-usbonly=1`
- 11 段 ranges 与 ufs96 相同；
- `serial=3`、`-v`；显示保持 ufs91 官方对照（`kona-custom=0`）、completion=0。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs101.img`** | **`d5edd4fe8f9a1eeb357af6b26dc114b6`** | `4622984360230da8413954fc1f098fc1425d197948b36520cc8fffb834284c55` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `31ba7d8b8c9ab50c1dd094abd118de6a` | `99ee0313ced98be80e3d738a673050001e71a56af22919eb1a6c38cf33315b93` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `48ff3cdbffff94d85c882b4200f13b68` | `2b97c3bfb22c4930500d03e417a75e582ce97cd15b9c5e0bd8a5af4077b7289f` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`049cccbc91ee0409ec204a10bbd9c7a931f23cd98da838ce63a77e32bcf7fb01`；ADT sha256：
`93f249f6a607d06e925ed56096a841163f2733bd266e1b9649208e66d7430868`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-completion=0 kona-bbdump=1 kona-bbdump-off=0 kona-bbdump-max=0 kona-bbdump-delay=30 kona-bbdump-usbonly=1 kona-bbdump-ranges=0x400:256,0x2900:512,0xba00:256,0xe700:256,0x35000:256,0x3bf00:256,0x3f900:256,0x48300:256,0x63100:256,0x66700:256,0x88e00:256 smp=1 cpumask=0xff kona-exec-sym=0 build-tag=ufs101 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- 刷机后 30 秒左右立即出现 begin + 11 条 range + ranges end；
- 端口存活后再开始 hex；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
