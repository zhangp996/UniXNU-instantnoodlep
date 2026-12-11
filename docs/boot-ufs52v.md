# boot-ufs52v：补齐 disp0 匹配属性 + kext 加载后重跑 matching

ufs52u 已让 AppleMobileDispH10P 成功 prelink 并加载（AppleCLCD 类注册，
`instances=0`、`matching none`）。本轮补齐 AppleCLCD personality 需要的属性，
并在 kext 加载后对已注册的 disp0 重新 `startMatching()` 3 次，打印每次的
AppleCLCD 实例数、probe/start 结果与 disp0 最终属性表。未刷机。

## 1. disp0 属性（`kona_publish_disp0`）

在原有 `compatible=disp0,t8015`、`IOClass=AppleARMIODevice`、`setName("disp0")`
之外新增：

- `IOName = "disp0"`（IONameMatch 比较的是 IOName/Registry 名，不是 compatible）；
- `name = "disp0"`；
- `backlight-control = true`（满足 AppleCLCD personality 的
  `BacklightMatching/IOPropertyMatch`）；
- 发布后保存 `gKonaDisp0` 供后续重匹配与属性 dump。

## 2. kext 加载后重跑 matching

`kona_load_apple_driver()`：

1. `OSKext::loadKextWithIdentifier("com.apple.driver.AppleMobileDispH10P", …,
   start=true)`，打印 `rc/loaded`；
2. 循环 3 次：`gKonaDisp0->startMatching()` → `IOSleep(200)` →
   打印 `kona disp0: class AppleCLCD meta=0x… size=0x… instances=N`；
3. 再打印 `IOMobileFramebufferLegacy` / `IOMobileFramebuffer` 实例数，以及
   `copyMatchingService("AppleCLCD")` / `("IOMobileFramebufferLegacy")` 命中的
   instance/class/name/path；
4. 用 `dictionaryWithProperties()` 遍历 disp0 的全部属性，逐行打印
   `kona disp0: prop <key> = <value>`（OSString/OSSymbol/OSNumber/OSBoolean
   分别格式化）。

AppleCLCD 自己的 probe/start IOLog 全部保留（它会指出缺哪个 DPU/DSI/寄存器/
backlight 通道）。

## 3. 预期日志

```
kona disp0: published name=disp0 compatible=disp0,t8015 class=AppleARMIODevice path=IOService:/ArmDTPlatform/disp0
kona disp0: loading com.apple.driver.AppleMobileDispH10P
kona disp0: AppleMobileDispH10P rc=0x0 loaded=1
kona disp0: class AppleCLCD meta=0x… size=0x1ed8 instances=0|>=1   (×3 次重匹配)
kona disp0: matching AppleCLCD instance=… path=…                  (若 probe 成功)
kona disp0: class IOMobileFramebufferLegacy meta=… instances=…
kona disp0: prop IOName = disp0
kona disp0: prop name = disp0
kona disp0: prop compatible = disp0,t8015
kona disp0: prop backlight-control = true
kona disp0: prop IOClass = AppleARMIODevice
```

目标：`AppleCLCD instances >= 1`（probe 成功）；start 失败的日志就是下一轮
DPU/DSI 最小实现的依据。

## 4. 若仍 instances=0 的排查点（已写进日志）

- `matching AppleCLCD none` 且 3 次重匹配仍为 0：说明 personality 没匹配到
  disp0，检查 disp0 属性表里 IOName/compatible/backlight-control 是否如打印；
- 注意 AppleCLCD 是 `AppleARMIODevice` 的 **provider** 匹配：若 AppleCLCD
  的 probe 被调用会打印它自己的 IOLog；若完全没有它的日志，说明
  IOCatalogue 没把 personality 应用到已存在的 disp0，下一轮可尝试
  `IOService::startMatching` 在 parent（ArmDTPlatform）侧/重新注册 disp0，
  或直接用 `IOService::probeCandidates` 端口。

## 5. 构建与四个 md5

构建命令同 ufs52u（kernel + payload：`offline-mobile-graphics-load=1
offline-legacy-register=1 offline-legacy-gop=1 legacy-userclient=1
kona-skip-ignition=1 build-tag=ufs52v`），prelink roots 仍含
`com.apple.driver.AppleMobileDispH10P`。

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52v.img`** | **`0049c5ebd1567cc756c7a4f11c8e4ae2`** | `930742b913096386f8a4d8689ada49a80815bd9773ee6238cf07d7ad228c3055` |
| `out-ufs52f/.../kernel/kernel.macho` | `586a75e3427d9ec705af13025058683d` | `003a113812f7564c98751000bd63ebda0444b7ca1679a2f2e954fa44fa80bd75` |
| `out-ufs52f/.../payload/payload.img` | `67ee053bcfe0d3cf7dcd7276b8b71eaf` | `f02efc922669d384622d62b84e9f34c8a3adc6fda5dcbab364523209726d2274` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。
archive sha256 `5c5b4b9853ddb0e7acc769cbaefc6e0362a29b97196a9135a9899f983704cf27`。

## 6. 改动文件

- `docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`（IOName/name/
  backlight-control、gKonaDisp0、3 次 startMatching、属性 dump）
- `docs/native-legacy-display-8796/build-report.json`
- `docs/boot-ufs52v.md`
