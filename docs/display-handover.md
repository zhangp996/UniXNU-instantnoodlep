# 显示线交接摘要（IN2020 / OnePlus 8 Pro, iOS 16.5）

## 结论
- 显示线**冻结**：官方实现对照也不得 backboardd 打开 framebuffer；卡点在显示之外（HID/前置或 IODisplay 依赖）。
- 最后稳定可出画面的基线：**ufs107/120 系列**（AppleH1CLCD + `IOFramebuffer=boolean` + 官方属性 + deferred swap）；纯官方 baseline：**ufs111**；属性增强：**ufs109**。
- ufs122 尝试在 framebuffer 下 attach IODisplay，但 **IOGraphicsFamily 无法预链接**（stock kernelcache 不含、运行时加载被策略禁用）。

## 已排除
- 类名/匹配：`AppleH1CLCD` 能被 `IOServiceMatching` 命中（count=1，注册早于 backboardd），backboardd 仍不 open。
- 属性：官方完整属性（IOMFBNumLayers/EDID/UUID 等）发布成功，仍不 open。
- 纯官方 NativeLegacyDisplay 源对照：结果相同（不 open）。
- boot-args 长度截断：最小参数集（len=404）可串口/挂载正常；长度不是显示卡点。
- 静音：`usbonly=0`、移除 `vc_disable_output/gc_enable` 后串口正常。
- IOGraphicsFamily prelink：stock kernelcache（49M，sha256 e6fa7559…）`grep -c IOGraphicsFamily`=0；XnuPrelink 只能选择原 kernelcache 条目，不能新增外部 kext；运行时 `OSKextLoadKextWithIdentifier` 报 “requests to user space are disabled”。

## 稳定基线镜像（未刷机也保留）
- `boot-ufs107.img`：custom=1、AppleH1CLCD、IOFramebuffer=boolean、官方属性、swap t≥20。
- `boot-ufs109.img`：在 ufs107 上加官方属性发布（IOMFBNumLayers/EDID/UUID）。
- `boot-ufs111.img`：纯官方 clone 源（仅 AppleH1CLCD 子类），probe 仅作 backend。
- `boot-ufs122.img`：IODisplay attach 代码（运行时 load 失败，attach=0）。

## 关键地址/属性
- GOP framebuffer：`0x9C000000`；1080×2376，stride 4320。
- 显示类：`AppleH1CLCD : NativeLegacyDisplay : IOMobileFramebufferLegacy`（8796 布局）。
- 字段：`+0xD10` family time、`+0xC48` family count；rings `+0x7F8`/`+0x258`；commandGate `+0x13B0`。
- 属性：`IOFramebuffer=(boolean)true`、`IOFramebufferUnit=0`、`IOFramebufferOnline=true`、`IOMFBNumLayers={MaxNumLayers:1}`、`DisplayAttributes/Transport/IOMFBMaxSrcPixels/IOMFBScalingLimits`、`IOMFBUUID`、`NativeDisplayEDID/IODisplayEDID`、`DisplayVendorID/ProductID`。
- backboardd 只 `IOServiceMatching("AppleH1CLCD")` → 失败再 `AppleM2CLCD` → `IOMobileFramebufferOpen`。
- backboardd pid 55；fbclient OPEN 打点 `kona fbclient: OPEN … comm=backboardd`。

## 下一步（item 15）
1. 触控/输入：S6SY791 stage3/4（GENI I2C 真实传输、复位/固件、帧解析）+ HID 发布（`AppleUserHIDEventService`/`IOHIDEventDriver`/`IOHIDEventDummyService` 可实例化类验证）。
2. 若 HID 发布后 backboardd 仍不 open，再评估 IOGraphicsFamily 的“外部 kext 并入 kernel”方案（需 kext 二进制 + 新链接工具）或用户态 kext 加载。
3. 不要继续在显示属性/类名上投入；已有结论已覆盖。
