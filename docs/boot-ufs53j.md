# boot-ufs53j：运行时枚举真实 IOSurface region，用真实 region/空字典创建默认 surface，装不上就不 start

ufs53i 实机已确认 `PurpleGfxMem` 在 iOS 16.5 上不存在：
`default-surface region=0`，随后 family 继续用 null default surface 并 panic 在
`IOSurface+0xc9bc`。本轮做三件事：**运行时枚举** IOSurfaceRoot/IOResources 下
的 region 名称与属性；用**真实存在的 region（或空字典）**重放原厂槽 285 的
创建序列；加**安全闸**——如果 `+0x13c8` 没装上，就不调用原厂 `start()`，只打印
`default-surface missing; start skipped to avoid panic`。产出
`boot-ufs53j.img`，未刷机，`kona-legacy-register` 仍为 0。

## 1. 为什么 iOS 16.5 上没有 PurpleGfxMem（实际数据）

- iOS 16.5 的 `com.apple.iokit.IOSurface` 预链接 Info.plist 只有一个
  personality：`IOClass=IOSurfaceRoot`、`IOProviderClass=IOResources`、
  `IOResourceMatch=IOBSD`；**没有** `PurpleGfxMem` 或
  `IOSurfaceMemoryRegion` 属性（`docs/boot-ufs53j/region-start-gate-evidence.txt`）。
- `IOSurfaceRoot::installMemoryRegions()` 的候选表是代码里写死的
  `"/vram"`（`0xfffffff00410f7e4`）、`"vram"`（`0xfffffff00410f7ea`）、
  `"PurpleGfxMem"`（`0xfffffff00410f7ef`）；每个条目还要由 provider
  （`0x4c8f278` 里对 provider vtable 的调用）成功安装后才会进 region 表。
  iOS 16.5 的本板 DT 里没有 `vram`/`IOSurface` 节点（只有
  `cont_splash_region@9c000000`），因此 `PurpleGfxMem` 查不到。
- ufs53i 的 `region=0` 就是最直接的实机证据；ufs53j 在 start 之前把
  `IOSurfaceRoot` 的 properties、它的 children、`IOResources` 下相关 child 的
  class/name/path/properties 全部打印，并对候选逐个 lookup，下一版日志会给出
  本板实际发布的 region 名。

## 2. 运行时 region 枚举与选择

在 `create_default_fb_surface()` 里、创建之前：

1. 打印 `IOSurfaceRoot` 的 properties（`OSSerialize` XML，截断到 720B）；
2. 打印 `IOSurfaceRoot` 的 children（class/name/path；相关的再打印 properties）；
3. 打印 `IOResources` 下 class/name 含 Surface/Region/vram/VRAM/surface/disp
   的 child（最多 16 个）；
4. 候选列表：
   - 固定候选 `"vram"`, `"/vram"`, `"PurpleGfxMem"`（来自原厂
     installMemoryRegions 的字符串）；
   - 加上 `IOSurfaceRoot` 属性的 `IOSurfaceMemoryRegion` /
     `IOSurfaceMemoryRegions`（OSString/OSData/OSArray 里的 OSString 或
     IOSurfaceMemoryRegion/name/IOName/region 键）；
5. 对每个候选调用 `0x4c90468(root, name)`（原厂 region lookup，参数就是
   C 字符串，family 的 `0x4e4e998` 也这样调），打印
   `region candidate <name> -> <ptr>`；第一个非空即选中，打印
   `selected IOSurfaceMemoryRegion=<name>`；
6. 全部失败则打印 `no IOSurfaceMemoryRegion resolved; using empty dict`，
   用**空字典**（不写 `IOSurfaceMemoryRegion` 键）。

## 3. 用真实 region/空字典重放原厂槽 285 的创建序列

原厂 `0x4e4ea10` 的字典把 `PurpleGfxMem` 写死，且 `0x4e4e998` 也写死同一个
名字；为了用真实 region/空字典，本轮按原厂槽 285 的反汇编**逐地址、逐顺序**
重放同样的调用：

