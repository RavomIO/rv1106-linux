# 硬件接口契约与开发板/定制底板对齐（Issue #14）

> **状态**：草案（EVB 侧已与仓库 `.dtsi` 及 `IDO-SOM1106-S1_PINOUT.xlsx` 交叉核对；定制底板 `RV1106G3` PCB1 侧所有未在本仓库出现的引脚与电路均标注为 `[TBD - 需核对 PCB1 原理图]`，**严禁推测或补填未核实引脚号**）。
>
> **关联 Issue**：`#7`（WS73V100 USB 角色与独立供电）、`#11`（实时调度/看门狗/J12/ACODEC）、`#12`（22-Pin 幸狐 `IMX415-98` 与 24/32-Pin CSI 短路风险，Refs `#6`）、`#14`（本契约）。
>
> **本仓库核对基线**：
> - `board/ido-evb1106-v1/dts/rv1106-ido-evb1106-v1.dtsi`
> - `board/ido-evb1106-v1/dts/rv1106-ido-evb1106-v1-spi-nand.dts` / `-emmc.dts` / `-sd.dts`
> - `docs/hardware/IDO-SOM1106-S1_PINOUT.xlsx`（116-Pin 核心板邮票孔定义）
> - `board/ido-evb1106-v1/overlay/overlay-ido-evb1106-v1/etc/init.d/S60wifi_init`、`S60micinit`
> - `README.md`、`AGENTS.md`

---

## 1. 已核实：`IDO-EVB1106-V1`（`IDO-SOM1106-S1`）引脚与总线分配

下表每一行均直接核对自 `rv1106-ido-evb1106-v1.dtsi` 与 `IDO-SOM1106-S1_PINOUT.xlsx`。三份介质 DTS（`spi-nand`、`emmc`、`sd`）均 `#include "rv1106-ido-evb1106-v1.dtsi"`，仅在 `chosen.bootargs`、`&sfc` 或 `&emmc` 节点上存在差异。

### 1.1 系统、调试、存储、网络、音频与板载控制

