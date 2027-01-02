# IDO-EVB1106-V1 (RV1106) Linux BSP & 原生 Fedora 构建仓库

本仓库维护 **触觉智能 IDO-EVB1106-V1** 开发板（核心板 **IDO-SOM1106-S1**，主控瑞芯微 **RV1106**）的开源 **Linux 5.10 + Buildroot** 板级适配层、独立的 **Linux 6.1.172 内核与驱动部署工具链**，以及 **Fedora 45 原生编译适配**（GCC 16 / OpenSSL 4.0 / CMake 4 / wget2），无需 Ubuntu 虚拟机或容器即可在本机完成构建与真机部署。

> 上游基础 SDK 采用开源 [LuckfoxTECH/luckfox-pico](https://github.com/LuckfoxTECH/luckfox-pico)（通过 `scripts/fetch-sdk.sh` 拉取到 `sdk/luckfox-pico/`）；Linux 6.1 内核树位于 `sdk/kernel-6.1/`（`rockchip-linux/kernel` `develop-6.1`）。两者均在 `.gitignore` 中排除，不直接提交进仓库。

---

## 目录结构

```text
.
├── apps/
│   ├── acodec-init/    # 零外部依赖 RV1106 ACODEC 双麦 ALSA 控制初始化工具
│   ├── board-probe/    # RV1106 uClibc 交叉编译自检应用模板（零警告）
│   ├── pawn-proto/     # 棋子控制协议、鉴权/隐私状态机薄库、CLI 与单元测试（#15）
│   ├── rknn-check/     # RKNN Runtime 2.3.2 隔离加载与 NPU 回归检查工具
│   ├── robot-check/    # PREEMPT/HRTIMER/WDT/UART4/SPI0/PWM2 硬件自检工具
│   ├── sntp-sync/      # 零外部依赖 uClibc SNTPv4 校时客户端（~9.4 KiB）
│   └── v4l-id/         # 精简 udev V4L2 设备识别工具（~5.3 KiB）
├── board/ido-evb1106-v1/
│   ├── buildroot/      # 128MB SPI NAND 精简 Buildroot defconfig
│   ├── configs/        # 三套 BoardConfig（eMMC / SPI NAND / Micro-SD）
│   ├── dts/            # 公共 DTSI（双路 IMX415）与三种介质 DTS
│   ├── host/           # Fedora 45 跨发行版依赖检查与 gcc/wget2 兼容 wrapper
│   ├── kernel/         # 内核增量配置与 Linux 6.1 迁移文档（rknpu61.md / kernel61-migration.md）
│   ├── overlay/        # 精简 rootfs 覆盖层（hostname、sshd、双 MIC ACODEC、WS73V100、RTC/SNTP）
│   └── patches/        # 幂等补丁（5.10 OpenSSL 4.0 兼容、6.1 RKNPU 固定时钟）
├── docs/
│   ├── hardware/                       # 规格书、硬件设计指南、核心板 PINOUT 表
│   ├── manuals/                        # 官方 Linux 开发/使用、NPU、星闪手册
│   ├── hardware-interface-contract.md  # EVB/定制底板硬件接口契约草案（#14）
│   ├── power-budget-template.md        # 分模块功耗实测与 6 小时续航评估模板（#13）
│   └── spi-nand-ota-recovery.md        # 128MB SPI NAND 只读 rootfs 与恢复流程（#16）
└── scripts/
    ├── install-fedora-deps.sh      # 安装 Fedora 原生编译依赖
    ├── fetch-sdk.sh                # 拉取开源 luckfox-pico SDK
    ├── apply-board.sh              # 将板级适配层、defconfig 与补丁同步进 SDK
    ├── build.sh                    # 一键原生编译 5.10 固件并归档镜像到 release/<medium>/
    ├── build-kernel61.sh           # 独立编译 Linux 6.1.172（PREEMPT/HRTIMER/MPP）内核、DTB、模块与 boot.img
    ├── build-mpp-rv1106.sh         # 交叉编译开源 rockchip-linux/mpp（RV1106 VEPU540C + CMA）
    ├── install-rknpu61.py          # 单独部署/回退 6.1 RKNPU 模块
    ├── install-kernel61-modules.py # 原子部署 6.1 全部模块、工具、RKNN 2.3.2 与启动脚本
    ├── power-profile.sh            # 板端功耗采样与可逆静默模式辅助脚本（#13，默认 dry-run）
    ├── prepare-trial-overlay.sh    # 试用版 Buildroot 安全加固 overlay 暂存生成脚本（#16，默认 dry-run）
    └── deploy-run.sh               # 一键交叉编译并通过 ADB over TCP/IP 推到真机运行
```

---

## 快速上手

### 1. 5.10 全量固件编译（Fedora 45 原生）

```bash
# 安装宿主机依赖并拉取上游 SDK（首次运行）
./scripts/install-fedora-deps.sh
./scripts/fetch-sdk.sh

# 全量编译 128MB SPI NAND 版本（与 IDO-EVB1106-V1-D256N128-C 匹配，约 37MB update.img）
./scripts/build.sh spi_nand

# 其他介质与分步编译
./scripts/build.sh emmc            # eMMC 版本（输出至 release/emmc/）
./scripts/build.sh sd              # Micro-SD 启动版本
./scripts/build.sh spi_nand kernel # 仅重编 5.10 内核与 DTB
./scripts/build.sh spi_nand uboot  # 仅重编 U-Boot
./scripts/build.sh spi_nand clean  # 清理构建产物
```

编译产物位于 `release/<medium>/`，包含一键烧录包 `update.img` 及各分区镜像。`spi_nand` 实测大小匹配 128MB SPI NAND：`boot.img` 3.6M (< 8M)、`rootfs.img` 18M (< 32M)、`oem.img` 13M (< 56M)、`userdata.img` 1.9M (< 8M)、`update.img` 37M。

### 2. Linux 6.1.172 内核编译与真机持久化部署

```bash
# 克隆 6.1 内核树（首次运行，默认锁定已验证 commit 77168c8d5ab82399f65a80e9f807b50ba37cf483）
KERNEL61_SHA="${KERNEL61_SHA:-77168c8d5ab82399f65a80e9f807b50ba37cf483}"
mkdir -p sdk/kernel-6.1 && git -C sdk/kernel-6.1 init && \
  git -C sdk/kernel-6.1 remote add origin https://github.com/rockchip-linux/kernel.git && \
  git -C sdk/kernel-6.1 fetch --depth 1 origin "${KERNEL61_SHA}" && \
  git -C sdk/kernel-6.1 checkout --detach FETCH_HEAD

# 编译 6.1.172 zImage、三份 DTB、模块及 SPI NAND FIT boot.img（产物在 release/spi_nand-k61/）
./scripts/build-kernel61.sh all
./scripts/build-kernel61.sh modules_install

# 交叉编译板端工具（SNTP 校时与 udev v4l_id）
make -C apps/sntp-sync
make -C apps/v4l-id

# 预检并原子部署 6.1 模块（安装至 /lib/modules/6.1.172/，不向 /oem 写入大文件，自动备份并保留 5.10 回退）
./scripts/install-kernel61-modules.py kunrv --dry-run
./scripts/install-kernel61-modules.py kunrv --clean-staging

# 如需还原原厂 5.10 启动脚本
./scripts/install-kernel61-modules.py kunrv --restore
```

详细技术说明见 [board/ido-evb1106-v1/kernel/rknpu61.md](board/ido-evb1106-v1/kernel/rknpu61.md) 与 [board/ido-evb1106-v1/kernel/kernel61-migration.md](board/ido-evb1106-v1/kernel/kernel61-migration.md)。

### 3. 交叉编译板端自检程序

```bash
./scripts/deploy-run.sh apps/board-probe
ADB_TARGET=<板子IP>:5555 ./scripts/deploy-run.sh apps/board-probe -- --version
```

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

## 硬件适配与 6.1 迁移状态

### 已适配并真机验证
- **调试串口**：`UART2_M1`（`GPIO1_B2/B3`，`fiq_debugger`，波特率 `115200`）
- **存储介质**：
  - SPI NAND（`&sfc`）：精确对齐真机 128MB 分区 `256K(env),1M@256K(idblock),1M(uboot),8M(boot),32M(rootfs),56M(oem),8M(userdata)` 与精简 Buildroot (`ido_evb1106_nand_defconfig`)；6.1 模块统一收口至 `/lib/modules/6.1.172/`，避免占用 `/oem`
  - eMMC（`&emmc`）与 Micro-SD 卡槽 J15（`&sdmmc`，带 `vcc3v3_sd` `GPIO0_A0` 供电使能与 idle pinctrl，支持热插拔自动挂载 `/mnt/sdcard`）
- **底板供电与状态灯（`gpio-leds`）**：已开启 `CONFIG_LEDS_GPIO` 与 `CONFIG_LEDS_TRIGGER_HEARTBEAT`，驱动 `work-sys`（`GPIO0_A2` 心跳灯）、`led_spd`（`GPIO0_A3`）、`led_link`（`GPIO0_A4`）、`lte_rst`（`GPIO1_B0`）、`lte_wifi_pwr`（`GPIO4_C1`，默认开启）
- **有线网络**：内置 10/100M FEPHY（`&gmac`，默认 DHCP）
- **系统时钟与 RTC**：内置 `rockchip-rtc`（`/dev/rtc0`）配合 `apps/sntp-sync` 与 `S99rtcinit`，联网后向可信 NTP 校时并回写 RTC，离线不覆写运行中时钟
- **USB 2.0 OTG**：`dr_mode = "otg"`（自动在 Type-C Device/ADB 与板载 USB HUB Host 之间切换；注意 Type-C 插入时 USB-A、Wi-Fi 与 4G 均被硬件切换断开）
- **AI NPU、视觉加速与视频编码（6.1.172 已冷启动验证）**：
  - `rknpu.ko`（v0.9.8，420 MHz 固定时钟补丁，`non-iommu`）→ `/dev/rknpu`；配套隔离部署的 RKNN Runtime `2.3.2`（`/opt/rknn-2.3.2/lib/librknnmrt.so`，不触碰 `/oem`）
  - `rk_vcodec.ko`（VEPU540C `HW_ID: 0x50603313`）→ `/dev/mpp_service` + `/dev/rk_dma_heap/rk-dma-heap-cma`，配合开源 `rockchip-linux/mpp` 实测 720p H.264 124.7 FPS / H.265 131.8 FPS（`ffmpeg` 全量解码零报错）
  - `rga3.ko`（v1.3.13，RGA2 hw `3.3.87975`）→ `/dev/rga`
  - `rve.ko`（v1.0.5）→ `/dev/rve`
  - `rk_dvbm`、`phy-rockchip-csi2-dphy*`、`video_rkcif`、`video_rkisp`、`v4l_id` 自动加载无报错
- **机器人主控实时性与 J12 外设（6.1.172 已实测通过）**：
  - 已启用 `CONFIG_PREEMPT=y`、`CONFIG_HIGH_RES_TIMERS=y`（`clock_getres = 1 ns`）、硬件看门狗 `&wdt`（`/dev/watchdog`，44s）
  - 已启用 40-pin J12 `UART4`（`/dev/ttyS4`，Pin 8/10）、`SPI0`（`/dev/spidev0.0`，Pin 19/21/23/24）与 `PWM2_M1`（`pwmchip0`，Pin 7 `GPIO2_A6`），无引脚冲突
  - 已部署 `acodec-init` + `S60micinit` 开机初始化双路差分麦克风（`DiffadcLR`、`VREFx0_975`）
- **双路 MIPI CSI `IMX415`**：2×2-Lane（`csi2_dphy1` + `csi2_dphy2`）；CSI0 挂 `I2C4_M2`（`0x1a`，`reset=GPIO1_A0`，`power=GPIO3_C5`），CSI1 挂 `I2C3_M2`（`0x1a`，`reset=GPIO1_A1`，`power=GPIO3_D3`）；内核同时保留 `gc2093.ko` 支持（原厂出厂默认配置为 `GC2093` `0x37`）
- **无线启动适配（WS73V100）**：内核已开启 `CONFIG_BT` / `CONFIG_BT_LE`，`S60wifi_init` 按内核版本和 USB 角色选择驱动（6.1 下 Type-C `device` 模式跳过加载不强切 USB，独立供电 `host` 模式加载 `/lib/modules/6.1.172/{cfg80211,ws73v100_plat,ws73v100,ble_soc,sle_soc}.ko`；5.10 保留原厂路径）
- **音频**：内置 `ACODEC` + `I2S0`（`pa-ctl-gpios = GPIO1_B1`、`acodec,micbias`、`init-mic-gain = 0x22`，默认双路差分 MIC `DiffadcLR` + 单声道 LINEOUT）
- **可选 RGB565 屏**：DTSI 中以 `status = "disabled"` 沉淀 1024×600 50MHz 时序节点，默认不占用 40-pin 扩展排针 J12
- **4G 模块（ML307R-DC）**：内核已开启 `USB_NET_CDCETHER`、`USB_SERIAL_OPTION`、`USB_ACM`、`PPP`
- **电源与 PMIC 保护**：保留 `I2C1_M0`（`0x6C/0x6D`）供核心板内部 PMIC 独占，不在内核中复用 `i2c1` 或 `pwm0`
- **默认登录**：`root` / `luckfox`（沿用上游 `overlay-luckfox-buildroot-shadow`，支持串口与 SSH 登录）

### 已知限制与待推进项（详见 GitHub Issues）
- **硬件短路风险：22-Pin 幸狐 `IMX415-98` 模组（#12，关联 #6）**：`IDO-EVB1106-V1` 24/32-Pin CSI 接口与幸狐 22-Pin 模组线序不兼容，直接插接可能导致 `1.8V <-> GND` 短路，**严禁直插**；`IMX415` 实体模组探测（#6）待更换兼容模组或转接板后现场验证取帧。
- **WS73V100 独立供电实测（#7）**：专有驱动源码（`sdk/ws73v100-wifi/`）不提交进本仓库；6.1 驱动（已对齐 `PREEMPT` vermagic）与 `S60wifi_init` 已部署。当前仅使用 Type-C 单线供电（`usb_mode=device`，硬件断开 USB Host），待备齐 9–30V DC-IN 独立供电并拔出 Type-C 后实测 USB Host 枚举与联网。
- **功耗实测与 6 小时续航评估（#13）**：`scripts/power-profile.sh`（默认 `dry-run`）与 `docs/power-budget-template.md` 已就绪并在真机完成状态/采样验证，待外接功率计补齐真实电流/功耗/电池参数。
- **EVB / 定制底板硬件接口契约（#14）**：`docs/hardware-interface-contract.md` 已与仓库 `.dtsi` 及 `IDO-SOM1106-S1_PINOUT.xlsx` 交叉核对；定制底板 `RV1106G3` PCB1 侧未在本仓库出现的引脚仍标注 `[TBD]`，待核对原理图。
- **控制协议与安全状态机（#15）**：`apps/pawn-proto/` 薄库、CLI 与宿主机单元测试已通过（ARM uClibc 交叉编译零警告，并在真机通过未配对拒绝与状态查询验证）；待与手机 App 对齐错误码并接入实际硬件执行器。
- **只读 rootfs、试用版加固与恢复流程（#16）**：`scripts/prepare-trial-overlay.sh`（默认 `dry-run`）与 `docs/spi-nand-ota-recovery.md` 已落地，待在物理开发板完成只读 rootfs 切换与恢复实测。

---

## 如何分辨板载是 eMMC 还是 SPI NAND
1. **看核心板丝印 / 芯片封装**（对照 `docs/hardware/IDO-SOM1106-S1_核心板规格书.pdf` 第 4 页与第 11 页）：eMMC 为较大的 BGA 方形芯片（8GB），SPI NAND 为较小的 8-pin WSON/SOP 芯片（128/256/512MB）；包装标签型号含 `E8` 为 eMMC，含 `N128`/`N256`/`N512` 为 NAND。
2. **插 Type-C 进 Loader 模式查**：按住背面 `Recovery` 键上电，在主机用瑞芯微 `upgrade_tool` / `RKDevTool` 读取 Flash 信息即可直接看到 eMMC 或 SPI NAND 容量。

---

## 开源协议（License）

- 本仓库原创的脚本、板级配置、overlay 与用户态应用（`apps/`、`scripts/`、`board/ido-evb1106-v1/` 中非第三方补丁/设备树部分）采用 **[Apache License 2.0](LICENSE)**（参考商业开源常见做法：含显式专利授权与商标保留条款）。
- Linux 内核补丁、设备树（DTS/DTSI）、上游 SDK（`luckfox-pico`、`rockchip-linux/kernel`、`rockchip-linux/mpp`）及 `docs/` 中的厂商规格书与手册，均保留其各自原权利人的许可与版权（如内核补丁与设备树沿用 GPL-2.0）。
