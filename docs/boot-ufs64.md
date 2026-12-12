# boot-ufs64：官方 IOMobileFramebufferUserClient externalMethod 拦截 + externalMethod(8) 查询

按官方参考 `MobileDisplayProviderProbe.cpp` / `LegacyDisplayProbe.cpp` 实现：
1) display 槽 141 `newUserClient` 仍转发原厂
   `IOMobileFramebufferLegacy::newUserClient`（不返回 unsupported）；
2) 对每个客户端复制 vtable（256 槽），把 **slot 168 externalMethod** 和
   **slot 175 registerNotificationPort** 换成包装器，记录 selector/参数并转发原函数；
3) probe 主动 alloc `IOMobileFramebufferUserClient`、init/attach/start 到
   `NativeLegacyDisplay`、调 `externalMethod(8)` 取宽高，打印返回与 values。

未刷机。

## 1. 客户端拦截

- 官方参考：`externalMethod` 槽 168、`registerNotificationPort` 槽 175；
- `interpose()` 复制 256 槽 vtable，替换 168/175，切换对象 vptr；
- arm64 构建没有 `ptrauth_calls`，官方 ptrauth 早退分支不生效；
- 日志：
  - `kona fbclient: interpose client=… pid=… vtable=… copy=…`
  - `kona fbclient: sel=N pid=… rv=… a0=… a1=… n=…`（限 48 行）
  - `kona fbclient: register port=… type=… ref=… rv=…`

## 2. 主动官方查询

- `OSMetaClass::allocClassWithName("IOMobileFramebufferUserClient")`；
- `init` / `attach(kona_pending_display)` / `start(kona_pending_display)`；
- `IOExternalMethodArguments` + `uint64_t values[2]`，`externalMethod(8, ...)`；
- 日志：`kona display: userclient init/attach/start/meta` 与
  `kona display: externalMethod(8) rv=… w=… h=…`。

## 3. 保留

`FB OPEN<n>`（newUserClient 计数）、/vram、原厂槽 285/320/332、
applyStateRequest surface、IOFramebuffer=0、IOFB 几何、isMainDisplay、
registerService、swap 线程、gc_enable(FALSE)、8 核 SMP、安全闸。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs64.img`** | **`c70808403d267073963b3c85e2435189`** | `7821569fb776632f7fd1f2fcf35655abe134a25bd5c3c7bbe86fdb91e2ec6a6b` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `c5c04e70726d99c2c32d321977348ec8` | `b85a157af2dc98eda4c0a445772a907029866178ca84432f17fefd2edd78eb9e` | 56090624 |
| `out-ufs52y/…/payload/payload.img` | `e08b835bb7eb235ca572c33c10116dae` | `7cb73a011e24bcd6b3c8c7287dc0548c72f964711a6ea53a563160ab9c8af16f` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`cb5e4f31588bae3bb79e04b9b08c6476850bf472b30e9e892396fcc5d8bffffb`；ADT sha256：
`49a91cddf8dcfac98a8c3e22355d34447307e9bc3c9111dd7da4702671eb99b7`；显示 archive sha256：`5f6c4fbefa20f9dc1d6519842c978a4ead245b63745d20d7aa36506e1dc35c11`；probe 源 sha256：
`d0717734b46c1e4f76eb3c967f2caf255181166d3b86e6ee22e3f129bb179383`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff build-tag=ufs64 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- `FB OPEN` 变化，或日志出现 `kona fbclient: sel=…`（说明有客户端在调外部方法）；
- `kona display: externalMethod(8) rv=… w=… h=…` 证明 client 契约是否成立；
- 若 alloc/attach/start 失败，日志给出阶段；下一步查原厂 user client 的 provider 要求；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
