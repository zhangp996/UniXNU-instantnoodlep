# boot-ufs99：去掉 boot-ui-focus，A/B 变体

ufs91 官方对照基线；ufs99 去掉 `boot-ui-focus=backboardd`，并用两个 payload 变体
比较 focus 参数是否参与 SpringBoard 的显示断言。未刷机。

## 1. 变体

| 变体 | 镜像 | boot-ui-focus |
| --- | --- | --- |
| A（无 focus） | `boot-ufs99.img` | 不传 |
| B（SpringBoard） | `boot-ufs99-sb.img` | `boot-ui-focus=SpringBoard` |

- 内核新增打印：
  `kona display: focus=<value> (boot-ui-focus=… kona-focus=…)`；
- `kona-focus=<name>` 会被解析并打印，但本内核没有 `PE_set_boot_argn`，
  不能改写 userland boot-args，所以用 A/B 两个 payload 实现切换；
- 显示保持 ufs91 官方对照（`kona-custom=0`）、completion=0、
  `serial=3`、`-v`。

## 2. 判据

- 无 focus 与 SpringBoard focus 两种情况下，SpringBoard 的
  `FBSDisplayMonitor` 崩溃地址/PC 是否变化；
- 变化 → focus 参数确实参与该断言；不变 → 断言与 focus 无关。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs99.img`（A）** | **`b26fbe2cdf0d6c54771db3a8c57bd362`** | `e87b0060b4356ab719316a0a451f4f763e23fa3cfd5cd27d08ee31604537df44` | 139321344 |
| **`/opt/in2020/boot/boot-ufs99-sb.img`（B）** | **`4130f3479b1e90a9a24a6d0f09f9f5bb`** | `52a2d956e463b01d01d26e8505a758fb6ebb1fa02b396297b063372e8ac16db2` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `49adcc775a05cd76c55079c686c4065b` | `01abbdb5dbc3cd3d87754cae3a99274e4a7b9a45e56bcf86aae2a96cb0c00a23` | 56127488 |
| A payload（无 focus） | `4213500cbdf63435fb726f6990bbc972` | — | 134217728 |
| B payload（SpringBoard focus） | `fdec73d867a8a82b996aa7df085e4687` | — | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`same as kernel`；ADT sha256：
`same as ufs94`；显示 archive sha256：`0f3dee65f96b7576628759b3aa66ede90b20f070657fd8f6132a187b34764d29`；probe 源 sha256：
`e966e39485133a3a8be716af30205d74e03f219727e18ef8ea22fb5d9bcc278a`；编译副本 `build/native-legacy-display/NativeLegacyDisplay.cpp`：
`17b2ef105848f8798fbaf3d17446af1bf53ad7615e8379dcc17389dddf1fce3f`。

## 4. 边界

- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