| 功能 / DTS 节点 | 信号 / GPIO | SOM Pin（BGA） | 电源域（xlsx） | 状态与说明 |
| :--- | :--- | :--- | :--- | :--- |
| 调试串口 `&fiq_debugger` | `UART2_TX_M1` / `GPIO1_B2` | 21（`F22`） | `VCCIO1 3.3V` | `okay`，115200 bps，`ttyFIQ0` |
| 调试串口 `&fiq_debugger` | `UART2_RX_M1` / `GPIO1_B3` | 22（`E22`） | `VCCIO1 3.3V` | `okay`，115200 bps，`ttyFIQ0` |
| USB 2.0 OTG `&usbdrd_dwc3` | `USB_DP` / `USB_DM` / `USB_ID` / `USB_VBUSDET` | 8 / 9 / 10 / 11（`—`） | `USB` | `dr_mode = "otg"`，经硬件切换器在 Type-C 与板载 HUB（2× Type-A + 4G `ML307R-DC` + `WS73V100`）间切换 |
| 以太网 `&gmac` | `FEPHY_RXP/RXN/TXP/TXN` | 67 / 68 / 69 / 70（`—`） | `FEPHY` | `okay`，内置 10/100M FEPHY（RJ45 `J11`） |
| 内置音频 `&acodec`（经 `&i2s0_8ch`） | `CODEC_MIC0P/0N`、`CODEC_MIC1N/1P`、`CODEC_MICBIAS`、`CODEC_LINEOUT`、`CODEC_AVSS` | 13 / 14 / 15 / 16 / 17 / 18 / 19（`—`） | `CODEC` | `okay`，`S60micinit` / `acodec-init` 配置双路差分 MIC（`DiffadcLR`、`VREFx0_975`）+ 单声道 LINEOUT |
| 音频功放使能 `&acodec` | `pa-ctl-gpios` / `GPIO1_B1` | 43（`F23`） | `VCCIO1 3.3V` | `GPIO_ACTIVE_HIGH` |
| Micro-SD 卡槽 `J15` `&sdmmc` | `SDMMC_D3` / `GPIO3_A6` | 1（`F3`） | `VCCIO4 1.8V/3.3V` | `okay`，4-bit，最高 50 MHz，`no-1-8-v` |
| Micro-SD 卡槽 `J15` `&sdmmc` | `SDMMC_DET` / `GPIO3_A1` | 109（`P5`） | `VCCIO4 1.8V/3.3V` | `okay`，检测脚 |
| Micro-SD 卡槽 `J15` `&sdmmc` | `SDMMC_D1` / `GPIO3_A2` | 110（`E3`） | `VCCIO4 1.8V/3.3V` | `okay` |
| Micro-SD 卡槽 `J15` `&sdmmc` | `SDMMC_CLK` / `GPIO3_A4` | 112（`E1`） | `VCCIO4 1.8V/3.3V` | `okay` |
| Micro-SD 卡槽 `J15` `&sdmmc` | `SDMMC_D2` / `GPIO3_A7` | 114（`D2`） | `VCCIO4 1.8V/3.3V` | `okay` |
| Micro-SD 卡槽 `J15` `&sdmmc` | `SDMMC_CMD` / `GPIO3_A5` | 115（`E2`） | `VCCIO4 1.8V/3.3V` | `okay` |
| Micro-SD 卡槽 `J15` `&sdmmc` | `SDMMC_D0` / `GPIO3_A3` | 116（`D3`） | `VCCIO4 1.8V/3.3V` | `okay` |
| SD 供电开关 `vcc3v3_sd` | `GPIO0_A0` | 30（`P22`） | `PMU 3.3V` | `GPIO_ACTIVE_HIGH`（`sdmmc_pwren`） |
| 心跳灯 `work-sys` | `GPIO0_A2` | 32（`N22`） | `PMU 3.3V` | `gpio-leds`，`heartbeat`，`default-state = "on"` |
| 网口速率灯 `led_spd` | `GPIO0_A3` | 33（`N23`） | `PMU 3.3V` | `gpio-leds`，`default-trigger = "none"` |
| 网口连接灯 `led_link` | `GPIO0_A4` | 34（`N21`） | `PMU 3.3V` | `gpio-leds`，`default-trigger = "none"` |
| 4G 复位 `lte_rst` | `GPIO1_B0` | 42（`G21`） | `VCCIO1 3.3V` | `gpio-leds`，`default-state = "off"` |
| 无线/4G 供电使能 `lte_wifi_pwr` | `GPIO4_C1`（复用 `PWM1_M1/SARADC_IN1`） | 5（`J3`） | `VCCIO2 1.8V` | `gpio-leds`，`default-state = "on"`；**1.8V 域** |
| Recovery 按键（DTS 注释） | `SARADC_IN0` / `GPIO4_C0` | 6（`J2`） | `VCCIO2 1.8V` | 低有效，用于进 Loader 烧录模式；**非急停键，1.8V 域** |
| 硬件看门狗 `&wdt` | 片内 `snps,dw-wdt @ 0xff5a0000` | — | — | `okay`，`/dev/watchdog`（6.1 实测 timeout 44 s） |
| RTC `&rtc` / SARADC `&saradc` | 片内外设 | — | `saradc` `vref = vcc_1v8` | `okay` |

> **关于 `I2S0` 邮票孔引脚（`GPIO2_A0..A5`）的核对提示**：`PINOUT.xlsx` Pin 60–65（`B14`/`C5`/`B12`/`B13`/`A11`/`A13`，`VCCIO5 1.8V/3.3V`）包含 `I2S0_LRCK`/`SCLK`/`MCLK`/`SDO3_SDI1`/`SDO0`/`SDI0` 复用，同时也是 DTS 注释中 `rgb565_pins`（`GPIO1_C0..D3, GPIO2_A0..A7`）覆盖的范围。DTS 中 `&i2s0_8ch` 为 `okay`（服务于 `acodec_sound`），但未显式引用上述外部 pinctrl；在未确认 SoC 驱动及底板走线前，**不要将 `GPIO2_A0..A5` 视作空闲 GPIO**。

### 1.2 40-Pin 扩展排针 `J12`（树莓派兼容，RGB565 默认禁用）

