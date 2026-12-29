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

## 5. RV1106 Linux 6.1 视频硬件编码（#8）

- 原厂 5.10 的 `mpp_vcodec.ko`（KMPP `/dev/vcodec`）与 `rockit.ko` 仅提供针对 Linux 5.10 ABI 的闭源 `.S` 汇编，在 `6.1.*` 开机脚本中明确跳过，不加载旧版二进制。
- 已通过 Linux 6.1 内核树 `rk_vcodec.ko`（`/dev/mpp_service`）+ 开源 `rockchip-linux/mpp` 打通 **RV1106 原生 6.1 H.264 / H.265 硬件编码**：
  - 内核补丁 [0002-mpp-rv1106-rkvenc-540c.patch](../patches/kernel61/0002-mpp-rv1106-rkvenc-540c.patch) 将 `rockchip,rkv-encoder-rv1106` 绑定至 `rkvenc_540c_data`（实测读取硅片 `HW_ID: 0x50603313`），`rv1106-ido-evb1106-k61.config` 启用 `CONFIG_ROCKCHIP_MPP_SERVICE=m`、`CONFIG_ROCKCHIP_MPP_RKVENC2=y`、`CONFIG_DMABUF_HEAPS=y`、`CONFIG_DMABUF_HEAPS_CMA=y`。
  - 用户态补丁 [0001-mpp-rv1106-vepu540c-cma.patch](../patches/mpp/0001-mpp-rv1106-vepu540c-cma.patch) 与构建脚本 [build-mpp-rv1106.sh](../../../scripts/build-mpp-rv1106.sh) 适配 `/dev/rk_dma_heap/rk-dma-heap-cma`（启用 `MPP_ALLOC_FLAG_CACHABLE` 保证 DMA cache 一致性）、注册 `rv1106`（仅开放 `HAVE_AVC | HAVE_HEVC`，安全拒绝未映射的 MJPEG）并兼容 uClibc。
  - 真机实测（1280×720 合成画面，15 帧）：H.264 **124.73 FPS**（PSNR 47.22 dB）、H.265 **131.77 FPS**（PSNR 45.87 dB），导出码流经宿主机 `ffmpeg -v error -f null -` 完整解码均零报错，内核 `tainted=0`。

## 6. RKNN Runtime 2.3.2 应用级持久化（#10）

- 通过 `scripts/install-kernel61-modules.py` 将官方 `armhf-uclibc` `librknnmrt.so`（219 KiB）隔离部署至 `/opt/rknn-2.3.2/lib/librknnmrt.so`（不改动 `/oem/usr/lib/librknnmrt.so`），并通过 `/etc/profile.d/rknn232.sh` 导出 `RKNN_RUNTIME_DIR`。
- 使用 [apps/rknn-check](../../../apps/rknn-check) 实测 `/oem/usr/share/RetinaFace.rknn` 与 `/oem/usr/share/yolov5s-640-640.rknn`：`api_version='2.3.2 (429f97ae6b@2025-04-09T09:11:49)'`、`drv_version='0.9.8'`，NPU DMA 内存分配与销毁均通过。

## 7. 机器人主控内核与外设增强（#11）

- `rv1106-ido-evb1106-k61.config` 启用 `CONFIG_PREEMPT=y` 与 `CONFIG_HIGH_RES_TIMERS=y`；`rv1106-ido-evb1106-v1.dtsi` 启用 `&wdt`（`/dev/watchdog`）、40-pin J12 `&uart4`（`/dev/ttyS4`）、`&spi0`（`/dev/spidev0.0`）与 `&pwm2`（`pwm2m1_pins` / Pin 7 `GPIO2_A6`），严格保护 `I2C1_M0`（PMIC）与 `PWM0`。
- 新增零外部依赖的 [apps/acodec-init](../../../apps/acodec-init)（9.3 KiB）与更新后的 `S60micinit`，开机自动配置双路差分麦克风（`ADC MIC Left/Right Gain=3`、`ADC ALC Left/Right Volume=26`、`DiffadcLR`、`VREFx0_975`）。
- 板端 [apps/robot-check](../../../apps/robot-check) 全项通过：`PREEMPT`、`clock_getres(CLOCK_MONOTONIC)=0.000000001s`、`Synopsys DesignWare Watchdog`（44s + magic close）、`/dev/ttyS4`、`/dev/spidev0.0`（50 MHz）、`pwmchip0/pwm0`。
