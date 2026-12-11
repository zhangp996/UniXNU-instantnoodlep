# boot-ufs53l：给 IOSurface 补 /vram memory region，用 cont_splash_region 做 reg

ufs53k 已把顺序/用户态修好，安全闸也生效；唯一缺口是 default surface 没有
memory region。本轮离线还原了 IOSurface.kext 的 region 发布逻辑，确认它查找
**根节点 `/vram`**，并在设备仓的 ADT 生成链路里新增该节点，`reg` 用现有
`cont_splash_region` 的 reserved 范围 `0x9c000000/0x2300000`。同时把 region
枚举的 base/size、factory 的 w/h/bpr/alloc/fmt、`+0x13c8` 写入结果都打出来。
安全闸保留。产出 `boot-ufs53l.img`，未刷机。

## 1. IOSurface.kext 如何发布 region（字符串/xref 证据）

- 字符串：`0xfffffff00410f7e4 "/vram"`、`0xfffffff00410f7ea "vram"`、
  `0xfffffff00410f7ef "PurpleGfxMem"`、`0xfffffff00410c200
  "IOSurfaceMemoryRegion"`。
- `IOSurfaceRoot::installMemoryRegions()` 的表构造在 `0x4c8ea80`：
  - `0x4c8eabc` 调用 `0x4c9d4a8`，参数是 `/vram` 字符串；该 stub 解析到
    `0x78e5034`，即
    `IORegistryEntry::fromPath(const char *, const IORegistryPlane *, ...)`。
  - 若 `/vram` 节点存在，`0x4c8eac0` 不跳走，随后把 `"vram"` 和
    `"PurpleGfxMem"` 加进 region 表（size 0x100/0x400）。
- `0x4c8f278` 的 installer 把 region 名放进
  `IOSurfaceMemoryRegion` 键，再调用 provider 的 vtable+0xd0：
  `(provider, root, dict, name, 0, size)`；provider 指针来自全局
  `0xfffffff005fb9ff0`。
- 结论：**DT/ADT 里需要根节点 `/vram`**；region 的物理范围由该节点的
  `reg`（以及 provider 的实现）决定。

## 2. 新增 ADT `/vram` 节点

### 2.1 生成器

`devicetree.py` 的 `generate()` 只在 `[adt]` 里输出 `defaults/options/product/
buttons` 四个固定根节点。本轮加了一个很小的通用扩展：

```python
# boot-ufs53l: optional root "vram" node for IOSurface.kext's memory region.
if 'vram' in platform:
    children.append(platform_node('vram', platform['vram']))
```

改动 diff 在 `docs/boot-ufs53l/devicetree-vram.patch`。

### 2.2 设备配置

`board.toml`：

```toml
[os_overrides."ios-16.5-20F66".adt.vram.bytes]
reg = "0000009c000000000000300200000000"   # <0x9c000000, 0x2300000>

[os_overrides."ios-16.5-20F66".adt.vram.string]
device_type = "vram"
compatible = "vram"
```

`reg` 是 16 字节：base `0x9c000000`，size `0x2300000`（即 DTS
`cont_splash_region@9c000000` 的 reserved 范围；GOP 扫描区
`0x9c000000/0x9c9f00` 在范围内）。payload ADT 已验证含且仅含一个
`vram` 节点，`reg` 字节正确。

## 3. 启动日志（本轮新增/保留）

- region 枚举：

```
kona legacy-display: region candidate vram -> 0x... base=0x9c000000 size=0x2300000
kona legacy-display: selected IOSurfaceMemoryRegion=vram
```

（若 lookup 失败则 `-> 0`，随后安全闸跳过；`/vram` 不存在时不会进 region 表。）

- factory 建 surface：

```
kona legacy-display: default-surface iosurface=0x... w=1080 h=2376 bpr=... alloc=... fmt=0x42475241 bpe=4 field_off=0x13c8
kona legacy-display: installed default-surface at +0x13c8 (fmt=0x42475241)
```

（w/h/bpr/alloc/fmt 由现有 getter 日志打印；`+0x13c8` 写入成功/失败均有日志。）

- 安全闸：

```
kona legacy-display: default-surface missing; start skipped to avoid panic
```

`+0x13c8` 未装上时绝不调用原厂 start。

## 4. Provider 清单（若 platform expert 不认 `/vram`）

`installMemoryRegions` 的 provider 是 `0x5fb9ff0` 指向的对象；它必须实现
vtable+0xd0（按名字创建 region）。如果它不是 platform expert、而必须由
`AppleARMIODevice` 提供，节点/属性清单如下：

1. **位置**：ADT 根节点 `/vram`（不是 `/arm-io/...`）。
2. **属性**：16 字节 `reg = <0x9c000000 0x2300000>`；root 的
   `#address-cells=2/#size-cells=2` 已给出，`reg` 是两个 u64 cell；
   `device_type="vram"`、`compatible="vram"` 可保留。
