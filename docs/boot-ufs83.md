# boot-ufs83：SpringBoard ioconnect/bootstrap 崩溃前转储

ufs82 证明 backboardd 只 open IOPMrootDomain、不碰 framebuffer。ufs83 把观测
扩到 SpringBoard（崩溃方），保留最近交互并在其退出时转储。未刷机。

## 1. SpringBoard 目标

- `kona_exit_note_exec` 遇到 path 含 `SpringBoard` 时记录
  `kona_springboard_pid`，打印 `kona sb: exec pid=…`；
- `kona ioconnect` 的目标：pid 55 **或** `kona_springboard_pid`；
- bootstrap 扫描的目标同样扩展到 SpringBoard。

## 2. 环形记录与崩溃转储

- `IOService::newUserClient` 记录 32 项
  `{pid, service, type, rv}`，`kona_ioconnect_dump()` 打印最近 12 项；
- bootstrap 记录 32 项 `send id/name`，`kona_bootstrap_dump()` 打印最近 12；
- `kona_exit_probe` 在 SpringBoard 退出（FBSDisplayMonitor 崩溃后）调用两个
  dump：
  ```
  kona ioconnect: dump last 12 (springboard=…)
  kona ioconnect: last pid=… service=… type=… rv=0x…
  kona bootstrap: dump last 12 (springboard=…)
  kona bootstrap: last pid=… send id=… name=…
  ```

## 3. 保留

ufs81/82 全部：completion=1（iOS SwapInfo）、deferred swap t>=20、
TEST FRAME、/vram、IOFB、isMainDisplay、registerService、user client 拦截、
gc、8 核、安全闸、诊断。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs83.img`** | **`eacc034cad42adb5314ffe9bb87ad474`** | `ac04291a59ccf9f124466d633138acb67b70483ab325f22de757f600221b7570` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `7f77d5329ffff30c3f9ba83e919343bd` | `99cf9c20dc0de5148608ffe990853971d98435f537e1a9bb6e6c8720454c4fa5` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `f3b7162f3e5c02ad61f61ff4ef366551` | `aea71e8fce26b11ae4f998f74c4e67884aa80fea430f229d5b8e725cc23e6ad2` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`cab2ca440cb860c47a87f4f1e12f2d65cdd7a23f8c4ad8e666b41dbca96290c1`；ADT sha256：
`5f241fdc37744a148fc16ecc73cf814dafc0d24c51d41c560f45e97825b4886d`；显示 archive sha256：`f4897c81ca109a54442f285f1c3d31e95920b5dde92153d82efbd289625f022c`；probe 源 sha256：
`9208dffa4701c51206084cf7ef533c5358bbf51e0e6ce1dd919c69d9b6001127`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`84e6f4cf49645035a7cf1b5f9631c0817d4119f36a28fd7e3e62ebcc2b2f498f`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 kona-swap-start=20 kona-completion=1 build-tag=ufs83 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据

- SpringBoard 退出时出现 `kona ioconnect: dump last 12` /
  `kona bootstrap: dump last 12`，其中最近 3 条就是崩溃前交互；
- 由服务名/rv 判断它缺的是哪个服务或显示条件；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
