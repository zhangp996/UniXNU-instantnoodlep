# boot-ufs53h：实现 family `create_default_fb_surface`（槽 285，void 签名），默认 surface 写入 +0x13c8

ufs53g 上机在 `registration observed class=NativeLegacyDisplay` 之后 panic：
`pc=0xfffffff004c869bc` 落在 IOSurface `__TEXT_EXEC+0xc9bc`，`x0=x19=0x100000`
被当作 IOSurface `this`，调用链来自 family 槽 331/332 的 swap/surface 记账。
本轮按官方设备页的语义实现 family 槽 285 `create_default_fb_surface()`（**void**），
用原厂 IOSurfaceRoot 工厂创建 BGRA 默认 surface、校验几何/分配、写入 family
default-surface 字段 **+0x13c8**，产出 `boot-ufs53h.img`。按任务要求只做本地构建，
未刷机，`kona-legacy-register` 仍为 0。

## 1. IOSurfaceRoot 服务证据

静态证据（本镜像的预链接内核）：

- 预链接 roots 明确包含 `com.apple.iokit.IOSurface`（见第 5 节 kernel 命令的
  `emit-prelink-8796.py --root com.apple.iokit.IOSurface`），IOSurface kext 的
  代码在 `__TEXT_EXEC` 区间 `0xfffffff004c7a000`–`0xfffffff004c9d8a4`。
- 内核字符串里有 `IOSurfaceRoot`、`IOCoreSurfaceRoot`、
  `IOSurfaceRoot::installMemoryRegions()` 和 `PurpleGfxMem`；这些字符串来自
  已预链的 `com.apple.iokit.IOSurface`，不是我们新加的。
- 原厂 `IOMobileFramebufferLegacy::start()` 在 `0xfffffff004e42e40` 取
  `"IOCoreSurfaceRoot"`，经 `0x4e5d130`（`IOService::nameMatching`）和
  `0x4e5d148`（`IOService::waitForService`）取得服务，并在
  `0xfffffff004e42e60` 存到 `this+0x13a8`；取不到时在
  `0xfffffff004e42e8c` 打印 `"%s: IOSurfaceRoot not available or of the wrong class"` 并
  让 start 返回 false。ufs53e/f/g 的实机日志都有
  `start(original path, disp0)=1`，说明该服务在启动时确实已被发布、class 正确。
- 本轮 probe 在 `start()` 之前新增打印（见第 7 节）：

```
kona legacy-display: IOSurfaceRoot present class=IOSurfaceRoot name=IOCoreSurfaceRoot path=...
```

  如果缺失则打印
  `IOSurfaceRoot absent reason=no-matching-service kext_loaded=0/1`，不会 panic。

结论：`IOSurfaceRoot`（IOName `IOCoreSurfaceRoot`）在 registry 中存在，证据是
原厂 start 的成功返回 + 本轮新增的 class/path 打印。

## 2. 槽 285 `create_default_fb_surface`（void）

### 2.1 槽位与签名

- 槽 285 的原厂函数地址：`0xfffffff004e4ea10`；
- 原厂 start 在 `0xfffffff004e43604` 通过 `ldr x8,[vptr,#0x8e8]; blr x8`
  （0x8e8/8 = 285）调用它，没有参数、没有使用返回值 —— 与官方文档
  “its `create_default_fb_surface()` slot returns void; its residual return
  register is not an object pointer” 一致；
- 本轮在生成的 ABI 头里把槽 285 声明为
  `virtual void create_default_fb_surface();`，在 `NativeLegacyDisplay` 里以
  `void create_default_fb_surface() override;` 实现。最终内核
  `__ZTV19NativeLegacyDisplay`（`0xfffffff00720ab18`）槽 285 =
  `0xfffffff0079d1b84` = `__ZN19NativeLegacyDisplay25create_default_fb_surfaceEv`，
  已不是原厂 `0xfffffff004e4ea10`。

### 2.2 原厂 factory 调用方式

反汇编证据（`docs/boot-ufs53h/default-surface-disassembly.txt`）：

- family start 把 `IOCoreSurfaceRoot` 服务存到 `this+0x13a8`；
- 原厂槽 285 在 `0xfffffff004e4eb40`：

```
ldr  x0, [x8, #0x13a8]      ; x0 = IOSurfaceRoot 服务
mov  x1, #0
ldur x2, [x29, #-0x20]      ; x2 = 只有一个键的属性字典
bl   0xfffffff004e5cea8     ; prelink 绑定桩
```

- 桩 `0xfffffff004e5cea8` 经表项 `0xfffffff00601e8f8` 跳到
  `0xfffffff004c900f0`（IOSurface `__TEXT_EXEC` 内的原厂 create-surface
  函数），也就是 “original IOSurfaceRoot factory”。
