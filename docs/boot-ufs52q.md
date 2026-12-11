# boot-ufs52q：追踪 backboardd 卡点（syscall / mach_msg / 端口 / 等待态）

ufs52p 实机结论：backboardd 从不 open 我们的 provider（只有 MobileGestaltHelper
打开后 `lines=0`），SpringBoard 仍崩在
`-[FBSDisplayMonitor _initWithBookendObserver:transformer:]+0x488`；从 backboardd
镜像里挖到 `IOMobileFramebuffer.framework`、`BackBoardServices.framework`、
`IOSurface.framework`、`main display`、`BKCADisplayMonitor` 等字面量。本轮给
backboardd 做“卡点快照”：最近 8 条 syscall、mach trap、mach_msg 参数与接收端口、
线程/等待态，每 5 秒由现有 watchdog 打印。未刷机。

## 1. 实现（新 patch `patches/xnu/zzz-bbtrace.patch`）

### 1.1 记录 backboardd pid

`bsd/kern/kona_exit_diag.c` 的 `kona_exit_note_exec()` 在路径含 `backboard` 时：

```c
extern volatile int kona_bb_pid;
kona_bb_pid = pid;
printf("kona bb: exec pid=%d path=%s\n", pid, path);
```

pid 存到 `bsd/dev/arm/systemcalls.c` 的 `volatile int kona_bb_pid`。

### 1.2 最近 8 条 syscall（名字 + 前 3 参数）

`unix_syscall()` 在 `kona_exit_note_syscall()` 之后：

```c
if (kona_bb_pid > 0 && proc_getpid(proc) == kona_bb_pid) {
	kona_bb_note_syscall(code, uthread->uu_arg[0], uthread->uu_arg[1],
	    uthread->uu_arg[2], get_saved_state_pc(state));
}
```

`kona_bb_note_syscall()` 存 8 项环（code/a0/a1/a2/pc）、最后 user pc，并记下
`current_thread()`。名字用已有的 `kona_sc_name()`。

### 1.3 mach trap 与 mach_msg 参数

- `osfmk/arm64/bsd_arm64.c` 的 `mach_syscall()` 在取到参数后调用
  `kona_bb_note_machtrap(call_number, pc, lr, args.arg1..3)`，记录最后一次
  mach trap 的编号/名字与 pc（含 `mach_msg2_trap`）；
- `osfmk/ipc/mach_msg.c` 新增 `kona_bb_msg_hook()`，在 `mach_msg_trap()` 与
  `mach_msg2_trap()` 入口调用：
  - legacy trap：`copyin(args->msg, &bits, 4)` 取 `msgh_bits`；
    `mach_msg2_trap`：`bits = (uint32_t)mb_ss`、`rcv_name = (uint32_t)(dc_rn >> 32)`；
  - `timeout` 直接取参数；
  - 若是 backboardd，且在接收：在它的 IPC space 读锁下
    `ipc_entry_lookup(space, rcv_name)`，把 `ie_object` 指针和
    `io_bits & IO_BITS_KOTYPE` 一起记录（端口本身没有字符串名，这里给出
    port 对象地址与 kobject 类型，便于判断是普通 port/port set/特殊 kobject）。

### 1.4 watchdog 打印

现有 5 秒 watchdog（`bsd/dev/arm/systemcalls.c` 的 `kona_sc_watchdog`）在
backboardd 出现后每 5 秒（最多 30 次）打印：

```
kona bb: t=… pid=… p_stat=… threads=… sc_n=… msg_n=… mach_call=… <name>
kona bb: thread=… th_state=… th_wait=… lastpc=… lr=… mach_pc=…
kona bb: msg kind=0|1 valid=… bits=0x… rcv=… timeout=… obj=… kotype=0x…
kona bb: sc[0..7] <name>(code) a0=… a1=… a2=… pc=…
```

`threads=` 来自遍历 `p->p_uthlist`（判断是否 fork 了子线程）；`th_state`/
`th_wait` 来自已有的 `kona_thread_state()`/`kona_thread_wait_event()`（osfmk
accessor，能看出是否睡在 IPC/锁上）；`mach_call` 是最后一次 mach trap 名字。

## 2. 预期日志

```
kona job: display-related exec pid=55 path=/usr/libexec/backboardd
kona bb: exec pid=55 path=/usr/libexec/backboardd
...
kona bb: t=… pid=55 p_stat=… threads=2 sc_n=… msg_n=… mach_call=42 mach_msg2_trap
kona bb: thread=0x… th_state=2 th_wait=0x… lastpc=0x… lr=0x… mach_pc=0x…
kona bb: msg kind=1 valid=1 bits=0x… rcv=0x… timeout=18446744073709551615 obj=0x… kotype=0x…
kona bb: sc[0] __semwait_signal(…) a0=… a1=… a2=… pc=…
kona bb: sc[1] …
```

