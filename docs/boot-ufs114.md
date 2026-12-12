# boot-ufs114：目录列举 + 任意文件导出（找官方 Apple logo 资源）

只加观测/导出，不改显示逻辑。ufs114 在 bbdump 线程（delay 60、usbonly、
quiet）里列出目标目录并用同一 hex/CRC 机制导出任意文件。未刷机。

## 1. 新参数

- `kona-ls=<path>`（可多次）：`vnode_lookup` + `vnode_readdir64`，
  打印 `kona ls: <name> type=… size=…`（≤128 项）；
- `kona-dump-path=<path>` + `kona-dump-off=<n>` + `kona-dump-max=<n>`：
  用现有 `kona_bbdump_emit`，每行 256B + CRC32，输出与 backboardd dump 相同格式。

## 2. payload

传：

```
kona-ls=/System/Library/CoreServices/SpringBoard.app
kona-ls=/System/Library/CoreServices
kona-ls=/System/Library/PrivateFrameworks
```

`kona-bbdump=1`、`kona-bbdump-delay=60`、`kona-bbdump-usbonly=1`、
`kona-bbdump-quiet=1`；显示侧仍是 ufs111 纯官方 + AppleH1CLCD（custom=0）。

## 3. 下一步

从 `kona ls` 结果里找 `BootProgress*`/`AppleLogo*`/`*logo*.png`/
`Progress*.png` 或 BootProgress/BootProgressUI framework 资源，再用
`kona-dump-path` 导出；主机 PNG→RGBA 后做 ufs115 真 logo 帧。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs114.img`** | **`0ef32cb88e14c012fe509cc3a27899ba`** | `306c31ff8b8a3b5736e010abb5740a2d6545e049646aa951193df2a694b1b700` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `0b76ea2b0a31f33bf4134ea5bd604c64` | `a3155a15d71e0508455f08fa19a383858e44e228311013f172b41be82ee16545` | 56152064 |
| `out-ufs52y/…/payload/payload.img` | `91430e5dfbd868ac3678a3589cff4656` | `00d441151bb38b1cece47495fcf53c593d80b43749b6d804d4cd52863009ddef` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`93a7bcb629021f035d4f3b5d7408680a0f6fc4e3bff439e7c33d5b8e860fd78e`；ADT sha256：
`4a4bf4267c04e238dab58b1b088f7a7670087e9ee4778150e876dfd798c22628`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-completion=0 kona-exec-sym=0 kona-bbdump=1 kona-bbdump-delay=60 kona-bbdump-usbonly=1 kona-bbdump-quiet=1 smp=1 cpumask=0xff kona-ls=/System/Library/CoreServices/SpringBoard.app kona-ls=/System/Library/CoreServices kona-ls=/System/Library/PrivateFrameworks build-tag=ufs114 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 串口出现 `kona ls: …`；
- 选定候选后用 `kona-dump-path` 导出，主机解码；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
