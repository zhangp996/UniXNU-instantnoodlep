# boot-ufs130：AppleCLCD 子节点放行 start + `kona-clcd=ACLCD` 主类变体

ufs129 实机已确认：AppleCLCD 子节点创建成功、属性齐全，但
`start=0 why=no-bootMapping/primary-gate-or-start-rejected`，backboardd 仍未
open。本轮做两个改动并默认走 ACLCD 主类：**次级节点跳过 primary/bootMapping
闸做最小 start**，以及 **`kona-clcd=ACLCD` 让 AppleCLCD 直接作为 disp0 主
provider**（走已验证的完整 start 路径）。本轮只本地构建，**未刷机**，
`hardware_tested=false`。

## 1. 改动

### 1.1 次级节点最小 start（`NativeLegacyDisplay.cpp`）

`NativeLegacyDisplay::start()` 在 `startDisplay()` 之前先判断实例是否
“次级”（`primary=false` 或 `bootMapping=null`，即 attach 到已发布 framebuffer
的 AppleCLCD 子节点，从未调用 `native_legacy_prepare_default_surface()`）：

```cpp
if(!primary || !bootMapping) {
    if(!IOMobileFramebufferLegacy::start(provider))return false;
    publishOneLayer();          // IOMFBNumLayers = { MaxNumLayers = 1 }
    return true;                // 不进入 surface/PM 闸，不做 scanout 所有权
}
if(!startDisplay(provider))return false;
...
```

主 provider（`primary=true`、`bootMapping` 已由
`native_legacy_prepare_default_surface()` 设好）仍走原完整路径，不变。
次级路径只做 family base start + 层属性 + 返回 true，因此
`kona appleclcd:` 行会变成 `start=1`。

### 1.2 主类变体 `kona-clcd=ACLCD`（`build-gop-legacy-display.py` 注入）

`native_legacy_display_allocate()`：

```cpp
char cls[16] = {0};
PE_parse_boot_argn("kona-clcd", cls, sizeof(cls));
if (cls[0] == 'A' && cls[1] == 'C') return new AppleCLCD;   // 新增
if (cls[0] == 'M' && cls[1] == '2') return new AppleM2CLCD;
return new AppleH1CLCD;                                     // kona-clcd=H1
```

- `kona-clcd=ACLCD`（本版默认）：`AppleCLCD` 直接作为 disp0 下的主 provider，
  走 `kona_pending_display` 的完整 surface/start 路径（与 AppleH1CLCD 完全
  同一实现，只是类名不同）；
- `kona-clcd=H1`：切回 AppleH1CLCD；
- `AppleCLCD : NativeLegacyDisplay` 的注入仍由 `KONA_APPLE_CLCD=1` 门控。

### 1.3 日志（`LegacyDisplayProbe.cpp`）

- 主 provider 发布后打印
  `kona appleclcd: main mode=<ACLCD|H1> class=<AppleCLCD|AppleH1CLCD> path=… start=1`；
- 子节点 start 成功后打印
  `kona appleclcd: start=1 secondary=1 class=AppleCLCD path=…`；
- 子节点在 start 前也调用 `kona_publish_official_props(service)`，补齐
  `IOMFBNumLayers` / `NativeDisplayEDID` / `IODisplayEDID` / `IOMFBUUID` /
  `DisplayAttributes` 等官方属性；原有的 `IOFramebuffer`/`IOFB*`/
  `displayType`/`IOClass` 属性继续发布；
- 子节点 `start` 仍可被 `kona-appleclcd-start=0` 关掉；`kona-appleclcd=0`
  关掉整个子节点实验。

## 2. 启动参数（payload 内 kernel args）

```
qcom-usb-debug=1 serial=3 -v debug=0x14e native-ufs-root=1 pmgr=2
kona-skip-ignition=1 amfi_get_out_of_my_way=1 kona-allow-unverified=1
kona-cs-attach-nocheck=1 cs_debug=1 offline-legacy-register=1
offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1
offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1
kona-legacy-register=1 kona-clcd=ACLCD kona-custom=0 kona-completion=0
kona-appleclcd=1 kona-exec-sym=0 smp=1 cpumask=0xff build-tag=ufs130
```

- 显示基线：ufs107 等价 + `kona-custom=0`（不启 swap、不画 logo）；
- `kona-clcd=ACLCD` 本版默认；改 `kona-clcd=H1` 即回到 AppleH1CLCD 主类；
- 8 核：`smp=1 cpumask=0xff`；
- 安全闸原样：`amfi_get_out_of_my_way=1 kona-allow-unverified=1
  kona-cs-attach-nocheck=1 cs_debug=1`；
- `kona-completion=0`。

## 3. 预期串口日志（ACLCD 默认模式）

