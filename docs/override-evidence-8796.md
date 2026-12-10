# 8796 override 槽位证据表（ufs52e 配套）

按协调者要求：先做安全实验 `ufs52e`（让 family kext 真正 start），再用**可验证证据**
识别 override 槽位；**不猜槽位、不启用盲 ABI provider**。本文件给出证据表与结论。

## 1. 方法

- 从我们自己的 kernel 取 `IOService` 的**真实 vtable**：`__ZTV9IOService`
  = `0xfffffff0071c08a8`，方法从 +16 开始，共 **168** 槽；用 `llvm-nm` 得到每个槽的
  符号名（我们的构建有符号）。
- 8796 的 `IOMobileFramebufferLegacy` vtable = `0xfffffff006023260`，共 **338** 槽；
  把第 0..167 槽与 `IOService` 第 0..167 槽逐一比较：**原地址 ≠ IOService 地址** 的
  就是 kext 覆盖的槽；再用 kext 的 `__PRETTY_FUNCTION__` 字符串/反汇编交叉验证签名。
- 字符串证据来自 prelinked kernel 中该 kext 的 `__TEXT`/`__TEXT_EXEC`
  （`__TEXT 0xfffffff00419bb40/0x8378`，`__TEXT_EXEC 0xfffffff004e29000/0x34544`）。

## 2. 13 个 override 的证据表

| slot | 原函数地址 | IOService 同槽符号 | 证据（字符串/行为） | 推断签名 | 状态 |
| --- | --- | --- | --- | --- | --- |
| 0 | `0xfffffff004e41c34` | `IOService::~IOService()` | `brk #1` thunk；引用 `IOMobileFramebufferLegacy`/`.cpp` | `~IOMobileFramebufferLegacy()` | 槽位确认；thunk 无正常体 |
| 1 | `0xfffffff004e41c48` | `IOService::~IOService()` | `brk #1` thunk；同上 | 删除析构 | 槽位确认；thunk 无正常体 |
| 7 | `0xfffffff004e41c54` | `IOService::getMetaClass()` | 返回 `0xfffffff006c74540`（metaclass） | `const OSMetaClass *getMetaClass() const` | **确认** |
| 14 | `0xfffffff004e42614` | `IOService::free()` | 槽位覆盖；引用 `IOMobileFramebufferLegacy::start`/`.cpp` | `void free()` | **确认（槽位+基类）** |
| 21 | `0xfffffff004e42404` | `IOService::init()` | `virtual bool IOMobileFramebufferLegacy::init(OSDictionary *)` | `bool init(OSDictionary *)` | **确认（字符串）** |
| 44 | `0xfffffff004e4dabc` | `IORegistryEntry::setProperties()` | `virtual IOReturn IOMobileFramebufferLegacy::setProperties(OSObject *)` | `IOReturn setProperties(OSObject *)` | **确认（字符串）** |
| 79 | `0xfffffff004e468a8` | `IOService::systemWillShutdown()` | 槽位覆盖；无字符串 | `void systemWillShutdown(IOOptionBits)` | 确认（槽位+基类） |
| 85 | `0xfffffff004e42644` | `IOService::probe()` | 槽位覆盖；引用 start 字符串 | `IOService *probe(IOService *, SInt32 *)` | 确认（槽位+基类） |
| 86 | `0xfffffff004e428cc` | `IOService::start()` | `virtual bool IOMobileFramebufferLegacy::start(IOService *)` | `bool start(IOService *)` | **确认（字符串）** |
| 87 | `0xfffffff004e43ff4` | `IOService::stop()` | `virtual void IOMobileFramebufferLegacy::stop(IOService *)` | `void stop(IOService *)` | **确认（字符串）** |
| 111 | `0xfffffff004e482bc` | `IOService::getWorkLoop()` | 槽位覆盖；无字符串 | `IOWorkLoop *getWorkLoop() const` | 确认（槽位+基类） |
| 141 | `0xfffffff004e44840` | `IOService::newUserClient()` | 槽位覆盖；无字符串 | `IOReturn newUserClient(task_t, void *, UInt32, IOUserClient **)` | 确认（槽位+基类） |
| 155 | `0xfffffff004e52390` | `IOService::setPowerState()` | 槽位覆盖；无字符串 | `IOReturn setPowerState(unsigned long, IOService *)` | 确认（槽位+基类） |

