# boot-ufs52h：slot 141 指向原厂 newUserClient + 槽位调用证据采集

ufs52g（md5 `5d064f04`）实机确认 provider 已注册、audit 能看到 registry 条目，但
SpringBoard 仍崩溃（`Too many corpses`），说明只有 registry 条目不够。本轮把 slot
141 指向原厂实现，并让每个未实现槽位在**第一次**被调用时打印
`unclassified slot=<n> callee=<lr> pid=<pid> comm=<proc>`，用于采集 SpringBoard /
backboardd 实际调用的槽位序列；不实现任何未确认的槽位，不刷机。

## 1. 本轮改动

### 1.1 slot 141 指向原厂实现（受 boot 参数控制）

`NativeLegacyDisplay::newUserClient()`（slot 141）不再直接返回
`kIOReturnUnsupported`，而是：

1. 从 prelinked 原厂 vtable 读 slot 141：
   `((uintptr_t *)kOriginalVtable)[141]`，要求落在 kernel text 范围
   `[0xfffffff000000000, 0xfffffff008000000)`，否则用 ABI 审计记录的地址
   `0xfffffff004e44840` 兜底；两者都无效则返回 unsupported。
2. 以 5 参数签名
   `IOReturn (*)(IOService *self, task_t, void *, UInt32, IOUserClient **)`
   调用原厂实现，`this` 就是我们的 `NativeLegacyDisplay` 实例（对象布局同为
   `0x1660`）。
3. 调用前后打印：进程/类型/handler、原厂地址、`IOMobileFramebufferUserClient`
   metaclass 是否存在及 size、原厂 user client 静态类指针
   `[0xfffffff00601f000+0xdc8]` 的值、`IOUserClientClass` 属性、返回码，
   成功时打印创建出的 class/object/vptr。

安全开关：**代码默认 `legacy-userclient=0`（保持守卫）**；
`boot-ufs52h` 的 payload 显式加 `--kernel-arg legacy-userclient=1` 才启用原厂路径。
若实机在 `newUserClient` 内崩溃，下一次重新打包 payload 时去掉该参数即可回到
守卫实现（无需改代码/archive）。

原厂函数会无判空地解引用静态类对象；因此调用前先检查
`IOMobileFramebufferUserClient` metaclass 是否存在、静态类指针是否落在
`0xfffffff0...` 内核对象范围。缺失时**拒绝调用**并打印
`meta missing (IOMobileGraphicsFamily not started); refusing original call`，
避免空指针 panic——这也是“类/属性缺失”的显式证据。

### 1.2 guard 打印调用者

header 的 170 个 opaque 槽统一改为
`kona_legacy_guard(<slot>, (uintptr_t)__builtin_return_address(0))`，
guard 只在每个槽第一次被调用时打印：

```
kona legacy-display: unclassified slot=211 callee=0xfffffff0xxxxxxxx pid=109 comm=SpringBoard
```

`callee` 是调用该虚函数的返回地址（在 prelinked kext / 用户 client 代码里），
`pid/comm` 用来确认调用者是不是 SpringBoard。槽位号与**原厂 vtable 槽位一一对应**
（见 2.1），因此日志里的 `slot=N` 就是下一轮要实现的原始槽位号。

## 2. 静态验证（构建产物）

### 2.1 vtable 布局与原厂逐槽对齐

- 我们内核的 `vtable for IOService` = `0xfffffff0071c08a8`，168 个方法槽；
  slot 140 = `IOService::newUserClient(task*, void*, UInt32, OSDictionary*,
  IOUserClient**)`，slot 141 = `IOService::newUserClient(task*, void*, UInt32,
  IOUserClient**)`（即 6 参数版在 140，5 参数版在 141）。
- prelinked 原厂 `IOMobileFramebufferLegacy` vtable =`0xfffffff006023260`，
  与 IOService vtable **只有 13 个槽不同**：
  `[0,1,7,14,21,44,79,85,86,87,111,141,155]`（与 ABI 证据表完全一致）。
  slot 141 = `0xfffffff004e44840`，即原厂 5 参数 `newUserClient`。
- `NativeLegacyDisplay` 的 vtable 前缀来自同一份 IOService 布局，自有的
  168..337 槽按索引一一对应 opaque guard。因此原厂 user client 通过 vtable
  调用 provider 时，落在哪个槽就能以原槽号记录。
- 构建产物核对：`NativeLegacyDisplay` vtable = `0xfffffff00720aad8`，
  slot 140 = `IOService::newUserClient(6 参)`（`IOServiceOpen` 入口，会转调
  slot 141）、slot 141 = 本类 `newUserClient`（`0xfffffff0079ce12c`）、
  slot 86 = 本类 `start`、slot 168/211/337 = opaque guard。

### 2.2 原厂 slot 141 的实际调用链（反汇编核对）

`0xfffffff004e44840`（`NativeLegacyDisplay` 的 slot 141 直接调用它）：

```
*handler = 0                                   // 先清零
name = this->vtable[61](0)                     // IORegistryEntry::getName(0)
IOLog("%s: newUserClient(%d)", name, type)     // 原厂日志（会以 NativeLegacyDisplay 前缀出现）
meta = *(uintptr_t *)(0xfffffff00601fdc8)      // IOMobileFramebufferUserClient 类对象
obj  = meta->vtable[0x68]()                    // OSMetaClass::alloc()（slot 13，纯虚，kext 覆盖）
if (!obj) return 0xe00002c9;                   // kIOReturnUnsupported
if (!obj->vtable[0x5d0](task, type, 0)) goto fail;   // 0x5d0/8 = 186：user client 新增的第一槽
if (!obj->vtable[0x360](this))           goto fail;   // 0x360/8 = 108：IOService::attach(provider)
if (!obj->vtable[0x2b0](this)) { obj->vtable[0x368](this); goto fail; } // 0x2b0/8=86 start，0x368/8=109 detach
*handler = obj; return 0;
fail: obj->vtable[0x28](obj); return 0xe00002c9;      // 0x28/8 = 5：release()
```

