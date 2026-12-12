# boot-ufs118：ls-only（独立于 bbdump）

ufs117 最小参数成功（len=404、串口/UFS 正常），但 `kona-bbdump=1` 先导
backboardd，ls 被拖住。ufs118 让 ls 独立执行。未刷机。

## 1. 改动

- 新增 `kona_ls_bootargs()`：在 probe 最早期扫描所有 `kona-ls=` 并直接
  `vnode` 列举，**不依赖 kona-bbdump**；
- payload `kona-bbdump=0`：不做 backboardd dump；
- ls 失败也打印原因：
  - `kona ls: open failed path=… rv=…`
  - `kona ls: readdir failed rv=…`
  - `kona ls: alloc failed path=…`
  - `kona ls: end count=… path=…`
- 最小参数（同 ufs117），只留一条
  `kona-ls=/System/Library/CoreServices`；
- 显示仍不启动；串口参数最前。

## 2. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs118.img`** | **`6b4b3e8bbe57e073794c47dc8fead0ff`** | `5e46ae344314f32951451da03f856a97257be53625fd592251dc3ffb5784898f` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `a29566bd031577f7f0bc7ccf724c5511` | `b0589ed645eb345b0e28ff598975316aaa706b013b2404a6531b7905e621adcc` | 56152064 |
| `out-ufs52y/…/payload/payload.img` | `87def57d4d1a27ef76622a09c0e627fb` | `84e8f6f74b2eda8179d981a032dc9cdcfe07841e2fb74d0938fdbfa5801f04dd` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`3896f068f6ae54f48320b082172be034f45014f7c1d5f742e6f93473de3e0cb3`；ADT sha256：
`622d74e26bdd0bf9c8b39b2d593dafe6bd700b3ed4ec004baea53bddef0f493d`；payload 内 kernel args：

```
boot-progress=2 qcom-usb-debug=1 serial=3 -v debug=0x14e native-ufs-root=1 pmgr=2 kona-skip-ignition=1 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 kona-bbdump=0 kona-ls=/System/Library/CoreServices smp=1 cpumask=0xff build-tag=ufs118 -no_slto_panic kextlog=0xfff kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 3. 判据 / 边界

- 刷机后快速出现 `kona ls:` 行，或 `open failed/readdir failed` 的原因；
- 不再被 bbdump 拖住；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
