# boot-ufs53m：定位 /vram installer panic，region 未解析时不再进 factory，保证不 panic

ufs53l（`af4606c7`）实机上 `/vram` 进了 ADT，但 IOSurface.kext 在安装 region 时
panic：`pc 0xfffffff004c8e1f0, lr 0xfffffff004c8db90, x1=0`。本轮离线做了地址级
定位，结论是 **provider/writer 尚未初始化就处理了 `/vram` region（cause c）**，
不是缺 `reg`/`device_type`，也不是单纯节点类不对。ufs53m **保留 `/vram` 节点**，
但在 region lookup 返回 0 时**跳过 factory**，因此不会进入 installer/logger 路径；
安全闸继续在 surface 缺失时跳过 start。未刷机。

## 1. 地址级定位

### 1.1 pc 0x4c8e1f0：属性设置 trampoline

`0x4c8e1e8` 是一个小 helper：

```
0x4c8e1e8  ldr x2, [x0, #0x20]   ; region name
0x4c8e1ec  cbz x2, 0x4c8e20c
0x4c8e1f0  ldr x8, [x1]          ; x1 = writer/provider object; x1=0 -> panic
0x4c8e1f4  ldr x3, [x8, #0x100]
0x4c8e1f8  ...   x1 = 0x410f65d
0x4c8e208  br  x3                 ; [x1]->vtable[0x100](x1, "Name", name)
```

`0x410f65d` 是 `"Name"`。也就是说它在给 **x1 对象** 设置 `Name` 属性；
panic 时 x1=0。

### 1.2 lr 0x4c8db90：哪个函数在调用它

`0x4c8db58` 是 region 的 logger，使用 `Size`（`0x410f61c`）、
`Allocated`（`0x410f621`）、`Free`（`0x410f62b`），并通过
`0x4c8dcac` 输出。它在 `0x4c8db8c` 处调用函数指针
`0x5fba230`：

```
0x5fb a230 -> 0x4c8e1e8
```

即 logger 调 helper，helper 再对 x1 设置 `Name`；x1 是 logger 的第二个参数
（writer/provider）。panic 的 `lr=0x4c8db90` 正是这次调用的返回地址。

### 1.3 installer 0x4c8f278 和 provider

`0x4c8f278` 的 installer：

```
x20 = *(0xfffffff005fb9ff0)       ; provider
x21 = *(0xfffffff005fb9710)       ; "IOSurfaceMemoryRegion"
x22 = [x20]->vtable[0x68]()       ; region provider
x23 = OSNumber(1)
x24 = OSSymbol(region name)
[x23]->vtable[0x100](x23, x21, x24) ; dict[IOSurfaceMemoryRegion] = name
[x22]->vtable[0xd0](x22, root, x23, name, 0, size)
```

静态镜像里：

```
0xfffffff005fb9ff0 -> 0xfffffff006c4d640
0xfffffff006c4d640 -> 0x0
```

`0x6c4d640` 的对象在静态镜像里 vtable 为 0，说明它是**运行时由
IOSurfaceRoot start 初始化**的 provider/全局对象。`/vram` 节点让 region 表里
出现 vram/PurpleGfxMem，但 installer/logger 在 provider 还没设置好时被调用，
所以传给 logger 的 x1=0，最终在 `0x4c8e1f0` 空指针。

## 2. panic 原因判定

- **不是 (a) 节点类**：`/vram` 由 `IORegistryEntry::fromPath("/vram")` 找到，
  它的 `reg`/`device_type`/`compatible` 都在；plain ADT 节点本身不是
  `IOService`，但 immediate fault 不是“cast 失败”，而是 writer=0。
- **不是 (b) 缺属性**：`reg` 16 字节、`device_type`/`compatible="vram"` 都已生成；
  缺的是 **provider 对象**。
- **是 (c) provider/顺序**：provider 全局 `0x5fb9ff0`/对象 `0x6c4d640` 在
  静态镜像是 0，运行时才由 IOSurfaceRoot start 填充；`/vram` 的 region 在其
  之前被 install/logger 处理，x1=0。

## 3. ufs53m 的修复

保留 `/vram` 节点（它是 range 描述，下一轮还要用），但在
`create_default_fb_surface()` 里：

```c
const bool haveRegion = kona_choose_region(root);
...
if (!haveRegion) {
    IOLog("kona legacy-display: no IOSurfaceMemoryRegion resolved; "
          "skipping factory to avoid installer panic\n");
    return;
}
```

