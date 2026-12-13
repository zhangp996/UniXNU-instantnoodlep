# boot-ufs129：显示线选项 1 —— 探测并发布 AppleCLCD 节点

本轮只加实验：在内核显示探针里用公开 `OSMetaClass` API 探测 `AppleCLCD`，
可 alloc 时 `init` / `attach` 到已发布的 framebuffer / `start` /
`registerService`，并把 `IOFramebuffer*` 等关键属性发布到该子节点；原有
`AppleH1CLCD` provider 不变。显示仍用 ufs107 基线但 `kona-custom=0`
（不启 swap、不画 logo）。本轮只本地构建，**未刷机**，`hardware_tested=false`。

## 0. 关键离线发现（先说结论）

`AppleCLCD` 的**实现**不在当前内核的预链接闭包里：

- `AppleCLCD` 类由 `com.apple.driver.AppleMobileDispH10P` 定义（stock
  kernelcache 里 `site.AppleCLCD`、`IOClass=AppleCLCD` personality、
  `ERROR: Can't find frameBuffer service` 都在它的地址范围内）；
- 当前 `ios-16.5-20F66` 的 `board.toml` 预链接 roots 在 boot-ufs53k 里移除了
  `com.apple.driver.AppleMobileDispH10P`（原因：它随预链接集合加载后与
  SystemOS/Data 挂载窗口抢资源）；现在 roots 只有
  `com.apple.iokit.IOMobileGraphicsFamily`，后者只定义
  `IOMobileFramebufferLegacy`，**不定义** `AppleCLCD`；
- 因此直接 `getMetaClassWithName("AppleCLCD")` 在当前基线会返回 NULL；
  内核二进制里的 `AppleCLCD` 字样来自 `sandbox` 的 IOKit 类名表和我们自己的
  探针字符串，不是类实现。

为让实验真正能跑（否则 `kona appleclcd:` 只会是 `meta=0` 的平凡失败），
本轮在**显示归档**里按 `AppleH1CLCD`/`AppleM2CLCD` 的同一模式定义
`AppleCLCD : NativeLegacyDisplay`，由 `KONA_APPLE_CLCD=1` 编译期门控；
探针仍走公开 API `getMetaClassWithName` / `allocClassWithName`，因此
“类存在 → alloc → init/attach/start/register → 属性 → registry path”
整条链被真实执行。这是任务里“有的移植直接 publishes AppleCLCD”的那条路线，
不改预链接闭包、不动稳定补丁。探针同时打印 `stockkext=0/1`
（`com.apple.driver.AppleMobileDispH10P` 是否已加载），把“stock 类缺失”也
留在串口证据里。

## 1. 实现

### 1.1 显示归档（`scripts/build-gop-legacy-display.py`）

在既有的 `AppleH1CLCD` / `AppleM2CLCD` 注入之后，`KONA_APPLE_CLCD=1` 时追加：

```cpp
class AppleCLCD : public NativeLegacyDisplay {
    OSDeclareDefaultStructors(AppleCLCD)
};
OSDefineMetaClassAndStructors(AppleCLCD,NativeLegacyDisplay)
```

这样 `OSMetaClass::getMetaClassWithName("AppleCLCD")` 返回真实注册的
metaclass，super 链为
`AppleCLCD->NativeLegacyDisplay->IOMobileFramebufferLegacy->IOService->…`。

### 1.2 运行时探针（`scripts/LegacyDisplayProbe.cpp`）

新增 `kona_appleclcd_probe(IOService *framebuffer)`，由
`kona-appleclcd` 门控（默认 **1**，本版启用），在 `kona_bring_up(true)`
之后、`kona_hid_dummy_start()` 之前调用；失败只打印，不 panic：

1. `OSMetaClass::getMetaClassWithName`（经 `OSSymbol`）取 meta，打印
   `meta/size/instances/stockkext/chain`；
