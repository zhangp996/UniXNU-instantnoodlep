# boot-ufs53s：property-only vram IOService + 写表，installer 仍关

按官方 opi5plus 的 /vram 说明：节点是 **IOService named "vram"**，只带属性、
**不映射内存**；`fromPath` 返回 0，表填充替代路径查找；先写表/不调 installer
验证用户态。ufs53s 在 ufs53r 的基础上把两个服务从带 `IODeviceMemory` 改成
**只带属性**（`reg`/`base`/`size`，memcount=0），再用原厂 C 字符串写表；
installer 保持 0。未刷机。

## 1. 官方要求与实现

- 创建并注册真正的 IOService：`AppleARMIODevice`，name/IOName = `"vram"`
  和 `"PurpleGfxMem"`，`compatible="vram"`；
- 属性：`reg = <0x9c000000, 0x2300000>`、`base=0x9c000000`、
  `size=0x2300000`；
- **不映射**：不调用 `IODeviceMemory::withRange`/`setDeviceMemory`，
  `memcount=0`；只 `attach(IOService::getPlatform())` + `registerService()`；
- 表填充：`+0x138="vram"`、`+0x148="PurpleGfxMem"`（C 字符串）、
  `+0x158=0x400`（cache/flags word）、`+0x160=1`、`+0x168=0x4c8f278`；
- `kona-region-install=0`：先不调 installer；`kona-region-write=1`：写表。

## 2. name/alias 类型证据

写表前创建 `OSSymbol::withCString("vram")` 和
`OSString::withCString("PurpleGfxMem")`，打印它们的
`getMetaClass()->getClassName()`；但表里仍写 **C 字符串**，因为：
- 原厂表填充 `0x4c8eaf0/0x4c8eafc` 写的就是 `0x410f7ea/0x410f7ef` 的
  C 字符串指针；
- installer `0x4c8f2ec` 把 `+0x148` 传给 `0x4c9d61c`，其目标 `0x78e6fe4`
  按字符串分配 **IOService**（meta 0x721b2c8，size 0x88），不是
  OSString/OSSymbol 转换。
所以表用 C 字符串是原厂语义；OSSymbol/OSString 只作为类型证据打印。

## 3. 预期日志 / 验收

```
kona legacy-display: name types OSSymbol class=OSSymbol OSString class=OSString; table keeps C strings per 0x4c9d61c service lookup
kona legacy-display: vram service class=AppleARMIODevice name=vram path=... attached=1 memcount=0
kona legacy-display: PurpleGfxMem service class=AppleARMIODevice name=PurpleGfxMem path=... attached=1 memcount=0
kona legacy-display: region-table probe ...
kona legacy-display: kona-region-write=1 (present=1)
kona legacy-display: region-table now +0x138=... +0x148=... +0x158=0x400 +0x160=0x1 +0x168=...4c8f278
kona legacy-display: region-table entry bytes name[...]=... alias[...]=... size[+0x158]=0x00000400 count[+0x160]=0x00000001 installer[+0x168]=...4c8f278
kona legacy-display: kona-region-install=0 (present=1)
kona legacy-display: region-table installer gated off (kona-region-install=0); table written only
kona legacy-display: no IOSurfaceMemoryRegion resolved; skipping factory to avoid installer panic
kona legacy-display: default-surface missing; start skipped to avoid panic
...
kona sr: check_np OK ...
```

关键验收：写表 + property-only `vram`/`PurpleGfxMem` 服务后仍能进用户态。
下一版把 `kona-region-install` 改 1，验证 installer 用服务属性创建 region。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53s.img`** | **`835ecc80c9cd383d1b98f8d9fd56d618`** | `d9937a3805090cfe4a62163e3c68c8bad8e8daf9244bbbafbfd3966dec538c4e` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `6caa6962da03473658f49462f2a879f1` | `1982681dcbad3d94fb975e8eea9b6be668b7ebecec23fd524289c406a7bfa109` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `6bffef97c542f1c21731e60ca7edfd2d` | `ab885b62d1268f165037cce6f0fc6207c85190c062d471bb9263a2864dd7ab97` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`a680937b355bdaab133a0cc9c9fdb908ed2dd77c28752bb0d6e3ee71ff31c09d`；ADT sha256：
`4999e5f953c9d9004ba6368b6997a1f82fd031468f85a8f0f186c708cf5a149b`；显示 archive sha256：`140221f552e86090a2abc08bbf16063fac3e2b51df494f04f52e7510ed5bd7da`；probe 源 sha256：
`f7180c189a80af1729c85a790194ee4f374b9370bf1ebd1651636374c1a2fefb`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`3492f7f9cd17d9c6a9ce96f1c9a0a7f745da339e2be2d7597690ddc9279fda96`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 kona-region-write=1 kona-region-install=0 build-tag=ufs53s -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

## 5. 保留项

- 安全闸保留（surface 缺失不 start、不 panic）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state`；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- `kona-legacy-register=0`，register deferred；
- AppleMobileDispH10P 仍不在预链接 roots；DT `/vram` 保持移除。

## 6. 改动文件

- `scripts/build-gop-legacy-display.py`：
  - `kona_publish_vram_service()` 改为 property-only（去掉
    `IODeviceMemory`/`setDeviceMemory`，加 `base`/`size` OSNumber）；
  - 写表前用 OSSymbol/OSString 打印类型证据，表仍用 C 字符串；
- `docs/boot-ufs53s/`：header、bindings、编译副本、build-report.json、
  property-only-service-evidence.txt；
- `docs/boot-ufs53s.md`、`docs/boot-ufs53s.json`；
- payload：`build-tag=ufs53s`、`kona-region-write=1`、`kona-region-install=0`。

## 7. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- 本版先验证“property-only vram 服务 + 写表、不调 installer”能否进用户态；
- 若成功，下一版 `kona-region-install=1`。


## 8. 状态：显示线已暂停（留档）

- **ufs53s 已构建，未刷机**；不继续构建显示镜像。
- 四个 md5：
  - image `835ecc80c9cd383d1b98f8d9fd56d618`
  - kernel `6caa6962da03473658f49462f2a879f1`
  - payload `6bffef97c542f1c21731e60ca7edfd2d`
  - trustcache `03157339a954724341e2c9efdc60d9fc`
- property-only 证据：`docs/boot-ufs53s/property-only-service-evidence.txt`
  （`vram`/`PurpleGfxMem` 是只带 `reg/base/size` 属性的
  `AppleARMIODevice`，`memcount=0`，不映射；表仍按原厂 C 字符串写）。
- 下一版计划：恢复显示线后，把 `kona-region-install` 改为 `1`，验证
  installer 用 property-only 服务创建 region，再走 factory/getters/`+0x13c8`。
- 暂停原因：主人把优先级切到 **CPU 8 核调度**，显示线由协调者挂起；
  本轮只留档，不构建新镜像。
