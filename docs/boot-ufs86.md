# boot-ufs86：方向 3 枚举结论 + 方向 2 门控基类 completion

ufs85 稳定且 family swap 前进、首次 sel=6（launchd_cache_lo）。ufs86 按
3 → 2 顺序：先给 backboardd 显示枚举入口的结论，再把基类 completion
放在 `kona-completion=1` 门控后（默认 0 保持 ufs85 稳定）。未刷机。

## 1. 方向 3：backboardd 显示枚举入口

**可用证据**

- backboardd 二进制不在 dyld 共享缓存里，主机也没有解出的
  `/usr/libexec/backboardd`（SystemOS dmg 未被现有主机工具解开），
  所以这里不能给出完整 binary xref；
- 设备侧 ufs52p 的 `zzz-bbstr` 扫描过滤器是：
  `IOMobileFramebuffer`、`IOFramebuffer`、`IOFB`、`IOSurface`、`BackBoard`、
  `BKS`、`Display`、`main display`；
- ufs82 `kona ioconnect`：pid 55 **只** 打开 `IOPMrootDomain`
  （入口 rv=0xffffffff、unsupported 0xe00002c7、成功 0x0），
  **没有任何** `IOMobileFramebuffer`/`IOFramebuffer` newUserClient 记录；
- ufs83 SpringBoard 崩溃前去问
  `com.apple.backboard.display.services` / `frontboard.systemappservices`；
- ufs85 family swap 字段前进、sel=6 来自 `launchd_cache_lo`，不是 backboardd。

**明确结论**

backboardd **从未走到显示枚举/IOMobileFramebuffer 匹配**；这不是类名或
`IOFramebuffer` 属性类型不匹配。缺的条件在上游（没有让它认为"有显示需要
接管"的 presence/通知），所以先不盲目加 AppleCLCD 风格 nub。

## 2. 方向 2：门控基类 completion

- `kona-completion=0`（默认）：ufs76 stub
  （count=0、`kIOReturnUnsupported`）；
- `kona-completion=1`：
  - 读 family `+0xD10`/`+0xC48` 作为 words0/words1 打印：
    `kona display: completion(base) id=… n=… words0=0x… words1=0x…`；
  - 调用 `IOMobileFramebufferLegacy::collectCompletionReports`；
- ufs85 的 deferred swap 字段推进（`family_time/family_count`）保留。

## 3. 方向 1

AppleCLCD 风格显示 nub 暂缓；等方向 3 的设备侧 `kona bbstr` 字符串/xref
落地后再决定暴露什么，避免盲目加节点引入 pc=0。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs86.img`** | **`37f19be03c3ffc558cd4e3b25a6c3aee`** | `ce4aab4043380d9c6c3955caec408d79b564c897ae1941bf7b27cf37257e91a0` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `5d7249957afd8558e1e121dc567b0e52` | `2e9979b335b8bd46d9e5d2a08493646bf96a391c850964f7ebca57fed7cbfab6` | 56123392 |
| `out-ufs52y/…/payload/payload.img` | `6357b36db6f93303aaf9e0028f667bbe` | `c7dae15510f71256ea36e775a7035c80ba4158c5ba55f4334ee6bd4d38421622` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`ae64ce9c95b61c11867d4689887323289a52050813141f98197bb4391d94e433`；ADT sha256：
`2a6e4c716af8c00e6f36447a3a2b6132ce98be15b4241a00cd070ffbd1ee6980`；显示 archive sha256：`8a78298c08d9885582207587721387fcb52de02e0db59cb24b434b25b946e184`；probe 源 sha256：
`0b8233e7e438b280467eab947fc79bd23ca97f2b6cf05ed6ed7d9651bc4173f5`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`9fd53bc17e576e8ac8d4dbe19cedd6b57534d488d4a76a56dfcbf86a67115079`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff boot-ui-focus=backboardd touch=2 touch-hid=1 touch-hz=60 kona-swap-start=20 kona-completion=0 build-tag=ufs86 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据

- 默认 `kona-completion=0` 稳定（ufs85 基线）；
- `=1` 时基类 completion 被调、words0/words1 有值；
- 方向 3 结论：backboardd 未进入显示枚举，不是类名/属性不匹配；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
