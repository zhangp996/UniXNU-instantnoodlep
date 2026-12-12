# boot-ufs88：SpringBoard bootstrap send→reply 配对（rv）

ufs87 结论：外部进程不读属性（pid 89 = 0 条），loader 只做 IOService 存在性。
ufs88 聚焦 SpringBoard 的 bootstrap 交互：`com.apple.backboard.display.services`
的 lookup 到底成功没有。未刷机。

## 1. send→reply 配对

- `kona_bootstrap_req` 记录发送 pid、name、rv；
- send：按 `msgh_id` 存 name/pid；
- reply：按 `msgh_id`（或 `id-100`）找回，`word1` 即 rv；
- SpringBoard：`kona sbxpc: name=… rv=0x… id=…`；
- backboardd register（`req_id==300`）：
  `kona bbxpc: register name=… rv=0x…`；
- 32 项 ring 追加 `name=… rv=0x… id=…`，SpringBoard 退出 dump 打出最近 12 条。

## 2. 属性 dump 时机修正

- 保留 pre-register dump；
- 在 `registerService()` 之后新增：
  ```
  kona fbprops: post-register begin class=…
  kona fbprops: post-register key=IOClass obj=0x…
  …
  kona fbprops: post-register end
  ```
- 保留 getProperty 打点。

## 3. 判读

- `kona sbxpc: name=com.apple.backboard.display.services rv=0x0`
  → 服务可用，问题在显示列表为空；
- rv!=0 → 服务不可用，问题在注册/权限；
- `kona bbxpc: register … rv=…` 看 backboardd 侧注册确认。

## 4. 保留

ufs85 稳定行为：family `+0xD10/+0xC48` 推进、deferred swap、TEST FRAME、
/vram、IOFB、isMainDisplay、registerService、client 拦截、gc、8 核、
安全闸；`kona-completion` 默认 0。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs88.img`** | **`32baa0ee5f2bda58b6f42070c225d278`** | `a1dcaaf7905f1d87a5a0f3a2619593844d0e26fef0a8d30be6bdf51899f22eb5` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `0f60a8dba908bde3df05ba76bea6adca` | `cf2105a5cfff294b456e5c8b913c397a86220daa38a177ccf9a33715c3005ae3` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `4521b5286aa1abc4b2885aca1b3adf18` | `b3af8cab73c4e552ca00b6d8d83e91c7e74a548ea442983aa7d4fe923d065c15` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`72282c62cd0e2b14c83e61e73d7ff8c57637b2ae6c35913f091d95e562218a11`；ADT sha256：
`625681010fcbaa73c869812a937c446436b3ab36dee95363aeb3bdec5ba47b63`；显示 archive sha256：`cc0ddf5635437c27736e57b8d00dc906fb3730a9adb01f1a3a830305701e06d6`；probe 源 sha256：
`2a66829b57f0c75c4a5818d461b626fd5be8a27d772be35c7a4cc36b911f9c1c`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`8736a4141ae97cc6bf5ff31974b7876b6ea2d9d37b0ce67807b8c972ad2bb950`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 kona-swap-start=20 kona-completion=0 build-tag=ufs88 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 6. 判据

- 得到 `kona sbxpc: name=com.apple.backboard.display.services rv=0x…`；
- backboardd 注册确认 `kona bbxpc: register … rv=…`；
- post-register 属性 dump 应看到非 0 obj；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