所以本轮失败时会打印 `original returned 0xe00002c9 client=0x0`，表示
class alloc / 0x5d0 初始化 / attach / start 其中一步拒绝了；日志里同时有
metaclass 是否存在、static class ref、`IOUserClientClass` 属性，用于定位是
“类缺失”还是“属性缺失”。

### 2.3 已确认字符串与符号

最终 kernel / boot image 内已确认包含：

```
kona legacy-display: newUserClient enter task=%p type=%u handler=%p pid=%d comm=%s original=0x%lx recorded=0x%lx enabled=%u
kona legacy-display: newUserClient user-client-class meta=%p size=0x%x name=%s
kona legacy-display: newUserClient static-class-ref=0x%lx IOUserClientClass=%s
kona legacy-display: newUserClient created class=%s object=%p vptr=0x%lx
kona legacy-display: newUserClient original returned 0x%x client=%p (0xe00002c9 = ...)
kona legacy-display: newUserClient disabled (legacy-userclient=0)
kona legacy-display: newUserClient IOMobileFramebufferUserClient meta missing (IOMobileGraphicsFamily not started); refusing original call
kona legacy-display: newUserClient static class ref=0x%lx not a kernel object; refusing original call
kona legacy-display: unclassified slot=%u callee=0x%lx pid=%d comm=%s
kona legacy-display: setProperties(%p) type=%s
kona legacy-display: setPowerState(%lu, %p)
kona legacy-display: stop(provider=%p)
```

## 3. 实机期望日志（本轮要采集的证据）

### 3.1 成功打开（理想）

```
kona legacy-display: newUserClient enter task=0x... type=0 handler=0x... pid=109 comm=SpringBoard original=0xfffffff004e44840 recorded=0xfffffff004e44840 enabled=1
NativeLegacyDisplay: newUserClient(0)
kona legacy-display: newUserClient user-client-class meta=0x... size=0x... name=IOMobileFramebufferUserClient
kona legacy-display: newUserClient static-class-ref=0xfffffff006c6ffb0 IOUserClientClass=none
kona legacy-display: newUserClient created class=IOMobileFramebufferUserClient object=0x... vptr=0x...
kona legacy-display: unclassified slot=<n> callee=0x... pid=... comm=...
...
```

### 3.2 打开失败（本轮失败也要有归因）

```
kona legacy-display: newUserClient original returned 0xe00002c9 client=0x0 (0xe00002c9 = class alloc/initWithTask/attach/start refused)
```

### 3.3 证据表（从日志填）

| slot | 首次 callee | pid/comm | 触发时机/接口 | 下一轮实现 |
| --- | --- | --- | --- | --- |
|  |  |  |  |  |
|  |  |  |  |  |

注意：guard 按第 3 条要求**每个槽只打印一次**，因此表里记录的是每个槽的首次
调用顺序与调用者；重复调用次数/顺序不在本轮范围内。若某个槽由 provider 自己
（如彩条/注册路径）先调用，也会记录对应 pid/comm，可与 SpringBoard 区分。

## 4. 回退

- `legacy-userclient=0`（代码默认）→ slot 141 立即返回
  `kIOReturnUnsupported`，行为等同 ufs52g（registry + 彩条 fallback 不变）。
- 本轮镜像的 payload 带 `legacy-userclient=1`。若实机在
  `newUserClient`（含原厂 alloc/attach/start）内部 panic，下一次只需重建 payload
  并去掉这个 `--kernel-arg legacy-userclient=1`，即可回到守卫实现；archive/kernel
  源码不用改。
- 彩条 fallback 完全保留（`kona_display_probe()` 未动）。

## 5. 构建与四个 md5

构建走锁 + `JOBS=6`，其余开关不变（`XNU_NATIVE_PAN=1`、
`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_LEGACY_DISPLAY=1`、trust cache 2820）：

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
  --kernel-arg legacy-userclient=1 --kernel-arg build-tag=ufs52h

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52h.img'
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52h.img`** | **`aafd19e1851610adffaf458dd31e408f`** | `52ec22fbea3959a38df10427b3a03d5688f96aa7f919b5fcf84584c8d94c422e` |
| `out-ufs52f/.../kernel/kernel.macho` | `ff846e4c798ee8c49b60e8b942ebd8d1` | `0af05aff120030583f123261b675d0b80d10db60c1cbe4404326f55d97e36653` |
| `out-ufs52f/.../payload/payload.img` | `7fe615f56a4fc6ce7358762c782d4227` | `0742914c1040d04b77c41c81efb7ce8d567de42c49594b11b69a8d98b950cb50` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。

archive：`libNativeLegacyDisplay.late.a` sha256
`8e66a88aad1cea21800423ac608a0aa44f7c184c9da16e63f47eec934918d899`
（`build-report.json` 记录 source/object/archive 三个哈希，`build-xnu` 链接前校验）。

## 6. 改动文件

- `docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`
  （slot 141 原厂转发、boot 参数开关、guard callee/pid/comm、生命周期日志）
- `docs/native-legacy-display-8796/OriginalLegacyFramebufferABI.h`
  （guard 双参数 + `__builtin_return_address(0)`）
- `scripts/gen_full_header_8796.py`（同步生成器）
- `docs/native-legacy-display-8796/build-report.json`

未做：未刷机、未动 userdata、未实现任何未确认槽位、未改 swap/present 路径。
下一轮按本轮实机日志的 slot 表实现**被真实调用**的最小 IOSurface/swap 契约。
