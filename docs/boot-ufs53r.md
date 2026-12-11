# boot-ufs53r：发布 vram/PurpleGfxMem IOService，写表用 C 字符串，installer 仍关

ufs53q 基线通过，确认 ufs53p 的挂死来自写表。离线复核 installer 的 name/alias
类型：表里 `+0x138/+0x148` 是 **C 字符串**，`0x4c9d61c` 的目标 `0x78e6fe4`
实际是按字符串分配/查找 **IOService**（类 meta 0x721b2c8，size 0x88），不是
OSString/OSSymbol 转换。因此挂死更可能是 **缺 `vram`/`PurpleGfxMem` 这个
IOService**，而不是裸 C 字符串类型。ufs53r 按官方 opi5plus fallback：发布
两个真正的 `AppleARMIODevice`（带 `IODeviceMemory` 0x9c000000/0x2300000），
再用原厂 C 字符串写表；installer 先保持 0。未刷机。

## 1. 证据

- 原厂表填充 `0x4c8eaf0/0x4c8eafc` 写入的就是
  `0x410f7ea "vram"`、`0x410f7ef "PurpleGfxMem"` 的 **C 字符串指针**；
- installer `0x4c8f2ec` 把 `+0x148` 的 alias 指针传给 `0x4c9d61c`
  （stub → `0x78e6fe4`）；该函数从字符串分配一个 **IOService** 类
  （meta 0x721b2c8，类名字符串含 `IOService`，size 0x88），即
  **按名字找/建 IOService**，不是 `OSString::withCString`；
- 因此把 `+0x138/+0x148` 写成 OSSymbol/OSString 对象会与 installer 的
  service-name 期待冲突；ufs53r 保持 C 字符串。

## 2. ufs53r 改动

- 新增 `kona_publish_vram_service()`：用
  `OSMetaClass::allocClassWithName("AppleARMIODevice")` 创建
  `"vram"` 和 `"PurpleGfxMem"` 两个服务；
  - `IOName`/name = 服务名；
  - `compatible="vram"`；
  - `reg = <0x9c000000, 0x2300000>`（16 字节）；
  - `IODeviceMemory::withRange(0x9c000000, 0x2300000)` 放进
    `setDeviceMemory()`；
  - `attach(IOService::getPlatform())` + `registerService()`；
  - 打印 class/name/path/attached/memcount。
- 在 `kona-region-write=1` 时，先发布两个服务，再写表：
  - `+0x138="vram"`、`+0x148="PurpleGfxMem"`（C 字符串）；
  - `+0x158=0x400`（cache/flags word）、`+0x160=1`、`+0x168=0x4c8f278`；
  - 打印 `region-table now` 与 `entry bytes`。
- `kona-region-install=0`：不调 installer；region lookup 预计仍为 0，
  跳过 factory，安全闸跳过 start。

## 3. 预期日志 / 验收

```
kona legacy-display: vram service class=AppleARMIODevice name=vram path=... attached=1 memcount=1
kona legacy-display: PurpleGfxMem service class=AppleARMIODevice name=PurpleGfxMem path=... attached=1 memcount=1
kona legacy-display: region-table probe ...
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

关键验收：**写表 + 两个 IOService 后仍能进用户态**（dyld/check_np）。
若仍挂死，说明是写表字段本身（count=1 等）而非服务名类型；下一版
`kona-region-write=0` 已证明纯基线，或改为只调 installer 不裸写。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53r.img`** | **`03afa0001ce93d05d66a419bad137114`** | `ef03d0c28f06e29fe1b65a0a9907ab570bf6bda16c7e7ba8351d389499d0778f` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `9ef5bdfefa35261dfc2072288dc97291` | `4d3b41b95f38b52fffbab9d6858c2d2fe232a3a333ab03345158ab225464daec` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `852d2225d34385565508e4f8e4cfa9ce` | `86377ab6d9cfc500dfd34f7256cbe929011f91b4ea55e200b10831c5f6a7d56f` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`bea9906baa26f0d7e4317a9d8daf352e2108191f135d7bcbc3f56ab8c89b48fe`；ADT sha256：
`0ef55463d6f886d3ea41e390768215b8246bd728c8af10e4ceebb346c6a9a71c`；显示 archive sha256：`e83f90973631fc23bf4cb00773277e3e7c742fb15bb75f7c3b6ba9771f352e41`；probe 源 sha256：
`f7180c189a80af1729c85a790194ee4f374b9370bf1ebd1651636374c1a2fefb`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`c6e83ef65ba418e79e56a504d9d649350372817bb3efea32dc8f23d449590480`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 kona-region-write=1 kona-region-install=0 build-tag=ufs53r -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

## 5. 保留项

- 安全闸保留（surface 缺失不 start、不 panic）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state`；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- `kona-legacy-register=0`，register deferred；
- AppleMobileDispH10P 仍不在预链接 roots；DT `/vram` 保持移除。

## 6. 改动文件

- `scripts/build-gop-legacy-display.py`：新增
  `kona_publish_vram_service()`（`AppleARMIODevice` + `IODeviceMemory`），
  在写表前发布 `"vram"`/`"PurpleGfxMem"`；表仍用 C 字符串；
- `docs/boot-ufs53r/`：header、bindings、编译副本、build-report.json、
  vram-service-evidence.txt；
- `docs/boot-ufs53r.md`、`docs/boot-ufs53r.json`；
- payload：`build-tag=ufs53r`、`kona-region-write=1`、`kona-region-install=0`。

## 7. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- 本版先验证“发布 vram 服务 + 写表、不调 installer”能否进用户态；
- 若成功，下一轮 `kona-region-install=1` 再验证 installer 用服务创建 region。
