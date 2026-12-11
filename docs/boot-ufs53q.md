# boot-ufs53q：pure baseline（write=0/install=0），隔离写表是否挂死源

ufs53p 去掉 properties dump 后仍挂死，最后日志停在
`IOResources child class=IOSurfaceRoot ...` 之后、`check_np` 之前。ufs53q
**只改 payload 参数**：`kona-region-write=0`、`kona-region-install=0`，
内核/ADT/代码与 ufs53p 完全相同（同一 kernel.macho
`12abec092ed82ec0c4e46e586fca75f1`），不写表、不调 installer。验收：必须看到 `check_np OK`
与 boot task 继续。未刷机。

## 1. 与 ufs53p 的差异

只改了 payload args：

- `kona-region-write=0`（ufs53p 是 1）
- `kona-region-install=0`（两者相同）
- `build-tag=ufs53q`

内核二进制不变（ufs53p 的 kernel），properties dump 仍已删除。启动时
`kona_install_region_table()` 会先打印原始字段 probe，再打印
`kona-region-write=0` 和 `region-table write gated off`，**不会**写
`+0x138/+0x148/+0x158/+0x160/+0x168`；随后 `kona_choose_region` 仍为 0，
跳过 factory，安全闸跳过 start。

预期日志：

```
kona legacy-display: region-table probe +0x138=... ... +0x188=...
kona legacy-display: kona-region-write=0 (present=1)
kona legacy-display: region-table write gated off (kona-region-write=0); no table write
kona legacy-display: IOResources child class=IOSurfaceRoot name=IOCoreSurfaceRoot path=...
kona legacy-display: no IOSurfaceMemoryRegion resolved; skipping factory to avoid installer panic
kona legacy-display: default-surface missing; start skipped to avoid panic
...
kona sr: check_np OK ...
com.apple.xpc.launchd (system) created
```

## 2. 结果判读

- **若看到 `check_np OK`**：说明写表（count=1/entry 字段）是 ufs53p 挂死源；
  下一轮必须用 provider/官方 IOService 方式写表，不能裸写字段。
- **若仍挂死**：说明 ufs53p 相对 ufs53k 还有别的差异。ufs53p 在 ufs53k
  基础上新增/保留了：
  - `kona_install_region_table()`（字段 probe、write/install 门控、entry 打印）；
  - 删除 `kona_log_properties`/properties dump；
  - `kona_choose_region()` 仍调用 `kona_log_children()`（`getChildIterator` +
    `getPath`）和 `kona_try_region()`；
  - DT `/vram` 已移除（board）。
  ufs53q 在 write=0 时仍会走 **字段 probe + `kona_log_children` 枚举**；
  若仍挂死，下一个可疑点是 `kona_log_children` 的 IORegistry 子节点遍历。
  完整 `git diff 817b4fd..3bac7fc`（仅 build builder/board/series/probe）在
  `docs/boot-ufs53q/diff-ufs53k-ufs53p.txt`。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。kernel 沿用 ufs53p。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53q.img`** | **`7428ea7841efe9b44dae884892365bdf`** | `141c82706986e0d05551277f533c808280b155ced65b12e9ed5d48ee3b16f0b8` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `12abec092ed82ec0c4e46e586fca75f1` | `c2af92a0c31c59511202124f5a37e13be275405867e9980c1c82ba8fd4a0886e` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `7781302e8a50103b84a95b554b265ed9` | `45074e78b29cdf45fc6e41c33c21e7e55654bb4a71582791e9ddae802adfa705` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`cc4df2fb82a8c8a580ffa98759d6286df1799a9ab2b1efd3000927da2d89a6a5`；ADT sha256：
`f71a6e7fc2b45701c83a197ee7a9371da22e3af962a1d54acb641935e77bf2dd`；显示 archive sha256：`a6b40549cc9bd909a7811cd998f30da06efede43cb100c7629e61d6fdcbb0aa5`；probe 源 sha256：
`f7180c189a80af1729c85a790194ee4f374b9370bf1ebd1651636374c1a2fefb`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`27badd3ed99b34550e61a89ef0219d8ab0517ee05d675857c19c89a5661f668d`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 kona-region-write=0 kona-region-install=0 build-tag=ufs53q -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

## 4. 保留项

- ufs53p 的代码不变：properties dump 已删、写表/installer 门控存在；
- 安全闸保留（surface 缺失不 start、不 panic）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state`；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- `kona-legacy-register=0`，register deferred；
- AppleMobileDispH10P 仍不在预链接 roots；DT `/vram` 保持移除。

## 5. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- 本版只验证“不写表/不调 installer”能否回到用户态；写表的安全写法
  （provider/IOService 而非裸字段）留到下一轮。
