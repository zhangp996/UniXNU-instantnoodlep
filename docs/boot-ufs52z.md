# boot-ufs52z：先定位 ufs52y 的 data abort，再修“基类元类未构造就发布”

ufs52y 实机黑屏并 panic：

```
kona legacy-display: registration observed class=NativeLegacyDisplay
kona legacy-display: registered (NativeLegacyDisplay)
kona legacy-display: IORegistry NativeLegacyDisplay absent
kona legacy-display: IORegistry IOMobileFramebufferLegacy absent
PANIC
<fffffff007084e2b> at pc 0xfffffff007883130, lr 0xfffffff007883164
x0: 0xfffffff006c74540   x21: 0xfffffff006c74540
esr: 0x96000005  far: 0x0
```

本轮先做符号化与根因分析，再给 `boot-ufs52z.img`；未刷机。

## 1. 符号化（mach.development.bcm2837.unstripped）

| 地址 | 符号 + 偏移 | 说明 |
| --- | --- | --- |
| `0xfffffff007883130` | `OSMetaClass::addInstance(OSObject const*, bool) const + 0x30` | 故障 pc |
| `0xfffffff007883164` | `OSMetaClass::addInstance(OSObject const*, bool) const + 0x64` | lr（返回点） |
| `0xfffffff007084e2b` | 无函数符号（原生 `__TEXT` 内，最近的是局部数据 `___doprnt.digits`） | panic 输出/调用者帧，不是故障点 |

`addInstance` 的反汇编（同一条路径）：

```
fffffff00788312c  ldr  x8, [x21, #0x8]     ; x8 = this->reserved
fffffff007883130  ldr  x9, [x8]            ; ← 故障：reserved == 0，读 [0]
...
fffffff007883150  ldp  x8, x0, [x21, #0x8]
fffffff007883160  bl   addInstance          ; 递归到 superClassLink
fffffff007883164  ldr  x8, [x21, #0x8]     ; lr 落在递归调用之后
```

`x0 = x21 = 0xfffffff006c74540` 是 8796 原始
`IOMobileFramebufferLegacy::gMetaClass` 对象；它的 `reserved`（+0x8）为 0，
说明这个 MetaClass **从未被构造**，不是普通空指针解引用。

## 2. 根因：发布早于基类 kext 的启动

不是“`new NativeLegacyDisplay` 在基类元类初始化前创建实例”这么简单：

- `new` 本身只分配内存；真正调用 `addInstance` 的是
  `IOService::start()` 的首次 publish 分支（`IOService.cpp:5254`），
  而 `getMetaClass()->addInstance(this)` 会沿 `superClassLink` 递归到
  `IOMobileFramebufferLegacy` 元类。
- 我们的 `NativeLegacyDisplay` 元类在 `preModLoad/postModLoad` 时已经构造，
  所以按旧实现能打印 `init=1`、`registered`；但它的父元类
  `IOMobileFramebufferLegacy::gMetaClass` 仍是全 0 对象。
- 触发点在 **publish/start**，因此在打印完
  `registration observed`（cpp 的 `registerService` 覆盖在我方
  `IOService::registerService()` 返回后记录）和两条 IORegistry 查询之后，
  IOConfig 线程才开始 `IOService::start()`，随后在 addInstance 里 data abort；
  这正好解释了“已注册但 registry 仍 absent，然后 PANIC”。

父元类为空的原因是调用顺序：

1. `bsd_init.c` 在 `IOKitBSDInit()` 之后直接调用
   `native_legacy_display_late_probe()`（由
   `#if XNU_NATIVE_LEGACY_DISPLAY` 编入，配置为 1）；
2. 我们 ufs52y 的实现把 `preModLoad/postModLoad`、`new`、`init`、
   `attach`、`registerService` 全部放在这个 **早** 入口里；
3. 真正“启动 `com.apple.iokit.IOMobileGraphicsFamily`”的
   `kona_display_audit()` 在 `kona_display_probe()`（SystemOS 挂载后、
   kern_exec）里才执行，晚于 `bsd_autoconf`。

于是：发布时原始 family 的 C++ 构造函数（`MetaClass::MetaClass` 链）还没跑，
`gMetaClass->reserved` 为 0，`addInstance` 递归到它即 `far=0x0`。

结论：**实例创建没有问题，问题是“在 family kext 启动前就 registerService”。**
旧 ufs52y 日志里的 `registration observed` 是 cpp 的 registerService 覆盖，
不是基类已就绪的证明。

## 3. start() 是否依赖原厂实现

官方 `start()` → `startDisplay(provider)` → `IOMobileFramebufferLegacy::start(provider)`
（原始槽 86）。反汇编槽 86 的首个动作是通过 `IOMobileFramebuffer` 基类 vtable
槽 88 调 `IOService::start(provider)`（`ldr x8,[x8,#0x2c0]; blr x8`，
目标 `0xfffffff0078e9368 = IOService::start`），随后才是 family 侧逻辑：

- 首段不碰 DPU，但会调用多个后端虚槽；本轮 8796 的推断槽
  （`startHardware`=337 等）如果错位，可能误入原厂代码；
- `startDisplay` 里的 `offline-legacy-pm/phase` 分支、`startVsync`、
  `startDirect` 都会继续走 `NativeLegacyDisplay` 的自有路径，需要
  GOP/IOSurface 资源齐全。

