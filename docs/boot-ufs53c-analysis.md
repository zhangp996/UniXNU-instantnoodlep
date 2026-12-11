# boot-ufs53b panic 离线分析：不是 DT/DPU，是原厂 `init()` 未执行（IOCommandGate 为空）

本轮只做离线分析，未出镜像、未刷机。结论先行：**panic 的 pc/lr 不在
`AppleMobileDispH10P`，而在 `com.apple.iokit.IOMobileGraphicsFamily` 的
`IOMobileFramebufferLegacy::start()` 槽 86 内；根因是我们的 ABI header 把
vtable 槽 21 映射成了 `IOService::init`，原厂
`IOMobileFramebufferLegacy::init()` 从未执行，它创建的
`IOCommandGate`（对象 +0x13b0）为空，start 在 +0xc7c 解引用它而崩溃。**
与 `reg`/`interrupts`/`backlight` 等 DT 资源无关，也与 0x38 偏移无关。

## 1. 地址归属：pc/lr 属于 IOMobileGraphicsFamily，不属于 AppleMobileDispH10P

从 `out-ufs52y/.../kernel/kernel.json` 的 extents（ufs53b 内核）：

| 模块 | 段 | 范围 |
| --- | --- | --- |
| `com.apple.driver.AppleMobileDispH10P` | `__TEXT` | `0xfffffff0041b8900` – `0xfffffff0041d57bc` |
| 同上 | `__TEXT_EXEC` | `0xfffffff004e94000` – `0xfffffff004f17d5c` |
| `com.apple.iokit.IOMobileGraphicsFamily` | `__TEXT_EXEC` | `0xfffffff004e29000` – `0xfffffff004e5d544` |

`pc=0xfffffff004e43548`、`lr=0xfffffff004e43528` 都落在 IOMobileGraphicsFamily
的 `__TEXT_EXEC`（偏移 `0x1a548`/`0x1a528`），**不在** AppleMobileDispH10P 的
任何段内。`AppleMobileDispH10P` 的 `__TEXT` 基址确实是
`0xfffffff0041b8900`，但它的可执行段从 `0x4e94000` 才开始，pc 在它之前。

用 8796 的 338 槽表（`docs/display-abi-8796/mobile-graphics-legacy-abi-8796.json`）
对齐：

```
pc 0xfffffff004e43548 -> slot 86 (IOMobileFramebufferLegacy::start)
                         函数基址 0xfffffff004e428cc，偏移 +0xc7c
lr 0xfffffff004e43528 -> 同一函数，偏移 +0xc5c
```

所以崩溃发生在原厂 `IOMobileFramebufferLegacy::start(IOService *)` 的后段，
不是 H10P 的代码。

## 2. 指令级故障点：`this->0x13b0` 为空后被解引用

`0xfffffff004e43544` 起（prelinked kernel.macho 中同一地址）：

```
fffffff004e43538  mov  x9, #0
fffffff004e4353c  str  x9, [sp, #0x10]
fffffff004e43540  str  xzr, [x8, #0x13d8]
fffffff004e43544  ldr  x0, [x8, #0x13b0]      ; x8 = this（x19/实例）
fffffff004e43548  ldr  x8, [x0]                ; ← pc：x0 == 0，读 [0]
fffffff004e4354c  ldr  x8, [x8, #0xb0]
fffffff004e43550  blr  x8                      ; 调用 gate 的虚方法
fffffff004e43554  ldr  x0, [sp, #0x98]
```

- `x8` 在 `0x...5344` 时就是 `this`（panic 里 `x8/x19 =
  0xfffffff535fb5000`，即我们的 `NativeLegacyDisplay` 实例）；
- `x0 = *(this + 0x13b0)`，随后的 `ldr x8,[x0]` 若 x0 为空即 fault；
- `x23 = 0xfffffff006023250` 正是原厂 `IOMobileFramebufferLegacy` 的
  `__ZTV - 16`（vtable 头），与"实例的基类 vtable 已被绑定"一致。

**关于 `x2 = -0x38`**：故障指令 `ldr x8,[x0]` 只用 `x0`，不使用 `x2`。
`x2` 是 caller-saved 寄存器，在 `0x...5344` 之前最近的两个调用
（`0x...518 bl 0x4e43c9c`、`0x...524 bl 0x4e43cd8`）都不写 `x2`；它是更早
调用留下的残留值（-0x38 = `x29-0x38` 附近的一个栈偏移量，见
`0x...5568 stur x0,[x29,#-0x38]` 的同类用法）。因此
"空指针 + 结构体偏移 0x38"的判断不成立；真正的空指针是
`this->0x13b0`。

