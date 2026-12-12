# boot-ufs122：framebuffer 下 attach IODisplay

A 线：官方 GopFramebuffer 的 `attachDisplayObject()` 在 start 后加载
IOGraphicsFamily、分配 IODisplay、设 EDID/Vendor/Product/name 并 attach 到
framebuffer。ufs122 在 probe 里按官方实现这个步骤。未刷机。

## 1. 实现

- probe 在发布后起 kernel thread，`IOSleep(3000)`；
- `OSKextLoadKextWithIdentifier("com.apple.iokit.IOGraphicsFamily")`；
- 若成功（或 start/stop error）：`OSMetaClass::allocClassWithName("IODisplay")`
  → `init()` → 设 `IODisplayEDID`/`DisplayVendorID`/`DisplayProductID`、
  `setName("NativeDisplay")` → `attach(framebuffer)` → `registerService()`；
- 打印：
  `kona display: iodisplay load=… alloc=… init=… attach=… path=…`。

## 2. prelink root 说明

按要求把 `com.apple.iokit.IOGraphicsFamily` 加进 `board.toml` 的 prelink
roots 后，prelink 步骤报：

```
Missing declared dependency com.apple.iokit.IOGraphicsFamily
```

说明该 kext 不在当前 kernelcache/prelink 闭包里，root 无法保留；已回退。
官方代码本身也是**运行时** `OSKextLoadKextWithIdentifier` 加载，因此 ufs122
走这条官方路径。若 SystemOS 里有 IOGraphicsFamily.kext，日志会显示
load/alloc/init/attach；否则会看到 load=-1/alloc=0，据此判断 kext 是否缺失。

## 3. 显示基线

AppleH1CLCD、官方属性（IOMFBNumLayers/EDID 等）、`IOFramebuffer=boolean`、
8 核、安全闸；`kona-custom=0`（不启 swap、不画 logo）；completion=0；
payload 关键参数最前。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs122.img`** | **`e614de25459ca17f24100d16c86555d4`** | `07964611a8c87860cd88c25cd43b2fa5e2f2eab2cba523256924095be02a52fb` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `6e43bbf11acdc598af3487aa2dbfefbe` | `778302923e4a099697a65de1e9a5450f7ffe5911f514f072fb3778c7ab13ed76` | 56184832 |
| `out-ufs52y/…/payload/payload.img` | `841f5da06d4897eae2d0c12564014117` | `c1255c6ccf36cc5e8ab7fb53fcee550de3d4929a3026a2bff85512adc5a7909a` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`3018482d6b5f81c834d44bd81d9a6639359cf474caaabb4ce50a1a549de1715d`；ADT sha256：
`e25a8e27f6a2f5dddd2e6fb4b8a24fa7b2ced9b6a5b4b1f88341baf7354cf99c`；payload 内 kernel args：

```
boot-progress=2 qcom-usb-debug=1 serial=3 -v debug=0x14e native-ufs-root=1 pmgr=2 kona-skip-ignition=1 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-clcd=H1 kona-custom=0 kona-completion=0 kona-exec-sym=0 smp=1 cpumask=0xff build-tag=ufs122 -no_slto_panic kextlog=0xfff kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- `kona display: iodisplay attach=1`、registry 出现 IODisplay 子节点；
- 若 load/alloc 失败，日志会给出具体值（kext 缺失/未加载）；
- 随后 backboardd 是否 open AppleH1CLCD、SpringBoard 是否不再崩；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
