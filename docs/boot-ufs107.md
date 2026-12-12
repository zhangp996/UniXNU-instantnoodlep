# boot-ufs107：真实 framebuffer 属性（IOFramebuffer=true 等）

ufs106 已证明 AppleH1CLCD 匹配 count=1、注册早于 backboardd，但仍不 open。
ufs107 把属性补成"真正的 framebuffer"并重新打开 getProperty/open 观测。未刷机。

## 1. 属性

- `IOFramebuffer = OSBoolean true`（不再是 OSNumber 0）；
- `IOFramebufferUnit = OSNumber 0`；
- `IOFramebufferOnline = OSBoolean true`；
- `displayType = OSNumber 0`、`IOFBDisplayMode = OSNumber 0`（先用默认，打印依据）；
- 保留 IOFBWidth/Height/RowBytes/Size、IOClass=AppleH1CLCD、IOProviderClass。

## 2. 观测

- 重新启用 ufs87 的 getProperty 打点：
  `kona fbprop: pid=… comm=… key=…`（限频 64），看 framework/backboardd
  在显示列表筛选阶段读哪些键；
- `IOService::newUserClient` 对任何 pid 记录前 96 次 open 尝试：
  `kona open: pid=… service=… type=… rv=…`（含失败）。

## 3. 保留

AppleH1CLCD/M2 类、匹配自检、registered tick、deferred swap、TEST FRAME、
gc、8 核、安全闸、completion=0、`-v serial=3`。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs107.img`** | **`9ded6f7a72cf336c40325bb07c77b92d`** | `1da89175ffccdf3e95c59615f1db4ee8935cb1f031832fe61682a99cdc49c3d6` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `a480689cb225c8031752994040c8d6ab` | `2f645cc4acabdf6ab9e5888c1b7ff18158a7e901ca32f4e6b253ecbdf9ae5012` | 56135680 |
| `out-ufs52y/…/payload/payload.img` | `09480bfd2e61ac80bc8f2b8c49466332` | `9dd43ebebb6a586d7706da18d11247521e615a489a485c14393ec9cf0c14c66a` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`02fb0850f012a0f4197cdebcacaeb38aeecd9e1b5d9d3b59993821aa7a8d39f1`；ADT sha256：
`2340bc0e9eca8e72b25750885895df6b13939dc7949f54c052b2301d6e220483`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=1 kona-clcd=H1 kona-swap-start=20 kona-completion=0 smp=1 cpumask=0xff kona-exec-sym=0 build-tag=ufs107 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- 出现 `OPEN enter pid=55` 或 `OPEN … comm=backboardd`；
- 若仍无，看 `kona fbprop` 读了哪些键与 `kona open` 是否尝试；
- `IOFramebuffer=true` 若 pc=0，用 panic pc/lr/x8 与限幅符号化给触发路径；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
