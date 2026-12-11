# boot-ufs52s：发布 disp0 display-subsystem 子 nub（假设实验）

ufs52q 的 backboardd 追踪证明它**没卡住**（10 线程、2508 syscall、837 条 mach
消息），只是从未 open 我们的 display provider。官方文档 mondrian/d1x 提到
`MiniIOMobileFramebuffer already publishes a disp0 display-subsystem child`、
`AppleCLCD and IOMobileFramebuffer already exist`，因此本轮在现有类名链主线
（不是 kext 分支）上补一个 `disp0` 子 nub，验证图形栈是否在找 display-subsystem
子节点。未刷机。

## 1. 实现

`docs/native-legacy-display-8796/NativeLegacyDisplay.cpp` 从 ufs52r 的 stub 恢复
为 ufs52o 的类名链 provider（IOMobileFramebuffer/Service/Legacy +
KonaFramebufferUserClient），并在 `IOMobileFramebufferLegacy::start()` 的
`registerService()` 之后调用新增的 `kona_publish_disp0(this)`：

```cpp
class KonaDisp0 : public IOService { OSDeclareDefaultStructors(KonaDisp0) };
OSDefineMetaClassAndStructors(KonaDisp0, IOService)
```

`kona_publish_disp0()`：

1. `new KonaDisp0` → `init(nullptr)` → `setName("disp0")`；
2. 属性：`IOClass="AppleARMIODevice"`、`compatible="disp0,t8015"`、
   `IOProviderClass=<provider 的 metaclass 名>`；
3. `attach(parent)`（parent = 我们的 IOMobileFramebufferLegacy 实例）→
   `registerService()`；注册后再设一次 `IOClass`（registerEntry 会用
   metaclass 名覆盖）；
4. 打印
   `kona disp0: published name=disp0 compatible=disp0,t8015 parent=… registry=… class=…`
   （registry 用 `getPath(gIOServicePlane)`）。

## 2. 预期日志

```
kona legacy-display: registered class=IOMobileFramebufferLegacy name=… base=0x… 1080x2376 stride=4320 depth=32
kona legacy-display: instance class=IOMobileFramebufferLegacy meta=… vptr=0x… super=IOMobileFramebufferService
kona disp0: published name=disp0 compatible=disp0,t8015 parent=IOMobileFramebufferLegacy registry=IOService:/ArmDTPlatform/IOMobileFramebufferLegacy/disp0 class=KonaDisp0
```

## 3. 判读与已知限制

- 若 SpringBoard 的 `FBSDisplayMonitor … +0x488` 断言**变化/消失**，说明
  display-subsystem 子节点确实是缺失项；若仍在同一点崩溃，则不是 disp0 节点
  本身，而是子节点的**类/属性匹配**或 user client 契约问题。
- **重要限制**：`IOClass` 属性不会改变我们的 metaclass（仍是 `KonaDisp0`）；
  AppleCLCD personality 的 `IOProviderClass=AppleARMIODevice` 是按类名枚举
  实例的，所以这个 nub 很可能仍不会被 AppleCLCD 匹配。本实验先验证“registry
  里出现 disp0 子节点、且崩溃点是否变化”，不宣称已匹配成功；若确认方向正确，
  下一轮要把 nub 做成真正 `AppleARMIODevice` 类（或按文档用
  `MiniIOMobileFramebuffer` 的 disp0 发布方式）。

## 4. 保留项

类名链、最小 fbclient、彩条、IOFB 属性、异常符号化、bbstr、backboardd 追踪
（ufs52q 的 zzz-bbtrace 仍在 series）、exit 诊断都保留；boot 参数沿用
`kona-skip-ignition=1 offline-legacy-gop=1 legacy-userclient=1`，未加载
IOMobileGraphicsFamily（避免与类名链重复），未刷机。

## 5. 构建与四个 md5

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
  --kernel-arg kona-skip-ignition=1 --kernel-arg offline-legacy-gop=1 \
  --kernel-arg legacy-userclient=1 --kernel-arg build-tag=ufs52s

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52s.img'
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52s.img`** | **`4ebda9af71b778924d38c47cb3a4814a`** | `f56df6b170660cd8ab3ff7044329e333b43d94d32f4cc901900c543077ea8dc0` |
| `out-ufs52f/.../kernel/kernel.macho` | `1567cb56061f14fe6bd2c83514e5cbe8` | `0dfc94a6ca7d4348a4ba023313ee9e06f40b3ce219b5acacc6d9bd4b2e0473ec` |
| `out-ufs52f/.../payload/payload.img` | `9996f2833e720d15159af7f310bf7661` | `263c9f1e1e54b45c3e56213201bc23b07f8a5fe5e9a36d6703fa41fe505c7aba` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。
archive sha256 `a011abd09f0f639515a2788cdbe020455af78355ffdc4fd8332575303a3c8c2c`。

静态核对：kernel/镜像含 `kona disp0: published name=%s compatible=disp0,t8015` 串，
以及既有 `classchain findable`/`kona bb:`/`kona exc: sym`/`kona fbclient:` 串。

## 6. 改动文件

- `docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`（恢复类名链 + disp0 子 nub）
- `docs/native-legacy-display-8796/build-report.json`
- `docs/boot-ufs52s.md`

kext 第 2 轮的文件（`kexts/kona-legacy-backend/*`）保持 commit 9421034 的状态，
未在本轮改动。
