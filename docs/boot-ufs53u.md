# boot-ufs53u：服务发布后调用 IOSurfaceRoot::installMemoryRegions，再 factory

ufs53t 实机显示官方 factory 路径能创建 surface，但 region 表为空（count=0），
查不到 PurpleGfxMem descriptor，memory=0 后释放。ufs53u 不再手工写表，
而是在 post-mount、property-only `vram`/`PurpleGfxMem` 服务 publish 之后，
调用 IOSurfaceRoot 自己的 **installMemoryRegions**（`0xfffffff004c8f278`，
打印 `IOSurfaceRoot::installMemoryRegions()` 的那个函数），然后打印表字段、
按 name 查询 PurpleGfxMem，再走 factory。安全闸保留。未刷机。

## 1. ufs53u 调用与诊断

在 `create_default_fb_surface()` 里、服务发布之后：

1. 打印：
   - `installer=0xfffffff004c8f278`
   - `provider_slot=0xfffffff005fb9ff0`
   - `provider=*provider_slot`（0x6c4d640）
   - `provider_vtable=*provider`
   - `count_before=*(root+0x160)`
2. provider/vtable 非 0 时调用
   `((int(*)(void*))0x4c8f278)(root)`，打印返回；
3. 打印表字段：
   `+0x138 name / +0x148 alias / +0x158 size / +0x160 count / +0x168 installer`；
4. 调 `0x4c90468(root, "PurpleGfxMem")`，打印 descriptor；非空则打印
   base/size（`getPhysicalAddress`/`getLength`），并写入 `kona_region_descriptor`；
5. 若仍为空，解析 provider 的 `vtable[0x68]` 得到 region provider，打印其
   vtable 与 `vtable[0xd0]` 函数指针，以及调用参数
   `(root, dict, name=vram, 0, size=0x400)`；**不实际调用 vtable[0xd0]**，
   避免额外挂死；
6. 之后仍走 factory（`IOSurfaceMemoryRegion=PurpleGfxMem`）、set memory/layout/
   allocate/getters，校验通过才写 `+0x13c8`；失败则安全闸跳过 start。

## 2. 关键边界

`installMemoryRegions`（`0x4c8f278`）是**消费** region 表的函数；表的建立发生在
`IOSurfaceRoot::start` 的 `0x4c8eae0` 区域，那里用
`IORegistryEntry::fromPath("/vram")`。官方记录说 `fromPath` 在两个 plane 都
返回 0；如果 property-only 服务不能让 start 时的表填充 count，installer 会
看到 `count=0` 并直接返回（日志会给出 `count_before/after` 与 lookup）。
所以本轮先验证调用本身不挂死，并记录表/ lookup 的实际值；若仍为 0，下一步
是让 `/vram` 在 IOSurfaceRoot start 之前以正确形式存在，而不是手工写表。

## 3. 预期日志

```
kona legacy-display: name types OSSymbol class=... OSString class=...; factory uses PurpleGfxMem, no table write
kona legacy-display: vram service class=AppleARMIODevice name=vram path=... attached=1 memcount=0
kona legacy-display: PurpleGfxMem service class=AppleARMIODevice name=PurpleGfxMem path=... attached=1 memcount=0
kona legacy-display: region-install installer=0xfffffff004c8f278 provider_slot=0xfffffff005fb9ff0 provider=0xfffffff006c4d640 vtable=0xfffffff005fba100 count_before=0
iOSurfaceRoot::installMemoryRegions()
kona legacy-display: region-install returned 0
kona legacy-display: region-table after count=... name=0x... alias=0x... size=0x... installer=0x...
kona legacy-display: region-install lookup PurpleGfxMem -> 0x...  (或 0)
kona legacy-display: default-surface factory surface=0x... dict_region=PurpleGfxMem
kona legacy-display: default-surface memory descriptor=...
kona legacy-display: default-surface ... getters ...
kona legacy-display: installed default-surface at +0x13c8  (或 safety gate)
```

若 lookup 为 0，会额外打印
`region-install provider[0x68]=... vtable=... vtable[0xd0]=... args=(..., not called)`。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53u.img`** | **`6349fd3c18a48154d3c24e88ffda5219`** | `50aac0a89651c1aa53a9e9c9198d4c077de275417203c17a340e1141122463b4` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `6603d7df9dd8b36282b448f69e11fb34` | `96b4d18f5066a18c90731f79bd529c5f35170f4aaf075e358700e084de433ad1` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `ee7ac81b379a379f4adf32e9b4a253ba` | `71f5d0adfb57c7db6eb3055b6fc88b822daf96901d51d6c7f2fd07907270816a` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`a257d5b6dbb41bdb5e8a01fef2ac56a106c05efdbb4984d085eb8c52132ad69b`；ADT sha256：
`e471dcf2fc1e0b639c9e8b98dda52e4cf82478746267ccde453e36f536deb8ee`；显示 archive sha256：`827c6a8db2532064e72e23c1758b8713c90ecd45396f77f615b9cac7f16e51b1`；probe 源 sha256：
`f7180c189a80af1729c85a790194ee4f374b9370bf1ebd1651636374c1a2fefb`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`725db4162a93cfb04f1e983c8b21630d8f123ec7f4f96b291717114c41a16c39`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs53u -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 保留项

- 安全闸保留（surface 缺失不 start、不 panic）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state`；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- `kona-legacy-register=0`，register deferred；
- AppleMobileDispH10P 仍不在预链接 roots；DT `/vram` 保持移除。

## 6. 改动文件

- `scripts/build-gop-legacy-display.py`：服务发布后调用
  `installMemoryRegions`（`0x4c8f278`），打印 provider/表/lookup/factory；
  不再手工写表；
- `docs/boot-ufs53u/`：header、bindings、编译副本、build-report.json、
  installer-call-evidence.txt；
- `docs/boot-ufs53u.md`、`docs/boot-ufs53u.json`；
- payload：`build-tag=ufs53u`，不含 region-write/install 参数。

## 7. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- 调用 installer 本身应只打印表/返回；若 count=0 则不会进入 provider
  vtable[0xd0]，不会因手工表挂死；
- 若 lookup 仍为 0，下一步是处理 `/vram` 在 IOSurfaceRoot start 之前的
  正确形式，而不是手工写表。
