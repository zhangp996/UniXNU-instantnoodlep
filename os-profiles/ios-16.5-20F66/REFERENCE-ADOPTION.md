# 参考镜像前段采纳记录（2026-12-10）

本文件是设备仓侧的简短清单；完整技术记录（参考 FV 39 个 FFS 的 GUID/大小/PE
sha256、参考 MemoryMapLib 46 条区域、逐条对比、trust cache 转换细节）在核心仓
`UniXNU/profiles/os/ios-16.5-20F66/REFERENCE-ADOPTION.md`。

## 采纳

- **MemoryMapLib 的 DDR 表**：换成参考 SEC 表里 33 条 DDR 区（含
  `Display Reserved` 0x9C000000/0x2300000、`UEFI FD` 0x9E400000/4 MiB、
  `DXE Heap` **0x9E800000..0x9F000000（8 MiB）**、`Free High`、`Free Tail`、
  `RAM Bank 2` 0xC0000000/3 GiB、`RAM Bank 3` 0x180000000/4 GiB）。
- **窗口**：`[payload.adt] owned_memory_size = "0x100000000"`（4 GiB），
  即参考 ADT 的 `darwinboot-memory-size`；旧的 256 MiB 依赖已删除的本地
  `Kernel` 区。
- **删除的自加区域**：`Kernel`(0xA0000000/256 MiB)、第二份 `DXE Heap`
  (0xB0000000/69 MiB)，以及参考没有的 `MPSS EFS`/`TZApps Reserved`/
  `PIL Reserved`/`Sched Heap`/`FV Region`/`ABOOT FV`/`SEC Heap`/
  `MMU PageTables`/`Log Buffer`/`Info Blk`/`DBI Dump`。
- **DarwinBoot 本地诊断**：+199/-18 全部撤回，子模块回上游 `59fcf5d`；
  实测撤回前后的 PE 都是 40,960 B / `d8cff122…`（旧 boot-audit 里本来就没有
  这批补丁）。参考 PE 22,016 B / `686f72d7…` 是更早的上游特性集，字节级一致
  列为遗留（需同时回退 loader app 或拿到确切提交）。
- **trust cache**：16.5 的 Apple v2 裸格式不再由 DarwinBoot 特殊接受，改在
  payload 侧转成 fileset 容器（`scripts/unixnu/payload.py::fileset_trustcache`）：
  66,265 B IMG4 → 66,248 B fileset，sha256
  `96f873df1f5b6b39dbc15d23f8ac04585f7c8c7fce687e80c0ff458951737edb`。

## 保留

- 身份：`iPhone10,3` / `D22`，不照搬参考的 iPad7,1/J120。
- RAMDisk 是 dense（`packed_data_ramdisk=false`），ADT 槽位用 `RAMDisk`
  而不是参考的 `PackedRAMDisk`；DarwinBoot 两者都认，语义等价。
- 不写 `GpuAddon` 占位符（没有 addon 文件；照抄会被 DarwinBoot 拒绝）。
- 设备侧 IMEM 与 MMIO/TLMM 窗口（内核前驱动需要），参考没有这些条目。
- 参考的 39 个驱动全在；本设备另有 16 个（USB/AdvancedLog/RamManager/ACPI/
  BDS-UI/开机图），属于内核前设备驱动。

## 产物

- `/opt/in2020/boot/boot-refpre.img`：139,321,344 B，
  md5 `ea2cd53394edd192b87e4956f702a346`，
  sha256 `50bb89e12b85dcf43d862568bd078b9bd65086b15871e4263e98e34c83bef7b8`。
- FD：4,194,304 B，sha256 `e0f943ca17754a3ad96716ce7dd35b9e7a778accff109125cef2b71846bafee4`。
- boot.json：`ramdisk_address 0x2400000`、`dtb_address 0x1f00000`、
  `size_mib 128`、`header_version 2`、`shim_bytes 112`、`reproducible=true`。
