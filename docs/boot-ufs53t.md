# boot-ufs53t：按官方 LegacyDisplayProbe 对齐，删除 region 表写入，服务 + factory + +0x13c8

官方参考仓库（`/opt/in2020/ref-unixnu-sheng`）的 `package/LegacyDisplayProbe.cpp`
**不写 region 表、不碰裸字段**：它创建一个带 GOP `IODeviceMemory` 的 provider nub，
attach/start 后调用 `display->start(nub)`；官方 driver 的 `startDisplay()` 走
`IOMobileFramebufferLegacy::start(provider)`（基类 family start），由基类
`create_default_fb_surface`（slot 285，`0x4e4ea10`）调用原厂 factory
`0x4c900f0`（dict `IOSurfaceMemoryRegion=PurpleGfxMem`）、校验并写 family
`+0x13c8`。ufs53s 手工写 region 表是官方路径没有的额外步骤，且已被 ufs53p
证明会挂死；ufs53t 删除它，只保留 property-only 服务 + factory + getters +
写 default-surface。未刷机。

## 1. 官方 default surface 路径（file:line）

- `package/LegacyDisplayProbe.cpp` ~661-700：
  - `IOService *nub=new IOService;`
  - `IODeviceMemory::withRange(video.v_baseAddr, video.v_rowBytes*video.v_height)`
  - `setDeviceMemory(ranges)`、`attach(IOService::getResourceService())`、
    `start(parent)`；
  - `display->probe(nub)` / `attach(nub)` / `start(nub)`。
  - **没有** `IOSurface` factory 调用、**没有** region 表/`+0x138` 等裸写。
- `drivers/GopFramebuffer/NativeLegacyDisplay.cpp:1417 start()` →
  1449 `startDisplay()` → 1450 `IOMobileFramebufferLegacy::start(provider)`。
- 基类 family `start()` 调 `create_default_fb_surface`（槽 285，
  `0xfffffff004e4ea10`）：
  - factory `0x4c900f0`，dict `IOSurfaceMemoryRegion=PurpleGfxMem`；
  - getters 校验 width/height/bpr/alloc/fmt/bpe；
  - 结果写 family `+0x13c8`。
- 所以官方路径的核心是 **provider + 基类 family start/factory + `+0x13c8`**，
  不是我们 ufs53s 手工填的 `+0x138/+0x148/+0x158/+0x160/+0x168` 表。

## 2. 与 ufs53s 的差异

- ufs53s **多做**了：手工写 region 表（name/alias/size/count/installer），
  这是官方参考没有的；ufs53p 已证明该写入会挂死。
- ufs53s **保留但官方不同**：服务发布（`vram`/`PurpleGfxMem`）是官方
  `/vram` IOService 的对应物，保留；官方 nub 是 plain IOService，
  iOS 16.5 family start 需要 `AppleARMIODevice`，所以我们的 provider 仍是
  `AppleARMIODevice`（带 GOP IODeviceMemory）。
- ufs53s 的自定义槽 285 是基类 factory 的等价替代；ufs53t 保留
  factory + getters + `+0x13c8`，但删掉表写入。

## 3. ufs53t 实现

- 删除 `kona_region_install_requested()`/`kona_install_region_table()`
  及 `kona-region-write`/`kona-region-install` 参数处理；
- 发布 property-only 的 `vram`/`PurpleGfxMem` `AppleARMIODevice`
  （`reg=<0x9c000000,0x2300000>`、`base/size`，**不映射**，memcount=0）；
- 写表前打印 `OSSymbol`/`OSString` 类名做类型证据，但不再写表；
- `create_default_fb_surface()`：
  - `kona_choose_region()` 仅作诊断；lookup 为 0 时用
    `PurpleGfxMem` fallback；
  - factory dict 带 `IOSurfaceMemoryRegion=PurpleGfxMem`；
  - set memory（若有 descriptor）/layout/allocate/getters；
  - 只有 getters 校验通过才写 family `+0x13c8`；
  - 失败/无 descriptor：release，安全闸跳过 start，不 panic。
- payload args 不再含 `kona-region-write/install`（官方路径没有表/installer）。

## 4. 预期日志 / 验收

```
kona legacy-display: name types OSSymbol class=... OSString class=...; factory uses PurpleGfxMem, no table write
kona legacy-display: vram service class=AppleARMIODevice name=vram path=... attached=1 memcount=0
kona legacy-display: PurpleGfxMem service class=AppleARMIODevice name=PurpleGfxMem path=... attached=1 memcount=0
kona legacy-display: region candidate ...
kona legacy-display: no IOSurfaceMemoryRegion resolved; using PurpleGfxMem fallback
kona legacy-display: default-surface factory surface=0x... dict_region=PurpleGfxMem
kona legacy-display: default-surface memory descriptor=...
kona legacy-display: default-surface layout=1
kona legacy-display: default-surface iosurface=0x... w=... h=... bpr=... alloc=... fmt=... bpe=...
kona legacy-display: installed default-surface at +0x13c8 (fmt=0x42475241)
kona legacy-display: start(original path, disp0)=...
```

不再出现 `region-table ...`/`installer` 日志；没有表写入，不会再因表挂死。
若 factory 失败，则安全闸打印 `default-surface missing; start skipped to avoid panic`，
用户态继续。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53t.img`** | **`d19d1a1aec4d22778dee780ce76c00e7`** | `371b3aecb6a60ec08f09796f946bb30d31c2f280f4f3307a5035a219dc764808` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `22fb1860d07047ec3652f96dc64674bc` | `e0e9d1a6ad29509fc3265620148780a361f9e05662cc6274b753377803c87cf0` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `df0d8d1044651bc911a6310c7677f2ce` | `1dde6fd9e6dc05b426fe1148ad3e8e03699cb4eb2947f35e2f561925f77267aa` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`7e8a09e13eef63ac101448e86ec02b8dc4589bcdea56fe598ee6ce90cb84ed9f`；ADT sha256：
`f9153f5361fc612148d27e1d1daf2f3108f79c092f94bd41cb319274f8d0f588`；显示 archive sha256：`2fe61dd3911e61540cd2adc10487d57d5a7a6fea4f6a03c2a7da7307b84faa88`；probe 源 sha256：
`f7180c189a80af1729c85a790194ee4f374b9370bf1ebd1651636374c1a2fefb`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`4c4908594d1e134b5f08893897a79774b137d372f03a04868d5fa2097ab912bb`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs53t -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

## 6. 保留项

- 安全闸保留（surface 缺失不 start、不 panic）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state`；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- `kona-legacy-register=0`，register deferred；
- AppleMobileDispH10P 仍不在预链接 roots；DT `/vram` 保持移除。

## 7. 改动文件

- `scripts/build-gop-legacy-display.py`：删除 region 表/installer 代码；
  保留 property-only 服务发布；factory 固定 `PurpleGfxMem` fallback；
  getters/`+0x13c8` 保留；
- `docs/boot-ufs53t/`：header、bindings、编译副本、build-report.json、
  official-alignment.txt；
- `docs/boot-ufs53t.md`、`docs/boot-ufs53t.json`；
- payload：`build-tag=ufs53t`，不含 region-write/install 参数。

## 8. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- 官方参考的 nub 是 plain IOService；iOS 16.5 family start 仍要求
  `AppleARMIODevice`，所以 provider 保留我们的 `disp0`（带 GOP
  `IODeviceMemory`）。
- 如果 factory 仍因缺 region 失败，安全闸会跳过 start；下一步按官方
  `/vram` 服务在更早阶段（family start 前）发布的时序处理。
