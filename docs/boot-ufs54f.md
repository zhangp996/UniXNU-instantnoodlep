# boot-ufs54f：pre-start 发布 IOFB 几何属性，让 backboardd 能 open framebuffer

ufs54d 长窗口显示 provider 已起、start=1、+0x13c8/registry 都在，但 backboardd
从不 open（`kona fbclient` 计数 0），registry 缺 `IOFramebuffer`/`IOFBWidth`/
`IOFBHeight`/`IOFBRowBytes`/`IOFBSize`。原因：原厂 start 路径在本镜像里没有把
这些几何属性发布到 provider（平台子类缺失）。ufs54f 在 pre-start 显式设置它们。
未刷机。

## 1. 原厂属性位置的离线证据

五个字符串在 kernel 镜像中的 VA：

```
IOFramebuffer  0xfffffff007136e97
IOFBWidth      0xfffffff007136ecc
IOFBHeight     0xfffffff007136ed6
IOFBRowBytes   0xfffffff007136ee1
IOFBSize       0xfffffff007136eee
```

对整个 `__TEXT_EXEC` 与 `__PLK_TEXT_EXEC` 做 adrp+add xref 扫描，**没有任何
代码引用**这些字符串。也就是说本镜像链接到的 family/driver 路径不会写这些
属性；官方板子上是平台子类写的。这与 ufs54d audit 的缺失一致。

类型：`IOFramebuffer` 是 IOKit 的 boolean 标记（`kIOFramebufferKey`，
`OSBoolean true`）；`IOFBWidth/Height/RowBytes/Size` 是 32-bit `OSNumber`。

## 2. ufs54f 实现

在 probe 的 `attach`/`start` 之前（pre-start）对 **display 实例**和
**disp0 provider** 都设置：

```
IOFBWidth=1080
IOFBHeight=2376
IOFBRowBytes=4320
IOFBSize=10264320
IOFramebuffer=true (OSBoolean)
```

日志：

```
kona legacy-display: IOFB properties display=0x... provider=0x... w=1080 h=2376 bpr=4320 size=10264320 IOFramebuffer=true
```

之后照常 `attach`/`start`（原厂槽 285/320/332、applyStateRequest 传 surface、
ADT /vram、安全闸都不变）。inline `installBootDimensions` 仍只写 GOP 全局；
显式属性复刻平台子类缺失的发布。

## 3. 判据

- `kona audit: registry IOFBWidth=1080 IOFBHeight=2376 IOFBRowBytes=4320 IOFBSize=10264320`
  且 `IOFramebuffer` 出现（`Yes`）；
- `kona fbclient: open pid=… comm=backboardd` 出现；
- SpringBoard 不再崩在 `FBSDisplayMonitor+0x488`。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs54f.img`** | **`4cc437a3ddab0915ef1f02ceb2c2a6fa`** | `a480e6dd3002c08c8939692a379192a64319cbf2edc43e9936ae1f59d4cfaeed` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `9ccd8d0f97fd8397a5eb46633414e9be` | `9cca147f8bbf905f50ecf353ee250ae75f254f385e1de7251d395ee6ab0304a8` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `938bb334235136165977510fb170817d` | `0fec52702f8f6a03296d3996aab1599b2d7d3314aa4a4e55db5525edd5a1247e` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`14e30405c4d0c69afb16f6e9a90c12f083e2ef8cf7eec4b6eea7230cd34b9ff5`；ADT sha256：
`253ba21344dcd585832378a7c7b03d080f12299e491367cb7e5c19956c8c8665`；显示 archive sha256：`cd246bb641b563b66038b440e5598695d8051adc5e41d630412c304edb653c2d`；probe 源 sha256：
`9e763927cfdb94ba57985421bb3fb7beb2d65d96d59190fd845a1a34f11b3a79`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs54f -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 保留项

- ADT 根 `/vram`；原厂槽 285=`0x4e4ea10`、320=`0x4e48fd4`、
  332=`0x4e4f548`；`applyStateRequest` 传 `+0x13c8` surface；
- pre-start fromPath/表/lookup 只读打印、post-start `+0x13c8`、安全闸；
- 官方参数、init 21/188/274/335、ignition/Data/carrier/trust cache/
  诊断 AMFI；`kona-legacy-register=0`。

## 6. 边界

- 本轮只本地构建，**未刷机**，`hardware_tested=false`；
- 若 backboardd 仍不 open，下一步检查它匹配的 class/属性名（是否要求
  `IOFramebuffer` 类或 `IOMobileFramebuffer` 类），以及 `IOFramebuffer`
  是否需要数值而非 bool；本轮先按 IOKit 约定 bool。
