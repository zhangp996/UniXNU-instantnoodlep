# boot-ufs74：回退 IOFramebuffer=OSNumber 0，保留 VBL

ufs73 实机：VBL 模拟成功（+0x108/+0x110 持续递增），但
`IOFramebuffer=OSBoolean true` 又触发 pc=0（x8 非 canonical，audit 之后），
说明 boolean 会让 IOKit 走进真正的 framebuffer 路径并撞 null 调用。
ufs74 回退数字 0，保留 VBL。未刷机。

## 1. 回退

- `IOFramebuffer` 回到 **OSNumber 0**（ufs71 稳定值）；
- `IOFBWidth/Height/RowBytes/Size`、
  `IOUserClientClass=IOMobileFramebufferUserClient` 不变；
- probe 打印 `IOFramebuffer=<number 0>`；
- boolean 路径在 null 调用修好之前禁用；ufs54i backtrace 兜底/安全闸仍在，
  但只保证 panic 报告安全，不修调用本身。

## 2. VBL 保留

- 30 Hz swap 线程每 tick 写 `+0x108`/`+0x110` =
  `mach_absolute_time()`；
- 打印 `kona display: vbl n=… t=… (+0x108)=… (+0x110)=…`；
- 观察 sel=3/4/5/6、backboardd open、FB OPEN。

## 3. 保留

/vram、IOFB 几何、isMainDisplay、registerService、user client 拦截、
swap、gc、8 核 SMP、安全闸、HID/端口/caller/bootstrap 诊断。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs74.img`** | **`ad673db81b4cb867ca7ccda344c2b982`** | `2ff75a44f4c86304fac2825c656797f40bfe1402f771eb8e1fa5f2e9892b083c` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `a72995f27bf6881dd3badd7426188d89` | `ae972160406ac401d24eb5b3af8bcf903f8d49c15f7b54fc3cb7648ffcb987bd` | 56123392 |
| `out-ufs52y/…/payload/payload.img` | `abee68411758791ba664a68dbcfe6f3a` | `89cf3c124163fa5888afbc90f53e09c7879d79512809160eb4c559fa9e9feb6d` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`332bc48e987ffa26cf9917bfa1a07ca910625736cb56069130197fd11707f358`；ADT sha256：
`d2e3568bab7ea3dd018a7ce3ef63097e229feeaa0b69c5940c55c84df49b456a`；显示 archive sha256：`db8231568424636aab2c92a049043867daade5f77f83d004f5bb5ebf91cb5284`；probe 源 sha256：
`84e94658b98c90f0a9d60793f78ef569ba9a3fecea30c84c45f04974fc53e611`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 build-tag=ufs74 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 不再 panic，VBL 递增；
- 若 sel=3/4/5/6 出现或 backboardd open，说明 VBL 是缺失环节；
- 若仍无，boolean/registry 路径是下一个要补的（先修 null 调用）；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
