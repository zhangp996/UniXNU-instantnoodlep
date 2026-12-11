# boot-ufs52g：修正 NativeLegacyDisplay 的 `no 32-bit GOP scanout` 误判

本轮只改显示 provider 的判断与发布路径，彩条 fallback、payload 参数、trust cache
（2820 项）、AMFI/PAN 构建开关全部保持不变。未刷机，未动持久 userdata。

四个 md5 见第 5 节；镜像在 `/opt/in2020/boot/boot-ufs52g.img`。

## 1. 误判的字段 / 条件

ufs52f 上 provider 打印 `no 32-bit GOP scanout` 后 `start failed`，但同一内核的
彩条探针打印 `depth=32 base=0x9c000000 w=1080 h=2376 stride=4320 display=1`。
误判的不是 depth，而是 `NativeLegacyDisplay::start()` 的第一个条件：

```c
if (!PE_current_console(&video) || !video.v_baseAddr || !video.v_width ||
    !video.v_height || video.v_depth != 32) {
        IOLog("kona legacy-display: no 32-bit GOP scanout\n");
        return false;
}
```

`PE_current_console()` 的实现（`pexpert/arm/pe_init.c`）是：

```c
int
PE_current_console(PE_Video *info)
{
        *info = PE_state.video;
        return 0;                 /* 0 = success, 与 kIOReturnSuccess 同极性 */
}
```

它无条件拷贝 `PE_state.video` 并**成功返回 0**。因此 `!PE_current_console(&video)`
恒为真，`start()` 在检查任何几何字段之前就直接 `return false`——后面的
`v_baseAddr/v_width/v_height/v_depth` 条件实际上一次都没有执行。

实测字段本身是健康的：

- `PE_state.video.v_depth = boot_args->Video.v_depth & kBootVideoDepthMask = 32`
  （`pe_init.c` 里逐个字段解析，与彩条探针读法一致）；
- `v_width=1080`、`v_height=2376`、`v_rowBytes=4320`、`v_display=1`；
- `PE_state.video.v_baseAddr` 带 bit0 的“物理地址”标志（`0x9c000001`），彩条路径
  用 `& ~(uintptr_t)1` 还原成 `0x9c000000`；provider 之前直接打印未掩码值。

修好第一处后又发现被它掩盖的第二处：late creator 用 `new NativeLegacyDisplay`
直接 `start()`，服务没有 attach 到 IOServicePlane。`IOService::registerService()`
要求节点已经是 registry 成员，否则打印 `not registry member at registerService()`
并**直接返回，不发布任何节点**。所以只修 depth 判断会走到 `registerService()`
但仍然“注册成功”是假象：registry 里什么都不会出现，audit 也找不到该 provider。

## 2. 修正 diff

### 2.1 共享彩条路径的唯一取数逻辑

新增 `patches/xnu/zzz-display-geometry.patch`（追加在 `patches/xnu/series` 末尾），
把彩条探针里已经成功的取数逻辑抽成一个导出函数，provider 直接调用它，不再另写
一套字段/掩码/判断：

```c
/* osfmk/kern/kona_display.c */
int
kona_display_read_geometry(uintptr_t *base, unsigned *width, unsigned *height,
    unsigned *stride, unsigned *depth, unsigned *rotate, unsigned *display)
{
        boot_args *args = (boot_args *)PE_state.bootArgs;
        uintptr_t pa = 0;
        unsigned w = 0, h = 0, s = 0, d = 0, r = 0, disp = 0;

        if (args) {
                pa   = (uintptr_t)args->Video.v_baseAddr & ~(uintptr_t)1;
                w    = (unsigned)args->Video.v_width;
                h    = (unsigned)args->Video.v_height;
                s    = (unsigned)args->Video.v_rowBytes;
                d    = (unsigned)(args->Video.v_depth & kBootVideoDepthMask);
                r    = (unsigned)((args->Video.v_depth >> kBootVideoDepthRotateShift) &
                    kBootVideoDepthMask);
                disp = (unsigned)args->Video.v_display;
        }
        ...
        return pa && w && h && s && d == 32 && !r &&
            w <= 16384 && h <= 16384 && s >= w * 4;
}
```

