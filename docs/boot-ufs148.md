# boot-ufs148：owner 授权严格要求已发布媒体 UUID（D5）

> `hardware_tested = true` — 已在 IN2020 实机验证（2026-12-13，镜像 md5
> `6137e5bf522635d504726f0e305dc38d`）：**panic=0、boot task=67**、
> `kona cpu: cpus=8 avail=8 run=7`、**`bit3=1`**；NativeUfs owner auth
> `accepted=1` 共 **136 次**（OS `97A3EB1A-…` / SystemOS `556915A0-…`，两窗口
> `policy_uuid` 一致）；**policy-only fallback 计数 = 0**。正式 10 项参数不变，
> 无 overlay、无安全开关、无 `kona-skip-ignition`。

## 1. 改动（相对 ufs147）

- 删除 `native_ufs_device_authorized()` 的“媒体无 UUID 时按已验证 block 的签名
  策略 UUID 接受”的 fallback（`binding=policy-only(no media uuid)`）。
- 现在与官方 `NativeVirtioBlock::verifiedVolumeQuery` 一致：
  - 媒体必须发布 `UUID`；
  - `UUID` 必须等于签名策略的 `volume_uuid`；
  - 否则拒绝并打印 `binding=media-uuid-missing` / `policy-uuid-mismatch` /
    `media-uuid-mismatch`。
- 依据：ufs146/ufs147 实机两窗口都打印了
  `binding=media+policy`（OS `97A3EB1A-…`、SystemOS `556915A0-…`），fallback
  从未被使用。

## 2. 构建期证据

| 检查 | 结果 |
| --- | --- |
| 严格绑定字符串 | `media-uuid-missing` 存在；`policy-only(no media uuid)` **不存在**；`media+policy` 存在 |
| 参数 | `payload.json` 恰为正式 10 项 |
| 策略 | 两个 `VROOT01` 策略与 owner 符号保持（与 ufs147 相同） |
| 干净树 | 构建结束 `git -C /opt/in2020/ufs52b-dev status --porcelain` 为空 |

## 3. 产物与四个 md5

| 产物 | 大小 | md5 | sha256 |
| --- | --- | --- | --- |
| `out-ufs52y/…/kernel/kernel.macho` | 121,942,016 B | `2ce26041712ee21148d03fad27c66864` | `44c0cf16cb9dedad3bea4fefc36152f03adbf17e0a50b4405d85c6f06bd9736f` |
| `out-ufs52y/…/payload/payload.img` | 134,217,728 B | `7460c31a6b550b89b18285331f8e5d8f` | `c4a358541a823ee419835ca00788d28c4d014dab36f7cd0193b04e0c3b6c54e9` |
| `/opt/in2020/boot/boot-ufs148.img` | 139,321,344 B | `6137e5bf522635d504726f0e305dc38d` | `a2633d1ea36e598eb7a4985e704cfb0253780e8f61781a05e3fcec360a4a9f40` |
| UEFI FD（固定输入） | 4,194,304 B | `90043951faa74391714b7d4a69bb3c3f` | — |

`payload.json`：`kernel_sha256 = 44c0cf16…`。

## 4. 实机结果（ufs148，2026-12-13）

| 判据 | 实机结果 | 结论 |
| --- | --- | --- |
| panic | **0** | 通过 |
| boot task | **67** | 通过 |
| 8 核 | `kona cpu: cpus=8 avail=8 run=7` | 通过 |
| dyld bit3 | **`bit3=1`** | 通过 |
| OS 窗口 owner auth | `accepted=1`，`policy_uuid=97A3EB1A-…` | 通过 |
| SystemOS 窗口 owner auth | `accepted=1`，`policy_uuid=556915A0-…` | 通过 |
| policy-only fallback | **0 次**（严格 `media+policy`） | 通过 |

`NativeUfs: owner auth … accepted=1` 共 **136 次**（OS + SystemOS 两窗口累计）。

### 复验判据

1. OS 窗口：`NativeUfs: owner auth … media_uuid=97A3EB1A-… policy_uuid=97A3EB1A-… binding=media+policy accepted=1`。
2. SystemOS 窗口：`NativeUfs: owner auth … media_uuid=556915A0-… policy_uuid=556915A0-… binding=media+policy accepted=1`。
3. **不得出现** `binding=media-uuid-missing`；若出现，说明该窗口的媒体身份没有
   发布，必须修 ADT/策略 UUID，而不是回退 fallback。
4. `kona owner: dyld_flags=… bit3=1 cache_authorized=1 root_recheck=1 (no ignition)`。
5. `boot task` 出现并推进、`panic=0`、`kona cpu: cpus=8 avail=8 run=7`。

## 5. 说明

- ufs148 只删除 device-only fallback，不改策略/镜像/owner key；实机已通过，D5 闭合。
- `native_ufs_device_authorized` 与官方 `verifiedVolumeQuery` 的媒体身份要求一致
  （剩余差异是 provider 实现位置，见 D6 记录）。
- 若后续某个窗口出现 `media-uuid-missing`，必须修 ADT/策略 UUID，不得回退 fallback。