```
factory 0x4c900f0(root, 0, dict)
  dict = {IOSurfaceMemoryRegion: <resolved>} 或空字典
set memory region 0x4c8a850(surface, region_desc)   // 有真实 region 时
set format       0x4c8aa4c(surface, 0x42475241)
surface_pre      0x4c8a8a0(surface, 0)
set byte +0x26   0x4c8aa5c(surface, 1)
layout           0x4e48778(surface, width, height, this+0x14a0)
allocate         0x4c81bb0(surface)
get memory       0x4c8483c(surface)  // 非空才继续
store            this+0x13c8 = surface
```

- 仍然填原厂平台子类会填的字段：`+0x1458` width、`+0x145c` height、
  `+0x14a0+0x00` format、`+0x14a0+0x08` bpe=4、`+0x14a0+0x48` gate=1、
  `+0x14a0+0x4c` plane format、`+0x1520` bit0=1；并做原厂槽 285 开头的
  per-swap 状态清零。
- `layout` 之前必须 `get memory` 非空，否则 release surface 并返回——原厂
  `0x4e48778` 对 `surface+0x30` 没有 null 检查，这一步是防 panic 的前置条件。
- 建好后仍用对象自己的 getter 读回：plane 0 width `0x4c8d1dc`、height
  `0x4c8d200`、allocation `0x4c8d158`、bytesPerRow `0x4c8d1ac`、
  pixelFormat `0x4c8d14c`、bytesPerElement `0x4c8d1b8`；要求
  `w=1080 h=2376 bpr∈{4320,4352} alloc>=0x9C9F00 fmt=0x42475241 bpe=4`。
  不匹配就 release + 清空 `+0x13c8`。

## 4. 安全闸：装不上就不 start

family 的 start 会在 startHardware 之后才调用槽 285，已经来不及阻止
`IOService::start()`。所以 probe 在 **start 之前**调用新导出的
`native_legacy_prepare_default_surface(display)`：

- 如果 display 的 `+0x13a8`（IOSurfaceRoot）为空，先用
  `nameMatching("IOCoreSurfaceRoot")` / `serviceMatching("IOSurfaceRoot")` +
  `waitForMatchingService(5s)` 解析并写入；
- 调 `create_default_fb_surface()`（内部幂等：`+0x13c8` 已装则只做状态清零后返回）；
- 返回 `+0x13c8 != NULL`。

probe：

```
kona legacy-display: default-surface prepared=%d
（prepared==0）
kona legacy-display: default-surface missing; start skipped to avoid panic
```

`prepared==0` 时直接 return，不 attach/start，family 不会拿到 null default
surface，不会再出现 IOSurface+0xc9bc 的 panic。`prepared==1` 才 attach/start，
并照常打印 `start(original path, disp0)=1` 和 family 的 IOLog。
family start 里槽 285 的第二次调用看到 `+0x13c8` 已装，只做状态清零、不重复创建。

## 5. 保留项

- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320 全部保留；
- GOP 4 KiB 对齐、只读 `PE_state` 不写、官方参数
  (`offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2
  offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB`) 保留；
- ignition / Data / carrier / trust cache 2820 / 诊断 AMFI 全部沿用；
- payload 仍 `kona-legacy-start=1 kona-legacy-register=0`，register deferred。

## 6. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53j.img`** | **`b15eca0ae721458dd318a38e083ba8cb`** | `9951e5310c541660afa6ee35cee2665068ba2e2dafcf8f6d7ac0ba83085dc033` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `3f8b915f4b192a323918e23dcab966c1` | `6952dc7f05a4c774e7d1045f3b60c5cca53ba69031b52b7a25ef339940d247ea` | 56193024 |
| `out-ufs52y/…/payload/payload.img` | `eade9ab73f6bff9502bddf4d5280de36` | `305995a81ab189b1a86cabc16529ed78b0dbe5374e22faa5f1ccb79c5c2ef7fa` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`d3c5500057cad7b8ff66150b263cdb980728e07d8dc6bf430fc41af6dd2a435d`；显示 archive sha256：
`3a8e6b948e34c498fb0d4ddceb1a54becd10830c19726160ec74253c6800fdc4`；probe 源 sha256：`1d8a234e12de2eebee339390d9fa2d04d8720d36cbd23e389d29199a9a97e38a`；编译副本
`build/native-legacy-display/NativeLegacyDisplay.cpp`：`f9bccfc1a11d9f74bab2e0833e5f2678aa7806fcc2956f8e348b1c1b620dffe5`；
payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs53j -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