说明：每个槽的“原函数地址 ≠ IOService 同槽地址”是**机器可验证**的；字符串进一步
确认了 `init/setProperties/start/stop`。没有字符串的槽位（79/85/111/141/155）仍由
**槽位索引 + IOService 同槽符号**确认，签名取自 IOService 基类，未猜测。

## 3. getAttribute / setAttribute / 像素信息 / startHardware

对 prelinked kernel 的全局字符串与 kext 段做了穷举搜索：

```
IOFramebufferInformation      0
IOFBPixelInformation          0
getAttribute                  0
setAttribute                  0
getPixelInformation           0
getDisplayDimensions          0
startHardware                 0
```

kext 的 `IOMobileFramebufferLegacy` 字符串只覆盖这些方法：
`clear_up_swap_queue_gated, disp_has_no_clients_gated, fetchASGCoeffs,
findAndRetainService, getCurrentActiveRegions_gated,
get_HDCP_downstream_state_gated, get_color_remap_mode,
get_protection_options_gated, hdcp_get_reply, hdcp_send_request_gated,
hotPlug_notify_gated, init, isDevice, isLayerValidForSwap, memcpy_reg,
parse_RTP_boot_args, readDataInEDT, record_swap_info_gated,
reprogramDisplayWithDummySwapAPT_gated, setDisplayRefreshProperties,
setProperties, setSystemConsoleMode_gated, spinner_surface_alloc, start, stop,
surface_complete, swap_submit, updateBufferMappingCount_gated,
verifyKeepOnScreen_gated, writeDebugInfo_gated`。

User client 只看到 `hdcp_get_reply/s_hdcp_get_reply/s_hdcp_send_request/stop`；
另有 `DisplayAttributes`/`_copyDisplayAttributes` 字符串，但没有对应的 provider 方法名。

**结论：** `getAttribute`、`setAttribute`、`getPixelInformation`、
`getDisplayDimensions`、`startHardware` 在 8796 的这条 kext 里**没有字符串/符号证据**，
无法确认槽位与签名；按协调者第 3 条，**不实现**这些槽位，也不启用
`offline-legacy-gop=1`。`start`/`stop` 的证据是充分的，但仅凭这两个不足以发布一个
可用的 `IOMobileFramebuffer` provider（还缺属性/像素/用户客户端契约）。

## 3b. DisplayAttributes / _copyDisplayAttributes 的使用者

字符串确实在 kernelcache 里，但**没有任何使用者**：

- `DisplayAttributes` 位于 `0xfffffff0041786fa`（`__PRELINK_TEXT`，RO）；
- `_copyDisplayAttributes` 位于 `0xfffffff004182866`（同段，`DisplayAttributes` 的
  第二个副本在其后 5 字节处，属于同一条 `_copyDisplayAttributes` 字符串）。
- 对 native kernel 的 `__TEXT`/`__TEXT_EXEC`/`__PRELINK_TEXT`/`__PLK_TEXT_EXEC`
  做了三类引用扫描：
  1. `adrp/add` 计算字符串地址；
  2. `ldr/ldur [pc, #imm]` 字面量池；
  3. 所有 DATA/PRELINK 段的 8 字节指针。
- 结果：**0 个 xref、0 个字面量、0 个数据指针**。这些串是原 kext `__TEXT`
  里随镜像保留的**用户态/框架字符串**，内核代码没有引用，不能据此定位
  `getAttribute/setAttribute` 的实现体。

结论：**不能**用 `DisplayAttributes`/`_copyDisplayAttributes` 证明 Legacy 有
attribute 虚方法；也不能据此反推出槽位。

## 3c. User client / IOSurface 交互

- `newUserClient`（slot 141，`0xfffffff004e44840`）的反汇编：
  - 通过静态类指针 `[0xfffffff00601f000+0xdc8]` 取 user client 类对象，
    调 `[class]+0x68`（分配/初始化），再按 `[obj]+0x5d0`、`+0x360`、`+0x2b0`、
    `+0x368` 依次调用；
  - 日志字符串 `"%s: newUserClient(%d)"`（`0xfffffff0041a1712`）。
  这是**原始 IOMobileFramebufferUserClient 的创建路径**，不是 attr 方法。
- 对 kext `__TEXT_EXEC` 的所有 `bl` 做符号解析：**没有**直接调用
  `IOSurface`/`IOGraphics`/`IOFramebuffer` 符号；surface 交互全部走
  **IOSurface 对象的虚调用**（`ldr x8,[x0]; ldr x8,[x8,#off]; blr x8`），
  即 pixel/swap 契约来自 `IOSurface` 对象，而不是 Legacy 的
  `getPixelInformation`。
