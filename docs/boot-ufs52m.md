# boot-ufs52m：内核自有类名链（IOMobileFramebuffer → Service → Legacy）

ufs52l（`b06f00bb`）的 raw clone 在后续原厂方法访问 ivar 时 panic（x9/x10/x11 的
`0xaaaa…`/zePoison 模式，x8 就是 clone 对象地址），raw clone 路线放弃。本轮改成
**内核自有的真实 C++ 类名链**：不加载 Apple kext（名字保持空闲），用我们自己的类
定义注册 `IOMobileFramebuffer`、`IOMobileFramebufferService`、
`IOMobileFramebufferLegacy` 三层，只发布 Legacy 实例。不跑任何原厂代码。

## 1. 类名链

provider archive（`docs/native-legacy-display-8796/OriginalLegacyFramebufferABI.h`
由 `scripts/gen_full_header_8796.py` 生成）：

```cpp
class IOMobileFramebuffer : public IOService { OSDeclareDefaultStructors(...) };
class IOMobileFramebufferService : public IOMobileFramebuffer { ... };
class IOMobileFramebufferLegacy : public IOMobileFramebufferService {
    OSDeclareDefaultStructors(IOMobileFramebufferLegacy)
    unsigned char originalPrivate[0x1660 - sizeof(IOMobileFramebufferService)];
public:
    // 13 个 owned override（free/init/setProperties/systemWillShutdown/probe/
    // start/stop/getWorkLoop/newUserClient/setPowerState + dtor/getMetaClass）
    // + 168..337 共 170 个 opaque；其中 9 个 pure 槽
    // [211,212,242,243,292,293,321,322,329] 走 kona_legacy_abstract()。
};
static_assert(sizeof(IOMobileFramebufferLegacy) == 0x1660, ...);
static_assert(338 == 168 + 170, ...);
```

- 父类占位类**不新增任何虚函数**（只覆盖 dtor/getMetaClass 这些已存在槽），因此
  Legacy 的 vtable 仍是 IOService 的 168 槽 + 自己的 170 槽 = 338；owned 13 与
  pure 9 的位置与 ABI 证据一致。
- 原 kernelcache 里 `IOMobileFramebuffer` 的 metaclass 大小 0x90 是原厂类自身的
  数据；我们的占位类没有额外数据，Legacy 用 `originalPrivate[0x1660 - sizeof(Service)]`
  保证对象大小 0x1660。
- 两级占位类只需 `OSDefineMetaClassAndStructors` 静态注册；它们在 kernel C++
  bootstrap 时注册类名，父类链
  `IOMobileFramebufferLegacy → IOMobileFramebufferService → IOMobileFramebuffer
  → IOService` 成立，`IOServiceMatching` 的 `applyToInstancesOfClassName()`
  才能递归到 Legacy 实例。

## 2. 不再加载原厂 kext（避免 duplicate class panic）

`OSMetaClass` 对重复类名会 `panic("… class %s is a duplicate…")`
（`libkern/c++/OSMetaClass.cpp` 的 postModLoad 路径）。本轮：

- `iokit/Kernel/KonaDisplayAudit.cpp`：删除
  `OSKext::loadKextWithIdentifier("com.apple.iokit.IOMobileGraphicsFamily", …)`，
  改为打印
  `kona audit: start com.apple.iokit.IOMobileGraphicsFamily skipped (kernel class-name chain)`；
- `bsd/kern/bsd_init.c` 里唯一另一个加载点在
  `native_mobile_graphics_load_probe()`，受 `offline-mobile-graphics-load` 控制，
  本 payload 未传，保持未加载。
- **不要**在后续 payload 加 `offline-mobile-graphics-load=1`（会与我们注册的类名冲突）。

## 3. 实例与发布

`native_legacy_display_late_probe()`（bsd_autoconf，IOKitBSDInit 之后）现在：

1. `new IOMobileFramebufferLegacy`（**我们自己的类**，真实 alloc/构造，无 raw
   clone、无原厂代码）；
2. `init(nullptr)` → `setName("IOMobileFramebufferLegacy")`；
3. `attach(IOService::getPlatform())`；
4. `start(nullptr)` → 读彩条同一 `kona_display_read_geometry()`，设置
   `IOClass=IOMobileFramebufferLegacy`、`IOFramebuffer`、`IOFBSize/IOFBWidth/
   IOFBHeight/IOFBRowBytes`，`registerService()`；
5. 打印
   `registered class=IOMobileFramebufferLegacy name=… base=… WxH stride=… depth=…`
   和 `instance class=%s meta=… vptr=… super=…`（super 应为
   IOMobileFramebufferService）。

`native_legacy_display_publish()`（`kona_display_probe()` 在 audit 之后弱引用调用）
只做诊断，不再创建/克隆任何对象：

- 三个类名逐一查 metaclass：
  `kona legacy-display: class name=%s meta=%p size=0x%x super=%s`；
- 实例：`classchain instance=%p class=%s meta=%p vptr=0x%lx path=%s`
  （`getPath(gIOServicePlane)` 给出 registry entry 路径）；
