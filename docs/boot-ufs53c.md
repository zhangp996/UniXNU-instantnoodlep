# boot-ufs53c：补上原厂 `init`（IOCommandGate）后再走 start

按 ufs53b 离线分析结论实现：生成 header 把槽 21 绑到
`IOMobileFramebufferLegacy::init(OSDictionary *)`（原厂 `0xfffffff004e42404`），
probe 打出 `this+0x13b0` 的 IOCommandGate 创建前/后值，然后继续原厂 start。
未刷机。

## 1. 改动

1. `scripts/build-gop-legacy-display.py` `generate_header()` 在
   `IOMobileFramebufferLegacy` 的 `public:` 增加：

   ```cpp
   // original init creates the IOCommandGate at +0x13b0
   virtual bool init(OSDictionary *properties = nullptr) override;
   ```

2. `write_bindings()` 允许槽 0..167 里的原厂 override 绑定，但只接受
   这一条 `init`（其余 <168 槽仍必须是 IOService 符号），避免误绑。
3. `scripts/LegacyDisplayProbe.cpp` `kona_create_instance()` 增加：

   ```
   commandGate-before-init=%p
   init=%d commandGate-after-init=%p
   ```

   直接读 `*(void **)((char *)display + 0x13b0)`（8796 原厂 init 唯一写点
   `0x4e424f0 str x0,[x8,#0x13b0]` 的字段）。
4. start 失败策略不变：不 register/release/stop/terminate，实例与 disp0 泄漏换命；
   guard 仍打印 + thread_terminate。
5. payload 参数不变（`kona-legacy-start=1`、官方 `offline-legacy-*` 全套、
   ignition/Data/carrier/2820 trust cache/诊断 AMFI/PAN）。

## 2. 构建产物验证

对 ufs53c 实际 archive 的 `NativeLegacyDisplay.late.o` 解析
`__ZTV19NativeLegacyDisplay`：

```
slot21 -> __ZN25IOMobileFramebufferLegacy4initEP12OSDictionary
Legacy imports = 158
init import = ['__ZN25IOMobileFramebufferLegacy4initEP12OSDictionary']
```

`bound_original_methods = 158`，绑定目标是候选槽 21 的地址
`0xfffffff004e42404`。最终 kernel 里含
`commandGate-before-init=` / `commandGate-after-init=` 字符串。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、
`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs53c.img`** | **`12f8722dc208ba548fafc451d10cf59e`** | `bda44b2def6ae6a735c569ff5e56b64f317db40a20cab49e9a6849ed9a1d1526` | 139,321,344 |
| `out-ufs52y/…/kernel/kernel.macho` | `85c5c99a923dc7cd0c55fada56200c01` | `4a37c64436dc2f5220a89fbe13502578cc8611f90603fae94c61f44f3726efc9` | 56,176,640 |
| `out-ufs52y/…/payload/payload.img` | `7d0d7f885834e8b94a505efa93e666a9` | `1945310395304f89d2d8218507a769a986df5253b4de58a1c41b489a2208f7fc` | 134,217,728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67,704 |

显示 archive sha256：
`f29c1456e3c47db40042c39621ea4b3c2c23ad33f748ca2769e9f1090551680e`；
probe 源 sha256：`c5d1ac15…`；payload 内 kernel sha256：`803415c4…`。

## 4. 上机期望日志

```
kona legacy-display: instance=0x…
kona legacy-display: instance class=NativeLegacyDisplay size=0x1660
kona legacy-display: commandGate-before-init=0x0
kona legacy-display: init=1 commandGate-after-init=0x…（非空）
kona legacy-display: kona-legacy-start=1 (present=1)
kona legacy-display: AppleARMIODevice meta=…
kona legacy-display: disp0 published class=AppleARMIODevice name=disp0 path=IOService:/ArmDTPlatform/disp0
kona legacy-display: provider=0x… class=AppleARMIODevice
kona legacy-display: attach(disp0)=1
virtual bool IOMobileFramebufferLegacy::start(IOService *)
IOMFB: driver commit:
… 原厂 start 的下一条 IOLog …
kona legacy-display: start(original path, disp0)=0|1
kona legacy-display: isMainDisplay=0|1
kona legacy-display: start failed; instance and disp0 retained …   （start=0 时）
```