- 本轮实现读同一个运行期表项
  `*(void**)0xfffffff00601e8f8`，以 `create(root, 0, properties)` 调用，
  **不修改** 原厂 checkout；builder 在编译前还会校验该表项确实落在
  `com.apple.iokit.IOSurface __TEXT_EXEC` 内（`build-report.json`
  的 `default_surface.factory_target = 0xfffffff004c900f0`）。
- 属性字典键取自 IOSurface kext 自身的字符串/原厂槽 285 的构造：
  `IOSurfaceWidth`、`IOSurfaceHeight`、`IOSurfaceBytesPerRow`、
  `IOSurfaceBytesPerElement`、`IOSurfacePixelFormat`、`IOSurfaceAllocSize`、
  `IOSurfaceMemoryRegion`。原厂槽 285 用的 region 值字符串是
  `"PurpleGfxMem"`（`0xfffffff0041a2134`），键
  `IOSurfaceMemoryRegion`（`0xfffffff00410c200`），本实现保持一致。

### 2.3 几何与 unit-scale

- 面板实际值：**1080x2376，stride/bytesPerRow=4320，BGRA（0x42475241）**，
  allocation 请求值 `4320*2376 = 10,264,320 = 0x9C9F00`；
- `offline-legacy-unit-scale=2` 只由 `native_legacy_gop_mapping_observed()`
  往 `/chosen` 发布 `display-scale`/`display-rotation`，改变的是逻辑点尺寸，
  **不改变** scanout 分配（官方 cpp 注释：“logical points = actual scanout
  pixels / scale … the scanout copy still moves one actual pixel per pixel”）；
  因此 surface 用实际 1080x2376/4320，而不是 540x1188/2160；
- 尺寸优先取 `installBootDimensions()` 写入的
  `kona_legacy_gop_width/height`（startHardware 已回读成功），取不到时回退到
  1080/2376。

### 2.4 校验

创建后从 IOSurface 对象读取 plane 0（`surface+0x10` 指向 plane，plane 记录
0x60 字节）：

| plane 偏移 | 字段 | 本轮校验 |
| --- | --- | --- |
| +0x00 | width | `== 1080` |
| +0x04 | height | `== 2376` |
| +0x10 | allocSize | `>= 10,264,320` |
| +0x14 | bytesPerRow | `== 4320` |
| +0x18 | pixelFormat | `== 0x42475241` (BGRA) |

这些偏移与 IOSurface getter/setter 的机器码一致：
`0x4c8ce04..0x4c8ce90` 写、`0x4c8d14c..0x4c8d1c0` 读，都是
`ldr x8,[x0,#0x10]; ldr/str w?,[x8,#imm]`。校验失败时只打印并 release，
不写字段、不 panic。

### 2.5 default-surface 字段偏移（+0x13c8）及证据

- family init 在 `0xfffffff004e425e4` / `0xfffffff004e425e8` 同时清零
  `this+0x13c0` 与 `this+0x13c8`；
- 原厂槽 285 成功路径在 `0xfffffff004e4ec54` 执行
  **`str x8, [x9, #0x13c8]`**（x8 = factory 返回的 surface，x9 = this）；
  失败路径（`0x4e4ec5c`/`0x4e4eca0`）不写；
- family stop 在 `0xfffffff004e4f6ec` 读 `[this+0x13c8]` 并 release，
  `0xfffffff004e4f700` 清零 —— 证明该字段持有 surface 引用；
- `this+0x13c0` 是另一个字段：槽 331 在 `0x4e4f4b0` 用它和请求里的 surface
  比较，槽 320 在 `0x4e48fec` 读它；原厂槽 285 不写 +0x13c0。因此本轮按
  官方文档只把默认 surface 写 **+0x13c8**，不碰 +0x13c0。

日志格式：

```
kona legacy-display: default-surface iosurface=%p w=%u h=%u bpr=%u alloc=%u fmt=0x%x field_off=0x13c8
kona legacy-display: installed default-surface at +0x13c8
```

## 3. 保留项

- init 槽 21、getDotPitch 槽 188、startHardware 槽 274、335 安全桩、
  getDisplayDimensions 内联槽 320 全部保留；
- GOP 4 KiB 对齐：`raw=0x9c000001` → `aligned=0x9c000000`，
  只把 aligned base 交给 `IODeviceMemory`，不改写只读 `PE_state`；
- 官方参数保持：`offline-legacy-register=1 offline-legacy-gop=1
  offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4
  artwork-display-gamut=sRGB`；
