# boot-ufs89：异常符号化硬边界（修 ufs88 二次 panic）

ufs88 显示/swap 正常，但 SpringBoard 异常后的符号化路径栈越界 panic
（far=sp+8）。ufs89 只修诊断：加硬边界 + `kona-exec-sym` 门控。未刷机。

## 1. 硬边界

- `entries`/`nlists` 改为 **static**，不再占异常线程栈；
- `spaths` 改 **static 12×128**；
- 符号名缓冲改 **static 128**；
- entry 表扫描 **≤64**，nlist 扫描 **≤64**（此前 8702089 nlist / 6834 entry 全扫）；
- 不做递归、不再用大栈局部数组。

## 2. `kona-exec-sym` 门控

`kona_exc_symbolicate` 开头解析 `kona-exec-sym`：

- 默认 1；
- =0 时只打印：
  ```
  kona exc: sym skipped (kona-exec-sym=0) pc=0x… unslid=0x… path=…
  ```
  然后直接返回，不做 cache/namei/符号查找。

payload 传 `kona-exec-sym=0`，保证不再触发符号化栈 panic；代码本身仍有边界。

## 3. 保留

- ufs88 的 sbxpc/bbxpc 配对与 post-register 属性 dump；
- ufs85 稳定行为：family `+0xD10/+0xC48` 推进、deferred swap、TEST FRAME、
  /vram、IOFB、isMainDisplay、registerService、client 拦截、gc、8 核、
  安全闸；
- `kona-completion=0`。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs89.img`** | **`65a17dc2b671ad8410d7a64050e620f7`** | `9d87a2463ae2144cbe04eb75a78512a2a97542da70609fdcaef2dbc2fabf41cc` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `6fcb08a827dd3f5c71f1c58966ade8be` | `cbaec85669685e8f7b1307464c0c83858995d782e49122cb2a80f4cfa68c1e6d` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `2893880a1f38a1f4bbe2a9d0229fad0c` | `37e06ac6ad26f4c02c23c1e82a873067a663361d2835b3b4ba9dd1e23690eaa8` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`ee3dd996520ae9e8ebe9c41f943e9666fa86f43897797ea7784c7c6880559100`；ADT sha256：
`45ea74976f418d00c8380350e74ad86e7034ba1eac3580954f9dcc93bd642101`；显示 archive sha256：`cc0ddf5635437c27736e57b8d00dc906fb3730a9adb01f1a3a830305701e06d6`；probe 源 sha256：
`2a66829b57f0c75c4a5818d461b626fd5be8a27d772be35c7a4cc36b911f9c1c`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`8736a4141ae97cc6bf5ff31974b7876b6ea2d9d37b0ce67807b8c972ad2bb950`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 kona-swap-start=20 kona-completion=0 kona-exec-sym=0 build-tag=ufs89 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据

- 不再出现符号化路径的二次 panic；
- 日志完整给出 `kona sbxpc: name=com.apple.backboard.display.services rv=0x…`；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
