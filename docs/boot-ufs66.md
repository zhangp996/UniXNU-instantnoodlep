# boot-ufs66：newUserClient/selector 打印真实 pid+comm

ufs64 的 client 契约成功，但 selector 日志的 pid 全是 0（那是 probe 自己
alloc 的 client）；FB OPEN6 说明另有进程真的 open。ufs66 在 `newUserClient`
里用 owning task 解析 pid/comm，在 selector 包装里用同一身份打印。未刷机。

## 1. 调用者身份

- `native_legacy_client_enter(task,type)`：
  - `proc = get_bsdtask_info(task)`；
  - `kona_client_pid = proc_pid(proc)`；
  - `kona_client_comm = proc->p_comm`；
  - 打印 `kona fbclient: OPEN enter pid=… comm=… type=… task=…`。
- `native_legacy_client_observed`：
  - 打印 `kona fbclient: OPEN pid=… comm=… type=… rv=… client=…`；
  - `kona_interpose(client,pid,comm)`，selector 统计里保存同一 comm。
- selector 包装：
  - `kona fbclient: sel=N pid=… comm=… rv=… a0=… a1=… n=…`；
  - `kIOReturnUnsupported`/`kIOReturnBadArgument` 额外打印
    `sel=N UNSUPPORTED/BADARG pid=… comm=… rv=…`；
  - 限频 96 行，足够覆盖 3/4/5/6 和 ufs64 的 28/78。

`IOUserClient` 头里没有 `getOwningTask/getTask`，所以用 newUserClient 的
owning task 作为身份来源；probe 自己 alloc 的 client 记为 pid=0 comm=probe。

## 2. 保留

FB OPEN<n>、swap、gc_enable(FALSE)、/vram、原厂槽 285/320/332、
applyStateRequest surface、IOFramebuffer=0、IOFB 几何、isMainDisplay、
registerService、IOUserClientClass、selector 拦截、8 核 SMP、安全闸。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs66.img`** | **`60ab24d5bcc6cf944dd8de093bd68eb0`** | `d5d1e56c05f64a4595831b8266a12aa410b967a4125cc632353ee23d21ca856e` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `632e0ec608f0e7838b806d0be12d1dd7` | `adc819c64e4fecf50e47ea56ac5bc094ad8ad86f9a3b82ef57cc75bc9d0af293` | 56090624 |
| `out-ufs52y/…/payload/payload.img` | `aa513da230aabd74d831ab2fa39b2d8f` | `9182208ed11fa4ef0a01ca7a8ba9db63a79473996b6b631ca3dcf16d9873dc83` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`ce5552ed48241b82317778b0046985d1a70f9515950493861aba23268b7e14e0`；ADT sha256：
`53d6f80be0c08ac02d1f344b9490f42d5bee2980f76c4d1ed296acd594322b06`；显示 archive sha256：`7578931e0ebbdfe2cf858b40a024a2d4d524797a862405ac05905a5938dd37c2`；probe 源 sha256：
`aee36e0bb261be9cecc51922bdfb062f688db01815721ffaf08706b173811319`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`f06ff62c7ebd8994ff9ec0c390eaa2d45845340528f60dd7cbf70716e05c4c3b`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 smp=1 cpumask=0xff build-tag=ufs66 -v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- 日志出现 `OPEN pid=<非 0> comm=backboardd/SpringBoard/…` 与对应 `sel=…`；
- 若 selector 3/4/5/6 返回 unsupported，日志直接给出调用者与 selector；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