| J12 引脚 | DTS 节点 / 设备 | 信号 / GPIO | SOM Pin（BGA） | 电源域（xlsx） | 说明 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| Pin 3 | `&i2c0`（100 kHz） | `I2C0_SDA_M0` / `GPIO1_A4` | 41（`G22`） | `VCCIO1 3.3V` | `okay` |
| Pin 5 | `&i2c0`（100 kHz） | `I2C0_SCL_M0` / `GPIO1_A3` | 39（`H21`） | `VCCIO1 3.3V` | `okay` |
| Pin 8 | `&uart4`（`/dev/ttyS4`） | `UART4_TX_M1` / `GPIO1_C5` | 52（`B21`） | `VCCIO6 1.8V/3.3V` | `okay`（依赖 RGB565 禁用） |
| Pin 10 | `&uart4`（`/dev/ttyS4`） | `UART4_RX_M1` / `GPIO1_C4` | 53（`C20`） | `VCCIO6 1.8V/3.3V` | `okay`（依赖 RGB565 禁用） |
| Pin 19 | `&spi0`（`/dev/spidev0.0`） | `SPI0_MOSI_M0` / `GPIO1_C2` | 55（`A21`） | `VCCIO6 1.8V/3.3V` | `okay`，max 50 MHz（依赖 RGB565 禁用） |
| Pin 21 | `&spi0`（`/dev/spidev0.0`） | `SPI0_MISO_M0` / `GPIO1_C3` | 54（`A22`） | `VCCIO6 1.8V/3.3V` | `okay` |
| Pin 23 | `&spi0`（`/dev/spidev0.0`） | `SPI0_CLK_M0` / `GPIO1_C1` | 56（`B20`） | `VCCIO6 1.8V/3.3V` | `okay` |
| Pin 24 | `&spi0`（`/dev/spidev0.0`） | `SPI0_CS0_M0` / `GPIO1_C0` | 57（`A20`） | `VCCIO6 1.8V/3.3V` | `okay` |
| Pin 7 | `&pwm2`（`pwmchip0`） | `PWM2_M1` / `GPIO2_A6` | 75（`A12`） | `VCCIO5 1.8V/3.3V`（EVB 侧 DTS 注释为 `3.3V`） | `okay`，`#11` 已实测无冲突 |

> **可选 RGB565 屏（`panel` / `&rgb` / `&vop` / `&display_subsystem`）必须保持 `status = "disabled"`**：`rgb565_pins` 占用 `GPIO1_C0..D3` 与 `GPIO2_A0..A7`，一旦启用会与 `UART4_M1`、`SPI0_M0`、`PWM2_M1` 直接冲突。
>
> **DTS 注释中未启用的原厂参考脚**：原厂 `GT911` 触摸（`&i2c0@0x5d`）使用 `GPIO2_B0`（SOM Pin 73，`A14`，`VCCIO5`）复位 / `GPIO2_B1`（SOM Pin 72，`C13`，`VCCIO5`）中断；当前未在 DTS 中启用。

### 1.3 双路 MIPI CSI（2×2-Lane `IMX415`：`J14` CSI0 + `J13` CSI1）

