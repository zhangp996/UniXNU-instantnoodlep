# 8796 legacy display ABI 运行时审计（boot-ufs52c）

本文记录在 `boot-ufs52b`（恢复用户态：ignition skip + Data/carrier/trust cache）
之上加的 **C++ IOKit 运行时 metaclass/vtable 探针**，以及把探针输出转成
`OriginalLegacyFramebufferABI.h`（8796）的脚本。**不刷机、不动 userdata。**

## 1. 为什么需要运行时探针

离线审计工具 `scripts/audit-mobile-graphics-legacy.py` 写死了 sheng/iOS-17 的
candidate（固定 vtable/构造地址与 `IOMobileGraphicsFamily` 文本哈希），而 8796
kernelcache 没有导出 `IOMobileFramebuffer*` 符号（`native_prelink.exports` 5781
个地址里 0 命中）。所以只能在内核运行时从 `OSMetaClass` 取真实数据：

- `OSMetaClass::getMetaClassWithName("IOMobileFramebufferLegacy")` / `"IOMobileFramebuffer"`
- `getClassSize()`（8796 的真实实例大小，替换 sheng 的 `0x18a0`）
- `getSuperClass()`/`getClassName()`（继承链）
- `meta->alloc()` 的实例 vptr（真实 vtable 地址）
- `___cxa_pure_virtual` 地址（纯虚槽判定）
- 每个 vtable 槽的地址与槽数

这就是 8796 的正式审计证据；**没有**实例化 iPadOS 17 ABI。

## 2. 探针实现

新增 `iokit/Kernel/KonaDisplayAudit.cpp`（C++，`IOLog` 输出），由
`osfmk/kern/kona_display.c` 在 SystemOS/Data 挂载、kprintf 打开之后调用
`kona_display_audit()`。输出格式：

```
kona audit: begin legacy display ABI probe (8796)
kona audit: class=IOMobileFramebufferLegacy meta=0x... size=0x... name=... super=0x... supername=...
kona audit: class=IOMobileFramebufferLegacy pure_virtual=0x...
kona audit: class=IOMobileFramebufferLegacy instance=0x... vptr=0x...
kona audit: class=IOMobileFramebufferLegacy slot[000]=0x...        # 或 ... pure
...
kona audit: class=IOMobileFramebufferLegacy slots=N pure=M
kona audit: class=IOMobileFramebuffer ...
kona audit: end
```

## 3. 抓取与生成 ABI 头

1. 刷 `boot-ufs52c.img`，用 USB CDC-ACM 抓串口日志（`QcomXnuUsbDebug`）：
   ```sh
   python3 -B drivers/QcomXnuUsbDebug/scripts/collect-xnu-usb.py \
     --serial QcomXnuUsbDebug --output /tmp/audit --wait 180 --seconds 0 --no-marker
   cp /tmp/audit/*.log /tmp/audit/audit.log
   ```
2. 在设备仓工作树运行解析器：
   ```sh
   python3 scripts/gen-legacy-abi.py /tmp/audit/audit.log
   ```
   产出：
   - `build/display-analysis/mobile-graphics-legacy-abi-8796.json`（meta/size/vptr/全部槽/pure 槽/槽数）
   - `build/native-legacy-display/OriginalLegacyFramebufferABI-8796.h`（draft：真实 class size、vtable、`kOriginalSlots[]`、`kAbstractSlots[]`；request 布局偏移标 TODO）
   - `build/native-legacy-display/original-bindings-8796.txt`（slot→address）

解析器自测（用合成日志，证明格式与产出）：

```
$ python3 scripts/gen-legacy-abi.py audit-sample.log
IOMobileFramebufferLegacy: meta=0xfffffff007a00000 size=0x18a0 vptr=0xfffffff007a01000 slots=358 pure=9 super=IOMobileFramebufferService
wrote build/display-analysis/mobile-graphics-legacy-abi-8796.json
wrote build/native-legacy-display/OriginalLegacyFramebufferABI-8796.h
wrote build/native-legacy-display/original-bindings-8796.txt
```

（上面的数字是合成样例，**不是** 8796 实测值；实测值由实机探针给出。）

## 4. 之后（审计通过才做）

1. 用实测 slot 表 + class size 生成最终 `OriginalLegacyFramebufferABI.h`，并
   用 `offline-legacy-validate=1` 对 request 布局（`kRequestRect*`/`kRequestSurfaces`
   等）做原始方法比对；
2. 按 sheng 配方做 IN2020 版 `build-gop-legacy-display.py`（用 8796 的
   vtable/meta/绑定，不再用 sheng 地址）；
3. `CONFIG_XNU_NATIVE_LEGACY_DISPLAY=y`，内核参数加
   `offline-legacy-gop=1 offline-legacy-phase=4 offline-legacy-validate=1` 等；
4. 只有 `NativeLegacyDisplay` 真正 publish `IOMobileFramebufferLegacy` 后，
   backboardd/WindowServer 才会拿到 provider。

## 5. 镜像与构建

`boot-ufs52c.img` = `ufs52b` 基线（main `dbfdd8b` 完整 series：ufs48 ignition、
ufs50 carrier、ufs51 Data、trust cache 2820）+ `zzz-display52.patch`
（`kona display:` 诊断 + 彩条）+ `zzz-display-audit.patch`（C++ 探针），构建参数同
ufs52b（锁、JOBS=6、`XNU_NATIVE_PAN=1`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`kona-skip-ignition=1`、`build-tag=ufs52c`）。

（ufs52b 已单独交付：image `88913b82…`、kernel `208a6859…`、payload
`dd5cbed…`、trustcache `03157339…`。）

### ufs52c 四个 md5

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52c.img`** | **`b314924bcb30d6ddbf37c57e9fba49bb`** | `1e70f7280b91d192af7b8437d3b966bbff5437831446454041389b7400fbd04c` |
| `out-ufs52c/.../kernel/kernel.macho` | `4293968ec8817d6143abe7fa56c3699a` | `bdba802ac07a8759da33d54808ee231933c6c6ed998a1e9d686aec1e7d230eae` |
| `out-ufs52c/.../payload/payload.img` | `f3b4597f7bd93543298aef8dd96ee888` | `50b3ce09cdbb03592195c45414015232828ff16634fa3322cb7a42c98663fd4c` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

payload `kernel_args` 含 `kona-skip-ignition=1`、`build-tag=ufs52c`；`_kona_display_audit`
与 `_kona_display_probe` 在 kernel.macho 中可见（`fffffff0079740b8` / `fffffff00727b404`）。

## 6. 改动文件

- `patches/xnu/zzz-display52.patch`（ufs52b：`kona display:` 探针 + 彩条）
- `patches/xnu/zzz-display-audit.patch`（本版：C++ vtable/metaclass 探针）
- `patches/xnu/series`（末尾两条）
- `scripts/gen-legacy-abi.py`（日志→ABI JSON/header）
- `iokit/Kernel/KonaDisplayAudit.cpp`、`iokit/conf/files`（探针源与构建项）
- `osfmk/kern/kona_display.c`（调用 `kona_display_audit()`）
- `docs/display-audit.md`、`docs/boot-ufs52c.json`

未动 UFS/dyld 逻辑文件、未刷机、未写 userdata 持久区。