2. `OSMetaClass::allocClassWithName("AppleCLCD")`，打印 alloc 结果；NULL 时
   打印明确原因（`meta-not-registered` 或 `allocClassWithName-null`）并返回；
3. `init()` → `attach(framebuffer)`（framebuffer 为已发布的 AppleH1CLCD；
   为空时回退 `IOResources`）→ 依次设置
   `IOFramebuffer=<boolean true>`、`IOFramebufferUnit=0`、
   `IOFBWidth=1080`、`IOFBHeight=2376`、`IOFBRowBytes=4320`、
   `IOFBSize=10264320`、`displayType=0`、`IOClass="AppleCLCD"`
   （以及 `IOFramebufferOnline=<boolean true>`）→ `start()` →
   `registerService()`；
4. 打印一行汇总
   `kona appleclcd: meta=… alloc=1 init=… attach=… start=… path=…`；
5. 逐项回读并打印上述属性的实际值。
   `start` 受 `kona-appleclcd-start`（默认 1）控制；子节点没有
   `native_legacy_prepare_default_surface()` 的 `bootMapping`/`primary`，
   因此在 `offline-legacy-pm=1` 下 `start` 预期返回 0，行内带
   `why=no-bootMapping/primary-gate-or-start-rejected`（明确失败原因），
   但节点仍已 attach + register。

## 2. 发布策略（两个都做）

- (a) **保留现有 AppleH1CLCD provider**：`kona-clcd=H1`、`kona-legacy-start=1`、
  `kona-legacy-register=1` 原样，主显示发布路径未改；
- (b) **新增 AppleCLCD 子节点**：attach 到主显示 framebuffer，
  `registerService()`，带 1.2 中的属性；串口会打印它的 registry path 与属性
  回读。backboardd 的 `IOServiceMatching("AppleCLCD")` 走
  `OSMetaClass::applyToInstancesOfClassName`，因此需要真实 metaclass —— 这是
  本轮注入类（而不是只写 `IOClass` 属性）的原因。

## 3. 启动参数（payload 内 kernel args）

```
qcom-usb-debug=1 serial=3 -v debug=0x14e native-ufs-root=1 pmgr=2
kona-skip-ignition=1 amfi_get_out_of_my_way=1 kona-allow-unverified=1
kona-cs-attach-nocheck=1 cs_debug=1 offline-legacy-register=1
offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1
offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1
kona-legacy-register=1 kona-clcd=H1 kona-custom=0 kona-completion=0
kona-appleclcd=1 kona-exec-sym=0 smp=1 cpumask=0xff build-tag=ufs129
```

- 显示基线：ufs107 等价 + `kona-custom=0`（不启 swap、不画 logo）、
  AppleH1CLCD + 官方属性 + `IOFramebuffer=<boolean>`；
- 8 核：`smp=1 cpumask=0xff`；
- 安全闸原样：`amfi_get_out_of_my_way=1 kona-allow-unverified=1
  kona-cs-attach-nocheck=1 cs_debug=1`；
- `kona-completion=0`；
- 本轮不带无关的 touch/hidabi 探针，串口聚焦显示。

## 4. 判据（串口日志）

```
kona appleclcd: meta=0x… name=AppleCLCD size=0x… instances=… stockkext=0 chain=AppleCLCD->NativeLegacyDisplay->IOMobileFramebufferLegacy->…
kona appleclcd: alloc=ok object=0x… class=AppleCLCD
kona appleclcd: init=1 attach=1 provider=AppleH1CLCD provider_path=IOService:/…/AppleH1CLCD props=…
kona appleclcd: meta=0x… alloc=1 init=1 attach=1 start=0 path=IOService:/…/AppleH1CLCD/AppleCLCD why=…
kona appleclcd: prop IOClass=AppleCLCD
kona appleclcd: prop IOFramebuffer=<boolean 1>
kona appleclcd: prop IOFramebufferUnit=0
kona appleclcd: prop IOFBWidth=1080
kona appleclcd: prop IOFBHeight=2376
kona appleclcd: prop IOFBRowBytes=4320
kona appleclcd: prop IOFBSize=10264320
kona appleclcd: prop displayType=0
```

