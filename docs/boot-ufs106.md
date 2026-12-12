# boot-ufs106：IOClass 属性 + serviceMatching 自检 + 注册时间

ufs105 已让 registry class=AppleH1CLCD、FBSDisplayMonitor 消失，但 backboardd 仍不
open。ufs106 补 IOClass/IOProviderClass、内核侧匹配自检与注册 tick。未刷机。

## 1. IOClass

- `display->setProperty("IOClass", OSSymbol("AppleH1CLCD"))`；
- `IOProviderClass` 取 provider 的实际类名；
- 打印 set 后 `getProperty` 的返回值。

## 2. 匹配自检

注册后打印注册 tick：
`kona legacy-display: registered at tick=0x…`

然后对 `AppleH1CLCD`、`AppleM2CLCD`、`IOMobileFramebuffer` 各做：
`IOService::serviceMatching(name)` + `getMatchingServices`，
打印 `kona match: <name> count=<n> first=<path>`。

- count 0 → 时序/注册问题；
- count>0 但 backboardd 仍不开 → 看 IOClass/属性。

## 3. 保留

AppleH1CLCD/AppleM2CLCD 类（kona-clcd 选择）、TEST FRAME、deferred swap、
gc、8 核、安全闸；completion=0；`-v serial=3`。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs106.img`** | **`ad588b32bd2e58293cd02ed14efe8515`** | `a37bc0f2fea4679119be62a788275fc125a550188aefa7a97f416c460de1a872` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `5aaa59808fc6f94fdb270f05850891ff` | `fd8307e1fbaed7b81d685db1b6c0bb2334352d976892f99c39e46177f5296134` | 56135680 |
| `out-ufs52y/…/payload/payload.img` | `7d8cc4d8b19b87a36440da16361bbb94` | `4bc34351972bb15d08b716b9419515d9d1415e9873f2b2681d49a2ba79be851b` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`eec4aab5f24dc42b1935d184544cc81af5d3a3a4ecff404cdab6fc8c7d493e09`；ADT sha256：
`704124d859c7aa9376aed1324cde3f77083944e534c5d76ff714ed28a12fff6f`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=1 kona-clcd=H1 kona-swap-start=20 kona-completion=0 smp=1 cpumask=0xff kona-exec-sym=0 build-tag=ufs106 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- `serviceMatching("AppleH1CLCD")` count ≥1 且 first 是我们的 path；
- 若 count 0，看注册 tick 与 backboardd exec 的先后；
- 若 count≥1 仍无 OPEN，检查 IOClass 属性/backboardd 的 IOServiceMatching；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
