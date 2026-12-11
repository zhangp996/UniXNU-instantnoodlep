# boot-ufs52x：先加载 AppleMobileDispH10P，再注册 AppleARMIODevice disp0

ufs52w 属性类型修对（`IOName=disp0,t8015` 等真实字符串），但 AppleCLCD 仍
`instances=0`。本轮按“personality 已就绪后再注册 provider”的顺序重做，并逐层
打印子服务、两个 plane 的属性、以及 ADT 是否已有 disp0 节点。未刷机。

## 1. 顺序调换

`native_legacy_display_probe()`：

1. **先** `OSKext::loadKextWithIdentifier("com.apple.driver.AppleMobileDispH10P", …, start=true)`，
   打印 `rc/loaded` 与当时的 `AppleCLCD instances`；
2. **再** `OSMetaClass::allocClassWithName("AppleARMIODevice")` 创建 disp0：
   `IOName="disp0,t8015"`、`compatible="disp0,t8015"`、`name="disp0"`、
   `backlight-control=true`（布尔）、`IOClass=AppleARMIODevice`，
   `attach(IOService::getPlatform())` → `registerService()`；
3. 注册后 3 次 `gKonaDisp0->startMatching()` + `IOSleep(200)`，每次打印
   `AppleCLCD meta/size/instances`；
4. 打印 `IOMobileFramebufferLegacy`/`IOMobileFramebuffer` 实例与
   `copyMatchingService("AppleCLCD")` 命中项；
5. **逐层打印 disp0 的子服务**（IOService plane `getChildIterator`）：
   `kona disp0: child[n] class=… name=… path=…` 与 `children total=N`，
   用于确认 AppleCLCD 是否作为 disp0 的子节点出现；
6. 分别打印 disp0 在 **IOService plane** 与 **IODeviceTree plane** 的属性集合：
   `kona disp0: prop[svc|dt] <key> = <value>`，确认 IOName 在设备树平面可见；
7. `IORegistryEntry::fromPath("/disp0", gIODTPlane)` 检查 ADT 里是否已有
   `disp0` 节点：`kona disp0: ADT /disp0 present …` 或 `ADT /disp0 absent`。
   （`gIODTPlane` 在导出头里没有声明，provider 里显式
   `extern const IORegistryPlane * gIODTPlane;`，内核符号解析。）

## 2. 预期日志

```
kona disp0: loading com.apple.driver.AppleMobileDispH10P (before disp0)
kona disp0: AppleMobileDispH10P rc=0x0 loaded=1
kona disp0: class AppleCLCD meta=0x… size=0x1ed8 instances=0
kona disp0: published name=disp0 compatible=disp0,t8015 class=AppleARMIODevice path=IOService:/ArmDTPlatform/disp0
kona disp0: class AppleCLCD meta=… instances=0|1   (3 次重试)
kona disp0: matching AppleCLCD instance=… path=…  (若成功)
kona disp0: child[0] class=AppleCLCD name=… path=…
kona disp0: children total=N
kona disp0: prop[svc] IOName = disp0,t8015
kona disp0: prop[dt] IOName = …（设备树平面）
kona disp0: ADT /disp0 absent|present …
```

- 目标 `AppleCLCD instances>=1`；若成功，`child[*]` 应出现 AppleCLCD（或其
  子服务），其 start 失败日志会指出缺哪个 DPU/DSI/backlight 寄存器。
- 若仍 0：看 `children total=0`、`prop[dt]` 与 `ADT /disp0 absent`。若 ADT 里
  没有 disp0，说明 `IONameMatch` 需要的是**设备树节点名**，下一轮改为在 ADT
  （device tree）里生成 `disp0` 节点（或给 `AppleARMIODevice` 设置设备树
  平面的 IOName/path），而不是仅在 IOService plane 挂运行时 nub。

## 3. 构建与四个 md5

参数与 ufs52w 相同（`offline-mobile-graphics-load=1 offline-legacy-register=1
offline-legacy-gop=1 legacy-userclient=1 kona-skip-ignition=1
build-tag=ufs52x`），prelink roots 仍含 AppleMobileDispH10P。

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52x.img`** | **`e6ac8896fdc934cafece951b23c14687`** | `920ad9ff86e25af3970bd66678caa5e568aca8d3202138a18456932742022892` |
| `out-ufs52f/.../kernel/kernel.macho` | `bb631dd52d64b6d51ad821788e6746b2` | `397c24f1989a16e60ec1d6318c31796dccac00124588e3aa4795919741045d48` |
| `out-ufs52f/.../payload/payload.img` | `1689c2c5b1de68e428f69bcb43bb3720` | `d32cbfba5908939032abe863a9c324c7b0afa8153d12228fcf96669ee5b0ee6a` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。
archive sha256 `e21ae49238fc5171d66606375503ef8342a969c17507ec3e48b5946273a6fe1e`。

## 4. 改动文件

- `docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`（load-first、
  children/双 plane 属性、ADT disp0 检查、gIODTPlane extern）
- `docs/native-legacy-display-8796/build-report.json`
- `docs/boot-ufs52x.md`
