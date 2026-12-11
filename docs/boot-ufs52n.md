# boot-ufs52n：把 SpringBoard 的 brk 用 dyld .symbols 符号化

ufs52m 的类名链方案实机成功（`findable IOMobileFramebuffer=1(1)`、registry path
`IOService:/ArmDTPlatform/IOMobileFramebufferLegacy`），但 SpringBoard 仍崩在
FrontBoardServices 的 `brk #1`：pc `0x1c6fc7c20`、image base `0x1c6f6f000`、
偏移 `0x58C20`。本轮在异常钩子里读 dyld 共享缓存 `.symbols` 的 local symbols，
把 unslipped pc 变成 `符号名+偏移`，并同时覆盖 `contextstored` 的 brk 作对照。
未刷机。

## 1. 实现（`bsd/kern/kona_exc_diag.c`，新 patch `zzz-exc-symbols.patch`）

### 1.1 每进程 dyld image 表

之前 `kona_exc_load_images()` 只加载一次；SpringBoard 先崩后，`contextstored`
会拿到 SpringBoard 的 image 表。现在缓存键是 pid（`kona_exc_img_pid`）：pid 变化
就清空并重新读该进程的 `task_get_all_image_info_addr`，保证对照例
（`contextstored` → MobileKeyBag）解析到自己的 image。

### 1.2 定位 image 与 cache VM offset

`kona_exc_symbolicate(pc, slide, image_path)`：

- `unslid = pc - slide`（slide 来自本进程 `vm_shared_region`，已有诊断）。
- 依次尝试主缓存与 `.01/.02/.03` 子缓存：
  - header 关键字段：`mappingOffset=0x10`、`mappingCount=0x14`、
    `dyldBaseAddress=0x20`、`localSymbolsOffset=0x48`、
    `localSymbolsSize=0x50`。
  - **注意 iOS 16.5 的 image 列表在 `0x1C0/0x1C4`**（新的 `imagesOffset/
    imagesCount`）；`0x18/0x1C` 是老的 UNUSED 字段（dyld_cache_format.h:
    `imagesOffsetOld`；新字段在 struct 尾部）。旧格式则回退 0x18/0x1C。
  - 用该缓存文件自己的 mapping 数组把 image address 换成 file offset；
    `.symbols` entry 的 `dylibOffset` 用 **shared-cache VM offset**
    （`image_addr - main_mapping0.address`，新格式）或文件偏移（旧格式）。
  - 字段偏移用本地编译的 struct 探针核对过：
    `symbolFileUUID=0x190`、`imagesOffset=0x1C0`、`imagesCount=0x1C4`、
    `sizeof(dyld_cache_header)=0x1D8`。

### 1.3 解析 .symbols

- 候选：找到 image 的缓存文件 + `.symbols`、主缓存 + `.symbols`，再补全部
  `.symbols` 变体（含 Cryptexes 路径）。
- 读 header 后打印
  `kona exc: symfile path=… magic=… mapoff=… maps=… imgs=… localsym=… size=…`。
- `dyld_cache_local_symbols_info` 在 `localSymbolsOffset`，6×u32：
  `nlistOffset / nlistCount / stringsOffset / stringsSize /
  entriesOffset / entriesCount`（偏移都相对该 info struct）。
- entry 兼容两种格式：
  - 新：16 字节 `dyld_cache_local_symbols_entry_64`（u64 dylibOffset、
    u32 nlistStartIndex、u32 nlistCount），按 VM offset 精确匹配；
  - 旧：12 字节 32 位 file offset。
- 命中的 dylib 的 nlist 区间按 16 字节 `nlist_64` 扫描：
  `n_strx @0, n_type @4, n_value @8`；取
  `(n_type & 0x0e) == 0x0e`（N_SECT）且 `n_value <= unslid` 的**最大**
  `n_value`；符号名从 `localSymbolsInfo + stringsOffset + n_strx` 读。
- 打印命中与前后各 2 个符号：
  `sym=<name>+0x<offset> (=symbol_value)`、`prev1/prev2`、`next1/next2`。
- 若 `.symbols` 没有该 image 或解析失败：再读主缓存的
  `localSymbolsOffset`（0 = stripped）并尝试同样查找；最后打印
  `.symbols` header 关键字段与首个 image path，保证下一轮可继续。

### 1.4 预期日志

SpringBoard（FrontBoardServices brk）：

