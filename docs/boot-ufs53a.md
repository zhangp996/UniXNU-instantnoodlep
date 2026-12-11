# boot-ufs53a：真正发布 NativeLegacyDisplay（kona-legacy-start=1）

ufs52z 已通过：family kext 启动成功
（`kona audit: start com.apple.iokit.IOMobileGraphicsFamily -> 0x0 loaded=1`），
`IOMobileFramebufferLegacy` 元类 `0xfffffff006c74540`、size `0x1660`，
早/晚两次探测都只创建实例、panic 计数 0。

本轮在 ufs52z 基础上把发布打开，并补齐发布阶段的观测；仍然只做本地构建，
未刷机。

## 1. 本轮改动

`scripts/LegacyDisplayProbe.cpp`：

1. `kona-legacy-start=1` 时按顺序执行
   `attach(IOService::getPlatform())` → `start(provider)` → `registerService()`：
   - `attach` 返回值直接打印；
   - `start` 直接按原厂虚路径调用并打印返回 bool（这是 cpp 的
     `start()` → `startDisplay()` → `IOMobileFramebufferLegacy::start(provider)`
     原厂路径）；
   - `IOService::registerService()` 的 C++ 签名是 `void`，因此打印
     “returned (void)”，随后用 registry 状态和元类实例计数验证发布结果。
2. 发布后打印：
   - `isMainDisplay`（cpp 的 primary 标志，直接对应 SpringBoard
     “no main display” 断言的正/反）；
   - `IOServicePlane` 中 `NativeLegacyDisplay` / `IOMobileFramebufferLegacy`
     的 present/absent、class、完整 path、`state=/busy=`；
   - 元类实例计数：`NativeLegacyDisplay`、`IOMobileFramebufferLegacy`、
     `IOMobileFramebufferService`、`IOMobileFramebuffer`、`AppleCLCD`。
3. 失败路径只打印：`start` 返回 false 时保留 cpp/原厂 IOLog，不 panic；
   `native_legacy_backend_guard` 继续是“打印 + thread_terminate”，不会
   把 panic 计数加一。

payload 参数只把 `kona-legacy-start=0` 改成 `1`，其余保持官方组合：
`offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2
offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB`，
以及 `kona-skip-ignition=1`、Data seed、carrier 补丁、2820 项 trust cache、
`configs/diagnostic.toml`（AMFI）、`XNU_NATIVE_PAN=1`。

## 2. start 路径与预期失败点

`start()` 会先 `startDisplay()`，其中调用原厂
`IOMobileFramebufferLegacy::start(provider)`（原始槽 86；它的首个动作是
经基类 vtable 槽 88 调 `IOService::start(provider)`），然后再做
`offline-legacy-pm/phase` 分支。

本树 `bootMapping/primary` 只在 `startHardware()` 里设置（`PE_current_console`
映射 GOP 后）。8796 的 `startHardware` 槽仍是推断值 337；如果原厂 `start`
没有走到它，`bootMapping` 为空，`offline-legacy-pm=1 phase=4` 会按原厂
安全路径 `IOMobileFramebufferLegacy::stop(provider)` 并返回 false：

```
kona legacy-display: pm stage=1 result=0xe00002d8 … （kIOReturnNotReady）
kona legacy-display: start(original path)=0
kona legacy-display: isMainDisplay=0
```

这是允许的结果：**不 panic、保留原厂失败 IOLog**。若 `start` 返回 1，
则说明 `startHardware` 被正确调用、GOP 映射成功，`isMainDisplay=1`。

## 3. 构建与四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、
`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53a.img`** | **`ce0018689f1387c983b3c21fc42c53e4`** | `d56b2a15a17a7cb16ab0800f6553dc37b97986b416c48aafcef1711b44955397` | 139,321,344 |
| `out-ufs52y/…/kernel/kernel.macho` | `573b528f4d449ede85f92c077788b33a` | `0e52e488d4a4c1ace16e4a6e8b90c74573c1abd91d2300644cac661b75515ab0` | 56,176,640 |
| `out-ufs52y/…/payload/payload.img` | `692ad015f1d6b118cd4a096a4d69f7ca` | `efe92ec5d530b1ed62acbae020441be9a20ae5df1369cad5489619e7974be4f6` | 134,217,728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67,704 |

