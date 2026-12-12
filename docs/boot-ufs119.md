# boot-ufs119：延迟 + vfs_context 的目录列举

ufs118 在早期 probe 做 vnode/readdir 触发 VFS 断言 panic。ufs119 把 ls 放到
root 挂载后的延迟线程，并用独立 vfs_context。未刷机。

## 1. 改动

- `kona_ls_start()` 起内核线程，`IOSleep(30000)` 后执行；
- 线程里 `vfs_context_create(NULL)`，`vfs_context_rele` 释放；
- `vnode_lookup` 后检查 `vp->v_type != VDIR`，非目录打印
  `open failed path=… rv=notdir`；
- `vnode_readdir64` 使用该 context；失败打印
  `readdir failed rv=…`，结束打印 `end count=…`；
- 说明：`vnode_iterate` 遍历的是 **mount 的 vnode**，不是目录子项，无法做
  目录列举；这里用"延迟时机 + 正确 context + VDIR 检查"避开早期断言；
- payload 同 ufs117 最小参数，`kona-bbdump=0`，一条
  `kona-ls=/System/Library/CoreServices`；显示不启动。

## 2. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs119.img`** | **`4650a658a9ecd1d8857425e7b7c69e3b`** | `639bed2ed7d81771050a0c64d72e0e6395a6bc473e60b122b1ccfdde64eea614` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `9ec7283b4453023c8962f373591e2da3` | `a519f8c1e772a35bfb415a13427e9ad19d41688691a8329137e5f57751027247` | 56152064 |
| `out-ufs52y/…/payload/payload.img` | `62d432f12f8152cd844d5bdc1db7f115` | `b644eceb57238047858031077f9c79674aeeda67a5b948a2e6d217d52fa53b92` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`882246356727a1d2239404a53791a6cbec4ccb015914cbd7ac2cae97e898b271`；ADT sha256：
`dfef8743118f592b955c8564c8e46457830cd447c80684c0fdb9f2ec16126788`；payload 内 kernel args：

```
boot-progress=2 qcom-usb-debug=1 serial=3 -v debug=0x14e native-ufs-root=1 pmgr=2 kona-skip-ignition=1 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-bbdump=0 kona-ls=/System/Library/CoreServices smp=1 cpumask=0xff build-tag=ufs119 -no_slto_panic kextlog=0xfff kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 3. 判据 / 边界

- 无 panic、串口正常；
- 30 秒后出现 `kona ls:` 行，或 `open failed/readdir failed` 的 rv；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