## 7. 构建命令

```sh
# kernel
UNIXNU_DIAGNOSTIC_AMFI=1 XNU_NATIVE_PAN=1 JOBS=6 UNIXNU_UNIQUE_CHIP_ID=a6cefefc NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/UniXNU kernel -D /opt/in2020/ufs52b-dev \
  --os ios-16.5-20F66 --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y -j 6 --data-ramdisk /opt/in2020/payload/data.dbr

# payload（build-tag=ufs53j）
... /opt/in2020/build-lock.sh /opt/UniXNU payload ... \
  --kernel-arg kona-legacy-start=1 --kernel-arg kona-legacy-register=0 \
  --kernel-arg build-tag=ufs53j

# boot image
flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb -o /opt/in2020/boot/boot-ufs53j.img'
```

## 8. 上机期望

先看 region 枚举：

```
kona legacy-display: enumerating IOSurfaceRoot/IOResources regions
kona legacy-display: IOSurfaceRoot properties=<xml>
kona legacy-display: IOSurfaceRoot child class=... name=... path=...
kona legacy-display: IOResources child class=... name=... path=...
kona legacy-display: region candidate vram -> 0x...（或 0）
kona legacy-display: region candidate /vram -> ...
kona legacy-display: region candidate PurpleGfxMem -> 0x0
kona legacy-display: selected IOSurfaceMemoryRegion=<real name>
```

创建：

```
kona legacy-display: default-surface root=... class=IOSurfaceRoot
kona legacy-display: default-surface factory surface=0x... dict_region=<real name>
kona legacy-display: default-surface set region <name> desc=0x...
kona legacy-display: default-surface memory descriptor=0x...
kona legacy-display: default-surface layout=1
kona legacy-display: default-surface iosurface=0x... w=1080 h=2376 bpr=4352 alloc=10731520 fmt=0x42475241 bpe=4 field_off=0x13c8
kona legacy-display: installed default-surface at +0x13c8 (fmt=0x42475241)
kona legacy-display: default-surface prepared=1
kona legacy-display: start(original path, disp0)=1
```

若确实没有 region：

```
kona legacy-display: no IOSurfaceMemoryRegion resolved; using empty dict
kona legacy-display: default-surface factory surface=0x... dict_region=(empty)
（若 factory 也没有 memory descriptor）
kona legacy-display: default-surface no memory descriptor before layout; releasing surface
kona legacy-display: default-surface prepared=0
kona legacy-display: default-surface missing; start skipped to avoid panic
```

无论哪种情况都不会再走到 family 的 null default surface panic。

## 9. 改动文件

- `scripts/LegacyDisplayProbe.cpp`：
  - 新增 `native_legacy_prepare_default_surface()` 调用；
  - start 前安全闸：`prepared==0` 时打印
    `default-surface missing; start skipped to avoid panic` 并 return；
- `scripts/build-gop-legacy-display.py`：
  - 槽 285 方法改为运行时枚举 region、用真实 region/空字典重放原厂创建序列；
  - 新增 `native_legacy_prepare_default_surface` 导出（解析 root + 幂等创建）；
  - builder 校验 factory/region lookup/setters/layout/allocate/getters 地址；
  - report 记录 region 候选、lookup、安全闸与 getter 地址。
- `docs/boot-ufs53j/`：header、original-bindings.S、编译副本、
  build-report.json、region/start-gate 证据；
- `docs/boot-ufs53j.md`、`docs/boot-ufs53j.json`；
- payload：`build-tag=ufs53j`，其余参数不变。

## 10. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- `kona-legacy-register=0` 保持不变；
- region 的真实名称以 ufs53j 启动日志里的 IORegistry 枚举为准；如果本板确实
  一个 region 都没有，安全闸会让 start 停下而不是 panic，下一轮再补 DT/region
  发布或改用不依赖 region 的 surface 背衬。
