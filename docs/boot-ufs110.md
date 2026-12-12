# boot-ufs110：matchreq 观测 + SpringBoard 符号化

ufs109 属性发布全成功但仍不 open。ufs110 合并 ufs108 的匹配打点，并把
`kona-exec-sym` 设为 1（限幅已修），看 SpringBoard 现在崩在哪。未刷机。

## 1. 匹配打点

内核 `IOService::getMatchingServices`/`copyMatchingService` 入口：
`kona matchreq: pid=… dict=<IOClass> fn=… count=0`（限频 96）；
backboardd pid=55 是否出现 `dict=AppleH1CLCD` 是下一步方向的分水岭。

## 2. 符号化

payload `kona-exec-sym=1`：
- 静态缓冲、entry/nlist ≤64、名字 ≤128；
- SpringBoard exit 时应打印真实符号（是否仍 FBSDisplayMonitor）。

## 3. 保留

ufs109 全部：属性发布（IOMFBNumLayers 等）、AppleH1CLCD、IOFramebuffer=
boolean、IOClass、open 打点、deferred swap、TEST FRAME、gc、8 核、安全闸、
completion=0。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs110.img`** | **`576b2c1e216df8f9f5ef638cfbecbb0d`** | `c303397d10ce201a859f95221ddc39088e30c7afec93cb46c5f6698b4a883771` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `923184881c7b3fb972f2b546f39932c8` | `05625c3f0b0a65f63779494c9fe2120647b9821ec7d3419839e9dc4fb60fed5b` | 56152064 |
| `out-ufs52y/…/payload/payload.img` | `6508a5c278d6e317f197d1ca761af999` | `1411082ac610ffef0121c643043f1e598ad7b3372560bf82ec1842b6f6a73524` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`2016aef57e423d9dd6a683d19499708aaa1cb4f06d5e53fe9c8c07cb409cb603`；ADT sha256：
`22bc473a6e68abb72e031cac43f96de646a79242fa6bbc6393b33458b027db89`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=1 kona-clcd=H1 kona-swap-start=20 kona-completion=0 kona-exec-sym=1 smp=1 cpumask=0xff build-tag=ufs110 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- `kona matchreq: pid=55 dict=AppleH1CLCD` 有/无；
- SpringBoard 符号名；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
