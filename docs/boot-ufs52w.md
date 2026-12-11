# boot-ufs52w：按 personality 原文逐键对齐 disp0（并修掉属性类型 bug）

ufs52v 的 disp0 属性 dump 暴露了真正原因：所有属性值打印成 `true`：

```
kona disp0: prop IOName = true / name = true / compatible = true /
            backlight-control = true / IOClass = true
```

不是匹配键选错，而是 `setProperty(const char *, const OSSymbol *)` 被 C++ 重载
解析成了 **`setProperty(const char *, bool)`**（`const OSSymbol *` 可隐式转
bool），于是 IOName/compatible/IOClass 都被存成了布尔 `true`。AppleCLCD 的
`IONameMatch=[disp0,t8015]` 永远匹配不上。

## 1. AppleMobileDispH10P personality 原文（匹配契约）

从 `/opt/UniXNU/out/ipsw/20F66/kernelcache.decompressed` 的 `__PRELINK_INFO`
（偏移 0x2db2c1d 附近）提取：

```xml
<key>IOKitPersonalities</key><dict>
  <key>AppleADBE0-8970X</key><dict>
    <key>IOClass</key><string>AppleCLCD</string>
    <key>BacklightMatching</key><dict>
      <key>IOPropertyMatch</key><dict>
        <key>backlight-control</key><true/>
      </dict>
    </dict>
    <key>IONameMatch</key><array><string>disp0,t8015</string></array>
    <key>IOProviderClass</key><string>AppleARMIODevice</string>
  </dict>
</dict>
```

**清单**（逐项）：

| key | 类型/值 | 说明 |
| --- | --- | --- |
| `IOClass` | string `AppleCLCD` | 驱动类 |
| `IOProviderClass` | string `AppleARMIODevice` | 我们的 disp0 必须是真的 AppleARMIODevice 实例（ufs52t 起已满足） |
| `IONameMatch` | **array** `["disp0,t8015"]` | 匹配的是 `IOName`（不是 compatible） |
| `BacklightMatching.IOPropertyMatch.backlight-control` | **bool** `true` | 嵌套匹配（AppleCLCD probe 用） |
| `IOMatchCategory` | 不存在 | 无 category 冲突 |
| `IOProbeScore` | 不存在 | 无 probe score |
| `IOUserClientClass` | 不存在 | 无 |

## 2. 修复

`docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`：

- 所有 `setProperty` 的 OSSymbol 值显式转 `(OSObject *)`，确保走
  `setProperty(const char *, OSObject *)`，而不是 bool 重载：
  - `IOName = "disp0,t8015"`（按 IONameMatch 数组原文）
  - `name = "disp0"`
  - `compatible = "disp0,t8015"`
  - `IOClass = "AppleARMIODevice"`
- `backlight-control = true` 保持**布尔**（清单要求 bool）。
- 三项重匹配（`startMatching()` ×3）与属性 dump 保留；这次 dump 会显示真实
  字符串值，可直接对照上表。

## 3. 预期日志

```
kona disp0: prop IOName = disp0,t8015
kona disp0: prop name = disp0
kona disp0: prop compatible = disp0,t8015
kona disp0: prop backlight-control = true
kona disp0: prop IOClass = AppleARMIODevice
kona disp0: class AppleCLCD meta=0x… size=0x1ed8 instances=1   (3 次重试内)
kona disp0: matching AppleCLCD instance=0x… class=AppleCLCD path=…
```

目标 `AppleCLCD instances >= 1`；若 probe 成功、start 失败，AppleCLCD 自己的
IOLog 会指出缺 DPU/DSI/backlight 的具体寄存器/通道。

## 4. 构建与四个 md5

参数与 ufs52v 相同（`offline-mobile-graphics-load=1
offline-legacy-register=1 offline-legacy-gop=1 legacy-userclient=1
kona-skip-ignition=1 build-tag=ufs52w`），prelink roots 仍含
`AppleMobileDispH10P`。

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52w.img`** | **`14b81f366bfde2e36c551595d4f69ee1`** | `476357217e9fcb5d4c5bc0779ffcd71821d9d077eef89a678c1af788c0fdc3bc` |
| `out-ufs52f/.../kernel/kernel.macho` | `c3aa34b4489784dc6046b10478161f5b` | `c8bd7a14c81b6263367ab1aa4115dfaed0af8189a52525e232952f6c4526788c` |
| `out-ufs52f/.../payload/payload.img` | `56b4e2f07e1eda48db36f334c76873e3` | `f2bd5ce729a05adb579fae6591f299b321b85cb37336c84fef279dcaeb20bc98` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。
archive sha256 `997673e5b7df13cef01732e4be0247a3964f385501611349b21d07715979fe0b`。

## 5. 改动文件

- `docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`（属性类型修复、
  IOName=disp0,t8015）
- `docs/native-legacy-display-8796/build-report.json`
- `docs/boot-ufs52w.md`
