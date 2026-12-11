# boot-ufs52r 第 2 轮：内核类名链退役 + 真正子类化 kext + 官方参数镜像

方向 (A) 第 2 轮。本轮交付：内核 core 不再注册
IOMobileFramebuffer/Service/Legacy 类名链（改由 family kext 提供）、
`KonaLegacyBackend` 改成 `: IOMobileFramebufferLegacy` 的真实子类并编译出
`.kext`、镜像按 d1x 参数集打包（`boot-ufs52r.img`）。kext 的 payload 安装尚未
接入（UniXNU payload 没有 `--kext`），镜像会在 family 加载后尝试
`loadKextWithIdentifier` 并打印失败原因、不 panic。

## 1. 槽位表/全反汇编（时间盒内未完成）

- 上一轮 `docs/display-abi-8796/reference-slot-map.md` 已有 5 个确认槽
  （free=14、stop=87、start=86、setPowerState=155、newUserClient=141），
  24 个 unknown 未变。
- 本轮时间优先给了 kext 子类化/镜像/打包，未做 `llvm-objdump` 全段反汇编，
  surface 槽仍未定（`create_default_fb_surface` 字符串 VA
  `0xfffffff0041a2182`，见上一轮报告）；下一轮按“__TEXT_EXEC 全反汇编 →
  ADRP/ADD/LDR 到字符串或 `__DATA_CONST` 指针 → 取 `ldr [vtbl,#imm]; blr`
  的 imm/8 → 与参考类方法体特征比对”的步骤继续，**不猜**。

## 2. 内核 core 类名链退役

`docs/native-legacy-display-8796/NativeLegacyDisplay.cpp` 已替换为 **5,760 B 的
stub archive**（sha256
`3fc189bfa9c1e5a85f40d75618d5af9048435cf2aaf252691d72303f0858333b`）：

- 不再定义/注册 IOMobileFramebuffer/Service/Legacy 任何类（避免与 family
  重复类名 panic；镜像里 `classchain findable` 字符串已消失）；
- 导出 `native_legacy_display_probe/late_probe`：打印
  `kona backend: kernel-core class chain disabled; loading
  com.unixnu.kona-legacy-backend`，然后调用
  `OSKext::loadKextWithIdentifier("com.unixnu.kona-legacy-backend", …,
  start=true)`，打印
  `kona backend: loadKextWithIdentifier rc=0x… loaded=0/1`；
- `native_legacy_display_publish` 只打印一行 `kona backend: publish`。

family 由 `bsd_init.c:552` 的 `offline-mobile-graphics-load` 分支加载
（本镜像已带此参数），随后 `bsd_init.c:555-560` 的
`offline-legacy-register` 调用上面的 probe。

## 3. kext 真正子类化

`kexts/kona-legacy-backend/KonaLegacyBackend.cpp`：

```cpp
#include "../../docs/native-legacy-display-8796/OriginalLegacyFramebufferABI.h"
class KonaLegacyBackend : public IOMobileFramebufferLegacy {
    OSDeclareDefaultStructors(KonaLegacyBackend)
    // init/free/start/stop/setProperties 都是 override，内部调用基类；
    // 其余 334 槽沿用 ABI 头里的 opaque/guard 定义（未确认槽不猜语义）
};
OSDefineMetaClassAndStructors(KonaLegacyBackend, IOMobileFramebufferLegacy)
```

- 基类/vtable 的符号在本 kext 里**保持 undefined**，期望加载时由已加载的
  `com.apple.iokit.IOMobileGraphicsFamily` 提供（`ld -r -kext` 允许
  undefined；`llvm-nm -u` 显示 IOLog/OSMetaClass/IORegistryEntry 以及基类符号）；
- 已编译并链接成功：
  `build/kona-legacy-backend/KonaLegacyBackend.kext/Contents/MacOS/KonaLegacyBackend`
  98,784 B，sha256
  `5894cceaba91eee646871b7918837c00d820078095310951aa4c8c79eb93cf8b`；