| 通道 / DTS 节点 | 功能 | 信号 / GPIO | SOM Pin（BGA） | 电源域（xlsx） | 说明 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| CSI0（`J14`）`&i2c4` | I²C SCL（400 kHz） | `I2C4_SCL_M2` / `GPIO3_C7` | 81（`A2`） | **`VCCIO7 1.8V`** | `imx415_0@1a`，**严禁接 3.3V 上拉** |
| CSI0（`J14`）`&i2c4` | I²C SDA（400 kHz） | `I2C4_SDA_M2` / `GPIO3_D0` | 82（`B2`） | **`VCCIO7 1.8V`** | `imx415_0@1a`，**严禁接 3.3V 上拉** |
| CSI0（`J14`） | 时钟 `MCLK_REF_MIPI0` | `MIPI_CLK0_OUT` / `GPIO3_C4` | 78（`B4`） | **`VCCIO7 1.8V`** | `mipi_refclk_out0` |
| CSI0（`J14`） | 电源使能 `power-gpios` | `GPIO3_C5` | 79（`A3`） | **`VCCIO7 1.8V`** | `GPIO_ACTIVE_HIGH` |
| CSI0（`J14`） | 复位 `reset-gpios` | `GPIO1_A0` | 38（`J22`） | `VCCIO1 3.3V` | `GPIO_ACTIVE_LOW` |
| CSI1（`J13`）`&i2c3` | I²C SCL（400 kHz） | `I2C3_SCL_M2` / `GPIO3_D1` | 83（`C2`） | **`VCCIO7 1.8V`** | `imx415@1a`，**严禁接 3.3V 上拉** |
| CSI1（`J13`）`&i2c3` | I²C SDA（400 kHz） | `I2C3_SDA_M2` / `GPIO3_D2` | 84（`C3`） | **`VCCIO7 1.8V`** | `imx415@1a`，**严禁接 3.3V 上拉** |
| CSI1（`J13`） | 时钟 `MCLK_REF_MIPI1` | `MIPI_CLK1_OUT` / `GPIO3_C6` | 80（`B3`） | **`VCCIO7 1.8V`** | `mipi_refclk_out1` |
| CSI1（`J13`） | 电源使能 `power-gpios` | `GPIO3_D3` | 85（`B1`） | **`VCCIO7 1.8V`** | `GPIO_ACTIVE_HIGH` |
| CSI1（`J13`） | 复位 `reset-gpios` | `GPIO1_A1` | 40（`H23`） | `VCCIO1 3.3V` | `GPIO_ACTIVE_LOW` |
| MIPI CSI RX 差分对 | `CLK1N/P`、`D1P/N`、`CLK0P/N`、`D0N/P`、`D3N/P`、`D2P/N` | 91/92、94/95、97/98、100/101、103/104、106/107 | `B10/A9`、`A8/B8`、`B6/A6`、`B5/A5`、`B19/C10`、`B7/C7` | **`VCCIO7 1.8V`** | `PINOUT.xlsx` 标注为 `GPI3_*`；`csi2_dphy1` + `csi2_dphy2` 启用，`csi2_dphy0` 禁用 |

---

## 2. 保留 / 禁止总线与关键电气安全红线

### 2.1 严格保护：内部 PMIC 总线 `I2C1_M0`（严禁启用或复用）

- **涉及引脚**：`GPIO0_A5`（`I2C1_SCL_M0`，SOM Pin 35 / BGA `M23`，`PMU 3.3V`）与 `GPIO0_A6`（`I2C1_SDA_M0`，SOM Pin 36 / BGA `M22`，`PMU 3.3V`）。
- **器件地址**：核心板 `IDO-SOM1106-S1` 内部 PMIC（7-bit `0x36` / 8-bit `0x6C–0x6D`）。
- **硬约束**：`&i2c1` 必须保持 `status = "disabled"`，禁止在任何 DTS 或应用层代码中启用 `i2c1` 或将 `GPIO0_A5/A6` 复用为其他功能（包括 `PWM5_M0`/`PWM6_M0`/`UART1_RTS/CTS_M0`）。

### 2.2 严格保护：`PWM0`（严禁启用）

- **涉及引脚**：`&pwm0` 默认复用 `pwm0m0_pins`（`GPIO1_A2`）。经核对 `IDO-SOM1106-S1_PINOUT.xlsx`，**`GPIO1_A2` 未引出至 116-Pin 邮票孔或 40-Pin `J12` 排针**。
- **原因与硬约束**：原厂 DTB 曾从 `rv1106g-evb1-v11.dts` 继承 `pwm-regulator`（`&pwm0`，800–1000 mV，init 900 mV），而 `IDO-SOM1106-S1` 由内部 PMIC 自主管理核心电源轨；仓库 DTS 已将 `vdd_arm` 固定为 `regulator-fixed`（900 mV），**必须保持 `&pwm0` `status = "disabled"`**，避免误翻转 PWM 电源轨。
- **备注**：`pwm0m1_pins`（`GPIO1_D2`，SOM Pin 47 / BGA `C22`，DTS 注释对应 `J12 Pin 26`）当前未使用。

### 2.3 电平域混接禁令：`VCCIO7 1.8V`（及 `VCCIO2 1.8V`）

