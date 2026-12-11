# boot-ufs53k：display probe 延后到 SystemOS/Data 挂载之后，移除 AppleMobileDispH10P，先恢复用户态

ufs53j 的安全闸生效、没有 panic，但 SystemOS mount 失败（errno 16/EBUSY），
共享缓存没挂上，launchd 在 `check_np` 报 ENOMEM。本轮先把 **挂载/用户态** 恢复到
ufs53g 的成功状态：legacy-display probe 不再在 SystemOS mount 之前加载 family/
碰 IOSurfaceRoot；整个 probe 移到 **SystemOS + Data 挂载之后**；并从预链接 roots
移除 `com.apple.driver.AppleMobileDispH10P`（AppleCLCD 平台子类不再加载）。
安全闸保留：surface 装不上时仍然 skip start、不 panic。产出 `boot-ufs53k.img`，
未刷机，`kona-legacy-register` 仍为 0。

## 1. ufs53j 回归的因果

- ufs53j 在 `bsd_autoconf` 的 `native_legacy_display_late_probe()` 里就调用
  `kona_bring_up(false)`，加载 `IOMobileGraphicsFamily` 并创建实例；这个点在
  SystemOS/Data mount 之前。
- `kona_make_disp0()` 用 `IOName=disp0,t8015` 发布 `AppleARMIODevice`；
  `com.apple.driver.AppleMobileDispH10P` 的 personality 正好是
  `IOClass=AppleCLCD`、`IOProviderClass=AppleARMIODevice`、
  `IONameMatch=["disp0,t8015"]`，于是 AppleCLCD 被拉起（日志 instances=1），
  和挂载窗口抢资源，SystemOS mount 出现 EBUSY。
- 因此本轮同时做两件事：**早期不再加载 family**；**移除 H10P**。

## 2. 本轮改动

### 2.1 早期 bsd_autoconf probe 变成 no-op

`scripts/LegacyDisplayProbe.cpp`：

```
native_legacy_display_late_probe(void)
{
    /* bsd_autoconf runs before the SystemOS/Data mounts.  Do not load
     * IOMobileGraphicsFamily or touch IOSurfaceRoot/AppleMobileDispH10P. */
    IOLog("kona legacy-display: early probe deferred until after SystemOS/Data mount\n");
}
```

没有 family 加载、没有 disp0、没有 IOSurfaceRoot 查询。

### 2.2 整个 display probe 移到 Data mount 之后

新增 `patches/xnu/zzz-display-defer.patch`，在 series 末尾应用：

- 从 `load_init_program()` 里、SystemOS mount 之后/Data mount 之前的
  `kona_display_probe()` 调用删除；
- 在 `native_owner_data_prepare()`（Data mount）和 watchdog policy 完成之后、
  `#if CONFIG_MEMORYSTATUS` 之前插入：

```
{
    extern void kona_display_probe(void);

    printf("kona legacy-display: probe after SystemOS/Data mounts\n");
    kona_display_probe();
}
```

- 同时把 `kona_display.c` 里的 `native_legacy_display_probe()` 调到
  `kona_display_audit()` 之前，让 audit 能看到已加载的 family 类。

### 2.3 移除 `com.apple.driver.AppleMobileDispH10P`

`board.toml` 增加：

```
[os_overrides."ios-16.5-20F66".kernel.prelink]
roots = [ ... 原 roots 去掉 com.apple.driver.AppleMobileDispH10P ... ]
```

构建日志的 `emit-prelink-8796.py` 命令行已不再包含
`--root com.apple.driver.AppleMobileDispH10P`；`kernel.json` 的 components
里也没有它（只有 `com.apple.iokit.IOMobileGraphicsFamily` 和
`com.apple.iokit.IOSurface` 等）。family 的 `OSBundleLibraries` 不依赖
H10P（见证据文件），所以移除安全。

### 2.4 地址稳定性

移除 H10P 后，family/IOSurface 的固定预链接地址没有变化：

- family 原厂槽 285 = `0xfffffff004e4ea10`；
- kernel `__ZTV19NativeLegacyDisplay` 槽 285 = `0xfffffff0079d1b84`；
- IOSurface factory 桩 `0x601e8f8` -> `0xfffffff004c900f0`。

与 ufs53i/ufs53j 相同，所以已编译的 display archive（含 region 枚举与安全闸）
仍然有效。

## 3. 事件顺序证据

新镜像的启动日志应出现（按顺序）：

```
bsd_init: ...（boot-progress stage 行）
kona legacy-display: early probe deferred until after SystemOS/Data mount   ← bsd_autoconf，早于挂载，只是声明延后
...
offline owner SystemOS mount ...（本轮应成功；若仍失败，它在 probe 之前，不是 probe 造成）
kona data: mount ... writable=1
kona legacy-display: probe after SystemOS/Data mounts                       ← 本轮新增的顺序标记
kona legacy-display: probe after SystemOS/Data mount (post-mount stage)
kona legacy-display: probe after audit (late archive linked)
...
kona legacy-display: default-surface prepared=...
```