- `Info.plist` 的 `OSBundleLibraries` 依赖 `com.apple.iokit.IOMobileGraphicsFamily`
  与 kpi.*（上一轮写入，未变）。

## 4. 镜像与参数

payload 参数（`boot-ufs52r`）：

```
kona-skip-ignition=1 offline-mobile-graphics-load=1 offline-legacy-gop=1
offline-legacy-register=1 offline-legacy-pm=1 phase=4 unit-scale=3
sheng-vsync=60 validate=1 transfer=1 retire=1 legacy-userclient=1
（保留 amfi_get_out_of_my_way/kona-*/cs_debug/kextlog 等既有参数）
```

四个 md5：

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52r.img`** | **`f9f59572e4982df75d7784d5a55dd890`** | `124ed70190a045c76e68fa7d0ffd325ece473a0fce4eb09ab970230eec37f70f` |
| `out-ufs52f/.../kernel/kernel.macho` | `83feca599aa4059bf1d7d965104c196b` | `ee5b96a4388c56909546813aeb1c9c77b07e8ecdcda41a761f785aad35d33a25` |
| `out-ufs52f/.../payload/payload.img` | `2e44e65af2e0dc5e051c1d0f16b0a5d3` | `2ef79cf3af7cf03afff4dc7497730b741eb72d34209de72d60908e6fb1d1d292` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

## 5. 预期日志与 kext 加载失败处理

```
kona backend: kernel-core class chain disabled; loading com.unixnu.kona-legacy-backend
kona backend: loadKextWithIdentifier rc=0x… loaded=0
```

由于 UniXNU payload **没有安装 kext 的入口**，镜像里没有
`/System/Library/Extensions/KonaLegacyBackend.kext`，`loadKextWithIdentifier`
会返回“找不到 kext”类错误（OSKext 自身会打印更细的路径/原因），probe 只打印
rc、不 panic，系统继续启动。下一轮的安装方案（按优先顺序）：

1. 给 `unixnu payload` 增加 `--kext <bundle>`，写入 Data 分区的
   `/System/Library/Extensions/`（需要更新 kext 白名单/缓存，参考
   `scripts/*kext*` 现有逻辑）；
2. 或用现有 `--object NAME=FILE[:OFFSET]` 机制把 kext 二进制塞进 payload 的
   已知位置，再在内核 probe 里用 vnode 写到可信路径；
3. 或在 prelink 阶段把 kext 作为 `--root` 依赖预链入 kernelcache（这就不是
   “独立 kext”了，仅作兜底）。

## 6. 剩余 unknown 清单（下一轮）

`registerService`、`isMainDisplay`、`getRefreshAttributes`、`kickSwapQueue`、
`cancelSwapsAfterTimeout`、`collectCompletionReports`（两个）、
`doSwapInfoNotify`、`setNotifyTagMaskGated`、`finfoSupportIOSharedQueue`、
`factoryPortal`、`executeFactoryConfigurations`、
`setFrameInfoNotificationState`、`notifyCrcReady`、`validateSwap`、
`getDotPitch`、`supportedFrameInfo`、`startHardware`、`setDigitalOutMode`、
`setDisplayDevice`、`setGammaTable`、`setColorRemapMode`、
`getColorRemapMode`、`swapSetColorMatrix`，以及 **surface 分配槽**。

下一步：全段反汇编 → 定位 surface 槽（必须有调用点+GOP base/stride/alloc
证据）→ 把 kext 的 29 个 override 收敛到槽位表 → payload 安装 kext → 再出
镜像接 NativeLegacyDisplay。

## 7. 改动文件

- `docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`（stub）
- `docs/native-legacy-display-8796/build-report.json`
- `kexts/kona-legacy-backend/KonaLegacyBackend.cpp`（真实子类化）
- `docs/boot-ufs52r.md`