显示 archive sha256：`6591aadd46202699faac1c9e15cf5015d440926fa5816cd95fee3d5f66f0ad89`；
probe 源 sha256：`7d4aabe0…`；payload 内 kernel sha256：`a08aef98…`。

## 4. 上机期望日志

早入口（IOKitBSDInit）：

```
kona legacy-display: early probe (IOKitBSDInit)
kona legacy-display: family load rc=0x0 loaded=1 meta=0xfffffff006c74540
kona legacy-display: family metaclass class=IOMobileFramebufferLegacy size=0x1660 super=…
kona legacy-display: owned metaclass=0x… class=NativeLegacyDisplay size=0x1660 super=IOMobileFramebufferLegacy
kona legacy-display: instance=0x…
kona legacy-display: init=1
kona legacy-display: kona-legacy-start=1 (present=1)
kona legacy-display: instance kept, publication deferred (early=1, kona-legacy-start=1)   ← 早调用 publish=false
kona legacy-display: meta NativeLegacyDisplay=0x… instances=1
kona legacy-display: meta IOMobileFramebufferLegacy=0xfffffff006c74540 size=0x1660 instances=…
```

晚入口（audit 之后，真正发布）：

```
kona legacy-display: probe after audit (late archive linked)
kona legacy-display: instance already created (0x…)
kona legacy-display: attach=1
kona legacy-display: start(original path)=0|1      ← 关键
kona legacy-display: isMainDisplay=0|1             ← 对照 FBSDisplayMonitor
kona legacy-display: pm stage=… result=0x…        ← 原厂 start 失败点（若有）
kona legacy-display: registerService returned (void)
kona legacy-display: IORegistry NativeLegacyDisplay present class=… path=IOService:/…
kona legacy-display: IOServicePlane NativeLegacyDisplay state=0x… busy=…
kona legacy-display: IORegistry IOMobileFramebufferLegacy present|absent …
kona legacy-display: meta NativeLegacyDisplay=… instances=1
kona legacy-display: meta IOMobileFramebufferLegacy=… instances=1
kona legacy-display: meta AppleCLCD=… instances=0|1
```

判定标准：

- `start(original path)` 与 `isMainDisplay` 是本轮新增的两个关键量；
- 若 `start=1 && isMainDisplay=1`，SpringBoard 的
  `-[FBSDisplayMonitor _initWithBookendObserver:transformer:]+0x488`
  （no main display）应有变化；
- 若 `start=0`，该断言大概率仍在，serial 里同时应能看到原厂
  `start_hardware failed` / PM 失败 IOLog，以及既有 `zzz-exc-*` 的
  user `EXC_BREAKPOINT` 场景；本轮没有删除这些诊断补丁。

## 5. SpringBoard `FBSDisplayMonitor+0x488`（顺带对照）

该崩溃是用户态断言，内核侧不能直接“打印是否仍崩溃”；只能从同一份串口里
既有诊断（`zzz-exit-diag.patch` 的进程退出行、`zzz-exc-diag.patch` /
`zzz-exc-symbols.patch` 的 EXC_BREAKPOINT pc/lr/symbol 行）读出。本轮新增的
`start(original path)` 和 `isMainDisplay` 是内核侧能提供的对照量：
`isMainDisplay=0` 与 `+0x488` 同时出现，说明仍“没有主显示器”；
`isMainDisplay=1` 而崩溃点变化，则说明后端已对外声明主屏，下一步转向
SpringBoard/IOKit 属性层。构建未移除任何 user-crash 诊断补丁。

## 6. 改动文件

- `scripts/LegacyDisplayProbe.cpp`：发布顺序（attach→start→registerService）、
  返回值/path/state/实例计数/isMainDisplay 打印
- `docs/boot-ufs53a/`：header、original-bindings.S、build-report.json
- `docs/boot-ufs53a.md`、`docs/boot-ufs53a.json`
- payload 命令行新增 `kona-legacy-start=1`；内核代码不变
