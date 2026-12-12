# boot-ufs82：在 IOService newUserClient 对 pid 55 打点

ufs81 稳定但 completion 未被调用、backboardd 仍不 open。ufs82 只做决定性
观测：backboardd 到底有没有尝试过 IOServiceOpen。未刷机。

## 1. 打点位置

`io_connect_trap` 在本 XNU 树没有符号；用户态 `IOServiceOpen` 走 IOService
RPC。因此在 `iokit/Kernel/IOService.cpp` 的全局 `newUserClient` 重载上加：

- `kona_ioconnect_note(service, owningTask, type, rv)`：
  - `current_proc()` / `get_bsdtask_info(owningTask)` 解析 pid；
  - 只有 pid==55 才打印；
  - `IOLog("kona ioconnect: pid=55 service=%s type=%u rv=0x%x", ...)`；
  - 限频 32 行。
- 入口（rv=0xffffffff）、成功（rv=0）、无 property 的旧重载
  （rv=kIOReturnUnsupported）都调用。

如果服务有自己的 override 且不落回这些 base 重载，我们的 display override
仍会打印 `kona fbclient: OPEN`；否则：

- 出现 `kona ioconnect: pid=55 …` → backboardd **尝试了**，失败看 rv/service；
- 一行都没有 → backboardd **从未走 common newUserClient**，问题在它的启动
  逻辑/依赖服务，不在 IOKit 匹配。

## 2. 保留

ufs81 全部：completion=1（iOS SwapInfo）、deferred swap t>=20、TEST FRAME、
/vram、IOFB、isMainDisplay、registerService、user client 拦截、gc、8 核、
安全闸、诊断。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs82.img`** | **`20de975164b30517cf9e4099fe27c3b5`** | `0c7d5163b04157c298b94bca63108afb9c55675d5266ac7476fca8ff3c208d10` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `8929dac54cf0cf86dbcd357ecc67cff2` | `72403d7e3d64412a8f643b23feefd584c65c579e2052b3aff842d7023f3cbe5e` | 56123392 |
| `out-ufs52y/…/payload/payload.img` | `3684efcead5356b42b0b3e979f77cf13` | `3d31494373f33a81d22fd10fb7714d47d24db937250da2df5ff3d2cba7f0a695` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`73313b335b32b0042bd768e5374684518531c5a7f1795b33a907f76dd1ad8aaf`；ADT sha256：
`8b541134b174f92a80a5ed73e9376a9253477d9cecdc3981785fb64d37d77ab8`；显示 archive sha256：`f4897c81ca109a54442f285f1c3d31e95920b5dde92153d82efbd289625f022c`；probe 源 sha256：
`9208dffa4701c51206084cf7ef533c5358bbf51e0e6ce1dd919c69d9b6001127`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`84e6f4cf49645035a7cf1b5f9631c0817d4119f36a28fd7e3e62ebcc2b2f498f`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 kona-swap-start=20 kona-completion=1 build-tag=ufs82 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据

- `kona ioconnect: pid=55 …` 出现 → 尝试过 IOServiceOpen，看 rv/class；
- 无该行 → 从未尝试，问题在启动逻辑/依赖服务；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
