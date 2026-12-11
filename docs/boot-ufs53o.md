# boot-ufs53o：只写 region 表不调 installer，验证字段与用户态

ufs53n（`c444d1c7`）实机在 `IOSurfaceRoot::installMemoryRegions()` 日志后挂死，
`+0x168=installer`、`+0x188=0x40000000`（默认 region size，不是函数指针）、
`+0x180` 是别的指针。本轮先离线逐字确认表布局/单位，再把 installer 用
payload 参数 `kona-region-install=0/1` 门控；ufs53o 默认 **0，只写表+打印**，
确认系统仍能进用户态、`check_np OK`。未刷机。

## 1. 离线结论（本机反汇编为准）

### 1.1 region 表布局（iOS 16.5）

`0x4c8eae0` 的表填充逐字：

```
count = [this+0x160]
name  = [this+0x138 + count*8]   ; "vram" (0x410f7ea)
alias = [this+0x148 + count*8]   ; "PurpleGfxMem" (0x410f7ef)
size  = [this+0x158 + count*4]   ; cache/flags word
count++
installer = [this+0x168] = 0x4c8f278
```

- 入口数组是**内联三数组**，不是单独 entry 指针：
  - `+0x138` name 指针数组（8 字节步长）
  - `+0x148` alias 指针数组（8 字节步长）
  - `+0x158` size/cache word 数组（4 字节步长）
  - `+0x160` count（u32）
  - `+0x168` installer 函数指针
- 官方 opi5plus 的 `+0x158/+0x168/+0x178/+0x180/+0x188` 与本机正好差
  `0x20`；本机 `+0x188=0x40000000` 是默认 region size（1 GiB），
  `+0x180` 是别的字段（实机是 0x...e878），都不是这张表。
- **size=0x400 不是字节数**：provider create `0x4c8d898` 在 `0x4c8d924`
  执行 `and w8, w21, #0xf00`，再存到 `+0x58`，即 installer 的 `w5`
  是 **cache/flags word**；0x400（bit 10）是合法值。真正的 region 范围
  由 provider 按 name（"vram"）去找；表的 size 字不是物理字节数。

### 1.2 installer 与挂死点

- `0x4c8f278` 本身没有 lock/timeout：打印头部、读 count、取 provider、
  `[provider]->vtable[0x68]` 新建 region provider，然后逐 entry
  `[regionProvider]->vtable[0xd0](root, dict, name, 0, size)`，成功调
  `0x4c902d8`。
- `provider->vtable[0x68] = 0x4c8d794`，新建 0x60 字节对象，vtable
  `0x5fba010`。
- `regionProvider->vtable[0xd0] = 0x4c8d898`（create）：
  - `0x4c8d8bc` 调 `[0x5fba188+0x88]`（0x4c8e0c4）做可用性检查；
  - `0x4c8d8d8/0x4c8d8e4` 建 memory 对象；`0x4c8d910` 取 name；
  - `0x4c8d924` 把 `w21 & 0xf00` 存为 cache word；
  - `0x4c8d94c` 创建 mapping，`0x4c8d9a0` 建 `IORangeAllocator`，然后
    `0x4c8da04` 返回，**方法本身没有 wait**。
- 挂死发生在 `installMemoryRegions()` 头部日志之后，最可能在
  provider create 的 memory mapping / `0x4c902d8` 或后续 provider 等待；
  不是 installer 的循环条件（count=1 不会循环等待）。本版先不调用它。

## 2. 确定安全的写表值

| 字段 | 偏移 | 值 |
| --- | --- | --- |
| name | +0x138 | `"vram"` 指针（0x410f7ea） |
| alias | +0x148 | `"PurpleGfxMem"` 指针（0x410f7ef） |
| size/cache | +0x158 | `0x400`（cache/flags，不是字节） |
| count | +0x160 | `1` |
| installer | +0x168 | `0x4c8f278` |

调用前必须满足：provider storage `0x6c4d640` 非 0、其 vtable
（`0x5fba100`）非 0、installer 指针非 0；本版只检查并打印，不调用。
**不要**写官方 `+0x158/+0x168/+0x178/+0x180/+0x188`，在本机会覆盖
size/其他字段并把 `+0x188` 当成函数指针。