- `setProperties`（slot 44，`0xfffffff004e4dabc`）读取的键是
  `CollectStatistics`、`IOMFBPreserveContents`、`MFBSetConsoleMode`
  （`0xfffffff0041a2076/2088/20a0`），并通过 `IORegistryEntry` 的属性
  虚调用（`[x0]+0x138`/`[x0]+0x6b8`）读写；这是 **IOKit property** 通道，
  不是 `getAttribute/setAttribute`。
- kext 的 `IOMobileFramebufferUserClient` 字符串方法只有
  `hdcp_get_reply/s_hdcp_get_reply/s_hdcp_send_request/stop`；
  `DisplayAttributes`/`_copyDisplayAttributes` 的用户态框架串在内核无引用。

## 3d. 明确结论（provider 契约设计）

**8796 的 IOMobileFramebufferLegacy 不定义 `getAttribute`、`setAttribute`、
`getPixelInformation`、`getDisplayDimensions`、`startHardware`**（无字符串、
无符号、无 xref）。它的可用契约是：

- `start/stop`（slot 86/87，签名已由字符串确认）；
- 继承的 IOService 生命周期（13 个 override 已确认）；
- `newUserClient`（slot 141）创建原始 user client（WindowServer 走它）；
- `setProperties`（slot 44）处理 `CollectStatistics/IOMFBPreserveContents/
  MFBSetConsoleMode`；
- swap/surface 通过 `IOSurface` 对象虚调用完成，pixel 信息来自 surface，
  不是 Legacy 的 pixel 方法。

因此 provider 的最小实现应围绕 **start/stop + 原始 newUserClient + IOSurface/swap**
设计；**不要**实现不存在的 `getAttribute/setAttribute/getPixelInformation`。
在拿到 ufs52e 的 registry 输出前不启用 provider。

## 4. ufs52e 安全实验

`boot-ufs52e.img` 在 `kona_display_audit()` 里把
`OSKext::loadKextWithIdentifier("com.apple.iokit.IOMobileGraphicsFamily", ...,
kOSKextExcludeNone, kOSKextExcludeNone)`（即真正 **start**，不是只 load），并打印：

- `start ... -> 0x<kr> loaded=<0/1>`；
- 两个类的 `meta/size/super`；
- registry 中所有 `Display/Framebuffer/IOMobile/IOFramebuffer` 类名与 service 名
  （最多 40 条），以及 match 数。

彩条直写 fallback 保留；`offline-legacy-gop` 未启用；未刷机。

四个 md5：

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52e.img`** | **`a5bdaf912e04f0e4aa139bf369199902`** | `49f50e7516b81348c4943dab4d0f1bf1785b5a102b6d343fd7940c7f7a964f4d` |
| `out-ufs52e/.../kernel/kernel.macho` | `110bfe7ffcca619d536b1a14bff264be` | `c2061b14c48d4afb9e923198491473d96df766f4216759990d6642e004291257` |
| `out-ufs52e/.../payload/payload.img` | `e5815abd24ee7fd2733a4d2b928b0689` | `cb018e9652cda4dd3b937732ec9466526fcc3cb8a28df8a5ae80f9f6be8b7d0a` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

payload 参数含 `kona-skip-ignition=1`、`build-tag=ufs52e`；kernel 中可见
`kona audit: start ...`、`kona audit: registry class=%s` 字符串。

实机日志（start 的 kr、registry 类名列表、provider 等待项）尚未回传，
这正是下一步要看的输出；`offline-legacy-gop` 保持关闭。

## 5. 下一步（需 ufs52e 实机日志）

1. 看 `kona audit: start ... -> 0x...` 与 registry 列表：
   - 若类 `IOMobileFramebufferLegacy/IOMobileFramebuffer` 出现：说明 start 后注册表可用，
     可继续从**实机 metaclass** 取 `alloc` 实例并做**不依赖方法名**的最小发布实验
     （仍先只打印，不启用 provider）。
   - 若仍 `meta=none` 或 start 失败：说明 prelink 中该 family 在本平台无法启动，
     需要换 `IOMobileFramebuffer` 的注册方式或补 provider nub。
2. `getAttribute/setAttribute/pixel` 的契约需要**别的证据源**（例如带符号的 8796
   RELEASE、或 Apple 公开的 IOMobileFramebuffer 头），在拿到之前不实现。