- **`VCCIO7` 固定为 `1.8V`**：包括 `I2C3_M2`（`GPIO3_D1/D2`）、`I2C4_M2`（`GPIO3_C7/D0`）、`MIPI_CLK0_OUT`/`MIPI_CLK1_OUT`（`GPIO3_C4/C6`）、CSI 电源脚（`GPIO3_C5/D3`）及全部 `MIPI_CSI_RX_*` 引脚（SOM Pin 78–85、91–107）。
- **硬约束**：**严禁将 3.3V 上拉电阻或 3.3V 推挽信号直接接入 `I2C3_M2` / `I2C4_M2` 或任何 `VCCIO7` 引脚**；若外接 3.3V 模组或传感器，必须增加 `1.8V ↔ 3.3V` 双向电平转换电路。
- **同步提示**：`VCCIO2` 同样为固定 `1.8V`（SOM Pin 5 `GPIO4_C1` / `SARADC_IN1`，SOM Pin 6 `GPIO4_C0` / `SARADC_IN0`），定制底板复用时不得直灌 3.3V。

### 2.4 摄像头接口短路危险警示（Issue #12，逐项留存）

- **手头模组（幸狐 Luckfox `IMX415-98 IR-CUT Camera`，22-Pin 树莓派 CSI 线序）**：
  - 供电：单路 `Pin 1 = +3.3V`（模组板载降压，外部 `AVDD/DVDD/DOVDD` 均为 `NC`）
  - 控制/I²C：`Pin 2 = SDA`、`Pin 3 = SCL`、`Pin 5 = IR-CUT`、`Pin 6 = GPIO-H`
  - 地线：`Pin 4 / 7 / 10 / 13 / 16 / 19 / 22 = GND`
  - MIPI：`CLK = 14/15`、`D1 = 17/18`、`D0 = 20/21`（`D2/D3 = 11/12, 8/9`）
- **开发板 `IDO-EVB1106-V1` 接口（无 22-Pin 座子）**：
  - 背面 `J14`（MIPI-CSI0）与 `J13`（MIPI-CSI1）：24-Pin 0.5 mm 抽屉上接，2-Lane MIPI，三路直供 `Pin 2 = 2.8V` / `Pin 4 = 1.8V` / `Pin 24 = 1.2V`（无 `3.3V` / `5V`），`Pin 8/9 = SDA/SCL (1.8V)`，`Pin 11/12 = D0N/P`、`Pin 14/15 = D1N/P`、`Pin 17/18 = CLKN/P`。
  - 正面 `J4`（MIPI-CSI2）：32-Pin 0.5 mm 上接，`5.0V` 供电，4-Lane 或 2+2 Lane（与 `J13/J14` 二选一）。
- **短路根因与禁令**：
  - 22-Pin 排线金手指接触 `J13` 触点后，主板 **`Pin 4 (1.8V)` 等供电脚直接顶到模组 `Pin 4 (GND)`（`1.8V <-> GND` 短路）**，触发开发板电源过流打嗝保护（红灯高速频闪、系统无法启动）。
  - **严禁将 22-Pin 幸狐 `IMX415-98` 模组再次直插主板 24-Pin `J13`/`J14` 或 32-Pin `J4`**，避免损坏模组或主板 LDO。（注：#12 记录断电拔除排线后空载重启 `kunrv` 已复核完好：`41.6°C`、`tainted=0`、`i2c-0/3/4` 及 `GPIO1_A0/A1`、`GPIO3_C5/D3` 正常。）
- **合规解决路线（二选一）**：
  1. **推荐**：采用官方适配的 24-Pin（`J13`/`J14`，如 `GC2093` 或适配 24-Pin `IMX415`）或 32-Pin（`J4`）模组（6.1.172 内核已就绪 `gc2093.ko` 与 `imx415.ko`）。
  2. **转接板**：制作 `24-Pin J13 ↔ 22-Pin 树莓派 CSI` 转接板——`J13` 的 `2.8V/1.8V/1.2V` 全悬空，从 40-Pin `J12 Pin 1 (VCC3V3)` 独立取 `3.3V` 给模组 `Pin 1`，做好 `1.8V ↔ 3.3V` I²C 电平匹配，MIPI 2-Lane 按 100Ω 差分等长重映射（`D0N/P ↔ 21/20`、`D1N/P ↔ 18/17`、`CLKN/P ↔ 15/14`）。