- ignition / Data / carrier / trust cache 2820 项 / 诊断 AMFI 全部沿用；
  payload 仍带 `kona-legacy-start=1 kona-legacy-register=0`，
  `kona-legacy-register` 仍为 0（register deferred）。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53h.img`** | **`0aeefbc22afa0efcc94f6fc384007f99`** | `1507e8573aa1279a91fa9e1ab4d0c296c66d6fa00563ae72809a92fce3d9f555` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `ed42ed5408da42ff2bffc1cdbd81f416` | `d190294db3e46bdbcede93fc5e8a377e19fd35f11fc92d845c38a77a69d39284` | 56193024 |
| `out-ufs52y/…/payload/payload.img` | `f8cd8be67362ce3cda557b2d064b5f5b` | `969d29e8f890e87d9de9ea5a3987d5470025067d54c1f0e17a5c2ada905c15f8` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`e32e52c037b3d12df52e305ed21902984004415d2a4f09c8b9e791a518c85838`；显示 archive sha256：
`55df8da1d1cdbeb16e998f9770d058b2e6508175e631874cc717c50a6587a194`；probe 源 sha256：`45de683a2b0dc1edff0b0288301101e70ad7e1a1ab4a01c9e1898d7607897f35`；编译副本
`build/native-legacy-display/NativeLegacyDisplay.cpp`：`d0bedfd163c6c144e31366752ca16a94049fd3588409f4f0a40165615a0c9629`；
payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs53h -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

## 5. 构建命令

```sh
# kernel
UNIXNU_DIAGNOSTIC_AMFI=1 XNU_NATIVE_PAN=1 JOBS=6 UNIXNU_UNIQUE_CHIP_ID=a6cefefc NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/UniXNU kernel -D /opt/in2020/ufs52b-dev \
  --os ios-16.5-20F66 --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y -j 6 --data-ramdisk /opt/in2020/payload/data.dbr

# payload（build-tag=ufs53h）
... /opt/in2020/build-lock.sh /opt/UniXNU payload ... \
  --kernel-arg kona-legacy-start=1 --kernel-arg kona-legacy-register=0 \
  --kernel-arg build-tag=ufs53h

# boot image
flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb -o /opt/in2020/boot/boot-ufs53h.img'
```

## 6. 上机期望

沿用 ufs53g 的成功行，新增：

```
kona legacy-display: gop raw=0x9c000001 aligned=0x9c000000 w=1080 h=2376 stride=4320 depth=32 bytes=10264320
kona legacy-display: disp0 deviceMemoryCount=1
...
kona legacy-display: IOSurfaceRoot present class=IOSurfaceRoot name=IOCoreSurfaceRoot path=IOService:/...
kona legacy-display: default-surface root=0x... class=IOSurfaceRoot
kona legacy-display: default-surface iosurface=0x... w=1080 h=2376 bpr=4320 alloc=10264320 fmt=0x42475241 field_off=0x13c8
kona legacy-display: installed default-surface at +0x13c8
kona legacy-display: start(original path, disp0)=1
kona legacy-display: isMainDisplay=1
kona legacy-display: start succeeded; registerService deferred (kona-legacy-register=0)
```

判定：

- 只要出现 `installed default-surface at +0x13c8` 且 `start=1`，槽 285 的
  默认 surface 就成立了；
- 若出现 `default-surface factory returned null (region PurpleGfxMem
  unavailable?)`：IOSurfaceRoot 工厂拒绝分配，说明 PurpleGfxMem 区域在
  本板尚未 install/可用；不 panic，下一轮查 IOSurfaceRoot
  `installMemoryRegions()` 的 region 发布；
- 若出现 `default-surface rejected`：factory 返回了对象但几何不符，
  日志会给出实际 w/h/bpr/alloc/fmt；
- 若 `IOSurfaceRoot absent ... kext_loaded=0/1`：服务没发布/class 不对，
  原因会直接打印，不会走到 0x100000 的 panic。

## 7. 改动文件

- `scripts/build-gop-legacy-display.py`：
  - 槽 285 `create_default_fb_surface`（void）加入 override 表；
  - builder 在编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`
    中注入方法实现（原厂 `/opt/UniXNU/...` checkout 不改），并校验
    `0x601e8f8` 表项指向 IOSurface `__TEXT_EXEC`；
  - report 增加 `default_surface` 证据（offset/store/factory/几何）。
- `scripts/LegacyDisplayProbe.cpp`：
  - 新增 `kona_report_surface_root()`，在 start 前打印
    `IOSurfaceRoot present class=... name=... path=...`，缺失时打印原因；
  - 实现 `native_legacy_surface_width/height/stride/allocation/format/planes`
    钩子（读 IOSurface plane 布局），不再全部返回 0。
- `docs/boot-ufs53h/`：生成的 header、original-bindings.S、编译副本、
  build-report.json、反汇编证据；
- `docs/boot-ufs53h.md`、`docs/boot-ufs53h.json`；
- payload：`build-tag=ufs53h`，其余参数不变。

## 8. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- `kona-legacy-register=0` 保持不变，registry 不出现 `NativeLegacyDisplay`；
- family 的 swap/surface 记账是否因此完全消除 0x100000 panic，需要上机
  验证；本实现保证槽 285 失败路径只打印、不 panic。
