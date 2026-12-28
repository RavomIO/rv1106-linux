# IDO-EVB1106-V1 (RV1106) Linux BSP & 原生 Fedora 构建仓库

本仓库维护 **触觉智能 IDO-EVB1106-V1** 开发板（核心板 **IDO-SOM1106-S1**，主控瑞芯微 **RV1106**）的开源 Linux 5.10 + Buildroot 板级适配层，以及 **Fedora 45 原生编译适配**（GCC 16 / OpenSSL 4.0 / CMake 4 / wget2），无需 Ubuntu 虚拟机或容器即可直接在本机一键编出完整固件。

> 上游基础 SDK 采用开源 [LuckfoxTECH/luckfox-pico](https://github.com/LuckfoxTECH/luckfox-pico)（不直接提交进本仓库，通过 `scripts/fetch-sdk.sh` 拉取到 `sdk/luckfox-pico/`）。

---

## 目录结构

```text
.
├── board/ido-evb1106-v1/
│   ├── configs/        # 三套 BoardConfig（eMMC / SPI NAND / Micro-SD）
│   ├── dts/            # IDO-EVB1106-V1 公共 DTSI 与三种介质 DTS
│   ├── host/           # Fedora 45 跨发行版依赖检查与 gcc/wget2 兼容 wrapper
│   ├── kernel/         # 内核增量配置（GC2093、4G ML307R-DC ECM/AT、PPP）
│   ├── overlay/        # 精简 rootfs 覆盖层（hostname、sshd、双 MIC ACODEC、RTC）
│   └── patches/        # 幂等 SDK 补丁（OpenSSL 4.0 extract-cert/sign-file 兼容）
├── scripts/
│   ├── install-fedora-deps.sh  # 安装 Fedora 原生编译依赖
│   ├── fetch-sdk.sh            # 拉取开源 luckfox-pico SDK
│   ├── apply-board.sh          # 将板级适配层与补丁同步进 SDK
│   └── build.sh                # 一键原生编译并归档镜像到 release/<medium>/
├── 开发手册/            # 官方 Linux 开发/使用、NPU、星闪手册
├── IDO-EVB1106-V1-开发板规格书.pdf
├── IDO-SOM1106-S1_核心板规格书.pdf
├── IDO-SOM1106-S1_硬件设计指南.pdf
└── IDO-SOM1106-S1_PINOUT.xlsx
```

---

## 快速上手（Fedora 原生编译）

```bash
# 1. 安装 Fedora 宿主机依赖（首次运行）
./scripts/install-fedora-deps.sh

# 2. 拉取开源 RV1106 SDK（首次运行）
./scripts/fetch-sdk.sh

# 3. 全量编译 eMMC 版本（默认输出至 release/emmc/）
./scripts/build.sh emmc

# 其他介质与分步编译示例
./scripts/build.sh emmc kernel     # 仅重编内核与 DTB
./scripts/build.sh emmc uboot      # 仅重编 U-Boot
./scripts/build.sh spi_nand        # 编译 SPI NAND 版本（128MB NAND 需按需裁剪 rootfs）
./scripts/build.sh sd              # 编译 Micro-SD (TF 卡) 启动版本
./scripts/build.sh emmc clean      # 清理构建产物
```

编译产物位于 `release/<medium>/`，包含完整一键烧录包 `update.img` 以及各分区镜像（`download.bin`、`idblock.img`、`uboot.img`、`env.img`、`boot.img`、`oem.img`、`userdata.img`、`rootfs.img`）。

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

### 已适配（基于规格书与 `IDO-SOM1106-S1_PINOUT.xlsx`）
- **调试串口**：`UART2_M1`（`GPIO1_B2/B3`，`fiq_debugger`，波特率 `115200`）
- **存储介质**：eMMC（`&emmc`）、SPI NAND（`&sfc`）、Micro-SD 卡槽 J15（`&sdmmc`）
- **有线网络**：内置 10/100M FEPHY（`&gmac`，默认 DHCP）
- **USB 2.0 OTG**：`dr_mode = "otg"`（自动在 Type-C Device/ADB 与板载 USB HUB Host 之间切换；注意 Type-C 插入时 USB-A、Wi-Fi 与 4G 均被硬件切换断开）
- **AI NPU & 视频编码**：`rknpu.ko`、`rga2`、`rkvenc`、`rkisp`、`rkcif`
- **MIPI CSI0 摄像头**：默认启用 `GC2093`（`gc2093.ko` + `gc2093_SIDA209300461_60IRC_F20.json`），保留 `SC3336` 兼容节点
- **音频**：内置 `ACODEC` + `I2S0`（默认配置双路差分 MIC `DiffadcLR` + 单声道 LINEOUT）
- **4G 模块（ML307R-DC）**：内核已开启 `USB_NET_CDCETHER`、`USB_SERIAL_OPTION`、`USB_ACM`、`PPP`
- **电源与 PMIC 保护**：保留 `I2C1_M0`（`0x6C/0x6D`）供核心板内部 PMIC 独占，不在内核中复用 `i2c1` 或 `pwm0`
- **默认登录**：`root` / `luckfox`（沿用上游 `overlay-luckfox-buildroot-shadow`，支持串口与 SSH 登录）

### 尚未包含 / 需后续补充
- **WS73V100 Wi-Fi 6 / BLE / 星闪（SLE）驱动**：属于海思/触觉智能闭源或专有驱动包，不包含在开源 `luckfox-pico` SDK 中；需从官方网盘获取驱动源码/固件后放入 `board/ido-evb1106-v1/` 集成。
- **RGB LCD 屏与喇叭功放使能脚（`pa-ctl-gpios`）**：因无底板完整原理图，当前未硬编码猜测 GPIO，可在实机核对引脚后补充至 `rv1106-ido-evb1106-v1.dtsi`。
- **128MB SPI NAND 裁剪**：当前 `luckfox_pico_defconfig` 产出的 `rootfs.img`（约 195MB）面向 eMMC/SD；若你的核心板是 128MB SPI NAND，需先裁剪 Buildroot 软件包再打包 `spi_nand`。

---

## 如何分辨板载是 eMMC 还是 SPI NAND
1. **看核心板丝印 / 芯片封装**（对照 `IDO-SOM1106-S1_核心板规格书.pdf` 第 4 页与第 11 页）：eMMC 为较大的 BGA 方形芯片（8GB），SPI NAND 为较小的 8-pin WSON/SOP 芯片（128/256/512MB）；包装标签型号含 `E8` 为 eMMC，含 `N128`/`N256`/`N512` 为 NAND。
2. **插 Type-C 进 Loader 模式查**：按住背面 `Recovery` 键上电，在主机用瑞芯微 `upgrade_tool` / `RKDevTool` 读取 Flash 信息即可直接看到 eMMC 或 SPI NAND 容量。