---

## 3. 具身可动棋子执行器 / 传感分工归属矩阵

归属分类严格划分为三类：**`RV1106 直控`**、**`外部协处理器 / 底盘 MCU`**、**`硬件直连电路`**。开发板与定制底板 `RV1106G3` PCB1 的接口对应关系分开列示。

| 子系统 / 器件 | 归属 | 原因与职责边界 | `IDO-EVB1106-V1` 验证基线 | `RV1106G3` 定制底板（PCB1） |
| :--- | :--- | :--- | :--- | :--- |
| **双轮驱动电机**（`M10` / `610` 行星减速） | **外部协处理器 / 底盘 MCU** | 电机闭环 PID、编码器测速、堵转保护及通信失联急停必须由实时 MCU 独立承担（对齐 `#11`）；RV1106 仅下发高层速度/位姿指令。 | 仅具备通信口：J12 `UART4`（`/dev/ttyS4`，Pin 8/10）或 `SPI0`（`/dev/spidev0.0`，Pin 19/21/23/24）；无电机驱动桥。 | `[TBD - 需核对 PCB1 原理图]`（确认 MCU 型号、电机驱动芯片、与 RV1106 互联总线及引脚号） |
| **4 路 `2g` 直线舵机**（头 / 手执行器） | **外部协处理器 / 底盘 MCU** | 需 4 路同步 PWM/位置插补、限位与失联回中安全态；RV1106 仅启用单路 J12 `PWM2_M1`（`GPIO2_A6`），不适合直接承载 4 路执行器。 | 仅启用 1 路通用 PWM：`PWM2_M1`（`pwmchip0`，J12 Pin 7）。 | `[TBD - 需核对 PCB1 原理图]`（确认 4 路舵机归属 MCU 通道、供电轨及软限位策略） |
| **IMU 姿态传感** | **外部协处理器 / 底盘 MCU**（推荐；若仅用于低频上层感知可由 RV1106 直读） | 若参与底盘运动闭环/防倾覆/急停判定，必须直连底盘 MCU 保证低延迟确定性；仅作非实时状态上报时可挂载 `I2C0_M0`。 | J12 `I2C0_M0`（100 kHz，`GPIO1_A3/A4`，`VCCIO1 3.3V`）未挂载 IMU。 | `[TBD - 需核对 PCB1 原理图]`（确认挂在 MCU 还是 RV1106 总线、地址、中断脚及 IO 电平） |
| **灯环 / 氛围灯效** | **外部协处理器 / 底盘 MCU**（或专用灯驱 IC） | 动画刷新、PWM/单总线时序及低功耗睡眠关断由 MCU 统一管理，避免 Linux 调度抖动造成闪烁。 | 仅板载状态灯 `gpio-leds`：`work-sys`（`GPIO0_A2`）、`led_spd`（`GPIO0_A3`）、`led_link`（`GPIO0_A4`）。 | `[TBD - 需核对 PCB1 原理图]`（确认灯珠类型、驱动接口、供电开关与引脚） |
| **蜂鸣器 / 短鸣提示** | **外部协处理器 / 底盘 MCU**（或无源扬声器走 `ACODEC`） | 关键安全告警/急停短鸣建议由 MCU 控无源/有源蜂鸣器（不依赖 Linux 启动）；语音/复杂音效走 RV1106 `ACODEC LINEOUT`。 | 无独立蜂鸣器；具备 `ACODEC LINEOUT` 单声道功放（`pa-ctl-gpios = GPIO1_B1`）及 1 路空闲 `PWM2_M1`。 | `[TBD - 需核对 PCB1 原理图]`（确认是独立蜂鸣器还是复用扬声器通道，以及对应引脚） |
| **物理暂停 / 急停 / 配对键** | **硬件直连电路**（急停断电回路）+ **MCU/RV1106 状态输入** | **硬急停必须由物理开关/硬件回路直接切断电机与舵机供电**，禁止仅依赖软件拦截；暂停/配对语义键可作为去抖输入送 MCU 或 RV1106。 | 仅 `SARADC_IN0` / `GPIO4_C0`（SOM Pin 6，`VCCIO2 1.8V`）作 `Recovery` 烧录键，无急停断电回路。 | `[TBD - 需核对 PCB1 原理图]`（确认急停是否硬件断电机电源、各按键引脚/电平与去抖电路） |
| **收音 / 镜头硬件隐私指示灯** | **硬件直连电路** | 为保证“灯灭即真断电/真静音”，隐私指示灯应直接耦合麦克风偏置/采集供电或摄像头供电使能轨（硬件级联，软件无法伪造熄灭）。 | 开发板无硬件隐私直驱灯。 | `[TBD - 需核对 PCB1 原理图]`（确认指示灯是否硬连 Mic/Cam 供电轨，或是否存在软件可旁路路径） |
| **`IMX415` 摄像头模组** | **RV1106 直控** | 直接接入 RV1106 MIPI CSI → `rkcif` → `rkisp` → `VEPU540C` / `RKNPU` 管线。 | `csi2_dphy1`/`2` + `I2C4_M2`/`I2C3_M2`（`VCCIO7 1.8V`）+ `MCLK_REF_MIPI0/1` + `reset`/`power` GPIO；**当前受 `#12` 线序短路阻塞**。 | `[TBD - 需核对 PCB1 原理图]`（确认 PCB1 摄像头座子针数/线序、供电 2.8V/1.8V/1.2V 或 3.3V、I²C 电平域及复位/使能脚） |
| **`ACODEC` 双路差分麦克风**（含单声道喇叭） | **RV1106 直控** | 使用 RV1106 片内 `ACODEC` + `i2s0_8ch`，由 `apps/acodec-init` 与 `S60micinit` 开机初始化。 | SOM Pin 13–19（`CODEC_MIC0/1`、`MICBIAS`、`LINEOUT`、`AVSS`），功放使能 `GPIO1_B1`。 | `[TBD - 需核对 PCB1 原理图]`（确认是否沿用双差分麦 + 功放使能脚，及与隐私指示灯的硬件耦合关系） |
| **`WS73V100` 无线模组（Wi-Fi / BLE / SLE）** | **RV1106 直控（USB Host）** | 在 EVB 上经板载 USB HUB 挂载于 RV1106 USB2.0 Host；专有驱动源码（`sdk/ws73v100-wifi/`）不在本仓库内。 | `lte_wifi_pwr` = `GPIO4_C1`（`VCCIO2 1.8V`）；Linux 6.1 下 `S60wifi_init` 只读 `/sys/kernel/debug/usb/ffb00000.usb/mode`：**`device` 模式跳过加载不强切 USB，`host` 模式加载模块**；受 `#7` 独立供电实测待办约束。 | `[TBD - 需核对 PCB1 原理图]`（**重要差异**：Issue `#14` 指出《03-RV1106G3底板PCB1实战复盘》未列出 `WS73V100`，需核实 PCB1 是否贴装/预留、是否改走独立 SDIO/USB 或外置无线芯片） |
| **Type-C OTG 切换与供电行为** | **硬件直连电路**（角色切换/供电路径）+ **RV1106 感知** | EVB 上 Type-C 与板载 USB HUB 共享唯一 USB2.0 OTG 控制器：插入 Type-C 后硬件切换为 Device/ADB/Loader，**导致 USB-A、`WS73V100` 与 4G `ML307R-DC` 同时被断开**。 | `dr_mode = "otg"`；独立供电需切 9–30V DC-IN 并拔出 Type-C（见 `#7`）。 | `[TBD - 需核对 PCB1 原理图]`（确认 PCB1 是否仍存在 Type-C 抢占 USB HUB 切掉无线/4G 的硬件开关、是否支持同时充电+Host/调试串口） |