证据文件 `docs/boot-ufs53k/probe-order-evidence.txt` 里包含：

- 构建后的 `kern_exec.c` 中 `probe after SystemOS/Data mounts` 的位置（在
  `Data mount`/watchdog 之后）；
- 早期 probe 的 no-op 源码；
- `kona_display.c` 中 probe 在 audit 之前的顺序；
- roots 覆盖、prelink 命令行无 H10P、`kernel.json` components；
- family/IOSurface 地址不变的证明。

## 4. 期望结果

1. `offline owner SystemOS mount failed` **不再出现**（或至少不再由 display
   probe 造成——probe 现在在它之后才运行）；
2. `kona data: mount ... writable=1` 正常；
3. `load_init_program` 继续，`kona sr: dyld check_np` 不再报 ENOMEM；
   launchd 进入用户态；
4. 之后才看到 `kona legacy-display: probe after SystemOS/Data mounts` 和
   display probe 的 surface/start 日志。若 surface 仍然缺失，安全闸打印
   `default-surface missing; start skipped to avoid panic`，不影响用户态。

## 5. 保留项

- 安全闸保留（surface missing 时 skip start、不 panic）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state` 不写；
- region 运行时枚举、真实 region/空字典创建、getter 校验；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- payload 仍 `kona-legacy-start=1 kona-legacy-register=0`，register deferred。

## 6. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53k.img`** | **`b6513ab8cb8fbda940e87d49561afcee`** | `f38bf798b217c884050eab98b21ee0d7585c2278f343e97807db2811dac47d83` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `90ab4e98478c5f8bfce75aef1892b2c2` | `93da0086ee89144eedccef22cca6cbd245f19ebb73fe2832742a7d87f1c957dd` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `e5686bd35a436bef1db90ccfb9f96451` | `85a7bdead30ef2fc4dbb391308401b92a8a04b8e61d496c5fb8ef529476cd142` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`60c0bfec3c66f6568e47587beff77a6db16c5a8e526ac230e94f4c6c5f17ff61`；显示 archive sha256：
`6f414281aa0432b638f263d7a021bbd85815c57b938ea5532b46f89c3c0421a0`；probe 源 sha256：`f7180c189a80af1729c85a790194ee4f374b9370bf1ebd1651636374c1a2fefb`；编译副本
`build/native-legacy-display/NativeLegacyDisplay.cpp`：`f9bccfc1a11d9f74bab2e0833e5f2678aa7806fcc2956f8e348b1c1b620dffe5`；
payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs53k -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

## 7. 构建命令

```sh
# kernel
UNIXNU_DIAGNOSTIC_AMFI=1 XNU_NATIVE_PAN=1 JOBS=6 UNIXNU_UNIQUE_CHIP_ID=a6cefefc NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/UniXNU kernel -D /opt/in2020/ufs52b-dev \
  --os ios-16.5-20F66 --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y -j 6 --data-ramdisk /opt/in2020/payload/data.dbr

# payload（build-tag=ufs53k）
... /opt/in2020/build-lock.sh /opt/UniXNU payload ... \
  --kernel-arg kona-legacy-start=1 --kernel-arg kona-legacy-register=0 \
  --kernel-arg build-tag=ufs53k

# boot image
flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb -o /opt/in2020/boot/boot-ufs53k.img'
```

## 8. 改动文件

- `scripts/LegacyDisplayProbe.cpp`：早期 `late_probe` 改为 no-op（只打印延后），
  后期 `native_legacy_display_probe` 增加 post-mount 顺序日志；安全闸保留。
- `board.toml`：`[os_overrides."ios-16.5-20F66".kernel.prelink]` 从 roots
  移除 `com.apple.driver.AppleMobileDispH10P`，其余 roots 不变。
- `patches/xnu/zzz-display-defer.patch`（新增）+ `patches/xnu/series`：
  把 `kona_display_probe()` 从 Data mount 之前移到之后，并调整
  `kona_display.c` 的 probe/audit 顺序。
- `docs/boot-ufs53k/`：header、bindings、编译副本、build-report.json、
  probe-order-evidence.txt；
- `docs/boot-ufs53k.md`、`docs/boot-ufs53k.json`；
- payload：`build-tag=ufs53k`，其余参数不变。

## 9. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- `kona-legacy-register=0` 保持不变；
- 目标顺序是“先 SystemOS/Data mount + 用户态，再 display surface”；如果本轮
  挂载恢复但 surface 仍缺失，安全闸会跳过 start，下一轮再处理 region/surface。
