# boot-ufs52k：provider 身份改为真正的 IOMobileFramebufferLegacy

ufs52j（`6a3b544c`）实机确认 SpringBoard 在 FrontBoardServices 里主动
`brk #1`（EXC_BREAKPOINT），调用链 SpringBoard → FrontBoard → FrontBoardServices，
与社区记录 `FBSystemShellInitialize → FBSDisplayMonitor → no main display` 吻合。
本轮修 provider 身份并保留/加强 newUserClient 证据；未刷机。

## 1. 为什么只改 `IOClass` 属性不够（证据）

- 用户态 `IOServiceMatching("IOMobileFramebuffer")` 生成的匹配字典把类名放在
  `IOProviderClass` 键上；内核 `IOService::copyExistingServices()` 对该键的处理是
  `OSMetaClass::applyToInstancesOfClassName()` —— **按 metaclass 名枚举该类的
  实例集合，并递归包含子类**（`libkern/c++/OSMetaClass.cpp` 的
  `applyToInstances()` 会遍历 child set），随后才用其余键做属性匹配。
- 因此发布 `class=NativeLegacyDisplay` 的 service **无论** `IOClass` 属性写什么，
  都不会出现在 `IOMobileFramebuffer` / `IOMobileFramebufferLegacy` 的实例集合里，
  FrontBoard/WindowServer 的类名匹配永远找不到它。
- 原厂 `IOMobileGraphicsFamily.kext` 在 kernelcache `__PRELINK_INFO` 里**没有
  `IOKitPersonalities`**（只有 OSBundleLibraries）；真正的显示驱动 personality 在
  `AppleMobileDispH10P.kext`：`IOClass=AppleCLCD`、
  `IOProviderClass=AppleARMIODevice`、`IONameMatch=disp0,t8015`。这些键依赖真实
  disp0 设备节点，不能瞎填；本轮不冒充 AppleCLCD。

## 2. 本轮改动

### 2.1 provider archive（`docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`）

1. **发布真正的原厂类实例**（新导出 `native_legacy_display_publish()`）：
   - `kona_meta_class("IOMobileFramebufferLegacy")` 取 metaclass；
   - `meta->alloc()` → `IOService::init(nullptr)`（原厂 init）→
     `setName("IOMobileFramebufferLegacy")` → 设 `IOClass`（OSSymbol
     `IOMobileFramebufferLegacy`）与 `IOFramebuffer/IOFBSize/IOFBWidth/
     IOFBHeight/IOFBRowBytes`（用彩条同一 `kona_display_read_geometry()`）→
     `attach(IOService::getPlatform())` → 显式 `IOService::start()`（不跑原厂
     start，它需要真实 disp0/IOSurface 会拒绝）→ `registerService()`；
   - 该实例的 vtable 是**原厂 vtable**，所以 slot 141 `newUserClient` 就是原厂
     实现（不再依赖 forward），创建的是原厂 `IOMobileFramebufferUserClient`；
   - 对象在失败路径**故意泄漏**（原厂 0/1 槽是 `brk #1` thunk，释放可能踩 trap）；
   - 打印：
     `kona legacy-display: publish original class=IOMobileFramebufferLegacy meta=…`、
     `publish alloc=…` / `publish alloc=null …`、
     `publish instance class=… object=… vptr=…`、
     `publish init failed …` / `publish attach failed …`、
     `published as class=IOMobileFramebufferLegacy real=IOMobileFramebufferLegacy object=… name=…`。
2. **fallback `NativeLegacyDisplay` 也带类名键并打印身份**：注册前后都设置
   `IOClass=IOMobileFramebufferLegacy`，打印
   `kona legacy-display: published as class=IOMobileFramebufferLegacy real=NativeLegacyDisplay name=…`。
3. **newUserClient 结果行**（B）：在原已详细的日志之外新增
   `kona legacy-display: newUserClient type=%u rv=0x%x client=%p`；
   若原厂静态类/ref 缺失，仍打印
   `user-client-class meta=…`、`static-class-ref=0x…`、
   `IOMobileFramebufferUserClient meta missing …` / `static class ref=… not a
   kernel object`（C 的缺失类名+地址证据）。

### 2.2 kernel patch `patches/xnu/zzz-display-identity.patch`

