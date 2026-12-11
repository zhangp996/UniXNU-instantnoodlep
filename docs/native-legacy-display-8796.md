# 8796 NativeLegacyDisplay：完整 338 槽 opaque 模型 + late archive + 启用构建

本轮完成：按官方 opaque 模型生成 **完整 338 槽**的 `NativeLegacyDisplay`
（168 个 IOService 继承槽 + 170 个新槽）、编译成
`libNativeLegacyDisplay.late.a`、接线到 `native_legacy_display_probe` /
`native_legacy_display_late_probe`，并启用 `XNU_NATIVE_LEGACY_DISPLAY=1` +
`offline-legacy-gop=1` 构建出 `boot-ufs52f.img`。未刷机、未动持久 userdata。

## 1. 完整 338 槽类（官方 opaque 模型）

`docs/native-legacy-display-8796/OriginalLegacyFramebufferABI.h`：

- `class NativeLegacyDisplay : public IOService`；
- `unsigned char originalPrivate[0x1660 - sizeof(IOService)]`（无其他数据成员，
  `sizeof(NativeLegacyDisplay)==0x1660`）；
- 0..167 槽：IOService 继承；头里声明我们要覆盖的 10 个基类虚函数
  （`free/init/setProperties/systemWillShutdown/probe/start/stop/getWorkLoop/
  newUserClient/setPowerState`）；
- 168..337 槽：**每槽一个** `virtual uintptr_t opaque<i>()`，实现体统一
  `return kona_legacy_guard(i);`；
- owned：`0,1,7,14,21,44,79,85,86,87,111,141,155`（基类 override 的槽位）+
  pure `[211,212,242,243,292,293,321,322,329]`（也实现为 guard，不抽象）；
- `static_assert(sizeof(NativeLegacyDisplay)==0x1660)`；
- `static_assert(338 == 168 + 170)`、pure 数量 9 的编译期检查。

**guard 行为**：`kona_legacy_guard(slot)` 用 338 位 bitset 只打印一次
`kona legacy-display: unclassified slot=<n> called`，返回 **0**（不 panic）。
未知签名下返回 0 对指针/void 安全；对 `IOReturn` 调用者可能被当作成功——这是
“绝不 panic”与“不盲用签名”之间的取舍，报告里明确记录。

## 2. late archive 与 build-report

在构建树 `tree/build/native-legacy-display/` 中：

- 用真实 XNU C++ 编译记录（`IOPlatformExpert.cpo.json`）编译
  `NativeLegacyDisplay.cpp` → `NativeLegacyDisplay.o`，`ar` 成
  `libNativeLegacyDisplay.late.a`（311,552 B）；
- `build-report.json`：
  `virtual_entries=338`、`owned_entries`=13+9 pure、
  `object_size=0x1660`、`vtable_header=[0,0]`、`archive_sha256` 等；
- `build-xnu` 的 `XNU_NATIVE_LEGACY_DISPLAY=1` 分支校验 archive/source 哈希后
  `-Wl,-force_load` 链接。

## 3. creator 接线

`offline-legacy-start.patch` 在 `IOKitBSDInit()` 之后调用
`native_legacy_display_late_probe()`；`IOUserClient` 侧还引用
`native_legacy_display_probe()`。我们在 archive 中同时导出：

- `native_legacy_display_probe()`
- `native_legacy_display_late_probe()`

两者都走 `kona_legacy_display_create()`：`new NativeLegacyDisplay` → `init` →
`start` → `registerService()`；失败只打印并保留彩条。`start` 读取
`PE_current_console` 的 GOP，设置 `IOFramebuffer/IOFBWidth/IOFBHeight/
IOFBRowBytes/IOFBSize`，并打印
`kona legacy-display: registered class=NativeLegacyDisplay name=… base/geom/stride`。

## 4. 构建与启用

- kernel：`XNU_NATIVE_LEGACY_DISPLAY=1`、`XNU_NATIVE_PAN=1`、
  `UNIXNU_DIAGNOSTIC_AMFI=1`、锁、`JOBS=6`、trust cache 2820；
- payload 参数含 `kona-skip-ignition=1`、`offline-legacy-gop=1`、
  `build-tag=ufs52f`；
