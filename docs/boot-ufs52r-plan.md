# boot-ufs52r 第一轮：8796 槽位表 + GopFramebuffer kext 构建骨架

方向 (A) 已拍板：按官方架构多轮移植。本轮**不刷机、不出启动镜像**，交付
槽位表与可编译的独立 kext 骨架（已实际编译、链接出 `.kext`）。

## 1. 8796 槽位表（`docs/display-abi-8796/reference-slot-map.md`）

生成器 `scripts/gen-reference-slot-map.py`（新）：

- 解析参考类 `NativeLegacyDisplay.cpp:445-2305` 的 **29 个 override**；
- 与 `mobile-graphics-legacy-abi-8796.json` 的 338 槽逐项比对（证据等级：
  `json` = 槽位 pretty 符号名匹配；`base` = 前几轮已验证的 IOService 基槽；
  `unknown` = 无证据，按约定不猜）；
- 同时扫描 `__TEXT.bin` 里的 `create_default_fb_surface` 字符串并尝试定位其
  ADRP+ADD 引用。

结果：**已定位 5 个**（有证据）：

| 参考 override | 8796 槽 | 证据 |
| --- | ---: | --- |
| `free()` | 14 | base（IOService::free） |
| `stop(IOService*)` | 87 | json（`IOMobileFramebufferLegacy::stop`） |
| `start(IOService*)` | 86 | json（`IOMobileFramebufferLegacy::start`） |
| `setPowerState(unsigned long, IOService*)` | 155 | base |
| `newUserClient(...)` | 141 | base（slot 141 原厂实现） |

其余 24 个 override（`registerService`、`isMainDisplay`、
`getRefreshAttributes`、`kickSwapQueue`、`cancelSwapsAfterTimeout`、
`collectCompletionReports`、`doSwapInfoNotify`、`setNotifyTagMaskGated`、
`finfoSupportIOSharedQueue`、`factoryPortal`、`executeFactoryConfigurations`、
`setFrameInfoNotificationState`、`notifyCrcReady`、`validateSwap`、
`getDotPitch`、`supportedFrameInfo`、`startHardware`、`setDigitalOutMode`、
`setDisplayDevice`、`setGammaTable`、`setColorRemapMode`、
`getColorRemapMode`、`swapSetColorMatrix`）在 8796 JSON 中没有可用的
pretty 符号，全部标 **unknown**。

**surface 槽位**：`create_default_fb_surface` 字符串在
`__TEXT.bin` 偏移 0x6642 → VA `0xfffffff0041a2182`；参考源码没有这个标识符
（文档名）。本轮 capstone ADRP+ADD xref 扫描未命中（0 条），按约定标
**unknown**，下一轮用 `llvm-objdump` + 完整 `__TEXT_EXEC` 反汇编定位调用
`create_default_fb_surface` 日志的函数，再取该函数里的
`ldr [vtbl,#imm]; blr` 槽位（`imm/8`）。

## 2. kext 构建骨架（`kexts/kona-legacy-backend/`）

实际产物（在 out 树里，未进 repo）：

```
build/kona-legacy-backend/KonaLegacyBackend.o             (编译通过)
build/kona-legacy-backend/KonaLegacyBackend               65848 B  (-r -kext 链接通过)
build/kona-legacy-backend/KonaLegacyBackend.kext/Contents/{Info.plist,MacOS/KonaLegacyBackend}
sha256 b1ed0fed55dc6d842603a523162b91d2e3559fd60282653a3bd7b516692abe78
```

文件：

- `KonaLegacyBackend.cpp`：`class KonaLegacyBackend : public IOService`，
  `OSDefineMetaClassAndStructors` + `start/stop`，并用
  `__attribute__((constructor))` 在 kext `__kmod_init_func` 阶段打印
  `kona kext: KonaLegacyBackend class registered (skeleton)`；
