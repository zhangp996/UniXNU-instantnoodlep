# boot-ufs53v：让根 /vram 在 IOSurfaceRoot::start 之前就位，fromPath 诊断 + installer

官方参考 probe 在 `native_legacy_display_late_probe` 里（surface service 找到之后）
创建 provider nub（plain IOService + IODeviceMemory）再 `display->start(nub)`；
它**不发布 /vram**，/vram 是官方平台 DT/archive 的节点，所以参考里没有 /vram
的发布时机。我们 fromPath 返回 0 的直接原因是 ufs53m 之后 ADT 里没有 `/vram`
节点；表建立是 `IOSurfaceRoot::start` 的 `0x4c8eae0` 区域用
`IORegistryEntry::fromPath("/vram")`。ufs53v 恢复**根 `/vram` ADT 节点**，
打印 DT/service plane 的实际 path/class/name，再在 post-mount 调 installer；
stop/start 只做门控兜底。未刷机。

## 1. 为什么 fromPath 是 0

- `IOSurfaceRoot::start` 的表建立代码用绝对路径 `/vram`；
- ufs53u 的 ADT 没有 /vram（ufs53m 删除），所以 fromPath 0、count 0；
- 官方 `/vram` 是平台 DT/archive 节点，probe 不发布它；
- 根节点 `/vram` 才是表建立路径；`arm-io` 子节点是 `/arm-io/vram`，不会匹配
  `/vram`。ufs53v 先恢复根节点，并打印两种 plane 的实际 path 作为证据；
  若 platform expert 没把根节点实例化，再考虑 arm-io/更早注册/stop-start。

## 2. ufs53v 实现

- `board.toml` 恢复 `[os_overrides."ios-16.5-20F66".adt.vram.*]`：
  `reg = <0x9c000000, 0x2300000>`、`device_type="vram"`、
  `compatible="vram"`；`devicetree.py` 输出根节点 `vram`；
- probe/builder 在服务发布后打印：
  - `IORegistryEntry::fromPath("/vram", gIODTPlane)` /
    `fromPath("/vram", gIOServicePlane)` / `fromPath("/arm-io/vram", gIODTPlane)`；
  - 每个结果的 `getPath`、class、name；
- 调 `installMemoryRegions`（`0x4c8f278`），打印 provider/表/lookup；
- 再走 factory（`IOSurfaceMemoryRegion=PurpleGfxMem`）、getters、校验通过才写
  `+0x13c8`；
- 兜底 `kona-surface-restart=1`（默认 0）：打印 provider 与风险，调
  `root->stop(provider)`（void）与 `root->start(provider)`，再 lookup；
- 安全闸保留；其它参数/功能不动。

## 3. 预期日志 / 验收

```
kona legacy-display: fromPath /vram DT=0x... path=... class=... name=vram; service=0x... path=...; /arm-io/vram=0x...
kona legacy-display: vram service class=AppleARMIODevice name=vram path=... attached=1 memcount=0
kona legacy-display: PurpleGfxMem service ...
kona legacy-display: region-install installer=0xfffffff004c8f278 provider=0x... vtable=0x... count_before=1
IOSurfaceRoot::installMemoryRegions()
kona legacy-display: region-install returned 0
kona legacy-display: region-table after count=... name=... alias=... size=... installer=...
kona legacy-display: region-install lookup PurpleGfxMem -> 0x... base=0x9c000000 size=0x2300000
kona legacy-display: default-surface factory surface=... dict_region=PurpleGfxMem
kona legacy-display: default-surface memory descriptor=0x...
kona legacy-display: default-surface layout=1
kona legacy-display: default-surface iosurface=... w=... h=... bpr=... alloc=... fmt=...
kona legacy-display: installed default-surface at +0x13c8
```

关键验收：`fromPath /vram DT=/service=` 的 path/class 证据，以及
`count_before/after`；若 count=1 且 lookup 非 0，factory 应拿到 descriptor。
若仍 0，日志会显示根节点是否在 DT plane 以及 `/arm-io/vram` 的 path，
下一轮按实际 path 调整（arm-io/更早注册/stop-start）。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53v.img`** | **`88a1977492c540e79aee6b618715dd16`** | `cb97cbc3c3b7d36a000038c526ff26f1c527dcb52207e387321628c46a2ba6c3` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `829598f8c9d2950324ff129b09daf853` | `0b0151b4d980b4e5e312fc69c22241c5c6f3c3a7c318ca5897543f6b634c27d9` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `4b0c8dea3cd70424688d918053cd541a` | `88c74205e81415c9fe677e6f81ababca04ffde9e0bfbe17767394fdb77bca319` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`5b2bf1150b3780c70c87fe56358a456a1b841b416972130f9248c5e9d8e65ffc`；ADT sha256：
`c086e3e5b31ead8506e436bd16a8e1d591451199f2c570da8c6a3d2700b069e3`；显示 archive sha256：`1e6664fd96c345a5c64439dbc19903ff4850f2317855c2905f241726dd6b6913`；probe 源 sha256：
`f7180c189a80af1729c85a790194ee4f374b9370bf1ebd1651636374c1a2fefb`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`48893f819163b8c077fe181d17d868e9e3edd98b872c59078d7d86ac44126dc0`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs53v -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 保留项

- 安全闸保留（surface 缺失不 start、不 panic）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state`；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- `kona-legacy-register=0`，register deferred；
- AppleMobileDispH10P 仍不在预链接 roots。

## 6. 改动文件

- `board.toml`：恢复根 `/vram` ADT 节点；
- `scripts/build-gop-legacy-display.py`：fromPath/plane 诊断、`installMemoryRegions`
  调用、`kona-surface-restart` 门控；
- `docs/boot-ufs53v/`：header、bindings、编译副本、build-report.json、
  frompath-evidence.txt；
- `docs/boot-ufs53v.md`、`docs/boot-ufs53v.json`；
- payload：`build-tag=ufs53v`。

## 7. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- stop/start 默认不执行（`kona-surface-restart=0`），先看根节点/fromPath
  证据；CPU 8 核线不受影响。
