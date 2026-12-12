# boot-ufs117：最小参数集（串口 + UFS + ls，不启动显示）

ufs116 串口恢复但 root 挂载 panic，说明 boot-args 有长度上限、尾部 UFS 参数被截。
ufs117 大幅减参数，显示代码完全不启动。未刷机。

## 1. payload 参数（顺序即优先级）

```
qcom-usb-debug=1 serial=3 -v debug=0x14e native-ufs-root=1 pmgr=2
kona-skip-ignition=1 amfi_get_out_of_my_way=1 kona-allow-unverified=1
kona-cs-attach-nocheck=1 cs_debug=1 kona-bbdump=1 kona-bbdump-delay=60
kona-bbdump-usbonly=0 kona-ls=/System/Library/CoreServices
smp=1 cpumask=0xff build-tag=ufs117
```

删掉所有 `offline-legacy-*`、`kona-legacy-start/register`、`kona-custom`、
`kona-completion`、`kona-exec-sym`；显示实例不 start/register。

## 2. 审计

probe 最早期打印：

```
kona bootargs: len=… tail=<最后 96 字符>
kona bootargs: has usbdbg=… has serial=…
kona bootargs: has ufsroot=… pmgr=…
```

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs117.img`** | **`2c7785a7e0b16b06b51685758242e250`** | `7757ab30854e1d6ba19a6ee8a80b859974ac63e0100dd62cd52c9d43ed65265d` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `ed81d37e9b48c2551e2ad14d89ee7ea9` | `49013c64067a6220d8f97fd4b64fd6855fb824d55b260977372bdd1b966491fa` | 56152064 |
| `out-ufs52y/…/payload/payload.img` | `8625b9e86f794c1a1f6d4eb82911de87` | `b287a33c495dbf2f100b060b3f1a2485726f1c3478b523651bef4399f8811313` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`fda589219a1215115836c7a3a81ef8acdce6ed2d934b92684c1fe8e1195f6009`；ADT sha256：
`6738dcf8debeff9f7deed3bfc7a408fd7c550d9398f232e410366a34a5d2943b`；payload 内 kernel args：

```
boot-progress=2 qcom-usb-debug=1 serial=3 -v debug=0x14e native-ufs-root=1 pmgr=2 kona-skip-ignition=1 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-bbdump=1 kona-bbdump-delay=60 kona-bbdump-usbonly=0 kona-ls=/System/Library/CoreServices smp=1 cpumask=0xff build-tag=ufs117 -no_slto_panic kextlog=0xfff kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- 串口正常、无 panic、`kona ls:` 行；
- `has ufsroot=1`/`pmgr=2` 确认尾部未被截；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
