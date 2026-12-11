# boot-ufs53p：去掉 registry properties dump，写表开/installer 关，回到用户态基线

ufs53o 的写表成功，但随后在 probe 的 `properties=<dict ID="0">` dump 之后挂死，
连 `check_np` 都没到。本轮移除 `OSSerialize`/`serializeProperties` 的属性 dump，
只保留 class/name/path；写表保留（`kona-region-write=1`），installer 仍关
（`kona-region-install=0`），并打印写入后的 5 个字段。目标是先看到
`check_np OK` 与 boot task 继续；若仍挂死，下一版把 `kona-region-write` 改 0
证明不写表能进用户态。未刷机。

## 1. ufs53o 挂死定位（按日志）

```
region-table now ... 
region-table installer gated off (kona-region-install=0)
kona legacy-display: IOSurfaceRoot properties=<dict ID="0">...
kona legacy-display: IOResources child class=IOSurfaceRoot ...
kona legacy-display: region-candidate properties=<dict ID="0">...
AMFI: finished: 1 0
（无 check_np OK、无 boot task、无 PANIC）
```

这几行 `properties=` 来自注入源码的 `kona_log_properties()`：它用
`OSSerialize::withCapacity(2048)` + `service->serializeProperties(xml)` +
`getLength()/text()` 序列化 IOSurfaceRoot 及其相关 child 的 **整个属性字典**。
挂死发生在这些 dump 之后、`check_np` 之前，因此优先怀疑属性序列化/
递归枚举阻塞，而不是 installer（本版本来就没调）。

## 2. ufs53p 改动

### 2.1 删除属性 dump

- 删除 `kona_log_properties()` 函数；
- 删除 `kona_log_children()` 里对 relevant child 的
  `kona_log_properties(child, "region-candidate")` 调用；
- 删除 `kona_choose_region()` 里的
  `kona_log_properties(root, "IOSurfaceRoot")` 调用；
- `kona_log_children()` 只保留
  `child class=%s name=%s path=%s`，不再打印属性字典。
- 属性读取逻辑（region 候选名）不受影响；只是不再序列化/打印整个字典。

### 2.2 写表与门控

- `kona-region-write`：默认 0（boot arg 缺失时）；本 payload 传 **1**，写表；
- `kona-region-install`：默认 0；本 payload 传 **0**，不调 installer；
- 写入后打印：
  - `region-table now +0x138/+0x148/+0x158/+0x160/+0x168/+0x178/+0x180/+0x188`
  - `entry bytes name[+0x138]/alias[+0x148]/size[+0x158]/count[+0x160]/installer[+0x168]`
- `kona-region-write=0` 时打印
  `region-table write gated off (kona-region-write=0); no table write`，
  不写表；`kona_choose_region` 为 0，跳过 factory，安全闸跳过 start。
- 本 payload args 含 `kona-region-write=1`、`kona-region-install=0`。

## 3. 预期日志 / 验收

```
kona legacy-display: region-table probe +0x138=... ... +0x188=...
kona legacy-display: kona-region-write=1 (present=1)
kona legacy-display: region-table layout=ios16 (...)
kona legacy-display: region-table now +0x138=... +0x148=... +0x158=0x400 +0x160=0x1 +0x168=...4c8f278
kona legacy-display: region-table entry bytes name[...]=... alias[...]=... size[+0x158]=0x00000400 count[+0x160]=0x00000001 installer[+0x168]=...4c8f278
kona legacy-display: kona-region-install=0 (present=1)
kona legacy-display: region-table installer gated off (kona-region-install=0); table written only
kona legacy-display: no IOSurfaceMemoryRegion resolved; skipping factory to avoid installer panic
kona legacy-display: default-surface missing; start skipped to avoid panic
...
kona sr: check_np OK ...
com.apple.xpc.launchd (system) created
```

关键验收：**`check_np OK` 与 boot task 继续**。如果仍挂死，说明写表本身
（count=1 等）导致，下一版把 payload arg 改成 `kona-region-write=0`，
不写表、installer 也关，先证明纯基线能进用户态。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53p.img`** | **`95b01fd2acdd932fcfc76d4ec9b6033f`** | `f4ec130d12cbd4051cca82c411714b39a822a616dca722a2b9efb5fdeeae85ae` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `12abec092ed82ec0c4e46e586fca75f1` | `c2af92a0c31c59511202124f5a37e13be275405867e9980c1c82ba8fd4a0886e` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `68c4a84e4db427923a21cac090c5e641` | `78c613e7f74c090e98d208e4dd02f990e11fcab3e16f3e716cbd1826044ddfdb` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`cc4df2fb82a8c8a580ffa98759d6286df1799a9ab2b1efd3000927da2d89a6a5`；ADT sha256：
`72d51febf03a57df68ea979b4e5cf9b9d470536b567a5025d95264b6b2fbecbe`；显示 archive sha256：`a6b40549cc9bd909a7811cd998f30da06efede43cb100c7629e61d6fdcbb0aa5`；probe 源 sha256：
`f7180c189a80af1729c85a790194ee4f374b9370bf1ebd1651636374c1a2fefb`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`27badd3ed99b34550e61a89ef0219d8ab0517ee05d675857c19c89a5661f668d`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 kona-region-write=1 kona-region-install=0 build-tag=ufs53p -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

## 5. 保留项

- 安全闸保留（surface 缺失不 start、不 panic）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state`；
- region 枚举、getter 校验、`+0x13c8` 写入；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- `kona-legacy-register=0`，register deferred；
- AppleMobileDispH10P 仍不在预链接 roots；DT `/vram` 保持移除。

## 6. 改动文件

- `scripts/build-gop-legacy-display.py`：删除 `kona_log_properties`/相关
  `properties=` 调用；`kona_log_children` 只打印 class/name/path；新增
  `kona-region-write` 门控与写后 5 字段打印；
- `docs/boot-ufs53p/`：header、bindings、编译副本、build-report.json、
  probe-dump-removal.txt；
- `docs/boot-ufs53p.md`、`docs/boot-ufs53p.json`；
- payload：`build-tag=ufs53p`、`kona-region-write=1`、`kona-region-install=0`。

## 7. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- 本版先验证“去 dump + 写表 + installer 关”能否回到用户态；
- 若仍挂死，下一版 `kona-region-write=0` 证明不写表基线，再定位写表
  count/entry 的影响。
