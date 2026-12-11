# boot-ufs52t：让 AppleCLCD→IOMobileFramebufferLegacy 真正绑定（AppleARMIODevice disp0）

ufs52s 证明 disp0 节点出现了但崩溃点不变：`KonaDisp0` 的 metaclass 不是
`AppleARMIODevice`，所以 AppleCLCD 的 `IOProviderClass=AppleARMIODevice` 永远
枚举不到它。本轮改走真正官方绑定：加载 `com.apple.driver.AppleMobileDispH10P`，
用 `OSMetaClass::allocClassWithName("AppleARMIODevice")` 创建 disp0 实例（真实
metaclass，不 raw clone、不伪造 vtable）。未刷机。

## 1. 实现（provider archive）

`docs/native-legacy-display-8796/NativeLegacyDisplay.cpp` 替换为 Apple 栈绑定
实验（内核 core 不再注册 IOMobileFramebuffer/Service/Legacy 类名链，避免与
family 重名 panic）：

`native_legacy_display_probe()`（由 `bsd_init.c:555` 的
`offline-legacy-register` 在 family 加载成功后调用）：

1. `OSMetaClass::allocClassWithName("AppleARMIODevice")`：
   - 该符号来自已加载的 `com.apple.driver.AppleARMPlatform`（prelink root），
     是具体类；若返回 NULL，打印
     `kona disp0: allocClassWithName returned null (abstract structors)` 并退出；
   - 若类名未注册，打印 `AppleARMIODevice name not registered (meta=0x0)`；
2. `init(nullptr)` → `setName("disp0")` → `compatible="disp0,t8015"` →
   `attach(IOService::getPlatform())` → `registerService()` → 再设一次
   `IOClass=AppleARMIODevice`；
3. 打印
   `kona disp0: published name=disp0 compatible=disp0,t8015 class=<真实 class> path=<registry> allocated=<obj>`；
4. `OSKext::loadKextWithIdentifier("com.apple.driver.AppleMobileDispH10P", …, start=true)`，
   打印 `rc=0x… loaded=0/1`；
5. 打印 `AppleCLCD` / `IOMobileFramebufferLegacy` / `IOMobileFramebuffer` 的
   metaclass、size、实例数，以及 `copyMatchingService` 命中的实例/registry path
   （AppleCLCD 是否 probe/start 了 disp0 的直接证据；AppleCLCD 自己的 IOLog
   也会打印 start/硬件缺失）。

payload 参数新增 `offline-mobile-graphics-load=1`（bsd_init 加载
IOMobileGraphicsFamily）与 `offline-legacy-register=1`（调用上面的 probe）；
保留 `kona-skip-ignition=1 offline-legacy-gop=1 legacy-userclient=1` 及全部
诊断。

## 2. 预期日志

```
kona disp0: probe begin (Apple stack bind experiment)
kona disp0: AppleARMIODevice meta=0x… 
kona disp0: allocClassWithName AppleARMIODevice=0x…
kona disp0: published name=disp0 compatible=disp0,t8015 class=AppleARMIODevice path=IOService:/ArmDTPlatform/disp0 allocated=0x…
kona disp0: loading com.apple.driver.AppleMobileDispH10P
kona disp0: AppleMobileDispH10P rc=0x0 loaded=1
kona disp0: class AppleCLCD meta=0x… size=0x… instances=N
kona disp0: class IOMobileFramebufferLegacy meta=0x… size=0x1660 instances=M
kona disp0: matching AppleCLCD instance=0x… class=AppleCLCD path=…
kona disp0: matching IOMobileFramebufferLegacy instance=0x… path=…
```

AppleCLCD 若绑定，registry 会出现 `AppleCLCD` 实例；其 `start` 若因缺 DPU/DSI
寄存器失败，它的 IOLog 会给出具体缺失点（下一轮据此决定是否实现最小 DPU
寄存器窗口）。

## 3. 判读与限制

- 若 `AppleMobileDispH10P rc=0x… loaded=1` 且 `matching AppleCLCD` 命中，说明
  官方 personality 绑定成功，SpringBoard 崩溃点应变化（不再是
  `FBSDisplayMonitor +0x488`）。
- 若 `matching AppleCLCD none`，先看 `instances` 与 AppleCLCD 自身日志：
  可能是 family 未 start（`OSBundleLibraries` 依赖未满足）或 AppleCLCD 的
  probe 因缺少 AppleARMIODevice 期望的属性（如 `compatible` 之外的中断/时钟）
  而拒绝。
- `allocClassWithName` 若返回 NULL（AppleARMIODevice 是 abstract），本轮只打印
  并停止（8796 没有 `lookupKernelClass` API；也不在运行时伪造类名，避免和
  AppleARMPlatform 重名 panic）。
- 本轮仍不安装 kext（UniXNU payload 无 `--kext`），`KonaLegacyBackend.kext`
  文件保持 commit 9421034 状态，未随镜像分发。

## 4. 构建与四个 md5

```sh
cd /opt/in2020
UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 XNU_NATIVE_PAN=1 UNIXNU_DIAGNOSTIC_AMFI=1 \
XNU_NATIVE_LEGACY_DISPLAY=1 NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/UniXNU kernel \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f -j 6 --data-ramdisk /opt/in2020/payload/data.dbr

UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 XNU_NATIVE_PAN=1 UNIXNU_DIAGNOSTIC_AMFI=1 NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/UniXNU payload \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f -j 6 --data-ramdisk /opt/in2020/payload/data.dbr \
  --trust-cache /opt/in2020/boot/ufs50-trustcache.v2 \
  --uefi /opt/in2020/uefi-instantnoodlep \
  --kernel-arg kona-skip-ignition=1 --kernel-arg offline-mobile-graphics-load=1 \
  --kernel-arg offline-legacy-register=1 --kernel-arg offline-legacy-gop=1 \
  --kernel-arg legacy-userclient=1 --kernel-arg build-tag=ufs52t

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52t.img'
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52t.img`** | **`358cd361d709e4de3024770ef01a52e6`** | `6fa8281111f195d0b0d3d8f698a5ee1b6c5864a050f910c294ae4b85e0b76a6a` |
| `out-ufs52f/.../kernel/kernel.macho` | `3042db20a9c5a293101c57190c56c125` | `9e07a0287494e65e75eae40e0f316dffb85f8f99a79a886760a50a21dcc08cbf` |
| `out-ufs52f/.../payload/payload.img` | `d8e992a8896a46f9270fa2f6714534c1` | `3ca31d9d3d172016191e8ecb93a15d589f2d3bb237d4e5b66f47e93a80b4ccca` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。
archive sha256 `014cb2a9824445d8ad4152262d8feb2091150fd27685a8c91fb57baf2231b2ec`。

静态核对：kernel/镜像含 `kona disp0: published name=disp0 compatible=disp0,t8015`、
`allocClassWithName AppleARMIODevice`、`AppleMobileDispH10P rc=0x%x`、
`matching %s instance=%p` 串，以及既有 `kona bb:`/`kona exc: sym:` 诊断。

## 5. 改动文件

- `docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`（Apple 栈绑定实验）
- `docs/native-legacy-display-8796/build-report.json`
- `docs/boot-ufs52t.md`
