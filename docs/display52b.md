# boot-ufs52b：修正基线 + ignition skip 参数 + 显示诊断（IN2020 / iOS 16.5）

本文件记录 **boot-ufs52b**：修掉 ufs52 实机上“没有 `kona ignition: skip sysctl`、
心跳停在 `last_syscall=202`”的问题，并把显示探针的字符串改成要求的 `kona display:`。
**未刷机、未动 userdata 持久区。**

## 1. 基线核对与真正原因

任务怀疑 ufs52 树缺 `zzz-ufs48-ignition-owner.patch`。核对结果：**不成立**。
ufs52 的树就是 `dbfdd8b`（boot-ufs51），完整 series 已包含：

```
$ git show dbfdd8b:patches/xnu/series | grep -E 'ufs48|ufs50|ufs51'
192:zzz-ufs48-ignition-owner.patch
205:zzz-ufs50-cryptex-open.patch
210:zzz-ufs51-data-mount.patch
```

并且 ufs52 的 kernel.macho 里本来就有 `kona ignition: skip sysctl` 字符串（见下）。
真正缺的是 **启动参数 `kona-skip-ignition=1`**：`zzz-ufs48` 的跳过分支只有在
`PE_parse_boot_argn("kona-skip-ignition")==1` 时才打印并返回 ENOENT；ufs52 用的是
`configs/diagnostic.toml`，其中没有该项，所以又走回 `security.mac.img4.ignition_blob`
失败路径，dyld 起不来。

ufs52b 的修正：

1. 基线仍取 `dbfdd8b`（完整 series，含 ufs48/50/51），在新工作树
   `/opt/in2020/ufs52b-dev`（分支 `ufs52b-dev`）上只追加显示补丁；
2. `build payload` 显式加 `--kernel-arg kona-skip-ignition=1`（并 `build-tag=ufs52b`）；
3. 显示探针所有打印改为 `kona display:` 前缀，满足要求的字符串检查。

## 2. 四个字符串的本地证据（`strings`/`grep`）

```
$ strings -a out-ufs52b/.../kernel/kernel.macho | grep -E \
    'kona ignition: skip sysctl|kona data: mount|kona carrier: select|kona display:'
kona ignition: skip sysctl %s -> ENOENT (hit %d)
kona data: mount dev=%#x path=%s writable=%d fstype=%s uuid=%s stage=%d
kona data: mount FAILED errno=%d (continuing, diagnostic)
kona carrier: select root=%s cache=%s dir=%s alt=%s file=%s
kona display: boot_args.Video base=0x%llx w=%u h=%u stride=%u depth=%u rotate=%u display=%u
kona display: PE_state.video base=0x%llx w=%lu h=%lu rb=%lu depth=%lu display=%lu
kona display: provider class=IOMobileFramebufferLegacy lookup=deferred (8796 ABI audit pending)
kona display: provider publish=no (refusing the iPadOS 17 ABI without the 8796 audit)
kona display: color-bar test pattern painted at 0x%llx (%ux%u stride=%u, %llu bytes)
kona display: framebuffer geometry unusable; test pattern skipped
kona display: framebuffer map failed (%llu bytes); test pattern skipped
kona display: backlight=ABL level retained (AMS678UW01 MIPI DCS 0x51 needs the DSI transport)
```

四项全部 FOUND：`kona ignition: skip sysctl`、`kona data: mount`、
`kona carrier: select`、`kona display:`。

payload 的 `kernel_args`（payload.json）：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1
cs_debug=1 kona-skip-ignition=1 build-tag=ufs52b -v debug=0x14e -no_slto_panic
kt_fixed_zones=120 disable-watchdogd=1 kextlog=0xfff native-ufs-root=1 pmgr=2
qcom-usb-debug=1 kona-publish-reverse=1
```

## 3. 构建（锁 + 指定环境 + 2820 trust cache）

```sh
cd /opt/in2020
UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 XNU_NATIVE_PAN=1 UNIXNU_DIAGNOSTIC_AMFI=1 NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/UniXNU kernel \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52b -j 6 --data-ramdisk /opt/in2020/payload/data.dbr

UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 XNU_NATIVE_PAN=1 UNIXNU_DIAGNOSTIC_AMFI=1 NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/UniXNU payload \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52b -j 6 \
  --data-ramdisk /opt/in2020/payload/data.dbr \
  --trust-cache /opt/in2020/boot/ufs50-trustcache.v2 \
  --uefi /opt/in2020/uefi-instantnoodlep \
  --kernel-arg kona-skip-ignition=1 --kernel-arg build-tag=ufs52b

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52b --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52b.img'
```

## 4. 四个 md5

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52b.img`** | **`88913b82aa15de9b6a44a87e30f891d8`** | `16ee5c040312f13f50f62497761ba977415fccb54858a72bc2087098420a77ad` |
| `out-ufs52b/.../kernel/kernel.macho` | `208a6859887b1132fde18c20ad1ec303` | `f688985be69df399936deab956d2eeabdb06bcf71fd0356721b35330c20102b8` |
| `out-ufs52b/.../payload/payload.img` | `dd5cbedac5d6520a6745158cb4193731` | `eda7ff72cb715e193064e2f5983588ec636bd8feeaf339386191c9d1e0e46759` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 报告：139,321,344 B、`fd_sha256=b5ed8475…`（RELEASE）、
`dtb_sha256=d4d09598…`、`ramdisk_bytes=134217728`、
`image_sha256=16ee5c04…`。

## 5. 彩条是否真的画到屏幕上

`kona_display_probe()` 的调用点：`load_init_program()` 里，SystemOS/Data 挂载完成、
`kona_kprintf_enable_after_mount()` 之后，`kona_cs_prepare_caches()` 之前：

```
	{ extern void kona_display_probe(void); kona_display_probe(); }
	kona_cs_prepare_caches();
```

这个点位于 **exec/ignition sysctl 之前**，所以即使 ufs52（缺 skip 参数）在
`security.mac.img4.ignition_blob` 卡住，探针也应已执行：映射
`boot_args->Video`（0x9c000000，1080x2376，stride 4320）并整屏写 8 条色带。
52b 加上 `kona-skip-ignition=1` 后，ignition 跳过、dyld 继续，彩条会保留到
console/用户态画面接管为止。

上机确认项：

1. [ ] 串口与屏幕出现 `kona display: boot_args.Video base=0x9c000000 w=1080 h=2376 stride=4320 depth=32 rotate=0 display=1`；
2. [ ] 屏幕出现 8 条竖彩条（白/黄/青/绿/品红/红/蓝/黑）；
3. [ ] 串口出现 `kona ignition: skip sysctl security.mac.img4.ignition_blob -> ENOENT (hit N)`；
4. [ ] 串口出现 `kona carrier: select …` 与 `kona data: mount … writable=1 … uuid=EBCC2299…`；
5. [ ] 之后 boot task 继续（backboardd 仍会因无 display provider 而受限，provider 需 8796 ABI 审计）。

## 6. 改动文件/行

- `/opt/in2020/ufs52b-dev/patches/xnu/zzz-display52.patch`（新增；`kona_display.c` 探针 + 彩条，字符串前缀 `kona display:`）
- `/opt/in2020/ufs52b-dev/patches/xnu/series`（末行 +5 行，`zzz-display52.patch`）
- `/opt/in2020/ufs52b-dev/docs/display52b.md`（本文件）
- `/opt/in2020/ufs52b-dev/docs/boot-ufs52b.json`（boot 报告）

未动 `drivers/KonaUfs`、`zzz-rootauth-bypass`、`zzz-exec-diag`、`zzz-mount-diag`、
`zzz-shared-region-diag`、`zzz-cryptex-probe`、`zzz-systemos-mount`、dyld 诊断与
board 的 `kona-*`/`native-ufs-*`；未刷机，Data 仍是 volatile seed。