## 3. `+0x13b0` 只在原厂 `init()` 里创建

在整个 IOMobileGraphicsFamily `__TEXT_EXEC`（`0x4e29000`–`0x4e5d544`）中，
对 `+0x13b0` 的写只有一条：

```
fffffff004e424f0  str  x0, [x8, #0x13b0]
```

它属于槽 21（`init(OSDictionary *)`，函数基址 `0xfffffff004e42404`）。
该指令前的调用链：

```
fffffff004e424e4  mov  x1, #0
fffffff004e424e8  bl   0xfffffff004e5ce90   ; binding stub
fffffff004e424ec  ldr  x8, [sp, #0x10]      ; this
fffffff004e424f0  str  x0, [x8, #0x13b0]    ; this->gate = 返回值
```

`0x4e5ce90` 是 prelink 绑定桩：`adrp x16,0x6021e000; ldr x16,[x16,#0x8e8];
br x16`，绑定表 `0xfffffff00601e8e8` 的值是 `0xfffffff007914fa4 =
IOCommandGate::commandGate(OSObject *, IOFunc)`。所以：

**`this+0x13b0` = 原厂 init 创建的 `IOCommandGate`。**

同一 init 还：

- 通过基类 vtable `0xfffffff0060215f0 + 0xb8`（=槽 21）调用
  `IOService::init(OSDictionary *)`（目标 `0xfffffff0078e939c`）；
- 解析 boot arg `iomfb_enable_edr_scaling`（字符串 VA `0xfffffff0041a0cb`，
  调用 `0x4e2d61c`）；
- gate 创建失败时打印 `"DISPLAY DRIVER FAILED TO LOAD" @IOMobileFramebufferLegacy.cpp`
  （该字符串由 `0x4e42800` 附近的 adrp/add 引用；`0x4e42510`/`0x4e425b8` 的
  `__PRETTY_FUNCTION__` 也证明这是槽 21）。
## 4. 为什么原厂 init 没执行：我们的槽 21 映射错了

对 ufs53b 实际 archive 里的 `NativeLegacyDisplay.late.o` 解析
`__ZTV19NativeLegacyDisplay` 重定位：

```
slot   0 -> __ZN19NativeLegacyDisplayD1Ev
slot   1 -> __ZN19NativeLegacyDisplayD0Ev
slot  14 -> __ZN19NativeLegacyDisplay4freeEv
slot  21 -> __ZN9IOService4initEP12OSDictionary      ← 错：应是 IOMobileFramebufferLegacy::init
slot  86 -> __ZN19NativeLegacyDisplay5startEP9IOService
slot 141 -> __ZN19NativeLegacyDisplay13newUserClientE...
```

对象里没有任何 `IOMobileFramebufferLegacy::init` 的未定义引用（157 个
Legacy 绑定里没有它），因为生成的 header 只声明 168..337 槽，0..167 全部
继承 `IOService`；`NativeLegacyDisplay.cpp` 也没有 `init()` override。
于是 probe 里 `display->init()` 调用的是 `IOService::init`，
`+0x13b0` 保持未初始化的值（本次为 0），start 一读就崩。

实例本身没问题（`x8/x19` 有效、`x23` 是绑定后的 vtable），
**缺的是 init 阶段的那一次原厂调用**。

## 5. 原厂 start 真正需要什么（暂时）

对槽 86 整段做字符串引用扫描，只看到 boot arg 和 service 名，没有任何
DT 属性名：

```
iomfb_panic_on_boot_failure
iomfb_disable_display
iomfb_drop_obsolete_swap
iomfb_drop_noop_swap
iomfb_swap_reject_panic
iomfb_benchmark_fps
iomfb_abort_swap_disable
light-em-up
IOCoreSurfaceRoot
use-legacy-DART
iommu-parent
setParameter
iomd-early-reclaim
iomd-cache-ttl
```

槽 21（init）也只有 `iomfb_enable_edr_scaling` 一个 boot arg。也就是说：

- 这一层 generic `IOMobileFramebufferLegacy` 不读取 `reg`/`interrupts`/
  `backlight` 等 DT 资源，**不需要**先补 DT 节点；
