# boot-ufs53n：移除 DT /vram，post-mount 写 IOSurfaceRoot region 表并调 installer

ufs53l 的 DT `/vram` 节点在 IOSurfaceRoot start 阶段触发 installer，provider
尚未初始化，`x1=0` panic。官方 opi5plus 记录也说 `fromPath("/vram")` 在所有
placement 下都返回 0，正确做法是**直接写 service 的 region 表并调 installer**。
ufs53n 移除 DT `/vram`，在 post-mount 阶段（IOSurfaceRoot start 已跑过、provider
已初始化）写表并调用 installer，然后走原厂槽 285 创建 default surface；失败则
安全闸跳过 start，不 panic。

## 1. 官方偏移与本机 iOS 16.5 偏移

- 官方 opi5plus 记录：`+0x158` name、`+0x168` alias、`+0x178` cache word、
  `+0x180` count、`+0x188` installer。
- 本机 iOS 16.5 反汇编（`0x4c8eae0` 表填充、`0x4c8f278` installer）：
  - `+0x138` = name（`"vram"`，0x410f7ea）
  - `+0x148` = alias（`"PurpleGfxMem"`，0x410f7ef）
  - `+0x158` = size/cache word
  - `+0x160` = count
  - `+0x168` = installer（`0x4c8f278`）
  两者正好相差 **0x20**（不同 IOSurfaceRoot revision 的成员布局）。
- 为避免把官方偏移直接写到本机对象上（会把 size/installer 等字段写坏，
  `+0x188` 在本机是默认 region size，不是函数指针），probe 先打印两套字段，
  按 `+0x188`/`+0x168` 是否指向 IOSurface 代码来**运行时判定布局**：
  - `+0x188` 是 IOSurface 代码指针 → 用官方布局；
  - 否则用本机验证过的 16.5 布局。
  这样既执行官方“写表+installer”的做法，又不会在 16.5 上写错字段。

## 2. ufs53n 的实现

### 2.1 移除 DT `/vram`

`board.toml` 的 `[os_overrides."ios-16.5-20F66".adt.vram.*]` 已移除；
payload ADT 里不再有 `vram` 节点/`0x9c000000` reg。`devicetree.py` 的通用
`vram` 扩展保留但无配置，不会生成节点。

### 2.2 post-mount 写表 + installer

在 `create_default_fb_surface()` 里、`kona_choose_region()` 之前调用
`kona_install_region_table(root)`：

1. 打印 `+0x138/+0x148/+0x158/+0x160/+0x168/+0x178/+0x180/+0x188`、
   `provider_slot=0x5fb9ff0`、`storage=0x6c4d640`、`provider_vtable`；
2. provider vtable 为 0 时打印 `region-table skipped: provider not initialized;
   surface path stays safe`，不写表、不调 installer；
3. 否则按运行时判定的布局写：
   - 16.5：`+0x138="vram"`、`+0x148="PurpleGfxMem"`、`+0x158=0x400`、
     `+0x160=1`、`+0x168=0x4c8f278`；
   - 官方：`+0x158="vram"`、`+0x168="PurpleGfxMem"`、`+0x180=1`、
     `+0x188` 保留原 installer，cache word `+0x178` 保留原值并打印；
4. 打印 `region-table ... installer=0x...` 并调用 installer；
5. 打印 installer 返回。

### 2.3 槽 285 surface

`kona_choose_region()` 在表写入/installer 之后运行；若能 lookup 到
`vram`/`PurpleGfxMem`，字典带 `IOSurfaceMemoryRegion` 走原厂 factory →
set memory → layout → allocate → getters；`w/h/bpr/alloc/fmt` 全部打印，
成功才写 `+0x13c8`。若仍 lookup 不到，打印
`no IOSurfaceMemoryRegion resolved; skipping factory to avoid installer panic`
并返回；安全闸打印 `default-surface missing; start skipped to avoid panic`，
不 start、不 panic。

## 3. 启动日志（预期）

```
kona legacy-display: region-table probe +0x138=... +0x148=... +0x158=... +0x160=... +0x168=... +0x178=... +0x180=... +0x188=... storage=... provider_vtable=...
kona legacy-display: region-table layout=ios16 (...)
kona legacy-display: region-table ios16 wrote name=vram alias=PurpleGfxMem size=0x400 count=1 installer=0xfffffff004c8f278
kona legacy-display: region-table ios16 installer returned 0
kona legacy-display: region candidate vram -> 0x... base=0x9c000000 size=0x2300000
kona legacy-display: selected IOSurfaceMemoryRegion=vram
kona legacy-display: default-surface iosurface=0x... w=1080 h=2376 bpr=... alloc=... fmt=0x42475241 bpe=4 field_off=0x13c8
kona legacy-display: installed default-surface at +0x13c8 (fmt=0x42475241)
kona legacy-display: start(original path, disp0)=1
```

若 provider 尚未初始化：

```
kona legacy-display: region-table skipped: provider not initialized; surface path stays safe
kona legacy-display: no IOSurfaceMemoryRegion resolved; skipping factory to avoid installer panic
kona legacy-display: default-surface missing; start skipped to avoid panic
```

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53n.img`** | **`c444d1c7b8106df308506ef51705280d`** | `01642dd9ffb681e2f823cb7e79bd5dc36d8d00377ec772d4f3f32243c85bc49d` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `80b5d12976eacfe32bff708bdbeb0fa4` | `a49caaec212080ebf4f2aee4617ed1aa8a602f51dc3c8abcc36a294741e9e78a` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `19334e7d18ed132da8ba7b537d6ee17c` | `f75373b4b3b3f1fc04a04a6a50da9d57c4121a2ed79a84de85a0f4b2825f735b` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`05bef8d83da86baeebc70139b8ef34c8b835c04220e5593ec44592ab7d8d6e8a`；ADT sha256：
`4b492237d88fdb649e6a8aea43e85fe906fe5dd796a0d62b796b667cd91c3179`；显示 archive sha256：`a3063bcf800f372211cb25f8b39c541ff2b099a8a7e330949cc7f443e9a4545b`；probe 源 sha256：
`f7180c189a80af1729c85a790194ee4f374b9370bf1ebd1651636374c1a2fefb`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`116d1fe8669ce8381ed06ce57f74a91803920053f65b7b4443394415b02e732b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs53n -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

## 5. 保留项

- 安全闸保留（surface 缺失不 start、不 panic）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state`；
- region 枚举、getter 校验、`+0x13c8` 写入；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- `kona-legacy-register=0`，register deferred；
- AppleMobileDispH10P 仍不在预链接 roots。

## 6. 改动文件

- `board.toml`：移除 `[os_overrides."ios-16.5-20F66".adt.vram.*]`；
- `scripts/build-gop-legacy-display.py`：新增 `kona_install_region_table()`，
  双布局运行时判定、provider vtable 检查、写表并调用 installer；
- `docs/boot-ufs53n/`：header、bindings、编译副本、build-report.json、
  layout-evidence.txt；
- `docs/boot-ufs53n.md`、`docs/boot-ufs53n.json`；
- payload：`build-tag=ufs53n`，其余参数不变。

## 7. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- `kona-legacy-register=0` 保持不变；
- 本版先按官方意图写表+installer；provider 未初始化时安全跳过，不 panic。
  若 installer 后 lookup 仍失败，日志会给出 provider/layout 细节，下一轮按
  官方 provider 形态继续。