即 **region lookup 为 0 时不调用 factory**，自然不会进入 installer/logger 的
panic 路径。probe 仍然：

1. 打印 region 枚举（名称、descriptor、base/size）；
2. 打印 factory 的 w/h/bpr/alloc/fmt（只有 region 解析成功才会走到）；
3. 打印 `+0x13c8` 是否写入；
4. surface 缺失时安全闸打印 `default-surface missing; start skipped to avoid panic`
   并跳过 start。

本版日志预期：

```
kona legacy-display: region candidate vram -> 0
kona legacy-display: region candidate /vram -> 0
kona legacy-display: region candidate PurpleGfxMem -> 0
kona legacy-display: no IOSurfaceMemoryRegion resolved; skipping factory to avoid installer panic
kona legacy-display: default-surface prepared=0
kona legacy-display: default-surface missing; start skipped to avoid panic
```

没有 panic。

## 4. 要真正拿到 region，installer 到底要什么

`installMemoryRegions`（`0x4c8f278`）需要：

1. **根节点 `/vram`**（`fromPath`），16 字节 `reg = <0x9c000000 0x2300000>`
   （root `#address-cells=2/#size-cells=2`），`device_type`/`compatible="vram"`。
2. **provider 对象**：`0x5fb9ff0` 指向的全局对象，必须在 `/vram` region
   被处理**之前**初始化。它的 `vtable[0x68]` 返回 region provider，
   region provider 的 `vtable[0xd0]` 执行 `(root, dict, name, 0, size)`。
3. 若 provider 必须是 `AppleARMIODevice`：
   - `IOProviderClass=AppleARMIODevice`；
   - `IODeviceMemory`/`reg` 覆盖 `0x9c000000/0x2300000`；
   - `IOName` 不要用 `disp0,t8015`（避免 AppleMobileDispH10P/AppleCLCD）；
   - 在 `IOSurfaceRoot::start`/`installMemoryRegions` **之前** publish+start。
4. 时序：我们的 `disp0` 在 SystemOS/Data 挂载之后才创建，晚于
   IOSurfaceRoot 的 start；所以它不能直接当 `/vram` 的 provider。要么把
   region install 延后，要么在更早的阶段创建 provider。

## 5. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53m.img`** | **`419934dd4eb20ed39229fc352d652a17`** | `f2a2681907367011a83ab982cee6e8d98f86061ded531865dcda360373abc9d4` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `43f93c7db6cd323a7503bb88aaf80d40` | `213ae6d2177a0ac02d36aae1cccb4ad2e5b67de765ef60746ca0455a394e3a9c` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `073411a96212645b7427722fe3a40103` | `b40a0f1782ca8d35634151ad0ad07f17b84c2c40c60413167fddd6d014a8a66f` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`69d4354e9b03daf43cdedd8a3c9f9657344e72c4370ce7aec20620e412134c5a`；ADT sha256：
`e8b65404c59bc3702b5ac3e6a7d347c9a20983d2bb1d0e826b5fa48ee1499cbb`；显示 archive sha256：`28f4a6ac2d42918e5839d7cc05adcc54d7020f395f6741a9c12695760d203e3b`；probe 源 sha256：
`f7180c189a80af1729c85a790194ee4f374b9370bf1ebd1651636374c1a2fefb`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`37dfa9e2c287f7b46a50a9623d8a9a6dc19d0a9844d7a720a0b84e983813cfc0`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs53m -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

## 6. 保留项

- 安全闸保留（surface 缺失不 start、不 panic）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state`；
- region 枚举、真实 region/空字典创建、getter 校验（有 region 时仍走原流程）；
- `/vram` ADT 节点（ufs53l 的 devicetree/board 改动保留）；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- `kona-legacy-register=0`，register deferred；
- AppleMobileDispH10P 仍不在预链接 roots。

## 7. 改动文件

- `scripts/build-gop-legacy-display.py`：region lookup 为 0 时跳过 factory，
  打印 `skipping factory to avoid installer panic`；
- `docs/boot-ufs53m/`：header、bindings、编译副本、build-report.json、
  panic-evidence.txt；
- `docs/boot-ufs53m.md`、`docs/boot-ufs53m.json`；
- payload：`build-tag=ufs53m`，其余参数不变；
- `/vram` ADT 与 `devicetree.py` 的 ufs53l 改动保持不变。

## 8. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- `kona-legacy-register=0` 保持不变；
- 本版先保证不 panic；真正 region 需要按第 4 节 provider 清单在
  IOSurfaceRoot start 之前提供 provider，或把 region install 延后。
