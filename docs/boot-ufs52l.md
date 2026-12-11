# boot-ufs52l：克隆 vtable 造 IOMobileFramebufferLegacy 实例（绕过 abstract alloc）

ufs52k（`1817eda3`）实机确认元类已注册（size 0x1660、父类
IOMobileFramebufferService），但 `meta->alloc()` 返回 NULL。本轮**不依赖
alloc**：手动分配 0x1660 对象 + 克隆 338 项 vtable（9 个 pure 槽换成不 panic 的
guard），再走原厂 init + IOService 注册路径，让 registry 里出现一个
metaclass 为 `IOMobileFramebufferLegacy` 的实例，供 FrontBoard 的
`copyExistingServices(类名)` 枚举到。未刷机。

## 1. `abstract structors` 的判定条件（file:line）

- `kona audit: class=… alloc=null (abstract structors)` 这句里的
  “abstract structors” 是**我们自己的标签**：
  `iokit/Kernel/KonaDisplayAudit.cpp:91`。
- `meta->alloc()` 为纯虚：`libkern/libkern/c++/OSMetaClass.h:1795`
  （`virtual OSObject * alloc() const = 0;`）。
- 8796 这个 kext 的 metaclass 用 **abstract structors** 定义：
  `libkern/libkern/c++/OSMetaClass.h:2052-2053`
  （`#define OSDefineAbstractStructors(...)` → `OSObject *
  className::MetaClass::alloc() const { return NULL; }`），
  配合 `OSMetaClass.h:1911-1916` 的 `_OSDeclareAbstractStructors`
  （主构造函数设为 private）。
- 结论：NULL 不是“metaclass 缺 structor 指针”，而是 kext 明确选择了
  abstract-structors 实现（alloc 返回 NULL）；而类里 9 个 pure 虚槽
  `[211,212,242,243,292,293,321,322,329]`（原厂 vtable 指向
  `___cxa_pure_virtual`）正是让它保持 abstract 的纯虚方法。两者是配套的：
  9 个 pure 槽是纯虚方法，abstract-structors 宏负责 alloc=NULL。

### 1b. 关于“把对象 metaclass 指针设为 0xfffffff006c74540”

XNU libkern 的对象**没有** per-object metaclass 指针字段：
`OSObject` 唯一数据成员是 `retainCount`
（`libkern/libkern/c++/OSObject.h:174-187`），`OSMetaClassBase` 无数据成员。
类身份由**虚函数 `getMetaClass()`（vtable slot 7）**给出，原厂 slot 7 的
thunk 固定返回 `0xfffffff006c74540`。因此克隆 vtable 即自动保留该身份；
`IOService::doServiceMatch()` 在首次发布时调用
`getMetaClass()->addInstance(this)`，把实例加入该元类的 instance set——这正是
FrontBoard 类名匹配枚举的集合。本轮据此实现，并打印
`got=…` 验证 `getMetaClass()` 返回值，而不是写一个不存在的字段（写第二个
word 会破坏 `retainCount`）。

## 2. 本轮实现（provider archive）

`docs/native-legacy-display-8796/NativeLegacyDisplay.cpp` 的
`native_legacy_display_publish()` 重写为：

1. `kona_meta_class("IOMobileFramebufferLegacy")` 取元类，日志
   `clone meta=%p (expect 0xfffffff006c74540)`。
2. `IOMallocAligned((2+338)*8, 16)` 分配私有 vtable：前 2 个 header word
   清零，从 `kOriginalVtable=0xfffffff006023260` 复制 338 项；
   9 个 pure 槽替换为 `kona_abs_211/212/242/243/292/293/321/322/329`
   （每个只打印一次 `kona legacy-display: abstract slot=N called` 并返回 0，
   **不 panic**）。
3. `IOMallocAligned(0x1660,16)` 分配对象并清零；
   `*(uintptr_t *)obj = cloned_vtable + 16`（Itanium ABI：对象首字即 method
   table 指针）。
4. 打印
   `clone vtable=… (orig=…) meta=… got=… obj=… vptr=…`；
   验证 `service->getMetaClass()` 返回原厂元类。
5. 调原厂 `init`（slot 21，`virtual bool init(OSDictionary*)`，传 NULL）；
   返回 false 只打印并保留 fallback，不继续。
6. 设置 `IOClass=IOMobileFramebufferLegacy`（OSSymbol）、`IOFramebuffer`、
   `IOFBSize/IOFBWidth/IOFBHeight/IOFBRowBytes`（与彩条同一
   `kona_display_read_geometry()`），`attach(IOService::getPlatform())`，再
   `registerService()`；**不跑原厂 start**（需要真实 disp0/IOSurface）。
