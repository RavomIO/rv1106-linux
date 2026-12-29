# IDO-EVB1106-V1 Linux 6.1 驱动迁移与真机诊断记录

本文档记录 `IDO-EVB1106-V1`（128MB SPI NAND，Linux `6.1.172`）的模块持久化部署、时钟同步、无线 USB 角色适配、IMX415 探测排查以及视频硬件编码核对结果。

## 1. 模块持久化与开机加载（#4, #7, #9）

使用 [install-kernel61-modules.py](../../../scripts/install-kernel61-modules.py) 完成 6.1.172 版本的原子化部署与校验：

```sh
make -C apps/sntp-sync
make -C apps/v4l-id
./scripts/install-kernel61-modules.py kunrv --dry-run
./scripts/install-kernel61-modules.py kunrv --clean-staging
```

- **存储隔离（#9）**：所有 6.1.172 模块（共 15 个 `.ko`，约 2.5 MiB）统一安装在根文件系统 `/lib/modules/6.1.172/`，不向已使用 99%（剩余 588 KiB）的 `/oem` 分区写入大文件或模型；清理重复的 `/root/ko-k61/` 后根分区无额外净膨胀。
- **保留原厂 5.10 回退路径**：
  - `/oem/usr/ko/insmod_ko.sh` 通过 `# BEGIN IDO-K61-MANAGED ... # END IDO-K61-MANAGED` 区块在 `6.1.*` 下按依赖顺序加载 `rk_dvbm`、`phy-rockchip-csi2-dphy-hw`、`phy-rockchip-csi2-dphy`、`video_rkcif`、`video_rkisp`、与当前设备树匹配的传感器驱动（`imx415` / `gc2093`）、`rga3`、`rknpu`、`rve`；原厂 `5.10.*` 内核仍走原有分支。
  - 可用 `./scripts/install-kernel61-modules.py kunrv --restore` 还原启动脚本；所有被覆盖文件均备份在 `output/k61-backups/`。
- **修复 udev `v4l_id` 缺失**：[apps/v4l-id](../../../apps/v4l-id) 交叉编译的 5.3 KiB uClibc `v4l_id` 安装至 `/lib/udev/v4l_id`，消除 `60-persistent-v4l.rules` 的 `No such file or directory` 报错。

## 2. 系统时钟与硬件 RTC 校准（#5）

- [apps/sntp-sync](../../../apps/sntp-sync)（9.4 KiB，零外部依赖）通过 UDP/123 向可信 NTP 服务器（`ntp.aliyun.com`、`ntp.tencent.com`、`time.cloudflare.com`、`pool.ntp.org`）校时，校验 Stratum 1–15 与时间戳合理范围。
- [S99rtcinit](../overlay/overlay-ido-evb1106-v1/etc/init.d/S99rtcinit) 开机等待默认路由就绪后调用 `sntp-sync --apply`，仅在成功拿到可信时间后执行 `hwclock -w -u` 回写 `/dev/rtc0`；离线或不可达时不写死日期、不覆盖正在运行的时钟。

## 3. WS73V100 无线模组与 USB 角色保护（#7）

- [S60wifi_init](../overlay/overlay-ido-evb1106-v1/etc/init.d/S60wifi_init) 在 `6.1.*` 下只读检查 `/sys/kernel/debug/usb/ffb00000.usb/mode`：
  - `device` 模式（Type-C 插入供电/调试）：记录日志并跳过加载，**不强制切换 USB 角色**。
  - `host` 模式（独立 9–30V DC-IN 供电且拔出 Type-C）：按依赖顺序从 `/lib/modules/6.1.172/` 加载 `cfg80211.ko`、`ws73v100_plat.ko`、`ws73v100.ko`、`ble_soc.ko`、`sle_soc.ko`（板端 `/etc/ws73/` 固件与 `/etc/ws73_cfg.ini` 已就位）。
  - `5.10.*` 保留原厂 `/oem/usr/ko/{plat_soc,wifi_soc,ble_soc,sle_soc}.ko` 路径。

## 4. IMX415 摄像头排查记录（#6）

在 `kunrv` 上通过临时内核诊断模块对双路 CSI（CSI0/J14 `i2c-4` 与 CSI1/J13 `i2c-3`）完成全矩阵真机实测：
- 显式启用 `pinctrl` 默认态（`mipi_refclk_out0` = `GPIO3_PC4`、`mipi_refclk_out1` = `GPIO3_PC6`）并实测锁定 `xvclk` 为 `27 MHz`、`37.125 MHz`、`24 MHz`。
- 遍历 `GPIO3_PC5`/`GPIO1_PA0`（CSI0）与 `GPIO3_PD3`/`GPIO1_PA1`（CSI1）全部 4 组物理电平 `(0,0)`、`(0,1)`、`(1,0)`、`(1,1)`。
- 扫描 `0x08..0x77` 全部 I2C 地址，并针对 `0x1a`/`0x37`/`0x10`/`0x36` 执行 IMX415 16-bit 寄存器 `0x311A` 写读探测。
- 结果：24 组组合均无任何 I2C 应答（`ret=-5` / `-EIO`），已排除 6.1 驱动版本、时钟频率和 GPIO 极性原因，需核查物理 FPC 排线朝向/座子接触、模组 24-pin 线序兼容性及 `VCC2V8_DVP`/`VCC1V8_DVP`/`VCC1V2_DVP` 供电实测。

## 5. RV1106 Linux 6.1 视频硬件编码核对（#8）

- 板端用户态 `/oem/usr/lib/librockchip_mpp.so.0`（157 KiB）及 `luckfox-pico/media/mpp/release_mpp_rv1106_*` 均为 **KMPP** 用户态封装，直接打开 `/dev/vcodec` 和 `/dev/mpi/valloc` 并调用 `mpp_vcodec_ioctl`。
- 原厂 `mpp_vcodec.ko` 与 `rockit.ko` 在 `sdk/luckfox-pico/sysdrv/drv_ko/{kmpp,rockit}/` 中仅提供针对 Linux 5.10 ABI 预编译的 ARM 汇编（`release_*_rv1106_arm_asm/*.S`），无 C 源码可供 Linux 6.1 重新编译。
- Linux 6.1 内核树 `drivers/video/rockchip/mpp/mpp_rkvenc2.c`（`/dev/mpp_service`）未包含 `rockchip,rkv-encoder-rv1106` / `rockchip,rkvenc-pp-rv1106` 匹配项，`rv1106_defconfig` 亦未启用 `CONFIG_ROCKCHIP_MPP_SERVICE`；且板端 uClibc 用户态库不走 `/dev/mpp_service`。
- 因此在 Linux 6.1 启动脚本中已明确跳过旧版 5.10 `mpp_vcodec.ko` 与 `rockit.ko`，避免加载旧版二进制报错；后续如需 6.1 硬件编码，需获取瑞芯微 RV1106 6.1 KMPP/Rockit 模块，或完成 `rk_vcodec`（non-IOMMU RV1106）与用户态 `rockchip-linux/mpp` uClibc 移植。
