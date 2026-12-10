# 8796 NativeLegacyDisplay ABI 参数化与编译验证

本轮完成：读懂官方 `NativeLegacyDisplay` 的头格式、按 8796 数据生成 ABI 头、
参数化检查脚本、编译通过（static_assert 全过）。**官方 2300 行
`NativeLegacyDisplay.cpp` 不能原样用于 8796**（原因见 §4），因此只编译了
确认子集的最小 CPU/registry 类，**没有启用** `CONFIG_XNU_NATIVE_LEGACY_DISPLAY`
或 `offline-legacy-gop=1`（见 §5）。未刷机。

## 1. 官方头格式（来自 build-gop-legacy-display.py）

生成的 `OriginalLegacyFramebufferABI.h` 必须定义：

- `class IOMobileFramebufferLegacy : public IOService`；
- `OSDeclareAbstractStructors(IOMobileFramebufferLegacy)`；
- `unsigned char originalPrivate[<object_size>-sizeof(IOService)]`；
- 基类覆盖：`free/init/setProperties/systemWillShutdown/probe/start/stop/
  getWorkLoop/newUserClient/setPowerState`；
- 槽 168..`virtual_entries-1`：每个槽一个 `virtual ... opaque<i>()`
  （abstract 槽加 `=0`）；特殊方法（sheng 版 `isMainDisplay`/`startHardware`/
  `getDotPitch`/`getDisplayDimensions`/`kickSwapQueue`/`completeCurrentSwap`/
  `validateSwap`/`collectCompletionReports`/`applyStateRequest`/
  `getRefreshAttributes`）只在有证据的槽位命名；
- `static_assert(sizeof(IOMobileFramebufferLegacy)==<object_size>)`；
- 构建报告字段：`virtual_entries`、`owned_entries`（自有实现 + pure 槽）、
  `object_size`、`vtable`、`vtable_header`；late archive 把未 owned 槽绑定到
  原始地址，owned 槽用编译出的 `NativeLegacyDisplay` 方法。

## 2. 8796 参数化 diff

| 项 | iPadOS 17（sheng） | 8796（本版） |
| --- | --- | --- |
| `virtual_entries` | 358 | **338** |
| `object_size` | `0x18a0` | **`0x1660`** |
| vtable | sheng `legacy_vptr` | **`0xfffffff006023260`** |
| vtable 头两 qword | 0/0 | **0/0**（实测） |
| pure 槽 | `[211,213,245,246,306,307,337,338,345]` | **`[211,212,242,243,292,293,321,322,329]`** |
| `owned_entries` | `[0,1,7,84,211,213,245,246,288,306,307,337,338,345]` | **13 个 override + 9 pure**：`[0,1,7,14,21,44,79,85,86,87,111,141,155,211,212,242,243,292,293,321,322,329]` |
| 基类 override 证据 | sheng 审计 | 13 槽逐一对 `__ZTV9IOService`（168 槽）确认 |

生成的 `docs/native-legacy-display-8796/OriginalLegacyFramebufferABI-8796.h`
包含 `kOriginalVtable`、`kVirtualEntries=338`、`kAbstractSlots[]`、
`kOriginalSlots[338]`，并 `static_assert(sizeof(...)==0x1660)`。
`abi-8796.json` 记录上述配置。

## 3. 编译验证（static_assert 通过）

用 XNU 的真实 C++ 编译记录（`KonaDisplayAudit.cpo.json`）替换源文件并加
`-fsyntax-only`，编译最小 `NativeLegacyDisplay-8796.cpp`：

```
clang-24 ... -fsyntax-only NativeLegacyDisplay-8796.cpp
rc 0
```

输出只有 945 条既有 warning（kernel 头里的 reserved identifier 等），
**没有 error，类大小/槽位的 static_assert 全部通过**。可复现脚本：
`scripts/syntax_check_8796.py`；ABI 检查：`scripts/check-native-legacy-display-8796.py`
（读 `abi-8796.json`，不再硬编码 358/0x18a0，运行输出 PASS）。

## 4. 官方 NativeLegacyDisplay.cpp 不能原样用于 8796

官方文件覆盖了 24 个类方法，其中只有 5 个能在 8796 的证据表里确认：

- 已确认：`start/stop/free/init/setProperties`（+ 13 个基类 override）。
- **未确认/8796 不存在**：`isMainDisplay`、`getDotPitch`、`supportedFrameInfo`、
  `kickSwapQueue`、`completeCurrentSwap`、`validateSwap`、
  `collectCompletionReports`、`startHardware`、`getRefreshAttributes`、
  `doSwapInfoNotify`、`setNotifyTagMaskGated`、`finfoSupportIOSharedQueue`、
  `factoryPortal`、`executeFactoryConfigurations`、
  `setFrameInfoNotificationState`、`notifyCrcReady`、`cancelSwapsAfterTimeout`、
  `getDisplayDimensions`、`setDigitalOutMode`、`setDisplayDevice`、
  `setGammaTable`、`setColorRemapMode`、`getColorRemapMode`、
  `swapSetColorMatrix`。
  这些方法在 8796 kernelcache 中没有字符串/符号/xref 证据；sheng 的槽位索引
  （358/0x18a0）也不适用。照搬会把错误槽位/签名编译进去，属于盲 ABI。

因此本轮只写了**最小 CPU/registry 类** `NativeLegacyDisplay-8796.cpp`：
- 实现已确认的 `start/stop/free/init/setProperties`，`start` 读取 GOP、
  `setProperty`（IOFBWidth/Height/RowBytes/Size）并 `registerService`；
- 9 个 pure 槽实现为空 guard；其余 opaque 槽**不实现**（留给原始地址绑定）；
- **没有 GPU 路径**（NativeGOPWire 的 GPU copy 在 8796 无证据，按任务只保留
  CPU/registry）。

## 5. 为什么没有开启 CONFIG/offline-legacy-gop

官方构建还需要 **late archive**：把编译出的 vtable 中所有非 owned 槽绑定到
`kOriginalSlots[338]` 的原始地址（sheng 用 candidate 符号表；我们直接有地址）。
这一步尚未生成/链接，因此没有打开 `CONFIG_XNU_NATIVE_LEGACY_DISPLAY=y` 和
`offline-legacy-gop=1`——否则内核会因 170 个 `opaque*` 未定义而链接失败。
下一步（机械化）：由 `kOriginalSlots` 生成 alias/late archive，再开配置构建
`boot-ufs52f`；在那之前彩条 fallback（boot-ufs52e）继续有效。

## 6. 未确认方法清单（一律不实现）

除 13 个基类 override（`free/init/setProperties/systemWillShutdown/probe/
start/stop/getWorkLoop/newUserClient/setPowerState` + 析构/getMetaClass）
与 9 个 pure guard 外，**所有 168..337 槽的 opaque 方法**均未确认；
`getAttribute/setAttribute/getPixelInformation/getDisplayDimensions/
startHardware` 明确不存在于 8796 Legacy 契约，不实现。

## 7. 文件

- `docs/native-legacy-display-8796/OriginalLegacyFramebufferABI-8796.h`
- `docs/native-legacy-display-8796/NativeLegacyDisplay-8796.cpp`
- `docs/native-legacy-display-8796/abi-8796.json`
- `scripts/gen_header_8796.py`、`scripts/syntax_check_8796.py`、
  `scripts/check-native-legacy-display-8796.py`
