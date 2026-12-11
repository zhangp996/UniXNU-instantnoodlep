# boot-ufs52u：把 AppleMobileDispH10P 真正 prelink 进内核，让 AppleCLCD 加载

ufs52t 证明 disp0 已以真实 `AppleARMIODevice` 实例发布（
`path=IOService:/ArmDTPlatform/disp0`），只差 AppleCLCD：运行时
`loadKextWithIdentifier("com.apple.driver.AppleMobileDispH10P")` 返回
`0xdc000001` 并打印 “Recorded kext … as a candidate … Can't load kext - not found”。

根因不是 identifier 写错，而是**我们自己重建的 kernel.macho 的 prelink roots 里
没有这个 kext**：原厂 kernelcache 的 `__PRELINK_INFO` 有它，但 UniXNU
`profiles/os/ios-16.5-20F66/profile.toml` 的 `roots` 列表只包含
IOMobileGraphicsFamily 等，没有 AppleMobileDispH10P。本轮把它加入 prelink
roots，重新出内核/镜像。未刷机。

## 1. __PRELINK_INFO 证据（原厂 kernelcache）

在 `/opt/UniXNU/out/ipsw/20F66/kernelcache.decompressed` 的 keyed-archive 里找到
以下记录（`grep`/`strings` 提取，非猜测）：

| 字段 | 值 |
| --- | --- |
| `CFBundleIdentifier` | `com.apple.driver.AppleMobileDispH10P` |
| `_PrelinkBundlePath` | `/System/Library/Extensions/AppleMobileDispH10P.kext` |
| `_PrelinkExecutableRelativePath` | `AppleMobileDispH10P` |
| `_PrelinkExecutableLoadAddr` | `0xfffffff004f84900` |
| `_PrelinkKmodInfo` | `0xfffffff007a59380` |
| `CFBundleVersion` / `ShortVersion` | `140.0` |
| `OSBundleCompatibleVersion` | 存在 |
| `OSBundleLibraries` | `com.apple.kpi.bsd`、`com.apple.driver.AppleARMPlatform`、`com.apple.kpi.libkern`、`com.apple.kpi.unsupported`、`com.apple.AUC`、`com.apple.iokit.IOAVFamily`、`com.apple.iokit.IOMobileGraphicsFamily`、`com.apple.kpi.iokit`、`com.apple.iokit.IOSurface` 等 |
| `IOKitPersonalities` | `AppleADBE0-8970X`：`IOClass=AppleCLCD`、`IONameMatch=[disp0,t8015]`、`IOProviderClass=AppleARMIODevice`、`BacklightMatching` 要求 `backlight-control=true` |

`AppleCLCD`/`AppleDCP` 在 kernelcache 里只是类名/字符串与 personality 引用，没有
独立的 kext 记录；真正要加载的是 `com.apple.driver.AppleMobileDispH10P`。
`OSBundleRequired` 在该记录窗口未出现（不是 Root/Console 强制），所以“excluded”
不是原因，**缺失的是 prelink 本身**。

## 2. 修复：加入 prelink roots

`/opt/UniXNU/profiles/os/ios-16.5-20F66/profile.toml` 的 `roots`（第 95 行附近）
新增：

```diff
   "com.apple.driver.AppleM2ScalerCSCDriver",
+  "com.apple.driver.AppleMobileDispH10P",
+  "com.apple.AUC",
   "com.apple.driver.ApplePMGR",
```

diff 存于 `patches/unixnu/0001-display-prelink-roots.patch`（本设备仓）。

重新构建后 kernel.macho 里已包含 `AppleMobileDispH10P.kext` 的 prelink 记录
（`grep -c "AppleMobileDispH10P.kext" kernel.macho` = 1），且 `AppleCLCD`、
`disp0,t8015`、`AppleADBE0-8970X` 均在内核镜像里。

## 3. 预期日志

provider 未改（仍是 ufs52t 的 Apple 栈绑定实验），镜像参数也相同，但这次
`loadKextWithIdentifier` 应能在 prelink 中找到 kext：

```
kona disp0: published name=disp0 compatible=disp0,t8015 class=AppleARMIODevice path=IOService:/ArmDTPlatform/disp0
kona disp0: loading com.apple.driver.AppleMobileDispH10P
kona disp0: AppleMobileDispH10P rc=0x0 loaded=1
kona disp0: class AppleCLCD meta=0x… size=0x… instances=N
kona disp0: matching AppleCLCD instance=0x… class=AppleCLCD name=… path=…
kona disp0: class IOMobileFramebufferLegacy meta=0x… size=0x1660 instances=M
```

AppleCLCD 的 probe/start 会打印它自己的 IOLog。若 start 因缺 DPU/DSI 寄存器
失败，日志会给出具体缺失点（下一轮据此实现最小 DPU 寄存器窗口）；若绑定成功，
registry 会出现 `AppleCLCD` → 原厂 `IOMobileFramebufferLegacy` 实例链，
SpringBoard 的 `FBSDisplayMonitor +0x488` 崩溃点应变化。

注意：AppleCLCD personality 的 `BacklightMatching` 还要求 disp0 上
`backlight-control=true` 属性；本轮未加，若匹配失败先补该属性。

## 4. 构建与四个 md5

```sh
cd /opt/in2020
UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 XNU_NATIVE_PAN=1 UNIXNU_DIAGNOSTIC_AMFI=1 \
XNU_NATIVE_LEGACY_DISPLAY=1 NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/UniXNU kernel \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f -j 6 --data-ramdisk /opt/in2020/payload/data.dbr
# payload 参数同 ufs52t：offline-mobile-graphics-load=1 offline-legacy-register=1
# offline-legacy-gop=1 legacy-userclient=1 kona-skip-ignition=1 build-tag=ufs52u
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52u.img`** | **`6f3936ad29c74b9b3e4385358e1a79ed`** | `6c614161fa1d9344c9203a246ddf22952ff8e01ec7e2d5abeb5311dabe2a0895` |
| `out-ufs52f/.../kernel/kernel.macho` | `7adda22ceb0546efcf0246381961eccd` | `7f0c40baf7a80b60375aba54e5748508699ab4b10a36a2f4501dd10797686638` |
| `out-ufs52f/.../payload/payload.img` | `c00d8269e233a5c4f3b4be0f1214f20a` | `503757821ece2f98091d65096419d57b9f16186a2ff68e5a1db4a7f2e9f854eb` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。

## 5. 改动文件

- `patches/unixnu/0001-display-prelink-roots.patch`（UniXNU profile roots 变更）
- `docs/boot-ufs52u.md`
- provider/kext 文件未改（保持 commit 2040f7d / 9421034 状态）
