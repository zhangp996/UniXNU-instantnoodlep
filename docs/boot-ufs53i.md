# boot-ufs53i：按原厂槽 285 逐字复刻默认 surface（单键字典 + IOSurfacePlane + 原厂布局 helper），getter 校验后写 +0x13c8

ufs53h 实机已经把 IOSurfaceRoot 找到了、factory 也返回了对象，但读回的
`w=0 h=0 bpr=0 alloc=0 fmt=0`，说明**几何根本不在 factory 的属性字典里**。
本轮完整反汇编原厂槽 285（`0xfffffff004e4ea10`）后确认：它只往
`IOSurfaceRoot` 传一个键 `IOSurfaceMemoryRegion = "PurpleGfxMem"`，几何/stride/
format 是随后用 `IOSurfacePlane` + family 布局 helper 设置的。本轮按原厂流程
填好 platform 字段后**调用原厂槽 285 本体**，再用 IOSurface 对象自己的 getter
读回校验，校验通过才保留 `+0x13c8`。产出 `boot-ufs53i.img`，未刷机，
`kona-legacy-register` 仍为 0。

## 1. 原厂槽 285 的完整流程（反汇编）

证据文件：`docs/boot-ufs53i/default-surface-disassembly.txt`。

1. 原厂 `start()` 在 `0xfffffff004e42e60` 把 `IOCoreSurfaceRoot` 服务存到
   `this+0x13a8`；ufs53h/ufs53i 的 probe 日志都显示
   `IOSurfaceRoot present class=IOSurfaceRoot name=IOCoreSurfaceRoot`。
2. `start()` 在 `0xfffffff004e43604` 用 `vptr+0x8e8`（槽 285）调用
   `create_default_fb_surface()`，无参数、无返回值。
3. 槽 285 的入口条件（`0x4e4ea90..0x4e4eacc`）：
   - `this+0x1520` bit0 必须为 1；
   - `this+0x145c`（height）和 `this+0x1458`（width）必须非零。
4. 它清空 `this+0xe0`、`+0x54c`、`+0x9b8` 等 per-swap 状态，然后构造
   **只有一个键**的属性字典：
   - 键 `IOSurfaceMemoryRegion`（`0xfffffff00410c200`）；
   - 值 `"PurpleGfxMem"`（`0xfffffff0041a2134`）。
5. `0x4e4eb40` 调 `0x4e5cea8`，桩表 `0x601e8f8` → `0x4c900f0`
   （IOSurface `__TEXT_EXEC` 内的原厂 create-surface 函数），参数为
   `(root, 0, dict)`。
6. 拿到对象后，槽 285 做：
   - `0x4e4e998(this)` 取 `PurpleGfxMem` 的 region 描述符（`0x4c90468`）；
   - `surface->set+0x30 = region`（`0x4c8a850`）；
   - `surface->set+0xa4 = config[0]`（`0x4c8aa4c`，pixel format）；
   - `surface->0x4c8a8a0(0)`、`surface->set byte+0x26 = 1`；
   - 调 `0x4e48778(surface, width, height, &config)`，由它创建
     `IOSurfacePlane` 并 `setPlane`；
   - `surface->allocate`（`0x4c81bb0`），再检查 `surface->+0x30` 非空；
   - 成功才在 `0x4e4ec54` 执行 `str x8,[x9,#0x13c8]`。
7. 所以 ufs53h 的失败原因很明确：我们只调了 factory、传了自造的几何键，
   但没有走 `IOSurfacePlane`/`setPlane`/layout helper，对象自然全是 0。

## 2. 本轮实现：填 platform 字段后调用原厂槽 285

原厂平台子类正常会填、但本 port 没有的三处状态，本轮由我们填：

| 字段 | 值 | 用途（反汇编证据） |
| --- | --- | --- |
| `this+0x1458` | 1080 | width；family 别处用 `+0x1458*4` 算 row bytes |
| `this+0x145c` | 2376 | height |
| `this+0x14a0+0x00` | `0x42475241` | surface pixel format（setter `0x4c8aa4c`） |
| `this+0x14a0+0x08` | 4 | bytesPerElement（`0x4e4e67c` 用它做行宽/块对齐） |
| `this+0x14a0+0x48` | 1 | 单平面布局 gate（`0x4e487e8` 检查 bit0） |
| `this+0x14a0+0x4c` | `0x42475241` | plane pixel format（plane+0x10） |
| `this+0x1520` bit0 | 1 | 原厂 create 路径使能 |

