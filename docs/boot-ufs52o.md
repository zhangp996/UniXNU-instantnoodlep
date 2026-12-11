# boot-ufs52o：最小 IOMobileFramebuffer user client（记录 backboardd 的 selector）

ufs52n 符号化确认 SpringBoard 崩在
`-[FBSDisplayMonitor _initWithBookendObserver:transformer:]+0x488`（断言“没有主显示器”），
且实机日志显示 backboardd 已经 exec、却拿到
`newUserClient type=0 rv=0xe00002c7 client=0 user-client-meta=0`：因为没加载
Apple kext，`IOMobileFramebufferUserClient` 不存在，我们只能拒绝。本轮实现一个
**我们自己的最小 user client**，让 open 成功并记录 backboardd 实际调用的
selector 序列。未刷机。

## 1. 实现（provider archive）

`docs/native-legacy-display-8796/NativeLegacyDisplay.cpp` 新增：

```cpp
class KonaFramebufferUserClient : public IOUserClient {
	OSDeclareDefaultStructors(KonaFramebufferUserClient)
public:
	IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args,
	    IOExternalMethodDispatch *dispatch, OSObject *target, void *reference) override;
	IOReturn clientClose(void) override;
	IOReturn clientDied(void) override;
	bool terminate(IOOptionBits options) override;
	void free(void) override;
};
```

### 1.1 newUserClient

`IOMobileFramebufferLegacy::newUserClient()`（不再返回 unsupported）：

- `type != 0`：打印 `kona fbclient: reject type=…`，返回
  `kIOReturnUnsupported`；
- `type == 0`：`new KonaFramebufferUserClient` → `initWithTask(task, security,
  type, NULL)` → `setName` → `attach(this)` → `start(this)` → `*client = uc`，
  返回 `kIOReturnSuccess`；
- 成功打印
  `kona fbclient: open pid=… comm=… type=0 client=… enabled=… user-client-meta=… static-ref=…`；
- 任一步失败打印原因并释放，绝不加载 Apple kext。

### 1.2 externalMethod

每次调用打印一行（全局最多 60 行，`kona_fbclient_lines`）：

```
kona fbclient: externalMethod pid=… comm=… selector=%u in0=0x… in1=0x… in2=0x… in3=0x…
              scalar_in=%u struct_in=%u scalar_out=%u struct_out=%u
```

然后**一律返回 `kIOReturnUnsupported`**（不猜任何 selector 的语义/不写输出），
保证只采集证据，不因猜错结构体而踩用户态内存。

### 1.3 生命周期

`clientClose` / `clientDied` / `terminate` / `free` 各打印一行
（`kona fbclient: close/died/terminate/free pid=… client=… lines=…`），
便于确认 backboardd 是否在 open 后立刻关闭、以及 60 行限额是否被截断。

## 2. 预期日志

```
kona job: display-related exec pid=55 path=/usr/libexec/backboardd
kona fbclient: open pid=55 comm=backboardd type=0 client=0x… enabled=1 user-client-meta=0 static-ref=0xfffffff006c6ffb0
kona fbclient: externalMethod pid=55 comm=backboardd selector=0 in0=0x0 in1=0x0 in2=0x0 in3=0x0 scalar_in=0 struct_in=0 scalar_out=0 struct_out=0
kona fbclient: externalMethod pid=55 comm=backboardd selector=… in0=… …
…
kona fbclient: close pid=55 client=0x… lines=N
```

如果 backboardd 打开后马上调用一串 selector，就能得到它的 display 方法表；
若它在 open 之外就报错，日志至少会给出 open/close。

## 3. 判读与下一轮

- `selector=` 序列就是下一轮要实现的最小方法集（显示模式、framebuffer、
  swap、通知端口等）；`in*/struct_in/scalar_out/struct_out` 给出每类调用的
  输入输出形状。
- 本轮所有方法返回 unsupported，backboardd 仍可能报错/放弃；这是预期，目标
  是拿到序列而不是让显示真正工作。
- 若只看到 `open` 而没有 `externalMethod`，说明 backboardd 依赖打开过程中的
  其它接口（如 `IOConnectSetNotificationPort` 或 properties），下一轮从
  `IOUserClient` 的标准 selector 与 `clientClose` 时序继续查。
- 若 60 行被截断，下一轮可改成按 selector 去重或提高限额（本轮先固定 60）。

## 4. 保留项

- ufs52m 的类名链（IOMobileFramebuffer/Service/Legacy）与 `classchain findable`；
- 彩条、IOFBWidth/Height/RowBytes/Size、`unclassified slot`/`abstract slot`；
- ufs52n 的 `kona exc: sym` 符号化与 per-pid image 表；
- ufs52i/j 的 `kona exit:`、fp/cache 诊断；
- `kona-skip-ignition=1`、`offline-legacy-gop=1`、`legacy-userclient=1`
  （现在只用于日志）、Data/carrier、trust cache 2820、
  `UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`；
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
  --kernel-arg legacy-userclient=1 --kernel-arg build-tag=ufs52o

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52o.img'
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52o.img`** | **`67c3d389abdbbe727775408f4bddc3a3`** | `b56af31df5688c538dcb9cb18e31993f44f066cdd3119f83cebf1d5f6c381df2` |
| `out-ufs52f/.../kernel/kernel.macho` | `a2ed6304bfb0d4385f44eaa2a10bede1` | `b6a825af7cd25f413166434bf20794875e88259b6ce40a235e52973836898c59` |
| `out-ufs52f/.../payload/payload.img` | `7775504db4ed2bbbb8ba26161cee1f48` | `448bc2327ba5de637edd59d903b7dc130b55268f7248cbdb85d4e2d841ba16f6` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。
archive `libNativeLegacyDisplay.late.a` sha256
`2e19f88edea2418c81b9c4bb311fddbe5343d92115eecd864454dd2f815f7b54`。

静态核对：kernel/镜像含 `KonaFramebufferUserClient` 的
vtable/gMetaClass/externalMethod/clientClose/terminate，以及
`kona fbclient: open/externalMethod/close/died/terminate/free` 全部日志串，
类名链与既有诊断串仍在。

## 6. 改动文件

- `docs/native-legacy-display-8796/NativeLegacyDisplay.cpp`
- `docs/native-legacy-display-8796/build-report.json`
- `docs/boot-ufs52o.md`