- 用与 FrontBoard 相同的类名匹配自证：
  `classchain findable IOMobileFramebuffer=%d(%d) IOMobileFramebufferLegacy=%d(%d)`
  （`IOService::serviceMatching()` + `getMatchingServices()`）；
- 若两者都为 0，打印
  `classchain not matchable; gIOServicePlane dump:`，随后递归遍历
  `IORegistryEntry::getRegistryRoot()` 的 IOServicePlane 子节点（深度 ≤12、
  最多 48 条），每行 `kona plane: depth=%u class=%s name=%s`，用于直接定位
  registry 里实际有什么。

`newUserClient` 不再调用原厂路径：只打印
`kona legacy-display: newUserClient type=%u rv=0x%x client=%p enabled=%u
user-client-meta=%p static-ref=0x…` 并返回 `kIOReturnUnsupported`；若以后原厂
family 被正确启动，日志会显示 user-client meta/static ref 是否就绪。
9 个 pure 槽被调用时打印一次
`kona legacy-display: abstract slot=N called` 并返回 0，所有 guard 都不 panic。

## 4. 期望日志

```
kona legacy-display: class name=IOMobileFramebuffer meta=0x… size=0x… super=IOService
kona legacy-display: class name=IOMobileFramebufferService meta=0x… size=0x… super=IOMobileFramebuffer
kona legacy-display: class name=IOMobileFramebufferLegacy meta=0x… size=0x1660 super=IOMobileFramebufferService
kona legacy-display: registered class=IOMobileFramebufferLegacy name=IOMobileFramebufferLegacy base=0x9c000000 1080x2376 stride=4320 depth=32
kona legacy-display: instance class=IOMobileFramebufferLegacy meta=0x… vptr=0x… super=IOMobileFramebufferService
kona legacy-display: classchain instance=0x… class=IOMobileFramebufferLegacy meta=0x… vptr=0x… path=…
kona legacy-display: classchain findable IOMobileFramebuffer=1(N) IOMobileFramebufferLegacy=1(M)
```

注意日志顺序：late_probe 在 bsd_autoconf 先注册，`class name=` 与
`classchain …` 在 `kona_display_probe()`（挂载后）打印。

## 5. 保留项

- slot 141 的 guard 日志、`unclassified slot=…`、彩条 fallback；
- ufs52j 的 `kona exc:`、ufs52i 的 `kona exit:`/clues、
  `kona job: display-related exec`；
- `kona-skip-ignition=1`、`offline-legacy-gop=1`、Data/carrier、
  trust cache 2820、`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`；
- 未刷机、未动持久 userdata。

## 6. 构建与四个 md5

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
  --kernel-arg legacy-userclient=1 --kernel-arg build-tag=ufs52m

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52m.img'
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52m.img`** | **`fde55359d3df7953b0ffec3dc8cf2ad8`** | `ddbed220eb0e2ac7b7d282093dfcdee8ab959fa7fd9146969729eae372ab8cd3` |
| `out-ufs52f/.../kernel/kernel.macho` | `c3058a88219fc00b9133441fbd9bce4e` | `12917c846ce25ecee75defaf9d0c06281b10498b7b3a6ac21b9c52d6f10856eb` |
| `out-ufs52f/.../payload/payload.img` | `40deb3ef6d81c61c95ec1bdd20dd9a63` | `b51197118e6620ce4ecd72ed6160de51e793f16e20aa9e7189c8515c6395aa3e` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。
archive `libNativeLegacyDisplay.late.a` sha256
`a596ae30d392ca11f306f34802fa968d7f61a72b17ca7c021b52ff25e754b878`。

静态核对：kernel/镜像里有 `IOMobileFramebuffer`、
`IOMobileFramebufferService`、`IOMobileFramebufferLegacy` 三套
vtable/gMetaClass（`__ZTV19IOMobileFramebuffer`、`__ZTV26IOMobileFramebufferService`、
`__ZTV25IOMobileFramebufferLegacy`），`_kona_legacy_abstract`，以及全部
`classchain`/`class name=`/`kona plane:`/`skipped` 日志串。

## 7. 限制与下一轮

- 不能加载原厂 IOMobileGraphicsFamily（重复类名 panic）；本镜像的两个加载点
  已关闭。若前端仍然找不到，下一步是补 user client/swap 契约，而不是再动类名。
- 若 `findable` 为 0，日志里的 gIOServicePlane dump 会直接指出实例在 registry
  中的实际 class/name，可据此判断是 attach/注册失败还是匹配状态问题。
- 占位类 `IOMobileFramebuffer`/`IOMobileFramebufferService` 只是类名链容器，
  没有任何显示语义；所有真实几何/属性在 Legacy 实例上。
- 未实机验证；无刷机、无 userdata 变更。

## 8. 改动文件

- `docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`（类名链实现）
- `docs/native-legacy-display-8796/OriginalLegacyFramebufferABI.h`（三类的头）
- `scripts/gen_full_header_8796.py`（生成器同步）
- `docs/native-legacy-display-8796/build-report.json`
- `patches/xnu/zzz-display-classchain.patch`（新；删 audit 的 family 加载 +
  更新 kona_display.c 注释）+ `patches/xnu/series`
- `docs/boot-ufs52m.md`