然后：

```
void NativeLegacyDisplay::create_default_fb_surface() {
    填上表字段；
    region = 0x4e4e998(this);                // 先取 PurpleGfxMem，避免原厂 helper 解空指针
    if (!region) { 打印并返回; }             // 不调用原厂，不 panic
    *(this+0x13c8) = NULL;
    0x4e4ea10(this);                         // 原厂槽 285 本体
    surface = *(this+0x13c8);
    if (!surface) { 打印并返回; }             // 原厂失败不写半成品
    用对象 getter 读回 w/h/bpr/alloc/fmt/bpe；
    不匹配 -> release + 清 +0x13c8；匹配 -> 保留。
}
```

**没有自己发明属性键**：factory 字典就是原厂那一个
`IOSurfaceMemoryRegion=PurpleGfxMem`，几何由原厂 `0x4e48778` 的
`IOSurfacePlane` 流程设置。

## 3. 读回校验：用对象自己的 getter，不读裸字段

| 量 | getter 地址 | plane 0 字段 | 期望 |
| --- | --- | --- | --- |
| width | `0xfffffff004c8d1dc`（surface, plane 0） | +0x30 | 1080 |
| height | `0xfffffff004c8d200`（surface, plane 0） | +0x34 | 2376 |
| allocation | `0xfffffff004c8d158` | +0x00 | `>= 0x9C9F00`（实际更大） |
| bytesPerRow | `0xfffffff004c8d1ac` | +0x14 | 4352（原厂 256 字节对齐）或 4320 |
| pixelFormat | `0xfffffff004c8d14c` | +0x10 | `0x42475241` (BGRA) |
| bytesPerElement | `0xfffffff004c8d1b8` | +0x18 | 4 |

为什么 bpr 可能是 4352：原厂块 helper `0x4e5b274` 对 4 bytes/element 返回
64x64 块；`0x4e4e67c` 把 `1080*4=4320` 按 `64*4=256` 对齐成 **4352**，
把 2376 按 64 对齐成 **2432**，数据区 `4352*2432 = 0xA17C00`，再加
0x20000 元数据并页对齐，得到约 `0xA38000` 的分配。所以校验接受
`bpr ∈ {4320, 4352}`，`alloc >= 0x9C9F00`。

`native_legacy_surface_*` 这几个 board hook 也改成调用同一组 getter
（width/height/stride/allocation/format/planes），不再读裸字段；它们只在
可选的 `offline-legacy-validate` 路径使用，本轮仍不打开。

## 4. default-surface 字段偏移（+0x13c8）证据

- family init `0x4e425e4/0x4e425e8` 同时清零 `+0x13c0`、`+0x13c8`；
- 原厂槽 285 成功路径 `0x4e4ec54`：`str x8,[x9,#0x13c8]`（x8=surface，x9=this）；
- family stop `0x4e4f6ec` 读 `+0x13c8` 并 release，`0x4e4f700` 清零；
- `+0x13c0` 是另一个字段（槽 331/320 读它），原厂槽 285 不写，本轮也不碰。

日志格式：

```
kona legacy-display: default-surface iosurface=%p w=%u h=%u bpr=%u alloc=%u fmt=0x%x bpe=%u field_off=0x13c8
```

## 5. 保留项

- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 / getDisplayDimensions
  内联槽 320 全部保留；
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
| **`/opt/in2020/boot/boot-ufs53i.img`** | **`952b11b81b29b801f6a16c8cee938ac3`** | `c216e4fae24ecbd0e1760c757be83d4ecb47cbc41f15288235cd3ba466be2c17` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `baea59f9c7b679fe4236adbcdb480504` | `4f77ffa1be4dbff041175ccf0c09f4bf33a50ee7984f6f8fe3fd19d7e3afcfc5` | 56193024 |
| `out-ufs52y/…/payload/payload.img` | `eca7e26bd4eaf3e7dd259706bb7dce16` | `35cab8e3ffd407975500d2d5ebf4d329afadaa59725382594fcb566ac2083014` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`38738aa185a7ddad26ada417938332abd2434ffcbd2f0ab0c02afeffe3f79c6c`；显示 archive sha256：
`b6d30b622b6c262d26b89d1c0e798762e7ac539ccbfc1b989c94ec91d0b84141`；probe 源 sha256：`d7ab2d9e92c40cea9bf8c3d22a3006ccc60a95a749adc559a040003221fa1581`；编译副本
`build/native-legacy-display/NativeLegacyDisplay.cpp`：`fdbee535edaf5ccd1a79df77a2e878f425663f44fadbf346db5011ddcf0cd592`；
payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs53i -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

## 7. 构建命令

```sh
# kernel
UNIXNU_DIAGNOSTIC_AMFI=1 XNU_NATIVE_PAN=1 JOBS=6 UNIXNU_UNIQUE_CHIP_ID=a6cefefc NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/UniXNU kernel -D /opt/in2020/ufs52b-dev \
  --os ios-16.5-20F66 --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y -j 6 --data-ramdisk /opt/in2020/payload/data.dbr

# payload（build-tag=ufs53i）
... /opt/in2020/build-lock.sh /opt/UniXNU payload ... \
  --kernel-arg kona-legacy-start=1 --kernel-arg kona-legacy-register=0 \
  --kernel-arg build-tag=ufs53i

# boot image
flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb -o /opt/in2020/boot/boot-ufs53i.img'
```

## 8. 上机期望

```
kona legacy-display: IOSurfaceRoot present class=IOSurfaceRoot name=IOCoreSurfaceRoot path=IOService:/IOResources/IOCoreSurfaceRoot state=0x1e busy=0
kona legacy-display: default-surface platform width=1080 height=2376 stride=4320 visible_alloc=10264320 fmt=0x42475241 dict=IOSurfaceMemoryRegion
kona legacy-display: default-surface region=0x...
kona legacy-display: default-surface iosurface=0x... w=1080 h=2376 bpr=4352 alloc=10731520 fmt=0x42475241 bpe=4 field_off=0x13c8
kona legacy-display: installed default-surface at +0x13c8 (fmt=0x42475241)
kona legacy-display: start(original path, disp0)=1
```

判定：

- 出现 `installed default-surface at +0x13c8` 且 `w=1080 h=2376` 即成功；
- `bpr=4352` 是原厂 256 字节行对齐的结果，`alloc` 会大于 0x9C9F00（约
  0xA38000）；若 bpr=4320 也接受；
- `default-surface region absent`：PurpleGfxMem 未发布，本轮直接跳过原厂
  create（不 panic），下一轮查 IOSurfaceRoot `installMemoryRegions()`；
- `default-surface original create failed; field +0x13c8 left unset`：原厂
  layout/allocate 失败，字段保持空，不会把半成品交给 family；
- `default-surface rejected: ... clearing +0x13c8`：factory 返回了对象但 getter
  读回的几何不符，release 并清空字段。

## 9. 改动文件

- `scripts/build-gop-legacy-display.py`：
  - 槽 285 实现改为填 platform 字段后调用原厂 `0x4e4ea10`；
  - builder 校验原厂 create / region helper / getter 地址都落在候选镜像的
    family / IOSurface `__TEXT_EXEC` 内；
  - report 记录原厂流程、单键字典、platform 字段、getter 地址与 256 字节行对齐。
- `scripts/LegacyDisplayProbe.cpp`：
  - 保留 IOSurfaceRoot class/path 打印；
  - `native_legacy_surface_*` 改为调用同一组 IOSurface getter。
- `docs/boot-ufs53i/`：header、original-bindings.S、编译副本、
  build-report.json、default-surface-disassembly.txt；
- `docs/boot-ufs53i.md`、`docs/boot-ufs53i.json`；
- payload：`build-tag=ufs53i`，其余参数不变。

## 10. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- `kona-legacy-register=0` 保持不变；
- 如果原厂 create 仍失败/几何仍不符，新日志会直接指出是 region、layout、
  allocate 还是 getter 校验哪一步；不会把半成品 surface 写给 family。
