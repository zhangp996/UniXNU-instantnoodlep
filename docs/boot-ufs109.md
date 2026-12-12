# boot-ufs109：按官方移植显示属性发布

ufs108 的匹配/打点保留；ufs109 按官方 GopFramebuffer 发布
`IOMFBNumLayers` 等整套显示属性，目标是避免 backboardd 走
IOSurfaceAccelerator abort。未刷机。

## 1. 已发布

- `IOMFBNumLayers = {MaxNumLayers:1}`（官方 publishOneLayer，关键）；
- `SupportRelbufInfoCb = 1`；
- `DisplayAttributes`（ProductAttributes/Chromaticity/DefaultWhitePoint/
  ContinuousFrequencySupport/NativeFormatWidth/Height/PreciseAspectRatio/
  SupportsStandby/DefaultColorSpaceIsSRGB/SupportsPQEOTF）；
- `Transport`（Upstream/Downstream=Other）；
- `IOMFBMaxSrcPixels`、`IOMFBScalingLimits`；
- `IOMFBUUID`；
- `NativeDisplayEDID`/`IODisplayEDID`（256B UNX EDID）、
  `DisplayVendorID`/`DisplayProductID`；
- `DisplayWidth=1080`、`DisplayHeight=2376`、`DPTimingModeId=2`。

每项打印 `kona publish: key=… ok=…`。

## 2. 已知简化

- `ColorElements`/`TimingElements` 目前是空 OSArray（官方
  `native_legacy_ioav_color/timing` 在 macOS 块中，未搬）；
- EDID/UUID 用官方风格默认（UNX 0x55d8、product 1、固定 UUID），
  官方 containerID/chip-id 派生在 macOS 块中，未搬；
- 关键 `IOMFBNumLayers` 已发布。

## 3. 保留

ufs107/108 全部：AppleH1CLCD、IOFramebuffer=boolean、IOClass、open 打点、
匹配打点、deferred swap、TEST FRAME、gc、8 核、安全闸、completion=0。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs109.img`** | **`23d07b91684f75ddbb5db21ff2e3a8fb`** | `abd820cbd2d8bc46e49f6b1644c52fa1e7e8575ccf2e5dbb00bbcc6ae2825b84` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `923184881c7b3fb972f2b546f39932c8` | `05625c3f0b0a65f63779494c9fe2120647b9821ec7d3419839e9dc4fb60fed5b` | 56152064 |
| `out-ufs52y/…/payload/payload.img` | `3e50aa31c338be2768cfb2c1672557eb` | `f4c3a2eba433bfe8fa87e9ab31e1ceea04e3d3c6eadc4d0fcba51b3838efee5f` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`2016aef57e423d9dd6a683d19499708aaa1cb4f06d5e53fe9c8c07cb409cb603`；ADT sha256：
`7a5d75648d075d62eddd16c487af7b859592e52f771449c377ef1c06c23df520`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=1 kona-clcd=H1 kona-swap-start=20 kona-completion=0 smp=1 cpumask=0xff kona-exec-sym=0 build-tag=ufs109 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- `kona publish` 全部 ok；
- 出现 `OPEN enter pid=55` / `comm=backboardd`；
- SpringBoard 不再 exit 于同一 pc；
- 若仍不开，下一步补官方 ColorElements/TimingElements 与 containerID/EDID；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