- `Info.plist`：`CFBundleIdentifier=com.unixnu.kona-legacy-backend`，
  `OSBundleLibraries` 显式依赖 `com.apple.iokit.IOMobileGraphicsFamily`
  （以及 kpi.*），`IOKitPersonalities` 用 `IOResources` + `IOResourceMatch=IOBSD`
  （骨架仅验证加载/打印，不接显示）；
- `build-kext.py`：复用
  `build/native-legacy-display/compile-command.json` 的 8796 头/编译参数
  （补 `-DKEXT=1` 与生成的 `meta_features.h` 的 include 路径），再用
  `ld -r -kext -arch arm64` 链接；本机 cctools ld64-956.6 支持 `-kext`。

## 3. 构建系统改动点（下一轮接入）

| 项目 | 现状 | 需要的改动 |
| --- | --- | --- |
| kext 编译 | 新脚本 `kexts/kona-legacy-backend/build-kext.py`（复用 cpo 参数） | 纳入 UniXNU 构建入口（如 `unixnu kext` target），产物放 `out-*/.../kexts/` |
| prelink 依赖 | 我们的 provider 目前是 kernel core 的 force-link archive（`build/native-legacy-display/*.a`） | kext 需加入 prelink 的 `--root` 列表，并且 `com.apple.iokit.IOMobileGraphicsFamily` 必须排在它前面；只有 family **started** 后其类/符号才可用 |
| payload 安装 | payload 只有 kernel/Data/trustcache/UEFI | 新增 `--kext <path>`，装入 Data 分区
  `/System/Library/Extensions/KonaLegacyBackend.kext`（或 `kexts/` 目录），并更新 kext 白名单/缓存 |
| 加载顺序 | `bsd_init.c:552` 的 `offline-mobile-graphics-load` 只加载 family | 在 family 加载后、SpringBoard 前调用
  `OSKext::loadKextWithIdentifier("com.unixnu.kona-legacy-backend", …, start=true)`；或走 launchd/kextd |
| 类名链 | `offline-legacy-register=1` 已接（`bsd_init.c:555-560` 调 `native_legacy_display_probe`） | 最终把该 probe 换成“注册 GopFramebuffer 后端”，并删除内核 core 里的
  IOMobileFramebuffer/Service/Legacy 类名链（避免与 family 重名 panic） |

## 4. 下一轮步骤（接 NativeLegacyDisplay）

1. 用完整反汇编定位 surface 槽（`create_default_fb_surface`）并补齐槽位表；
2. 把 `GopFramebuffer/NativeLegacyDisplay.cpp` + `OriginalMobileFramebufferABI.h`
   + `NativeGOPPresenter.cpp`/`NativeGOPWire.h` 移植进
   `kexts/kona-legacy-backend/`，按 8796 槽位表实现 29 个 override（未知槽先
   guard 打印，不接真实语义）；
3. 在 family 加载后加载本 kext（依赖校验），再用 `offline-legacy-register=1`
   注册后端；确认 log 出现 `kona kext:`、`NativeLegacyDisplay` 类与 registry 条目；
4. 最后才按 d1x 参数集（`phase/unit-scale/sheng-vsync/validate/transfer/retire`）
   打开帧路径。

## 5. 保留项与约束

- 现有类名链、最小 fbclient、彩条、异常符号化、bbstr、backboardd 追踪
  （ufs52q `282288b7`）**不动**；本轮的 kext 骨架不随镜像分发、不刷机；
- 官方配方启动镜像以后命名 `boot-ufs52r.img`，不覆盖 `boot-ufs52q.img`；
- 本轮没有产生新的启动镜像，因此没有四个 md5；kext 骨架的 sha256 见上。

## 6. 改动文件

- `scripts/gen-reference-slot-map.py`
- `docs/display-abi-8796/reference-slot-map.md`
- `kexts/kona-legacy-backend/{KonaLegacyBackend.cpp,Info.plist,build-kext.py}`
- `docs/boot-ufs52r-plan.md`