```
kona exc: sym begin pc=0x1c6fc7c20 slide=0x… unslid=0x1c6fbfc20 path=/System/Library/PrivateFrameworks/FrontBoardServices.framework/FrontBoardServices
kona exc: sym image file=/System/Library/Caches/com.apple.dyld/dyld_shared_cache_arm64 cache_addr=0x… vm_off=0x… file_off=0x… first=…
kona exc: symfile path=…/dyld_shared_cache_arm64.symbols magic=dyld_v1  arm64e mapoff=0x… maps=… imgs=… localsym=0x… size=0x…
kona exc: sym symbols nlist=… entries=… strings=… localsym=0x…
kona exc: sym symbols entry16 start=… count=…
kona exc: sym symbols hit pc_unslid=0x… sym=<函数名>+0x… (=0x…)
kona exc: sym symbols prev1=…(0x…) prev2=…(0x…)
kona exc: sym symbols next1=…(0x…) next2=…(0x…)
```

`contextstored` 的 brk（对照）会用自己的 pid/image 表打印同样的 `sym begin/
symfile/hit`，符号应落在 MobileKeyBag。

## 2. 判读

- 若命中的名字是 `FBSDisplayMonitor` / `FBSystemShellInitialize` /
  “no main display” 一类，断言缺的就是显示服务条件，下一轮按命中函数补齐
  （如 IOClass 之外还要 `IOFramebuffer` 的 open/user client、swap 或
  `IOFBDisplayMode` 属性）。
- 若命中别的函数，函数名会直接指出 FrontBoard 期望的 service 契约。
- 若日志只有 `symfile` header 而没有 `hit`，看 `sym image not found`/`entry
  not found`/`localsym=0` 分支：分别表示 image 不在已试缓存、entry 偏移
  格式不符、或 .symbols 缺失；同时会打印首个 image path 供下一轮定位。

## 3. 保留项

- ufs52m 的类名链（IOMobileFramebuffer → IOMobileFramebufferService →
  IOMobileFramebufferLegacy）与 `classchain findable` 诊断；
- 彩条、IOFB* 属性、`newUserClient type/rv/client`、guard/abstract slot；
- ufs52i/j 的 `kona exit:`、`kona exc:` fp/cache 诊断；
- `kona-skip-ignition=1`、`offline-legacy-gop=1`、Data/carrier、
  trust cache 2820、`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`；
- 未刷机、未动持久 userdata。

## 4. 构建与四个 md5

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
  --kernel-arg legacy-userclient=1 --kernel-arg build-tag=ufs52n

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52n.img'
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52n.img`** | **`c1771b7ebdcbb6fc17cad2a00a504a7b`** | `ed75717e3dbdc2831fdbb6286293074e2e7716db16e970ea7021e54acc78515c` |
| `out-ufs52f/.../kernel/kernel.macho` | `91d364a081e03206d8b48f7fbcee574e` | `f8e3ad9c86f3731a0d8a6b1dcb3282d740b790a7db9f366ca5ccc878bd150076` |
| `out-ufs52f/.../payload/payload.img` | `cd7c9d172e30db32de296e9dbfb38543` | `b82e81f2d69661e69cef389050512bb064d62be6cc2c778fe75beaeb6e0eca2d` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。

静态核对：kernel/镜像含 `kona exc: sym begin`、`symfile path=%s magic=%.16s`、
`sym %s hit pc_unslid=…`、`prev1/prev2/next1/next2`、`sym maincache localsym=`、
`sym image not found in cache`，以及既有的 `classchain findable`/`abstract
slot`/`kona exit:` 串。

## 5. 限制与下一轮

- 若 `.symbols` 文件不存在或 local symbols 被裁剪，只能得到 header + 首个
  image path（已打印），下一轮可改用 dyld_all_image_infos 的函数起始
  （LC_FUNCTION_STARTS）近似。
- `.symbols` 的 64-bit entry 按“主缓存 VM 偏移”匹配；若命中的是子缓存
  image 且苹果用其它基准，日志会显示 `entry not found`（vm/file 两条路径都
  打印），可据此修正。
- 符号化在异常钩子里同步读文件，只在被监视进程（每 comm 最多 3 次）执行，
  可能让该次崩溃现场延迟数秒；不影响下一次启动。
- 未实机验证本轮输出；无刷机、无 userdata 变更。

## 6. 改动文件

- `bsd/kern/kona_exc_diag.c`（新增符号化，per-pid image 表）
- `patches/xnu/zzz-exc-symbols.patch`（新）+ `patches/xnu/series`
- `docs/boot-ufs52n.md`