- 链接结果：kernel 中有
  `_native_legacy_display_probe`、`_native_legacy_display_late_probe`、
  `_kona_legacy_guard`、`NativeLegacyDisplay` 类与
  `kona legacy-display: registered…` / `unclassified slot` 字符串；
- 彩条直写 fallback 保留。

四个 md5：

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52f.img`** | **`ac6577d53785b3e36e63ae36874f2463`** | `1747039fafa38b602ba80f50d6e8d5ce8a93e16ae887c81729b340d34cc1b323` |
| `out-ufs52f/.../kernel/kernel.macho` | `22f7de2279398d4248819ca2958c1aad` | `f442dc7d3d8b364a737300ceaa55807ea2d59a6d022c2bcdef5d4faa9be48aac` |
| `out-ufs52f/.../payload/payload.img` | `6e964630c74488785a99f6d424819a5f` | `b50ce0f5e6adda142b56c2cbb14b6d99855887e1b77174d7167c3ce6654e5b1c` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

## 5. 槽位状态

- **owned（有证据、实现）**：13 个基类 override 槽
  `0,1,7,14,21,44,79,85,86,87,111,141,155`；pure 槽
  `[211,212,242,243,292,293,321,322,329]` 作为 guard（不实现语义）。
- **guard（未确认、不实现但可安全返回）**：其余 168..337 共 170-9=161 个槽，
  统一打印一次并返回 0。
- **未实现/不声称**：`getAttribute/setAttribute/getPixelInformation/
  getDisplayDimensions/startHardware` 等（8796 无这些契约）；GPU/swap/CPU copy
  的帧呈现本轮**未实现**，provider 目前只做 registry 发布与几何属性设置。

## 6. 下一步（WindowServer/backboardd）

`WindowServer` 要真正拿到 provider，还需要：类/服务名匹配（当前是
`NativeLegacyDisplay`，不是 `IOMobileFramebuffer`）、原始 user client 的
`newUserClient` 语义（当前返回 `kIOReturnUnsupported`）、swap/surface 队列
与 vsync 通知。这些不在本轮；先看 `boot-ufs52f` 上
`kona legacy-display: registered …` 与 registry 是否出现
`NativeLegacyDisplay`，再决定是否接线原始 user client。

## 7. boot-ufs52g：`no 32-bit GOP scanout` 误判修正

ufs52f 的 `start failed` 与 depth 无关，误判条件是
`!PE_current_console(&video)`：`PE_current_console()` 成功时返回 0（它只是拷贝
`PE_state.video`），取反恒真，几何检查从未执行。ufs52g 让 provider 调用彩条路径
同一处导出的 `kona_display_read_geometry()`（读 `boot_args->Video`，base 用 `& ~1`
掩码、depth/rotate 掩码），并在判定前打印每个条件的实际值；注册日志增加
`depth=%u`。同时发现 late creator 未 attach，`registerService()` 会以
`not registry member at registerService()` 静默返回，故先
`attach(IOService::getPlatform())`（同 `NativeAdrenoPublish`）再 start/注册。
audit 探针新增 registry 命中节点的 `IOFramebuffer`、`IOFBWidth`、`IOFBHeight`、
`IOFBRowBytes`、`IOFBSize` 属性输出。详见 `docs/boot-ufs52g.md`。

## 8. boot-ufs52h：slot 141 原厂 newUserClient + 槽位调用证据

ufs52g 实机确认 provider 注册成功但 SpringBoard 仍崩（`Too many corpses`），本轮把
slot 141（5 参数 `newUserClient`）指向原厂实现 `0xfffffff004e44840`（由
`kOriginalVtable[141]` 运行时读取，记录地址兜底），以同一 `0x1660` 对象布局调用；
原厂路径会 alloc `IOMobileFramebufferUserClient` 并 attach/start 到本 provider。
所有未实现槽位在第一次被调用时打印
`unclassified slot=<n> callee=<lr> pid=<pid> comm=<proc>`（slot 号与原厂 vtable
一一对应），用于采集 SpringBoard/backboardd 的真实调用序列。安全默认是
`legacy-userclient=0`（仅守卫）；boot-ufs52h 的 payload 显式传
`legacy-userclient=1` 启用，若原厂路径崩溃，去掉该 payload 参数即可回退。
详见 `docs/boot-ufs52h.md`。
