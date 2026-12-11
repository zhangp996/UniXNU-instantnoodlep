# boot-ufs53b：用真正的 AppleARMIODevice(disp0) 作为原厂 start 的 provider

ufs53a 的实机结果已经越过元类/发布阶段：

```
kona legacy-display: instance already created (0xfffffff5056bf000)
kona legacy-display: kona-legacy-start=1 (present=1)
kona legacy-display: attach=1
virtual bool IOMobileFramebufferLegacy::start(IOService *)
IOMFB: driver commit:
virtual bool IOMobileFramebufferLegacy::start(IOService *): provider was not AppleARMIODevice.
（随后 panic flush，无 PANIC 文本）
```

`NativeLegacyDisplay instances=1`、`IOMobileFramebufferLegacy instances=1` 都已注册，
卡点是原厂 `IOMobileFramebufferLegacy::start` 拒绝平台节点作为 provider。本轮
把 provider 换成真正的 `AppleARMIODevice`（`disp0`），仍未刷机。

## 1. 改动

`scripts/LegacyDisplayProbe.cpp` 新增 `kona_make_disp0()`：

1. 查 `OSMetaClass::getMetaClassWithName("AppleARMIODevice")`；不存在时先
   `OSKext::loadKextWithIdentifier("com.apple.driver.AppleARMPlatform", …,
   kOSKextExcludeNone, kOSKextExcludeNone)` 再查，并打印结果。
2. `OSMetaClass::allocClassWithName("AppleARMIODevice")`，`init()`；
3. `setName("disp0")`，`setProperty("IOName", "disp0,t8015")`、
   `setProperty("compatible", "disp0,t8015")`；
4. `backlight-control` 用**显式 `(OSObject *)OSBoolean::withBoolean(true)`**
   传给 `setProperty(const char *, OSObject *)`，避免落进 `bool` 重载；
5. `attach(IOService::getPlatform())` → 打印返回值 → `registerService()` →
   打印 disp0 的 class/name/完整 path。

发布段改为：

```
provider = kona_make_disp0();
attach(provider)                        // 打印 attach(disp0)=
start(provider)                         // 原厂 start，打印返回 bool 与全部 IOLog
isMainDisplay=
start == 1 ? registerService() : 只打印、不 register/release/stop/terminate
```

失败策略：`start` 返回 0 时**故意不注册、不 release、不 stop/terminate**，
对象和 disp0 都保留（泄漏换命）。guard 仍是
`IOLog + thread_terminate`，不会把 panic 计数加一。

payload 参数不变（`kona-legacy-start=1` 与官方 `offline-legacy-*` 全套、
ignition/Data/carrier/2820 trust cache/诊断 AMFI/PAN 都在）。

## 2. 对 ufs53a panic 的判断与规避

ufs53a 的 panic 发生在原厂 start 打印 “provider was not AppleARMIODevice”
之后，且没有 PANIC 文本。最可能是原厂失败路径（provider 类型不符）返回
false 后，`IOService::start` 的失败清理/再次匹配进入 `stop`/`terminate`
递归，或我们随后又 `registerService` 触发第二次 start。53b 做了两层规避：

1. 先把 provider 换对，避免走进 provider 类型拒绝分支；
2. 即使 start 返回 false，也不再 register/release/stop/terminate，
   只保留对象并返回，切断失败路径上的递归。

如果 53b 仍在原厂 start 内部 panic，串口会停在 start 的最后一条 IOLog 上，
那就是下一处要修的硬件/寄存器缺失点，而不是我们的生命周期代码。

## 3. 构建与四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、
`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53b.img`** | **`691e7ea4fdb0db7c3847cf70a1c867b1`** | `549b70cddf8e84e9ee4c2d8591ad587ff8b03d3583a8e083415dca4b3cfd7461` | 139,321,344 |
| `out-ufs52y/…/kernel/kernel.macho` | `ad74eea50ecffa0e42b2de81b9492886` | `5157c0a7b70832ff48bceb041c6294f2bc98368694e27d23789f1120132b8af4` | 56,176,640 |
| `out-ufs52y/…/payload/payload.img` | `1fadcd9a3467bb58ee140b9685606435` | `750fccc9fb09fb76a923c57199d927fd480ae187594597f6136f1f69910bd511` | 134,217,728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67,704 |

显示 archive sha256：`a379ad5d4c01a9cf5222444503a505f2829e7b0c6d30addba5a86cdd844552d8`；
probe 源 sha256：`8c9b23bd…`；payload 内 kernel sha256：`d4017a06…`。

## 4. 上机期望日志

```
kona legacy-display: probe after audit (late archive linked)
kona legacy-display: instance already created (0x…)
kona legacy-display: kona-legacy-start=1 (present=1)
kona legacy-display: AppleARMIODevice meta=0x…
kona legacy-display: disp0 alloc=0x…
kona legacy-display: disp0 attach(platform)=1
kona legacy-display: disp0 published class=AppleARMIODevice name=disp0 path=IOService:/ArmDTPlatform/disp0
kona legacy-display: provider=0x… class=AppleARMIODevice
kona legacy-display: attach(disp0)=1
virtual bool IOMobileFramebufferLegacy::start(IOService *)
IOMFB: driver commit:
… 原厂 start 的 IOLog（DPU/DSI/backlight/寄存器缺失点）…
kona legacy-display: start(original path, disp0)=0|1
kona legacy-display: isMainDisplay=0|1
kona legacy-display: start failed; instance and disp0 retained on purpose …   （start=0 时）
或 kona legacy-display: registerService returned (void)                        （start=1 时）
kona legacy-display: meta NativeLegacyDisplay=… instances=1
kona legacy-display: meta IOMobileFramebufferLegacy=… instances=…
kona legacy-display: meta AppleCLCD=… instances=0|…
```

判定：

- 若不再出现 `provider was not AppleARMIODevice`，说明 provider 类型关已过；
- 下一条原厂 IOLog 就是它真正缺的硬件（DPU/DSI/backlight）——把它作为下一轮输入，
  若它是 `panic` 前的最后一行，则按该寄存器/时钟继续补；
- `isMainDisplay` 与 SpringBoard `FBSDisplayMonitor+0x488` 仍按上一轮方式对照。

## 5. 改动文件

- `scripts/LegacyDisplayProbe.cpp`：`kona_make_disp0()`（AppleARMIODevice/属性/
  attach/register）、发布改为 provider=disp0、失败不注册不释放
- `docs/boot-ufs53b/`：header、original-bindings.S、build-report.json
- `docs/boot-ufs53b.md`、`docs/boot-ufs53b.json`
- payload 命令行 `build-tag=ufs53b`，其余参数不变