## 3. 判读

- `p_stat` + `th_state` + `th_wait`：若 `th_wait` 非 0 且 `mach_call` 是
  `mach_msg2_trap`/`mach_msg_trap`，说明卡在接收（等 launchd/系统服务端口）；
  `timeout=UINT64_MAX` 表示永久等待。
- `msg bits` 的 send/rcv 位 + `rcv` + `obj/kotype`：如果是普通 port、port set
  或 kobject，可判断等的是服务端口还是 IOKit 用户客户端口；下一轮可把
  `obj` 反查到具体 kobject/端口所属 task（本轮的 `kotype` 先给出类型）。
- `threads=`：>1 说明 backboardd 已起子线程，卡的是某个工作线程而非主线程。
- 若 `sc[0..7]` 停在 `__semwait_signal`/`psynch`/`kevent`/`select`，则卡点在
  libdispatch/runloop 而不是 IOKit match；若停在 `open`/`getattrlist`，是文件/
  权限；若停在 `mach_msg*`，按上面的端口信息继续。
- 若 `kona bb:` 一条都没有：exec 路径判断失败（不是 backboardd）或 backboardd
  在 watchdog 30 次窗口之后才启动；下一轮可放宽窗口/改成事件触发。

## 4. 保留项

- 类名链（IOMobileFramebuffer/Service/Legacy）与 `classchain findable`；
- 最小 `KonaFramebufferUserClient` 与 `kona fbclient:` 日志；
- 彩条、IOFB 属性、`abstract slot`/`unclassified slot`；
- ufs52n 的 `kona exc: sym` 符号化与 per-pid image 表；
- ufs52p 的 `kona bbstr:` 字符串挖掘；
- ufs52i/j 的 `kona exit:`、fp/cache 诊断；
- `kona-skip-ignition=1`、`offline-legacy-gop=1`、Data/carrier、
  trust cache 2820、`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`；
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
  --kernel-arg legacy-userclient=1 --kernel-arg build-tag=ufs52q

flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52f --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-ufs52q.img'
```

| 产物 | md5 | sha256 |
| --- | --- | --- |
| **`/opt/in2020/boot/boot-ufs52q.img`** | **`282288b7ff3d14b74022664d632b48bd`** | `89f36568b229c51d2208dc557a8a2ec7fc910bde8dcba7e448e60962d35cee0b` |
| `out-ufs52f/.../kernel/kernel.macho` | `56378444ab702f0917ac7f2459c5d960` | `9e5295e3d43586b06c6842fb0828939e96f768010a93076239f2c6d8a3260273` |
| `out-ufs52f/.../payload/payload.img` | `901f5177276b437dc88ef8eb8dd4d186` | `b4cf889e1af913f89397690d66780bfd8245fdf80ed898a69a95e28f8510149d` |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` |

boot 镜像 139,321,344 B；payload 128 MiB；Data seed 未改。

静态核对：kernel/镜像含 `kona bb: exec`、`kona bb: t=`、`kona bb: thread=`、
`kona bb: msg kind=%d`、`kona bb: sc[%u]`，以及既有 `kona bbstr: begin`、
`classchain findable`、`kona fbclient: open` 串。

## 6. 限制与下一轮

- syscall 环只有 8 条、watchdog 最多 30 次（约 150 秒）快照；更早/更晚的活动
  会被覆盖或错过，必要时下一轮提高上限或改成“状态变化才打印”。
- `timeout` 为 `mach_msg_timeout_t`（毫秒，legacy）/`mach_msg_timeout_t`
  （trap2 也是毫秒）；`UINT64_MAX` 等价于永久等待。
- 端口解析只给 `ipc_entry` 的 object 指针与 `IO_BITS_KOTYPE`，没有符号名
  （Mach 端口本身无名字）；若需要“哪个 launchd 服务”，下一轮用
  `obj`/`ip_receiver`/port set 内容继续反查。
- `p_stat` 是 BSD 状态，真正的阻塞原因以 `th_state`/`th_wait` 与
  `mach_call`/`msg` 为准。
- 未实机验证本轮输出；无刷机、无 userdata 变更。

## 7. 改动文件

- `bsd/dev/arm/systemcalls.c`（backboardd 记录与 watchdog 打印）
- `bsd/kern/kona_exit_diag.c`（exec 时记录 backboardd pid）
- `osfmk/ipc/mach_msg.c`（mach_msg/mach_msg2 参数与接收端口）
- `osfmk/arm64/bsd_arm64.c`（mach trap 编号/pc）
- `patches/xnu/zzz-bbtrace.patch`（新）+ `patches/xnu/series`
- `docs/boot-ufs52q.md`