`kona_display_probe()` 改为调用同一函数（输出字符串、彩条绘制、backlight 行
全部保持原样）；provider 通过 `extern "C"` 调用它。这样彩条和 provider 对
base/width/height/stride/depth/rotate/display 的读法**物理上只有一处**。

### 2.2 provider 判断与注册

`docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`：

```diff
     if (provider && !IOService::start(provider)) {
         return false;
     }
-    if (!PE_current_console(&video) || !video.v_baseAddr || !video.v_width ||
-        !video.v_height || video.v_depth != 32) {
-        IOLog("kona legacy-display: no 32-bit GOP scanout\n");
+    /* PE_current_console() copies PE_state.video and returns 0 on success; the
+     * copy is kept for the parsed v_offset/v_length evidence only, never as the
+     * success test. */
+    console_ret = PE_current_console(&video);
+    usable = kona_display_read_geometry(&base, &width, &height, &stride,
+        &depth, &rotate, &display);
+    /* Print every precondition's actual value before deciding. */
+    IOLog("kona legacy-display: geometry console_ret=%d base=0x%lx width=%u height=%u stride=%u depth=%u rotate=%u display=%u offset=%lu length=%lu\n", ...);
+    IOLog("kona legacy-display: condition base!=0=%d w!=0=%d h!=0=%d stride!=0=%d depth==32=%d rotate==0=%d stride>=w*4=%d display!=0=%d\n", ...);
+    if (!usable) {
+        IOLog("kona legacy-display: no 32-bit GOP scanout (base=0x%lx %ux%u stride=%u depth=%u rotate=%u display=%u)\n", ...);
         return false;
     }
     ...
     registerService();
-    IOLog("kona legacy-display: registered class=NativeLegacyDisplay name=%s base=0x%lx %lux%lu stride=%lu\n", ...);
+    IOLog("kona legacy-display: registered class=NativeLegacyDisplay name=%s base=0x%lx %ux%u stride=%u depth=%u\n",
+        getName() ? getName() : "?", (unsigned long)base, width, height,
+        stride, depth);
     return true;
```

creator 补 attach（与 `NativeAdrenoPublish.cpp` 里 late service 的做法一致），
并补齐内核引用的 `native_legacy_display_probe` 符号：

```diff
+    gKonaLegacyDisplay->setName("NativeLegacyDisplay");
+    if (!gKonaLegacyDisplay->attach(IOService::getPlatform())) {
+        IOLog("kona legacy-display: attach to platform failed\n");
+        gKonaLegacyDisplay->release();
+        gKonaLegacyDisplay = nullptr;
+        return;
+    }
     if (!gKonaLegacyDisplay->start(nullptr)) {
         IOLog("kona legacy-display: start failed (color-bar fallback)\n");
     }
```

### 2.3 audit 打印 registry 属性

`zzz-display-geometry.patch` 同时扩展 `iokit/Kernel/KonaDisplayAudit.cpp`：
registry walk 命中 display/framebuffer 类时，除 `class=`/`name=` 外再打印
`IOFramebuffer / IOFBWidth / IOFBHeight / IOFBRowBytes / IOFBSize`
（OSNumber 值，缺失打印 `<missing>`）。

### 2.4 archive 构建脚本

新增 `scripts/build-native-legacy-display-8796.py`：复用
`iokit/DEVELOPMENT/IOPlatformExpert.cpo.json` 的真实编译参数编译
`build/native-legacy-display/NativeLegacyDisplay.cpp`，用 cctools 的 Darwin `ar`
打包（GNU ar 生成的 archive 会被 ld64 忽略：`ignoring file ... built for iOS-arm64`），
并按 source/object/archive sha256 重写 `build-report.json`，供 `build-xnu` 校验后
`-Wl,-force_load`。

## 3. 修正后的期望输出（代码级）

同一硬件、同一 payload 下，`NativeLegacyDisplay` 的 start 现在会先打印：