---

## 4. `RV1106G3` 定制底板（PCB1）逐项核对清单

本仓库当前**不包含**《11-19 可动棋子需求会议》《12-3 Demo0.1 物料表》《03-RV1106G3底板PCB1实战复盘》原文及 PCB1 原理图/网表。合入任何定制底板 DTS 变更前，必须逐项完成下表签核：

- [ ] `[TBD - 需核对 PCB1 原理图]` **PMIC 与禁区核验**：确认 `I2C1_M0`（`GPIO0_A5/A6`，`0x6C/0x6D`）未接任何底板外设；确认 `PWM0`（`GPIO1_A2`）与 `PWM0_M1`（`GPIO1_D2`）未被误用作电源调压或外设控制。
- [ ] `[TBD - 需核对 PCB1 原理图]` **电平域核验**：确认 `VCCIO7 1.8V`（`I2C3_M2`/`I2C4_M2`、MIPI 控制与差分线）与 `VCCIO2 1.8V`（`GPIO4_C0/C1`）无 3.3V 上拉混接；确认 `VCCIO4` / `VCCIO5` / `VCCIO6` 实际供电电压（1.8V vs 3.3V）。
- [ ] `[TBD - 需核对 PCB1 原理图]` **无线模组存在性与接口**：核实 PCB1 是否包含 `WS73V100`（还是采用其他无线模组/外置方案），其供电使能脚、复位脚、以及数据通道（USB / SDIO / UART）。
- [ ] `[TBD - 需核对 PCB1 原理图]` **Type-C USB 角色与断联行为**：核实插入 Type-C 调试/充电时是否仍会硬件断开 USB Host 通道上的无线或 4G 模组；确认 `#7` 独立供电验收拓扑在 PCB1 上是否适用。
- [ ] `[TBD - 需核对 PCB1 原理图]` **底盘 MCU 选型与通信总线**：确认双轮电机（`M10` / `610` 行星减速）与 4 路 `2g` 直线舵机所连接的 MCU 型号，以及 RV1106 ↔ MCU 间使用 `UART4`、`SPI0` 还是其他通道（含电平、流控、复位/升级脚与急停反馈脚）。
- [ ] `[TBD - 需核对 PCB1 原理图]` **IMU 归属与中断**：确认 IMU 器件型号、挂载总线（MCU vs RV1106 `I2C0_M0`/其他）、I²C 地址、INT 引脚及供电电压。
- [ ] `[TBD - 需核对 PCB1 原理图]` **灯环与蜂鸣器/短鸣**：确认灯环信号引脚与供电关断控制、蜂鸣器型号（有源/无源）与驱动引脚（及是否与 `ACODEC LINEOUT` 互斥）。
- [ ] `[TBD - 需核对 PCB1 原理图]` **物理暂停/急停与配对按键**：确认硬急停开关是否物理切断执行器供电轨（而非仅接 GPIO）；确认各按键 GPIO 编号、上下拉及与 `Recovery` 键（`SARADC_IN0`/`GPIO4_C0`）是否分离。
- [ ] `[TBD - 需核对 PCB1 原理图]` **收音/镜头硬件隐私指示灯**：确认两路隐私指示灯为硬件直连驱动（耦合真实电源/偏置轨），而非纯软件 GPIO LED。
- [ ] `[TBD - 需核对 PCB1 原理图]` **摄像头座子与线序**：逐针核对 PCB1 CSI 连接器针数、供电脚电压及 I²C/MIPI 线序，杜绝 `#12` 同类 `1.8V <-> GND` 短路风险。
- [ ] `[TBD - 需核对 PCB1 原理图]` **音频通道与功放**：确认双路差分 MIC 接线、偏置电压及喇叭功放使能脚是否与 EVB（`GPIO1_B1`）一致。
- [ ] `[TBD - 需核对 PCB1 原理图]` **RGB565 屏互斥**：确认 PCB1 未占用 `GPIO1_C0..D3` / `GPIO2_A0..A7` 引出冲突外设，维持 `panel` / `&rgb` / `&vop` / `&display_subsystem` 禁用状态。

---

## 5. DTS 变更与编译验证约定

- **当前状态**：本文件仅固化接口契约与待核对清单，**本次未修改任何 DTS / 内核配置**。待第 4 节 PCB1 核对清单闭合后，若需新增 PCB1 专用 DTS 或调整 `rv1106-ido-evb1106-v1.dtsi`，必须在对应 PR 中保留 `I2C1_M0` / `PWM0` / RGB565 禁用约束，并执行以下构建验证：
  - Linux 6.1：`./scripts/build-kernel61.sh all`
  - Linux 5.10 三份 DTB（见 `AGENTS.md`）：编译 `rv1106-ido-evb1106-v1-{emmc,spi-nand,sd}.dtb` 零报错。
