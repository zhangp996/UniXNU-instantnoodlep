# 8796 IOMobileFramebufferLegacy ABI 离线还原（kernelcache）

本轮只出 **ABI 数据**，不启用 provider、不刷机。数据来自固定 kernelcache
（prelink 用的那一份），并用我们自己的 prelink map 定位 kext 的段。

## 1. 来源与提取

- kernelcache：`/opt/UniXNU/out/ipsw/20F66/kernelcache.decompressed`
  - 大小 50,888,704 B
  - sha256 `e6fa75598f47b5a9460a60913e2ac8e4cd6cd60eb475bb31da65b68ffbcfdad5`
- 它是 **monolithic `MH_EXECUTE`**（25 条 load command），不是 fileset；kext
  以 `__PRELINK_TEXT`/`__PRELINK_INFO` 形式内嵌。`__PRELINK_INFO.__info` 中该
  bundle 的记录：
  - `CFBundleIdentifier = com.apple.iokit.IOMobileGraphicsFamily`
  - `_PrelinkBundlePath = /System/Library/Extensions/IOMobileGraphicsFamily.kext`
  - `_PrelinkExecutableLoadAddr = 0xfffffff004f67b40`
  - `_PrelinkExecutableSize = 0x8378`
  - `_PrelinkKmodInfo = 0xfffffff007a392c0`
- 我们 prelink 输出的 `kernel.json` 给出该 kext 在 **prelinked kernel** 的
  段范围（native，用于本次反汇编）：
  - `__TEXT` `0xfffffff00419bb40` + `0x8378`
  - `__TEXT_EXEC` `0xfffffff004e29000` + `0x34544`
  - `__DATA_CONST` `0xfffffff00601e780` + `0x60d0`
  - `__DATA` `0xfffffff006c6d2c0` + `0x1f2c8`
- 提取出的段：`docs/display-abi-8796/com.apple.iokit.IOMobileGraphicsFamily/`
  （`__TEXT.bin`、`__TEXT_EXEC.bin`、`__DATA_CONST.bin`、`__DATA.bin`、
  `segments.json`）。

## 2. 符号表与 vtable 符号名

kext 的符号表**被剥离**：kernelcache 的 `nm` 共 5,868 个符号，`__ZTV` 仅 210
个且全是 XNU/IOKit 内建类；没有任何 `IOMobileFramebuffer*` 符号。因此
`__ZTV25IOMobileFramebufferLegacy`（约定名）**不在符号表里**，vtable 是从
**构造函数写 vptr 的指令**还原的：

- vptr store：`0xfffffff004e41bf8: str x8, [x0]`，`x8 = 0xfffffff006023260`
- vtable 头两 qword（`vtable-16`/`vtable-8`）都是 0（Itanium offset/typeinfo），
  方法从 `0xfffffff006023260` 开始
- **槽位总数 338**，其中 **pure 槽 9 个**，索引
  `[211, 212, 242, 243, 292, 293, 321, 322, 329]`，pure 地址
  `___cxa_pure_virtual = 0xfffffff0079f6f20`

## 3. 类大小与父类

- 元类对象：`0xfffffff006c74540`（由 `getMetaClass()` thunk
  `0xfffffff004e41c54` 返回；`__kmod_init_func` thunk 在
  `0xfffffff004e41b48` 用 `adrp/add` 传入）。
- `IOMobileFramebufferLegacy` 元类构造：
  `0xfffffff004e41c6c`，`x1 = 0xfffffff0041a0d8a`（类名）、
  `x2 = 0xfffffff006c70000`（父元类）、`mov w3, #0x1660` →
  **类大小 0x1660 = 5728 B**。
- 父类 `IOMobileFramebuffer` 元类构造：`0xfffffff004e37724`，
  `x1 = 0xfffffff00419d113`、`mov w3, #0x90` →
  **父类大小 0x90 = 144 B**。
- 与 sheng 的 iOS 17 审计对比：sheng 是 `0x18a0`、358 槽、9 pure；8796 是
  `0x1660`、338 槽、9 pure，且 pure 索引不同（sheng 的
  `[211,213,245,246,306,307,337,338,345]`），再次证明 sheng 审计不能用于 8796。

## 4. 前 10 个槽位

| slot | 地址 | 名称/说明 |
| --- | --- | --- |
| 0 | `0xfffffff004e41c34` | kext thunk，`brk #1`（stripped；占位/抽象） |
| 1 | `0xfffffff004e41c48` | kext thunk，`brk #1`（stripped） |
| 2 | `0xfffffff00787c4b8` | `OSObject::release(int) const` |
| 3 | `0xfffffff00787c250` | `OSObject::getRetainCount() const` |
| 4 | `0xfffffff00787c490` | `OSObject::retain() const` |
| 5 | `0xfffffff00787c480` | `OSObject::release() const` |
| 6 | `0xfffffff00787c4cc` | `OSObject::serialize(OSSerialize*) const` |
| 7 | `0xfffffff004e41c54` | `IOMobileFramebufferLegacy::getMetaClass()`（返回 `0xfffffff006c74540`） |
| 8 | `0xfffffff00787a44c` | `OSMetaClassBase::isEqualTo(OSMetaClassBase const*) const` |
| 9 | `0xfffffff00787c2c8` | `OSObject::taggedRetain(void const*) const` |

完整 338 槽地址表在 JSON 与头文件的 `kOriginalSlots[338]` 中。

## 5. 生成物

- `docs/display-abi-8796/mobile-graphics-legacy-abi-8796.json`
  （51,608 B：来源 sha、段、类大小、父类、vtable、338 槽、pure 索引、符号名）
- `docs/display-abi-8796/OriginalLegacyFramebufferABI-8796.h`（8,175 B：
  `kOriginalMetaclass`、`kOriginalVtable`、`kVirtualEntries=338`、
  `kAbstractSlots[]`、`kOriginalSlots[338]`，并
  `static_assert(sizeof(IOMobileFramebufferLegacy) == 0x1660)`）
- `docs/display-abi-8796/com.apple.iokit.IOMobileGraphicsFamily/*.bin`
- 提取脚本：`scripts/kc_extract_legacy_abi.py`（可重跑，固定上述 kernelcache；
  需要 `kits/XnuPrelink` 的 `native_prelink.macho` 与 capstone）

## 6. 还没做的事

- **没有**启用 `CONFIG_XNU_NATIVE_LEGACY_DISPLAY`，也没有加
  `offline-legacy-gop=1`；本轮只出 ABI 数据。
- 下一步：用这份 8796 头文件实现 `NativeLegacyDisplay`（或 `NativeGOPDisplay`
  形态）并加 `kIOMapWriteCombineCache`，用 `offline-legacy-validate=1` 校验
  request 布局，再发布 `IOMobileFramebufferLegacy` provider。
- 彩条 fallback 仍保留在 `boot-ufs52d.img` / `boot-ufs52c.img`；未刷机。