7. 内核内自证：用 `IOService::serviceMatching("IOMobileFramebuffer")` +
   `IOService::getMatchingServices()`（与 FrontBoard 相同的类名枚举路径）
   检查实例是否可枚举，打印
   `clone findable parent=%d(%d) legacy=%d(%d)`。
8. 最后打印要求的
   `kona legacy-display: clone vtable=… meta=… obj=… init=… register=…`
   （`register=1` 以“可被上面两条类名匹配枚举到”为准）。

分配的对象与 vtable 在失败/成功后都故意保留（原厂 0/1 槽是 `brk #1` thunk，
释放可能踩 trap）；guard 全部 return 0。

## 3. 期望日志

```
kona audit: class=IOMobileFramebufferLegacy meta=0xfffffff006c74540 size=0x1660 name=IOMobileFramebufferLegacy super=0xfffffff006c70000 supername=IOMobileFramebufferService
kona audit: class=IOMobileFramebufferLegacy alloc=null (abstract structors)
kona legacy-display: clone meta=0xfffffff006c74540 (expect 0xfffffff006c74540)
kona legacy-display: clone vtable=0x… (orig=0xfffffff006023260) meta=0xfffffff006c74540 got=0xfffffff006c74540 obj=0x… vptr=0x…
kona legacy-display: clone findable parent=1(N) legacy=1(M)
kona legacy-display: clone vtable=0x… meta=0xfffffff006c74540 obj=0x… init=1 register=1
```

随后 FrontBoard 的 `IOServiceMatching("IOMobileFramebuffer")` 应能枚举到该实例；
`IOServiceOpen` 会进入克隆 vtable 的 slot 141（原厂 newUserClient）。
被调用的 9 个 pure 槽若真的被调用，会打印
`abstract slot=N called`（每个槽一次）并返回 0，不会 panic。

失败分支都有明确日志：`missing class=…`、`vtable/object alloc failed`、
`init returned false`、`attach failed`，并保留旧的 fallback
（`NativeLegacyDisplay` + `published as class=IOMobileFramebufferLegacy
real=NativeLegacyDisplay`）。

## 4. 保留项

- ufs52j 的 `kona exc:` 异常现场诊断、ufs52i 的 `kona exit:`/clues、
  `kona job: display-related exec`；
- 旧 fallback provider、slot 141 原厂 forward（`legacy-userclient=1`）、
  彩条、audit、registry guard；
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
  --kernel-arg legacy-userclient=1 --kernel-arg build-tag=ufs52l

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52l.img'
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52l.img`** | **`b06f00bbdd582f457424a81eb266568c`** | `381b727a517a3ff94a297f05be13fefcd6c5364bec37b6887e77b0b629412a3d` |
| `out-ufs52f/.../kernel/kernel.macho` | `696afa57550ef70dd8ae06c83050afc9` | `d207e2f2dcadf4ded4a87667a365c8449c350814d3b5a7eecaa31f12e25ec93f` |
| `out-ufs52f/.../payload/payload.img` | `b2c193712a9ec810c6455c03b9045b14` | `b5ee444acf5f40c762df4b57e9484418975a550f38667f9ea8eacd3b1442f48a` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。
archive `libNativeLegacyDisplay.late.a` sha256
`cd93f0bd087b1afbdf9309776ec0079f93a3822da98716d788bf53764a1e9ca9`。

静态核对：kernel 与镜像含 `kona_abs_211/212/242/243/292/293/321/322/329`、
`abstract slot=%u called`、`clone meta/vtable/findable` 全套日志串，以及既有
`kona exc:`/`kona exit:`/`published as class=… real=NativeLegacyDisplay`。

## 6. 限制与下一轮

- 若原厂 `init` 内部解引用未初始化成员导致崩溃，本轮无法捕获（Kernel 崩溃即
  重启）；`init` 返回 false 则只打印并保留 fallback。guard 已全部保证不 panic。
- `register=1` 的判据是内核内 `getMatchingServices("IOMobileFramebuffer")`
  能枚举到该实例；若 `platformAdjustService` 或匹配状态导致不可见，日志会给
  `findable parent=0/legacy=0`，即 registry 差异可直接定位。
- 原厂 `start` 未执行；若后续 user client/swap 依赖它初始化的 surface/lock，
  下一轮按 slot 调用日志再补。
- 未实机验证；无刷机、无 userdata 变更。

## 7. 改动文件

- `docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`
- `docs/native-legacy-display-8796/build-report.json`
- `docs/boot-ufs52l.md`