## 3. ufs53o 实现

- `board.toml` 保持无 DT `/vram`；
- `create_default_fb_surface()` 在 `kona_choose_region()` 之前调用
  `kona_install_region_table(root)`：
  1. 打印 `+0x138/+0x148/+0x158/+0x160/+0x168/+0x178/+0x180/+0x188`、
     provider storage/vtable；
  2. provider vtable 为 0 时打印 `region-table skipped`，不写不调；
  3. 写本机 16.5 表（name/alias/size=0x400/count=1/installer=0x4c8f278）；
  4. 打印 `region-table now` 与 `entry bytes`（name/alias/size/count/installer）；
  5. 解析 `kona-region-install`，默认 0：打印
     `region-table installer gated off (kona-region-install=0); table written only`
     并返回，不调用 installer；
  6. 只有 `kona-region-install=1` 才调用 installer 并打印返回。
- 之后 `kona_choose_region()` 若仍为 0，打印
  `no IOSurfaceMemoryRegion resolved; skipping factory to avoid installer panic`，
  安全闸打印 `default-surface missing; start skipped to avoid panic`，不 start。
- payload 参数：`kona-region-install=0`（默认）。

预期日志：

```
kona legacy-display: region-table probe +0x138=... +0x148=... +0x158=... +0x160=... +0x168=... +0x178=... +0x180=... +0x188=...
kona legacy-display: region-table layout=ios16 (...)
kona legacy-display: region-table now +0x138=... +0x148=... +0x158=... +0x160=... +0x168=...
kona legacy-display: region-table entry bytes name[...]=... alias[...]=... size[...]=... count[...]=... installer[...]=...
kona legacy-display: kona-region-install=0 (present=1)
kona legacy-display: region-table installer gated off (kona-region-install=0); table written only
kona legacy-display: no IOSurfaceMemoryRegion resolved; skipping factory to avoid installer panic
kona legacy-display: default-surface missing; start skipped to avoid panic
```

用户态应继续 `check_np OK`，不会出现 `installMemoryRegions()` 挂死。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53o.img`** | **`17931f3c817e438a64fc432548deef37`** | `946fb859d972f413f37774975353411db8cacf8c8c79a1b2a174d3d25011366a` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `c4dc60d0ecc87960f2ff24a12f1a35c0` | `7814787474289679a1594fa2e8d2690d9fd890349f55226c2f794e8c4e04188b` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `f84ed925900aae371cae0feec30497ae` | `7c550ff03c1330d601b551b6bf65d277075805515a0bb23c4bed711af71b0dc8` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`36298dc218e75321c52a99a27c539e1af587a7322e4ee867c1b30e007abac34d`；ADT sha256：
`b752a90a9bd8fbdca5784da20e3d4ac76dd1744803697c161a911a11701ae16a`；显示 archive sha256：`1a4889e8ff17ef55b98dc9a12bcda17fc47158206a9923ba424a33c9e59b23aa`；probe 源 sha256：
`f7180c189a80af1729c85a790194ee4f374b9370bf1ebd1651636374c1a2fefb`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`c04fe604305d24a0dd15e2835c9d72c060f6207099b958be4e2735f65b808e7d`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 kona-region-install=0 build-tag=ufs53o -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

## 5. 保留项

- 安全闸保留（surface 缺失不 start、不 panic）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state`；
- region 枚举、getter 校验、`+0x13c8` 写入；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- `kona-legacy-register=0`，register deferred；
- AppleMobileDispH10P 仍不在预链接 roots；
- DT `/vram` 保持移除。

## 6. 改动文件

- `scripts/build-gop-legacy-display.py`：`kona_install_region_table()` 增加
  `kona-region-install` 门控、`region-table now`/`entry bytes` 打印；
- `docs/boot-ufs53o/`：header、bindings、编译副本、build-report.json、
  installer-analysis.txt；
- `docs/boot-ufs53o.md`、`docs/boot-ufs53o.json`；
- payload：`build-tag=ufs53o`、`kona-region-install=0`，其余参数不变。

## 7. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- 本版只写表不调 installer；下一轮按 `kona-region-install=1` 再验证
  installer 的挂死点（provider mapping/0x4c902d8）。