**离线判据**：kernel.macho 里能检索到 `kona appleclcd:`、`AppleCLCD`
类名字符串和子节点属性键。

**上机判据**：出现以上 `kona appleclcd:` 行（alloc/start/path 三态齐全），
无 panic、用户态正常；若 backboardd 开始 `open` 任何 AppleCLCD 相关服务，
或 SpringBoard 不再崩 `FBSDisplayMonitor`，即为突破。

## 5. 构建与四个 md5

构建走 `/opt/in2020/build.lock`（flock 全程持有）、`JOBS=6`、
`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`、
`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`、`KONA_APPLE_CLCD=1`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs129.img`** | **`aaab2feea5b7b13c2be139e180a418b8`** | `29597efdc18714b25c6498e786e6061559a1d2d3d369eb8f55923a7bdb0f62f0` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `c734782fb4ff7037e56969dc4b199fed` | `cf9743ebdc037fededb28468a14f767fdb0b31fa12c9c24a0407d0d0f6fe688d` | 56188928 |
| `out-ufs52y/…/payload/payload.img` | `471d96a4f5e9d56577644299e39f24e2` | `f65e9951f26467a95a32e19ee08a814a3027efc82eccf11ab58569986a051fa3` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`db0f0a1f2b29d589ba7db5d80855f7bcf0cdef335d07ce3808adab02c3cf039c`；
ADT sha256：`be2a242e1ba21f8b7705ba40adfc11218af7c84f3ba75726f888456f13a247ba`；
trust cache fileset sha256：`6f52615eb782110cfd8b08b0be51c2ffa84dbd21d0d869cb3e8baec09f144d3a`。

### 5.1 构建后离线核验（已做）

- `kernel.macho` 内 `kona appleclcd:` 字符串 **11** 处、
  `site.AppleCLCD` **1** 处（注入类的 OSMetaClass site）、
  `AppleCLCD` 共 **6** 处、`IOFramebufferUnit` **3** 处、
  `com.apple.driver.AppleMobileDispH10P` **1** 处（`stockkext=` 检查串）；
- `kernel.macho` 从 56184832 B（ufs126）增到 56188928 B，diff 正好 4096 B
  （新增类 + 探针），说明归档重建生效；
- `payload.json` 的 `kernel_args` 含 `kona-custom=0 kona-completion=0
  kona-appleclcd=1 smp=1 cpumask=0xff` 与全部安全闸；
- `registerService()` 在本 XNU 的 `copyNotifiers(gIOMatchedNotification,
  kIOServiceMatchedState, …)` 里置 matched 位，所以即使子节点 `start=0`，
  它仍会进入 `kIOServiceMatchedState`，会被
  `IOService::getMatchingServices` / backboardd 的
  `IOServiceMatching("AppleCLCD")` 枚举到（visibility 不依赖 start 成功）。

## 6. 边界与风险

- 只新增一个显示子节点与只读探测；主 AppleH1CLCD provider、UFS/挂载/安全闸
  补丁序列均未改；
- 注入类与 stock `AppleCLCD` 同名：若将来把
  `com.apple.driver.AppleMobileDispH10P` 加回预链接集合，会重复注册类名，
  必须先移除注入（本轮明确不加 H10P）；
- 子节点 `start` 预期返回 0（无 `bootMapping`/`primary`），因此“节点已发布但
  未真正驱动 scanout”；这不是 panic，属于安全闸行为；
- 若要在设备上运行 **stock** `AppleCLCD`（`site.AppleCLCD`，含真实
  DPU/DSI/backlight start 路径），需把 `AppleMobileDispH10P` 加回预链接 roots
  （ufs53j 的挂载 EBUSY 风险；但探针现已延后到挂载之后，风险窗口已缩小），
  这需要协调者单独决定；
- 本轮只本地构建，未刷机，`hardware_tested=false`。
