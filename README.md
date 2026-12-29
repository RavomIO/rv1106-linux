# IDO-EVB1106-V1 (RV1106) Linux BSP & 原生 Fedora 构建仓库

本仓库维护 **触觉智能 IDO-EVB1106-V1** 开发板（核心板 **IDO-SOM1106-S1**，主控瑞芯微 **RV1106**）的开源 Linux 5.10 + Buildroot 板级适配层，以及 **Fedora 45 原生编译适配**（GCC 16 / OpenSSL 4.0 / CMake 4 / wget2），无需 Ubuntu 虚拟机或容器即可直接在本机一键编出完整固件。

> 上游基础 SDK 采用开源 [LuckfoxTECH/luckfox-pico](https://github.com/LuckfoxTECH/luckfox-pico)（不直接提交进本仓库，通过 `scripts/fetch-sdk.sh` 拉取到 `sdk/luckfox-pico/`）。

---

## 目录结构

```text
.
├── apps/
│   ├── board-probe/    # RV1106 uClibc 交叉编译自检应用模板（零警告）
│   ├── sntp-sync/      # 零外部依赖 uClibc SNTPv4 校时客户端
│   └── v4l-id/         # 精简 udev V4L2 设备识别工具
├── board/ido-evb1106-v1/
│   ├── buildroot/      # 128MB SPI NAND 精简 Buildroot defconfig
│   ├── configs/        # 三套 BoardConfig（eMMC / SPI NAND / Micro-SD）
│   ├── dts/            # 公共 DTSI（当前配置双路 IMX415）与三种介质 DTS
│   ├── host/           # Fedora 45 跨发行版依赖检查与 gcc/wget2 兼容 wrapper
│   ├── kernel/         # 内核增量配置与 Linux 6.1 迁移记录（RKNPU/模块/诊断）
│   ├── overlay/        # 精简 rootfs 覆盖层（hostname、sshd、双 MIC ACODEC、WS73V100、RTC/SNTP）
│   └── patches/        # 幂等 SDK/内核补丁（OpenSSL 4.0 兼容、6.1 RKNPU 固定时钟）
├── docs/
│   ├── hardware/       # 规格书、硬件设计指南、核心板 PINOUT 表
│   └── manuals/        # 官方 Linux 开发/使用、NPU、星闪手册
└── scripts/
    ├── install-fedora-deps.sh    # 安装 Fedora 原生编译依赖
    ├── fetch-sdk.sh              # 拉取开源 luckfox-pico SDK
    ├── apply-board.sh            # 将板级适配层、defconfig 与补丁同步进 SDK
    ├── build.sh                  # 一键原生编译 5.10 固件并归档镜像到 release/<medium>/
    ├── build-kernel61.sh         # 独立编译 Linux 6.1.172 内核、DTB、模块与 boot.img
    ├── install-rknpu61.py        # 单独部署/回退 6.1 RKNPU 模块
    ├── install-kernel61-modules.py # 原子部署 6.1 模块、v4l_id、sntp-sync 与启动脚本
    └── deploy-run.sh             # 一键交叉编译并通过 ADB over TCP/IP 推到真机运行
```

---

## 快速上手（Fedora 原生编译）

```bash
# 1. 安装 Fedora 宿主机依赖（首次运行）
./scripts/install-fedora-deps.sh

# 2. 拉取开源 RV1106 SDK（首次运行）
./scripts/fetch-sdk.sh

# 3. 全量编译 128MB SPI NAND 版本（与 IDO-EVB1106-V1-D256N128-C 真机匹配，约 37MB update.img）
./scripts/build.sh spi_nand

# 或编译 eMMC / Micro-SD 与分步编译示例
./scripts/build.sh emmc            # 编译 eMMC 版本（输出至 release/emmc/）
./scripts/build.sh sd              # 编译 Micro-SD (TF 卡) 启动版本
./scripts/build.sh spi_nand kernel # 仅重编内核与 DTB
./scripts/build.sh spi_nand uboot  # 仅重编 U-Boot
./scripts/build.sh spi_nand clean  # 清理构建产物

# 4. 交叉编译并一键部署板端自检程序（默认 ADB_TARGET=192.168.6.110:5555）
./scripts/deploy-run.sh apps/board-probe
ADB_TARGET=<板子IP>:5555 ./scripts/deploy-run.sh apps/board-probe -- --version
```

编译产物位于 `release/<medium>/`，包含完整一键烧录包 `update.img` 以及各分区镜像（`download.bin`、`idblock.img`、`uboot.img`、`env.img`、`boot.img`、`oem.img`、`userdata.img`、`rootfs.img`）。其中 `spi_nand` 实测分区大小完全匹配 128MB SPI NAND：`boot.img` 3.6M (< 8M)、`rootfs.img` 18M (< 32M)、`oem.img` 13M (< 56M)、`userdata.img` 1.9M (< 8M)、`update.img` 37M。

---

## Fedora 45 原生适配说明

| Fedora 45 变更 | 影响环节 | 本仓库解决方式 |
| :--- | :--- | :--- |
| 无 `dpkg` | `project/build.sh` 依赖检查 | `board/ido-evb1106-v1/host/build-depend-tools.txt` 改为跨发行版工具与 `gcc -m32` 实测 |
| OpenSSL 4.0 移除 `ENGINE_*` | Linux 5.10 `scripts/extract-cert` / `sign-file` | `board/ido-evb1106-v1/patches/0001-kernel-openssl4-compat.patch` |
| `wget2` 移除 `--passive-ftp` | Buildroot 2023.02 源码下载 | `board/ido-evb1106-v1/host/wrappers/wget` 过滤该参数 |
| GCC 16 默认 C23 + permerror | Buildroot `host-m4` 等旧 C 宿主机工具 | `board/ido-evb1106-v1/host/wrappers/gcc`（仅作用于宿主机 C 编译，不影响交叉编译器） |
| CMake 4 移除 `< 3.5` 兼容 | Buildroot `unzip` 等旧 CMake 包 | `scripts/build.sh` 自动导出 `CMAKE_POLICY_VERSION_MINIMUM=3.5` |

---

## 硬件适配状态与注意事项

### 已适配（已与 `IDO-EVB1106-V1-D256N128-C` 真机出厂设备树对齐）
- **调试串口**：`UART2_M1`（`GPIO1_B2/B3`，`fiq_debugger`，波特率 `115200`）
- **存储介质**：
  - SPI NAND（`&sfc`）：精确对齐真机 128MB 分区 `256K(env),1M@256K(idblock),1M(uboot),8M(boot),32M(rootfs),56M(oem),8M(userdata)` 与精简 Buildroot (`ido_evb1106_nand_defconfig`)
  - eMMC（`&emmc`）与 Micro-SD 卡槽 J15（`&sdmmc`，带 `vcc3v3_sd` `GPIO0_A0` 供电使能与 idle pinctrl）
- **底板供电与状态灯（`gpio-leds`）**：`work-sys`（`GPIO0_A2`）、`led_spd`（`GPIO0_A3`）、`led_link`（`GPIO0_A4`）、`lte_rst`（`GPIO1_B0`）、`lte_wifi_pwr`（`GPIO4_C1`，默认开启）
- **有线网络**：内置 10/100M FEPHY（`&gmac`，默认 DHCP）
- **USB 2.0 OTG**：`dr_mode = "otg"`（自动在 Type-C Device/ADB 与板载 USB HUB Host 之间切换；注意 Type-C 插入时 USB-A、Wi-Fi 与 4G 均被硬件切换断开）
- **AI NPU & 视频编码**：`rknpu.ko`、`rga2`、`rkvenc`、`rkisp`、`rkcif`
- **双路 MIPI CSI `IMX415`**：2×2-Lane（`csi2_dphy1` + `csi2_dphy2`）；CSI0 挂 `I2C4_M2`（`0x1a`，`reset=GPIO1_A0`, `power=GPIO3_C5`），CSI1 挂 `I2C3_M2`（`0x1a`，`reset=GPIO1_A1`, `power=GPIO3_D3`）；内核同时保留 `gc2093.ko` 支持（原厂出厂默认配置为 `GC2093` `0x37`）
- **音频**：内置 `ACODEC` + `I2S0`（`pa-ctl-gpios = GPIO1_B1`、`acodec,micbias`、`init-mic-gain = 0x22`，默认双路差分 MIC `DiffadcLR` + 单声道 LINEOUT）
- **可选 RGB565 屏**：DTSI 中以 `status = "disabled"` 沉淀 1024×600 50MHz 时序节点，默认不占用 40-pin 扩展排针 J12
- **4G 模块（ML307R-DC）**：内核已开启 `USB_NET_CDCETHER`、`USB_SERIAL_OPTION`、`USB_ACM`、`PPP`
- **电源与 PMIC 保护**：保留 `I2C1_M0`（`0x6C/0x6D`）供核心板内部 PMIC 独占，不在内核中复用 `i2c1` 或 `pwm0`
- **默认登录**：`root` / `luckfox`（沿用上游 `overlay-luckfox-buildroot-shadow`，支持串口与 SSH 登录）

### 尚未包含 / 需后续补充
- **WS73V100 Wi-Fi 6 / BLE / 星闪（SLE）驱动**：属于海思/触觉智能专有驱动包（真机出厂位于 `/oem/usr/ko/{plat_soc,wifi_soc,ble_soc,sle_soc}.ko`），不包含在开源 `luckfox-pico` SDK 中；需从官方网盘获取驱动源码/固件后集成到 `board/ido-evb1106-v1/`。
- **心跳灯驱动开关**：若自编内核需 `work-sys` 自动按 `heartbeat` 闪烁，可在 `rv1106-ido-evb1106.config` 中追加 `CONFIG_LEDS_TRIGGER_HEARTBEAT=y`。

---

## 如何分辨板载是 eMMC 还是 SPI NAND
1. **看核心板丝印 / 芯片封装**（对照 `docs/hardware/IDO-SOM1106-S1_核心板规格书.pdf` 第 4 页与第 11 页）：eMMC 为较大的 BGA 方形芯片（8GB），SPI NAND 为较小的 8-pin WSON/SOP 芯片（128/256/512MB）；包装标签型号含 `E8` 为 eMMC，含 `N128`/`N256`/`N512` 为 NAND。
2. **插 Type-C 进 Loader 模式查**：按住背面 `Recovery` 键上电，在主机用瑞芯微 `upgrade_tool` / `RKDevTool` 读取 Flash 信息即可直接看到 eMMC 或 SPI NAND 容量。