因此 ufs52z 把“发布/start”做成默认关闭的可选项，第一次上机只验证
family 加载、元类链和实例创建；避免在槽位未回归前再次进 start。

## 4. 修正

`scripts/LegacyDisplayProbe.cpp`：

1. 新增 `kona_family_ready()`：显式
   `OSKext::loadKextWithIdentifier("com.apple.iokit.IOMobileGraphicsFamily",
   false, false, kOSKextExcludeNone, kOSKextExcludeNone)`，打印 `rc/loaded`；
   用 `OSMetaClass::getMetaClassWithName("IOMobileFramebufferLegacy")` 查基类，
   打印 `class/size/super`。**基类元类不存在就只打印并返回，不创建实例。**
2. `kona_owned_metaclass_ready()`：family 就绪后才 `preModLoad/static init/
   postModLoad`，打印 `NativeLegacyDisplay` 元类地址、size、父类；只执行一次。
3. `kona_create_instance()`：打印 `instance=`、class/size、`init=`；
   失败时 `release()` 并打印，不 panic。
4. 早入口 `native_legacy_display_late_probe()`（IOKitBSDInit）只做
   “加载 family + 创建实例”，**不发布**；
   晚入口 `native_legacy_display_probe()`（`kona_display_probe` 的 audit 之后）
   复查 family/元类，只有命令行 `kona-legacy-start=1` 才
   `attach+registerService`（默认 0，本轮就是 0）。
5. `native_legacy_backend_guard()` 从 `panic()` 改为
   `IOLog + thread_terminate(current_thread())`，任何未分类叶只停线程不 panic。
6. 其余 `native_legacy_*` 观察钩子保持“只打印/返回安全值”。

本轮命令行新增 `kona-legacy-start=0`，其余官方参数不变。

## 5. 构建与四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、
`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs52z.img`** | **`a48df24a43c53f80bbc09da806052fe5`** | `4e2124bf59f7fcd2e216d508246ec793927d0e41482dfddb2cd028b00dce57f6` | 139,321,344 |
| `out-ufs52y/…/kernel/kernel.macho` | `138f5dc6eecdec4f7c680c3713e22224` | `6a879f9d50ddfee13d811f67a007afb5b99bc1ff1d61a98f2cd652a59c95b9f0` | 56,176,640 |
| `out-ufs52y/…/payload/payload.img` | `d7c8b6c34e245a8f0a1d05f771957098` | `906156aff92300022bee6404c1c6b97a6851107150b7ac024ddc42a22e2525be` | 134,217,728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67,704 |

显示 archive sha256：`7e35d8aead1c40b73f71a954fef84585dcef3a9e47a1a9e2c94999dd88f50a96`；
probe 源 sha256：`74523542…`；候选仍为 `b33ca960…`。
`kernel.macho` 中已含 `early probe (IOKitBSDInit)`、`family load rc=`、
`owned metaclass=`、`publication deferred` 等字符串。

## 6. 上机期望日志

```
kona legacy-display: early probe (IOKitBSDInit)
kona legacy-display: family load rc=0x0 loaded=1 meta=0x…   ; 若 0xdc000001/0 也会打印
kona legacy-display: family metaclass class=IOMobileFramebufferLegacy size=0x1660 super=…
kona legacy-display: preModLoad=0x…
kona legacy-display: postModLoad=0
kona legacy-display: owned metaclass=0x… class=NativeLegacyDisplay size=0x1660 super=IOMobileFramebufferLegacy
kona legacy-display: instance=0x…
kona legacy-display: instance class=NativeLegacyDisplay size=0x1660
kona legacy-display: init=1
kona legacy-display: kona-legacy-start=0 (present=1)
kona legacy-display: instance kept, publication deferred (kona-legacy-start=0)
kona legacy-display: IORegistry NativeLegacyDisplay absent
kona legacy-display: IORegistry IOMobileFramebufferLegacy absent
...
kona legacy-display: probe after audit (late archive linked)
kona legacy-display: family load rc=0x… loaded=1 meta=0x…
kona legacy-display: instance already created (0x…)
kona legacy-display: instance kept, publication deferred (kona-legacy-start=0)
```

判定：

- **不再有 addInstance panic** 是本轮通过条件；
- 若 `family metaclass absent`，说明 `loadKextWithIdentifier` 在本树仍失败，
  下一步不是猜槽位，而是把 family 的加载结果/错误码和
  `OSKext::isKextWithIdentifierLoaded` 作为下一轮输入（必要时走
  “内核自注册基类元类”的 52m 路线，但那是另一条实验线）；
- 只有当 `kona-legacy-start=1` 时才进入 `attach+registerService`，那时
  才会调用原厂 `IOMobileFramebufferLegacy::start`，需要单独一轮验证。

## 7. 改动文件

- `scripts/LegacyDisplayProbe.cpp`：family 先加载/校验、实例创建与发布分离、
  失败只打印、guard 不 panic、新增 `kona-legacy-start` 门控
- `docs/boot-ufs52z/`：本轮生成的 header、original-bindings.S、build-report.json
- `docs/boot-ufs52z.md`、`docs/boot-ufs52z.json`
- 其余（board.toml、defconfig、builder、payload 参数）沿用 boot-ufs52y；
  `kona-legacy-start=0` 只加在 payload 命令行