判断点：

- `commandGate-before-init=0x0`、`commandGate-after-init=0x…` 证明原厂
  init 真正执行；
- 若 start 不再在 `+0xc7c`（`this+0x13b0`）崩溃，而是停在
  `IOCoreSurfaceRoot`/`light-em-up`/DART/DPU 等下一步，就按该 IOLog
  决定补 DT 还是走 offline 路径；
- start=0 时不 register/release/terminate，仍不 panic。

## 5. `light-em-up` / `IOCoreSurfaceRoot` / `use-legacy-DART` / `iommu-parent` 是否需要显式传

按 ufs53c 内核里原厂 start 的实际调用点（不是猜）分类：

| 名字 | 用法（地址级证据） | 结论 |
| --- | --- | --- |
| `light-em-up` | 在 `0xfffffff004e42d98` 取字符串，`sub x1,x29,#0x3c`、`mov w2,#4`、`bl 0x4e2d61c`（4 字节 boot arg 解析 helper；init 解析 `iomfb_enable_edr_scaling` 也用同一 helper） | **boot arg**，可选；不传则走默认 |
| `IOCoreSurfaceRoot` | `0xfffffff004e42e44` 取字符串后 `bl 0x4e5d130` → 绑定表 `0x601eb08` = `IOService::nameMatching`，再 `bl 0x4e5d148` → `0x601eb18` = `IOService::waitForService` | **service 名**，不是命令行参数；官方 dby-w09 记录明确“IOCoreSurfaceRoot has to be published for the display stack to complete” |
| `use-legacy-DART` | `0xfffffff004e431f4` 把字符串作为 x1，对 `provider`（start 的 x1，存在 `[x29-0x28]`，即 disp0）调用 vtable `+0x118`（槽 35 = `IORegistryEntry::getProperty(char const *)`） | **disp0 的 DT/属性名**，不是 boot arg |
| `iommu-parent` | 同上，`0xfffffff004e4321c` 对 provider 调槽 35 `getProperty`；随后 `bl 0x4e5d0dc` → `IOMapper::copyMapperForDevice` | **disp0 的 DT/属性名**，不是 boot arg |

官方文档核对：

- `unixnu.com` 的显示/启动参数文档没有把这四个列成 board 参数（本树
  UniXNU docs 只出现 `IOCoreSurfaceRoot` 的服务要求，见
  `docs/devices/dby-w09.md:423`）；
- 参考设备 `UniXNU-sheng/board.toml` 的 `kernel_args` 里没有
  `light-em-up`/`IOCoreSurfaceRoot`/`use-legacy-DART`/`iommu-parent`；
- 因此本轮**不显式传**任何一项，保持官方默认。若上机后 start 的 IOLog
  明确需要它们：
  - `light-em-up` 才考虑作为 boot arg（官方未给取值，不能猜，需先看默认
    路径的日志）；
  - `use-legacy-DART`/`iommu-parent` 应作为 disp0 节点属性（DT），
    而不是命令行；
  - `IOCoreSurfaceRoot` 只能靠 IOSurface/IOGPU 栈发布该服务（官方记录说
    可以无 GPU 硬件完成），不是参数。

## 6. 改动文件

- `scripts/build-gop-legacy-display.py`：header 增加槽 21 `init` override；
  binder 允许并只允许该 <168 槽绑定
- `scripts/LegacyDisplayProbe.cpp`：`commandGate-before-init` /
  `commandGate-after-init` 打印
- `docs/boot-ufs53c/`：header、original-bindings.S、build-report.json
- `docs/boot-ufs53c.md`、`docs/boot-ufs53c.json`
- payload：`build-tag=ufs53c`，其余参数不变