3. **Provider 类**：`AppleARMIODevice`，`IOProviderClass=AppleARMIODevice`；
   需要 `IODeviceMemory`/`reg` 覆盖 `0x9c000000/0x2300000`。
4. **匹配名**：`IOName` 不能是 `disp0,t8015`（那会匹配
   `AppleMobileDispH10P`/AppleCLCD，ufs53k 已移除该 kext），用独立名字。
5. **方法**：实现 vtable+0xd0 的“按名字创建 region”方法，返回
   `IOMemoryDescriptor`；`installMemoryRegions` 会把它放进
   `IOSurfaceMemoryRegion` 表。
6. **时序**：必须在 `IOSurfaceRoot` 执行 installMemoryRegions **之前**
   publish+start。我们现在的 `disp0` 在 SystemOS/Data 挂载之后才创建，
   晚于 IOSurfaceRoot 的 start，所以它不能直接当 provider；要么把 region
   install 延后，要么让 platform expert 负责 `/vram`。

下一版日志会直接给出 lookup 是否成功、描述符 base/size。如果 `/vram`
足够，factory 会拿到 memory descriptor 并完成 surface；如果不够，安全闸
继续跳过 start，不 panic。

## 5. 保留项

- 安全闸（surface missing 不 start、不 panic）；
- init 21 / getDotPitch 188 / startHardware 274 / 335 桩 /
  getDisplayDimensions 内联槽 320、GOP 4 KiB 对齐、只读 `PE_state`；
- region 运行时枚举、真实 region/空字典创建、getter 校验；
- 官方参数、ignition / Data / carrier / trust cache 2820 / 诊断 AMFI；
- `kona-legacy-register=0`，register deferred；
- AppleMobileDispH10P 仍不在预链接 roots（ufs53k 的修复保留）。

## 6. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53l.img`** | **`af4606c7b9bbf7eede436bd2976e685c`** | `69c84a1763d8800f5c0a568d3526198e569dd5b9b2c652cc9647afaa0cd3e36e` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `59a98a1c48676b8b6c7d1b373fe2c22b` | `0d1125e963a8af323a473d4278c436ab5d47c05c979fa88fe4cc32af8acbfb29` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `7754b8da22a1c0d30b427650a38dcca4` | `61aeee0c96010a135f891ce82edab589ac63f8acfebf61479e055fe14d7b4491` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`d8f523530c3c76103d383ad377de638d0fd5e5889929a17832c7e113ff04da35`；ADT sha256：
`9f1e2af762ff02fb961e1e7022f72b971ba4d8530fe4eb4d116e2762b6c59aff`；显示 archive sha256：`4c4064e7013da0ac94416515670dc63652f923ad5bb9c7d763565f8dc30c1005`；probe 源 sha256：
`f7180c189a80af1729c85a790194ee4f374b9370bf1ebd1651636374c1a2fefb`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`4e588b4ecfc7014f9e5ff0e4defc5d0de8f227287217c4c3ca9caeba5f1ef8c9`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=0 build-tag=ufs53l -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1
```

## 7. 构建命令

```sh
# kernel（含 region base/size 日志）
UNIXNU_DIAGNOSTIC_AMFI=1 XNU_NATIVE_PAN=1 JOBS=6 UNIXNU_UNIQUE_CHIP_ID=a6cefefc NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/UniXNU kernel -D /opt/in2020/ufs52b-dev \
  --os ios-16.5-20F66 --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y -j 6 --data-ramdisk /opt/in2020/payload/data.dbr

# payload（build-tag=ufs53l，新 ADT /vram）
... /opt/in2020/build-lock.sh /opt/UniXNU payload ... \
  --kernel-arg kona-legacy-start=1 --kernel-arg kona-legacy-register=0 \
  --kernel-arg build-tag=ufs53l

# boot image
flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb -o /opt/in2020/boot/boot-ufs53l.img'
```

## 8. 改动文件

- `board.toml`：新增 `[os_overrides."ios-16.5-20F66".adt.vram.bytes]` 与
  `.string`，`reg=0x9c000000/0x2300000`；
- `/opt/UniXNU/scripts/unixnu/devicetree.py`：`generate()` 在 `[adt].vram`
  存在时输出根节点 `vram`（diff 见
  `docs/boot-ufs53l/devicetree-vram.patch`）；
- `scripts/build-gop-legacy-display.py`：region 描述符增加
  base/size 日志，新增 `IOMemoryDescriptor.h`；
- `docs/boot-ufs53l/`：header、bindings、编译副本、build-report.json、
  iosurface-region-evidence.txt、devicetree-vram.patch；
- `docs/boot-ufs53l.md`、`docs/boot-ufs53l.json`；
- payload：`build-tag=ufs53l`，其余参数不变。

## 9. 边界

- 本轮按任务只做本地构建，**未刷机**，`hardware_tested=false`；
- `kona-legacy-register=0` 保持不变；
- `/vram` 节点是否足以让 provider 建立 region，以启动日志的 lookup/base/size
  为准；若仍为 0，报告第 4 节的 provider 清单就是下一步的最小改动。
