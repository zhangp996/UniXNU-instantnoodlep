# boot-ufs111：纯官方 GopFramebuffer 源（板级适配 + AppleH1CLCD）

按主人选择 A：从官方 clone 取 `NativeLegacyDisplay.cpp` 及依赖，替换我们的
自定义显示实现；只保留板级适配与 AppleH1CLCD 类名。未刷机。

## 1. 实现

- 官方 clone 源已复制进 GopFramebuffer 源；
- builder `KONA_PURE=1`：移除我们源侧的 completion 覆盖（回官方 iOS stub）与
  getProperty 覆盖；保留 AppleH1CLCD/AppleM2CLCD 子类 + allocate（唯一自定义）；
- 板级适配补丁（applyStateRequest 第四参、默认 surface、GOP/几何）保留；
- probe 仍编译，因为官方源引用它的 board backend 钩子
  （native_legacy_backend_guard/native_adreno_*/client enter/observed）；
- payload `kona-custom=0`：probe 的 swap/TEST FRAME/gc/audit 尾巴不执行，
  显示由官方 start/属性代码驱动；
- payload `kona-legacy-start=1 kona-legacy-register=1` 仅让 board backend
  发布实例；`kona-completion=0`、官方 offline-legacy 参数；
- 其它系统补丁（8 核 SMP、UFS/APFS、trustcache、Data/SystemOS 挂载）不变。

## 2. 与 ufs109/110 的差异

- 源侧 completion/getProperty 自定义已移除；
- AppleH1CLCD 类与板级适配保留；
- 不再有 swap 线程/defer/gc_enable(FALSE)/TEST FRAME/completion=1；
- 保留内核 `newUserClient` 的最小 open 日志（kona open pid/service/type/rv）。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs111.img`** | **`31ae2b203aea7e04c7cbf06e17c94a07`** | `8c4100bff9349e67ea2e087b08bff317ff580f125cd22b55d14218d3c7d49b1a` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `075847535d73b8a4f22c388c3474a959` | `65953971486fb3dc0a44aaef6cbac8662c50dec3048c43f15e960c7fb18d5e26` | 56152064 |
| `out-ufs52y/…/payload/payload.img` | `59eb5744316fcde44da061f873b63f8a` | `0eb8d929aabbd6efa38bdc77caaea6f0713a3f019df9cd74d46a84e9e045f20f` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`433d2c117337f7ecb1616eca1d3c8a24ead108676a96f23e275a45940b084288`；ADT sha256：
`2031624a033bd1e36aa7a5896c4801096b4ed5224f2f6bf8eb0ad7edab390bed`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-completion=0 kona-exec-sym=0 smp=1 cpumask=0xff build-tag=ufs111 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- panic=0、用户态起来（boot task/check_np OK）；
- registry class=AppleH1CLCD；
- backboardd 是否 open（保留的最小 `kona open` 日志）；
- SpringBoard 是否仍崩 FBSDisplayMonitor；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
