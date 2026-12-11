# 显示线状态（已暂停，留档）

- **基线**：ufs53q（`kona-region-write=0`、`kona-region-install=0`）实机能进
  用户态，dyld 共享缓存映射继续，`PANIC 计数=0`；说明裸写 region 表是
  ufs53p 的挂死源。
- **当前镜像**：`boot-ufs53s.img` 已构建、**未刷机**。
  - image md5 `835ecc80c9cd383d1b98f8d9fd56d618`
  - kernel md5 `6caa6962da03473658f49462f2a879f1`
  - payload md5 `6bffef97c542f1c21731e60ca7edfd2d`
  - trustcache md5 `03157339a954724341e2c9efdc60d9fc`
- **ufs53s 做法**：发布 property-only 的 `vram`/`PurpleGfxMem`
  `AppleARMIODevice` 服务（`reg=<0x9c000000,0x2300000>`、`base/size`，
  `memcount=0`，不映射），再用原厂 C 字符串写 region 表；
  `kona-region-write=1`、`kona-region-install=0`，installer 仍关。
- **证据**：`docs/boot-ufs53s/property-only-service-evidence.txt`；
  报告 `docs/boot-ufs53s.md` / `.json`。
- **下一版计划**：恢复显示线后把 `kona-region-install` 改为 `1`，验证
  installer 用 property-only 服务创建 region，然后 factory/getters/+0x13c8。
- **暂停原因**：主人把优先级切到 **CPU 8 核调度**，显示线由协调者挂起；
  本轮不构建新镜像、不刷机。