- DPU/DSI/backlight 的硬件寄存器路径属于平台子类
  `AppleMobileDispH10P`/`AppleCLCD`，我们并没有实例化那条类链；
- start 接下来更可能卡在 `IOCoreSurfaceRoot` 服务缺失、`light-em-up`
  背光路径、`iommu-parent`/`use-legacy-DART` 的 DART 配置上——这些都要等
  gate 修好后由它自己的 IOLog 告诉我们。

## 6. 结论与下一版镜像的最小改动（尚未构建）

**不选 (a) 补 DT，也暂不切 (b) offline 路径**。当前崩溃是 ABI 映射 bug，
不是资源缺失；先修 init，否则任何资源补充都不会被读到。

建议 ufs53c 的最小改动（一行 header + 现有 binder 自动完成绑定）：

1. `scripts/build-gop-legacy-display.py` 的 `generate_header()` 在
   `IOMobileFramebufferLegacy` 的 `public:` 里加：

   ```cpp
   // 8796: original init creates the IOCommandGate at +0x13b0
   virtual bool init(OSDictionary *properties = nullptr) override;
   ```

2. builder 的绑定逻辑不用改：对象 vtable 槽 21 会变成
   `__ZN25IOMobileFramebufferLegacy4initEP12OSDictionary`，现有的
   `write_bindings()` 会把它 `.set` 到槽 21 的原始地址
   `0xfffffff004e42404`。
3. probe 在 `display->init()` 后增加一行证据日志：
   `*(void **)((char *)display + 0x13b0)`（gate 指针），确认非零；
   并保留现有 start 失败不 register/release/terminate 的策略。
4. 预期：原厂 init 打印/创建 gate 成功，start 越过 +0xc7c，进入
   `IOCoreSurfaceRoot`/`light-em-up`/DART 或 DPU 路径；串口下一条
   IOLog 就是下一轮要补的资源。

离线验证（本轮已在 /tmp 做，不改树）：把上述 `init` override 加进 header
副本并用同一 kernel compile record 编译，得到

```
slot 21 -> __ZN25IOMobileFramebufferLegacy4initEP12OSDictionary
Legacy init import: ['__ZN25IOMobileFramebufferLegacy4initEP12OSDictionary']
Legacy imports total 158
```

证明该改法会让槽 21 变成原厂 init（随后由 binder 绑到
`0xfffffff004e42404`）。

若修好 init 后 start 仍失败，再二选一：

- (a) 只有当串口出现明确的 `getProperty("reg"/"interrupts"/...)` 失败时，
  才从 vendor DT 拷对应节点；目前没有任何证据；
- (b) 若 start 依赖 `IOCoreSurfaceRoot` 或平台子类服务而本树没有，
  再切 `offline-legacy-phase/pm` 的 offline 路径，由我们的
  `start()` 直接绑 GOP 后端，不调用原厂 start。

## 7. 证据索引（地址/文件）

| 证据 | 位置 |
| --- | --- |
| pc/lr 归属 | IOMobileGraphicsFamily `__TEXT_EXEC` `0x4e29000`–`0x4e5d544`，偏移 `0x1a548`/`0x1a528` |
| slot 86 基址/偏移 | `0x4e428cc`，pc `+0xc7c`，lr `+0xc5c` |
| 故障指令 | `0x4e43544 ldr x0,[x8,#0x13b0]`；`0x4e43548 ldr x8,[x0]` |
| `+0x13b0` 唯一写 | `0x4e424f0 str x0,[x8,#0x13b0]`（slot 21 `init`，基址 `0x4e42404`） |
| gate 绑定 | `0x601e8e8 -> 0x7914fa4 IOCommandGate::commandGate` |
| super init | 基类 vtable `0x60215f0 + 0xb8` → `0x78e939c IOService::init(OSDictionary*)` |
| 我们的槽 21 | `NativeLegacyDisplay.late.o`: `__ZN9IOService4initEP12OSDictionary` |
| start 字符串 | `0x4e42d98 light-em-up`、`0x4e42e44 IOCoreSurfaceRoot`、`0x4e431f4 use-legacy-DART`、`0x4e4321c iommu-parent` 等 |

本轮未构建镜像、未给 md5；下一步是否出 ufs53c 由上述 evidence 决定。