```
kona legacy-display: geometry console_ret=0 base=0x9c000000 width=1080 height=2376 stride=4320 depth=32 rotate=0 display=1 offset=0 length=0
kona legacy-display: condition base!=0=1 w!=0=1 h!=0=1 stride!=0=1 depth==32=1 rotate==0=1 stride>=w*4=1 display!=0=1
```

然后注册并打印要求的行：

```
kona legacy-display: registered class=NativeLegacyDisplay name=NativeLegacyDisplay base=0x9c000000 1080x2376 stride=4320 depth=32
```

`start failed (color-bar fallback)` 不再出现；彩条仍然由 `kona_display_probe()`
在同一张 0x9c000000 扫描区上绘制（fallback 保留）。彩条探针原有的
`kona display: provider publish=no (refusing the iPadOS 17 ABI without the 8796
audit)` 一行保持原样：它说的是**原始 IOMobileFramebufferLegacy / iPadOS 17 ABI**
仍未实例化，不指 `NativeLegacyDisplay`——后者本轮已经注册。

## 4. registry 输出（audit 探针，期望）

`kona_display_probe()` 末尾仍调用 `kona_display_audit()`。provider 在
`bsd_autoconf → IOKitBSDInit()` 之后即注册，audit 在 `load_init_program()`
挂载完成后运行，因此 IOServicePlane 里应能看到：

```
kona audit: begin legacy display ABI probe (8796)
kona audit: start com.apple.iokit.IOMobileGraphicsFamily -> 0x0 loaded=...
kona audit: registry class=NativeLegacyDisplay name=NativeLegacyDisplay
kona audit: registry   IOFramebuffer=1
kona audit: registry   IOFBWidth=1080
kona audit: registry   IOFBHeight=2376
kona audit: registry   IOFBRowBytes=4320
kona audit: registry   IOFBSize=10264320
kona audit: registry display/framebuffer matches=N
kona audit: end
```

（属性顺序按 walk 顺序；`matches` 计数包含原有 IOMobile* class 条目。）

静态核对已确认这些字符串和新符号都进了 kernel 与 boot image：
`_kona_display_read_geometry`、`_native_legacy_display_probe`、
`_native_legacy_display_late_probe`、`registered ... depth=%u`、
`geometry console_ret=`、`kona audit: registry   %s=` 均在
`mach.development.bcm2837.unstripped` 与 `boot-ufs52g.img` 里。
**未实机验证**（本轮明确不刷机），`hardware_tested=false`。

## 5. 构建与四个 md5

构建命令（锁、`JOBS=6`、`XNU_NATIVE_PAN=1`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_LEGACY_DISPLAY=1`、trust cache 2820 不变）：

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
  --kernel-arg build-tag=ufs52g

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52g.img'
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52g.img`** | **`5d064f04e9dc6381994b29a142296ca7`** | `7e53ed278d0dd6bc16928ef25cb8c5d11561603487b0c87341727d696aa4f98e` |
| `out-ufs52f/.../kernel/kernel.macho` | `53b9bdd4d093e7bb0ab85d33a3854df4` | `01aadfb0292a05488b5ac21dfd57ceae4bc19f86c8debba6eeb7be5bf93c2ac3` |
| `out-ufs52f/.../payload/payload.img` | `31479363185c2781b93048609068763b` | `6b5f65d6e21c4167e49ac7b35ee672a05a1272cc822caf4f80919f1f06a60373` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；`payload` 128 MiB；Data seed 复用原有
`EBCC2299-B76F-4E2A-ADE4-0A4D30D5180F`，userdata 未改。

## 6. 本轮改动文件

- `patches/xnu/zzz-display-geometry.patch`（新增）+ `patches/xnu/series`
- `docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`
- `docs/native-legacy-display-8796/build-report.json`
- `scripts/build-native-legacy-display-8796.py`（新增）

未做：刷机、实机日志采集、userdata 变更、8796 原始 user client/swap 语义。
下一步实机看第 3、4 节的日志，再决定 WindowServer/provider 客户端接线。