`osfmk/kern/kona_display.c` 在 `kona_display_audit()`（它会
`OSKext::loadKextWithIdentifier("com.apple.iokit.IOMobileGraphicsFamily", …,
startOpt=kOSKextExcludeNone)` 真正 start 该 family）之后弱引用调用：

```c
{
	extern void native_legacy_display_publish(void) __attribute__((weak));

	if (native_legacy_display_publish != 0) {
		native_legacy_display_publish();
	}
}
```

原因：原厂 `IOMobileFramebufferLegacy` metaclass 只有在 family 启动后才注册，
早于 audit 的 `bsd_autoconf` 阶段取不到。

## 3. 期望日志与判读

```
kona audit: class=IOMobileFramebufferLegacy meta=0x…
kona legacy-display: publish original class=IOMobileFramebufferLegacy meta=0x…
kona legacy-display: publish alloc=0x…
kona legacy-display: publish instance class=IOMobileFramebufferLegacy object=0x… vptr=0x…
kona legacy-display: published as class=IOMobileFramebufferLegacy real=IOMobileFramebufferLegacy object=0x… name=IOMobileFramebufferLegacy
```

之后 FrontBoard 的 `IOServiceMatching("IOMobileFramebuffer")` 应能在
`IOMobileFramebuffer` 类实例集合（含子类 `IOMobileFramebufferLegacy`）里枚举到
该实例；`IOServiceOpen` 进入原厂 slot 141，原厂自身会打印
`IOMobileFramebufferLegacy: newUserClient(<type>)`，成功与否决定 FrontBoard 是否
继续。若原厂路径失败，日志给出 `publish alloc=null` / `init failed` /
`attach failed`（分别指向类抽象、init 拒绝、registry attach 失败），
以及 user client 侧的 `meta missing` / `static class ref` 值。

## 4. 保留项

- ufs52j 的 `kona exc:` 异常现场诊断、ufs52i 的 `kona exit:`/clues、
  `kona job: display-related exec`；
- 彩条 fallback、`legacy-userclient=1` 的 forward 路径（fallback 实例仍可用）、
  audit、registry guard；
- `kona-skip-ignition=1`、`offline-legacy-gop=1`、Data/carrier、
  trust cache 2820、`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`；
- 未刷机、未动持久 userdata。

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
  --kernel-arg legacy-userclient=1 --kernel-arg build-tag=ufs52k

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52k.img'
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52k.img`** | **`1817eda3d7f850cdada5f3c3e37faf6c`** | `bd53029665fcd90a62ba29fca47fc0aa7abec4c2e88aea92f248632cf8202181` |
| `out-ufs52f/.../kernel/kernel.macho` | `0bd60e07486c4542deb0c6db60a6bb62` | `f3ec1bc90c95b13433983846b0f1915dccb4c9f6bda0de96a25a818248915759` |
| `out-ufs52f/.../payload/payload.img` | `d9535de5f212bbce8294fd6a8a2c5f2a` | `17a6fda7cdf5ad0cba1366dd9b432fe3b189636ca0c63eca8b0481be4b669add` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。
archive `libNativeLegacyDisplay.late.a` sha256
`78f14d6c5eb267a522435a61aeec51631457d95befbe6706c77fd257882d4b11`。

静态核对：kernel 与镜像含 `_native_legacy_display_publish`、
`published as class=IOMobileFramebufferLegacy real=…`、
`publish original/instance/alloc/init/attach`、
`newUserClient type=%u rv=0x%x client=%p`，以及既有 `kona exc:`/`kona exit:`/
`legacy-userclient` 串。

## 6. 限制与下一轮

- 若原厂类 alloc 返回 NULL（abstract structors），日志明确打印
  `publish alloc=null …; fallback stays`，此时回退到旧行为，需要改走“最小
  user client/替代类”方案。
- 原厂实例未跑原厂 `start`：若 user client 的 attach/start 依赖它初始化的
  surface/lock，可能在 `newUserClient` 内失败（打印 `rv`）或崩溃；本轮就是
  用 A/B 的身份修正把断言从“找不到 provider”推进到“原厂 user client 是否
  可用”。
- 未实机验证；无刷机、无 userdata 变更。

## 7. 改动文件

- `docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`（身份发布 +
  newUserClient 结果行）
- `docs/native-legacy-display-8796/build-report.json`
- `patches/xnu/zzz-display-identity.patch`（新增）+ `patches/xnu/series`
- `docs/boot-ufs52k.md`
