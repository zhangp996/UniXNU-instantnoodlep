# boot-ufs104：延迟解析 ranges + early alive 审计

ufs94 成功、ufs96+ 失败；唯一实质改动是 ranges。ufs104 把 ranges 解析推迟到
dump 线程 begin 之后，早期只打印 `early alive`（含 bootargs 长度/尾部），
并把 ranges 放到 boot-args 末尾，避免长参数截断关键尾部。未刷机。

## 1. ranges 解析审计

- `kona_bbdump_parse_num` 只读 const char*，不写 NUL、不用 strtok；
- ranges 是 192 字节本地缓冲，由 `PE_parse_boot_argn` 填充；
- 之前 early parse 只是读；ufs104 进一步把它推迟到 dump 线程、begin 之后；
- 无未初始化指针解引用。

## 2. 可能的 boot-args 截断

ufs94 的 boot-args 没有 ranges；ufs96+ 多出约 150 字符，可能截断尾部
（`qcom-usb-debug`/`armcpu-*`）。ufs104：

- ranges 参数放到 boot-args **末尾**；
- probe 最早期打印：
  `kona bbdump: early alive custom=… bootargs_len=… tail=…`
  用尾部 64 字符确认关键参数是否还在。

## 3. 其余

- 无 serial=3、delay=60、不碰 vc/console（`usbonly` 只打印）、11 段 ranges、
  256B + CRC、quiet、kona-custom=0、completion=0；
- delay 后立即 begin，然后才 PE_parse ranges/解段。

## 4. ufs94 payload 原文（成功抓 3.3MB 的那次）

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-bbdump=1 kona-bbdump-off=0 kona-bbdump-max=0 kona-bbdump-delay=150 kona-bbdump-usbonly=1 smp=1 cpumask=0xff kona-completion=0 kona-exec-sym=0 build-tag=ufs94 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs104.img`** | **`a371407cfc0cb55a8208ab07d15af5fd`** | `a1d0705c559863e423aeda676bc53cde5e453240f21bdb06c138701cda140dca` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `8846b6beb587f80db964c19a45274040` | `1431f74b8c16906e2645a71bfb5177d9623d1413d766e3750d631d0edb8c1cd5` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `17ddcf4a45d9dae5c442a290b188a572` | `833f85ad0e7b43233822cf574bce5e6df0a19ac275e71cf2a6bf0cdc9eaf04ba` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`d91d2090cfdb6be80b24e7eec4a0c91ccd41c5c6e1a26977e9cada20ba4bef95`；ADT sha256：
`6f35b30694caea5217161649e7c101ea8ad79c527819dc76e6a482dc3e42df0b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-completion=0 kona-bbdump=1 kona-bbdump-off=0 kona-bbdump-max=0 kona-bbdump-delay=60 kona-bbdump-usbonly=1 smp=1 cpumask=0xff kona-exec-sym=0 build-tag=ufs104 kona-bbdump-ranges=0x400:256,0x2900:512,0xba00:256,0xe700:256,0x35000:256,0x3bf00:256,0x3f900:256,0x48300:256,0x63100:256,0x66700:256,0x88e00:256 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据 / 边界

- 早期出现 `early alive`，其 `bootargs_len`/`tail` 显示关键参数是否被截断；
- delay 后 begin 出现；ranges 解析在 begin 之后；
- 若仍无 CDC，tail 是否缺少 qcom-usb-debug 即可判断截断；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
