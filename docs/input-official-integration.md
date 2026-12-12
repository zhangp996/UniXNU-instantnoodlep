# 官方输入组件接入分析（ShengHidInput / QcomGeniSpi / ShengNovatekTouch）

## 已拉取
- `/opt/in2020/refs/ShengHidInput`（`NativeHidInput.cpp`）
- `/opt/in2020/refs/QcomGeniSpi`
- `/opt/in2020/refs/ShengNovatekTouch`

## HID 层如何绑定 IOHIDDevice（关键）
- `NativeHidInput.cpp` 直接 `#include <IOKit/hid/IOHIDDevice.h>` 和生成的
  `OriginalHidDeviceABI.h`；`class NativeHidInput : public IOHIDDevice`，
  `OSDefineMetaClassAndStructors(NativeHidInput,IOHIDDevice)`。
- 官方不把 IOHIDFamily 加进 kernelcache：IOHIDFamily 本来就在 kernelcache 里
  预链接（我们的 roots 也含 `com.apple.iokit.IOHIDFamily`）。缺的是**编译期
  的 ABI 头**，不是类本身。
- `scripts/build-sheng-hid-input.py` 从**目标 native kernel** 生成
  `OriginalHidDeviceABI.h`：定位 `IOHIDDevice` vtable（官方 iOS 17：207 槽、
  `0xfffffff005d045c0`），校验 IOHIDFamily `__TEXT_EXEC` 哈希、抽象槽 180
  （`newReportDescriptor`）、`handleStart/handleReport` ABI，然后按该 vtable
  生成只含私有存储的 `IOHIDDevice` 头，编译 `NativeHidInput.cpp`，产出
  `build/sheng-hid-input/libShengHidInput.a` 与 `NativeHidInput.late.o`。
- components.toml：`ShengHidInput` `build_stage="kernel"`、
  `build=["build-sheng-hid-input.py"]`、`outputs=["build/sheng-hid-input/
  libShengHidInput.a","build/sheng-hid-input/NativeHidInput.late.o"]`；依赖
  `ShengNovatekTouch`，后者依赖 `QcomGeniSpi`。
- 结论：**late archive 链接预链接符号**是官方做法；我们的 IOHIDFamily 已在
  kernelcache，只需要把 ABI 生成器适配到我们的 iOS 16.5 内核并编译
  `NativeHidInput.cpp`，再把 `.late.o`/`.a` 加进链接。

## 与我们的差距
- 官方脚本硬编码 iOS 17 的 vtable/哈希；需按我们的 kernel 重新生成
  `IOHIDDevice` vtable（槽位数/抽象槽/handleStart/handleReport ABI）。
- `NativeHidInput::start` 依赖 provider（官方是 ShengNovatekTouch 的传输
  驱动）；我们的 S6SY791 驱动需提供同样的 provider/报告描述符/快照一致性。
- S6SY791 走 **GENI I2C**（不是 Nvt 的 GENI SPI）：复用 Nvt 的
  `nvt_bus`（read/write/reset）、`nvt_identify`、`nvt_fw_parse`、
  `nvt_download_firmware`、`nvt_read_frame` 结构，替换协议；未知报文格式
  标注 TODO。

## 下一步
1. 把 `build-sheng-hid-input.py` 的 ABI 生成适配到我们的 kernel（生成
   `OriginalHidDeviceABI.h`），编译 `NativeHidInput.cpp`，加入 late archive，
   `touch-hid=1` 验证 start=1/published。
2. S6SY791 + GENI I2C stage3/4：识别/寄存器、复位、固件、读帧。
3. 显示保持 ufs107 基线（custom=0），HID 成功后观察 backboardd 是否 open
   AppleH1CLCD。

## 当前镜像
- ufs125：运行时属性 + start 尝试（未上机）；官方 ABI 移植尚未完成。