```
kona appleclcd: main mode=ACLCD class=AppleCLCD path=IOService:/ArmDTPlatform/disp0/AppleCLCD start=1
kona appleclcd: meta=0x… name=AppleCLCD size=0x… instances=1 stockkext=0 chain=AppleCLCD->NativeLegacyDisplay->IOMobileFramebufferLegacy->…
kona appleclcd: alloc=ok object=0x… class=AppleCLCD
kona appleclcd: init=1 attach=1 provider=AppleCLCD provider_path=IOService:/…/disp0/AppleCLCD props=…
kona appleclcd: meta=0x… alloc=1 init=1 attach=1 start=1 path=IOService:/…/disp0/AppleCLCD/AppleCLCD
kona appleclcd: start=1 secondary=1 class=AppleCLCD path=IOService:/…/disp0/AppleCLCD/AppleCLCD
kona appleclcd: prop IOClass=AppleCLCD
kona appleclcd: prop IOFramebuffer=<boolean 1>
…（IOFBWidth=1080/IOFBHeight=2376/IOFBRowBytes=4320/IOFBSize=10264320/displayType=0）
```

`kona-clcd=H1` 时主 provider 行变为
`kona appleclcd: main mode=H1 class=AppleH1CLCD path=IOService:/ArmDTPlatform/disp0/AppleH1CLCD start=1`，
子节点路径为 `…/disp0/AppleH1CLCD/AppleCLCD`。

**上机判据**：出现 `kona appleclcd: start=1`（子节点或主类任一）；随后
backboardd 是否 `open` AppleCLCD；SpringBoard 是否不再崩
`FBSDisplayMonitor`。

## 4. 构建与四个 md5

构建走 `/opt/in2020/build.lock`（flock 全程持有）、`JOBS=6`、
`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`、
`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`、`KONA_APPLE_CLCD=1`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs130.img`** | **`b82003bb68122a70fbe11e7dc70ad8a2`** | `ebde2a29e4195807e32b96d3a40246b58eedb90dac728059e2ca368564751b7c` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `88a79ae5964318c2a3d01c4b505e636a` | `95ee1e39991f4398f11012dd58a058703c8a7c4fec6b25310c8052d4dd5778fa` | 56188928 |
| `out-ufs52y/…/payload/payload.img` | `f37e1fb59933fb9f67c54fcb6f97cfe5` | `433223e2fba0284c7ffe797e89c1198e38b0698a9eb7a513cb3a0a55e6f30ec8` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`29daea3f34c333ab2fac788d221ac6179290f2daa87224a7aa43d88e02149195`；
ADT sha256：`00cf97a085abc980e0fc1bf1648fe6bd2496e33817d69c88c5cfeef1121c3290`；
trust cache fileset sha256：`6f52615eb782110cfd8b08b0be51c2ffa84dbd21d0d869cb3e8baec09f144d3a`。

### 4.1 构建后离线核验（已做）

- 生成的 `build/native-legacy-display/NativeLegacyDisplay.cpp` 里：
  - 第 1426 行 `boot-ufs130: an AppleCLCD child`（次级最小 start）；
  - 第 2987/2990 行 `class AppleCLCD` / `OSDefineMetaClassAndStructors`；
  - 第 3001 行 `if (cls[0] == 'A' && cls[1] == 'C') return new AppleCLCD;`；
  - `NativeLegacyDisplay.o` / `NativeLegacyDisplay.late.o` / `LegacyDisplayProbe.o`
    时间戳 18:43，确认归档重建而非复用 ufs129 缓存；
- `kernel.macho` 内 `kona appleclcd:` **13** 处（较 ufs129 的 11 处新增
  main 行与 `start=1 secondary=1` 行）、`start=1 secondary=1` **1** 处、
  `kona appleclcd: main mode` **1** 处、`site.AppleCLCD` **1** 处；
- `payload.json` 的 `kernel_args` 含 `kona-clcd=ACLCD kona-custom=0
  kona-completion=0 kona-appleclcd=1 smp=1 cpumask=0xff` 与全部安全闸。

## 5. 边界与风险

- 次级节点 `start=1` 只表示 family base start + 层属性成功；它没有自己的
  `bootMapping`/`primary`，不做 scanout/PM 所有权，因此这是“可被匹配/打开”
  的最小节点，不是第二个主显示；
- 主类变体 `kona-clcd=ACLCD` 复用 AppleH1CLCD 的完整 surface/start 路径，
  仅类名不同；若主类路径出现问题，`kona-clcd=H1` 可切回；
- stock `AppleCLCD`（`site.AppleCLCD`，含真实 DPU/DSI/backlight start）仍
  不在预链接闭包里（`com.apple.driver.AppleMobileDispH10P` 未加回），本轮
  仍用注入类；`stockkext=0` 会在串口标出；
- 本轮只本地构建，未刷机，`hardware_tested=false`。
