# boot-ufs53w：根 /vram 已让 start 填表 count=1；删除手工 installer，直接走 factory

ufs53v 实机证明 ADT 根 `/vram` 生效：`fromPath("/vram", gIODTPlane)` 返回
`IODeviceTree:/vram@9C000000`（class `IOPlatformDevice`，name `vram`），
`count_before=1`——**IOSurfaceRoot::start 自己已经把 region 表填好**
（name=`vram`、alias=`PurpleGfxMem`、size=0x400）。随后我们手工调
`installMemoryRegions` 返回 0 并挂死，这一步是多余的。ufs53w 删除手工
installer 调用和任何表写入，保留只读打印，直接走原厂 factory + getters +
family `+0x13c8`。未刷机。

## 1. ufs53v 的关键证据

```
fromPath /vram DT=0xfffffff61659d200 path=IODeviceTree:/vram@9C000000
  class=IOPlatformDevice name=vram; service=0
region-install installer=… count_before=1
region-install returned 0
region-table after count=1 name=0x410f7ea(vram) alias=0x410f7ef(PurpleGfxMem) size=0x400
（之后无输出）
```

- ADT 根节点被 platform expert 实例化成 `IOPlatformDevice`，路径
  `/vram@9C000000`，DT plane 可见；
- start 自己填表 count=1，name/alias 是原厂 `__TEXT` 字符串；
- 手工 `installMemoryRegions` 是消费表且挂死，必须删除。

## 2. ufs53w 改动

- 保留 ADT 根 `/vram` 节点（关键）；
- **删除** `installMemoryRegions` 调用和表写入；
- 保留只读打印：
  - `count_before/after`、`+0x138/+0x148/+0x158/+0x160/+0x168`；
  - `0x4c90468(root,"PurpleGfxMem")` lookup；
  - provider vtable[0x68]/[0xd0] 参数（不调用）；
- 服务发布后直接：
  - factory `0x4c900f0(root, 0, dict{IOSurfaceMemoryRegion=PurpleGfxMem})`；
  - **post-factory lookup** PurpleGfxMem（只读）；
  - set memory（如果有 descriptor）/layout/allocate；
  - getters 校验 w/h/bpr/alloc/fmt/bpe；
  - 通过才写 family `+0x13c8`；
- 之后 probe 走 `attach/start`；失败则安全闸跳过 start，不 panic；
- stop/start 兜底仍由 `kona-surface-restart` 门控，默认 0。

## 3. 预期日志

```
fromPath /vram DT=0x... path=IODeviceTree:/vram@9C000000 class=IOPlatformDevice name=vram; service=0
region-install installer=0xfffffff004c8f278 ... count_before=1
region-install manual call removed; using the start-filled table (count_before=1)
region-table after count=1 name=0x410f7ea alias=0x410f7ef size=0x400 installer=...
region-install lookup PurpleGfxMem -> 0x...  (是否非 0 取决于 factory 是否已建 region)
default-surface factory surface=0x... dict_region=PurpleGfxMem
factory-time lookup PurpleGfxMem -> 0x...
default-surface memory descriptor=0x...
default-surface layout=1
default-surface iosurface=... w=... h=... bpr=... alloc=... fmt=0x42475241 bpe=4
installed default-surface at +0x13c8
default-surface prepared=1
start(original path, disp0)=1
```

目标：`lookup PurpleGfxMem` 非 0、`prepared=1`、`start=1`，registry 出现实例。
若 factory 仍无 descriptor，post-factory lookup 会给出 0，并保留安全闸；
下一步再分析 factory 内部 installer 的 provider 时序。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53w.img`** | **`8a296ea8655e8217e0a46b4e829555b1`** | `e54cc1be6b8b8ca52f06d5e3d411cd3fd24cc3e64eae4d47ed4989daa098110d` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `c0437215ec433c1e0457ab2e92f0e593` | `fa9daf091d1790655e2691becce2afaaa8970b5ff6a5a219283584ccb9fbc941` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `9a8c47fba8dc5d762baefdc971ab0862` | `62edc3e5c5f44a3dcd5e651306eca1fe00d41c6bd4ecc2c5b36ac8c72dfc5548` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`4d7a138002e12bbc33cb5f2e1ed561d8c25970917d083c4d970108c5ee0d4a57`；ADT sha256：
`3eb408d4595b84baef2f38c16da281631beb9190c843c4a8da8b48e0979f1cae`；显示 archive sha256：`36bdb7d922614390b2ff7247f022fd012c734dc47bfb76ebfa44008d8ac9c75c`；probe 源 sha256：
`f7180c189a80af1729c85a790194ee4f374b9370bf1ebd1651636374c1a2fefb`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`d3ea417576a7a0f7372236446c964c721b571708b3f0808f1bc4a42926534cd2`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs53w -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 保留项

- 安全闸保留（surface 缺失不 start、不 panic）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state`；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- `kona-legacy-register=0`，register deferred；
- AppleMobileDispH10P 仍不在预链接 roots。

## 6. 改动文件

- `scripts/build-gop-legacy-display.py`：删除手工 `installMemoryRegions`
  调用；保留只读表/lookup 打印；加 post-factory lookup；factory/getters/
  `+0x13c8` 保留；
- `board.toml`：根 `/vram` 节点保留；
- `docs/boot-ufs53w/`：header、bindings、编译副本、build-report.json、
  factory-path-evidence.txt；
- `docs/boot-ufs53w.md`、`docs/boot-ufs53w.json`；
- payload：`build-tag=ufs53w`。

## 7. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- 删除手工 installer 后，factory 内部会走它自己的 region 安装；若仍无
  descriptor，post-factory lookup/日志会给出证据。
