# AGENTS.md — RV1106 / IDO-EVB1106-V1 仓库维护约定

## 仓库原则
- **板级适配与上游 SDK 解耦**：所有自定义 DTS、内核 config fragment、BoardConfig、rootfs overlay、宿主机兼容 wrapper 和 SDK 补丁一律维护在 `board/ido-evb1106-v1/` 与 `scripts/` 中，**不要直接修改 `sdk/luckfox-pico/` 后忘记回写到 `board/ido-evb1106-v1/`**。
- **Fedora 原生优先**：本仓库默认面向 Fedora（当前验证环境：Fedora 45 / GCC 16 / OpenSSL 4.0 / CMake 4 / wget2）原生编译，不引入 Ubuntu 容器依赖。
- **保护核心板 PMIC 总线**：`I2C1_M0`（`GPIO0_A5/A6`，地址 `0x6C/0x6D`）为核心板内部 PMIC 专用，禁止在 DTS 中启用 `i2c1` 或将其引脚复用为其他功能。

## 常用验证命令
- 同步板级文件、Buildroot defconfig 与幂等补丁：`./scripts/apply-board.sh`
- 全量编译 128MB SPI NAND 固件：`./scripts/build.sh spi_nand`
- 全量编译 eMMC 固件：`./scripts/build.sh emmc`
- 单独编译内核与 DTB：`./scripts/build.sh spi_nand kernel`
- 单独编译 U-Boot：`./scripts/build.sh spi_nand uboot`
- 交叉编译并在真机运行自检程序：`./scripts/deploy-run.sh apps/board-probe`
- 验证全部三份 DTS 编译：
  ```bash
  make O="$(pwd)/sdk/luckfox-pico/sysdrv/source/objs_kernel" \
       -C sdk/luckfox-pico/sysdrv/source/kernel ARCH=arm \
       CROSS_COMPILE="$(pwd)/sdk/luckfox-pico/tools/linux/toolchain/arm-rockchip830-linux-uclibcgnueabihf/bin/arm-rockchip830-linux-uclibcgnueabihf-" \
       rv1106-ido-evb1106-v1-emmc.dtb rv1106-ido-evb1106-v1-spi-nand.dtb rv1106-ido-evb1106-v1-sd.dtb
  ```

## 提交规范
- `sdk/`、`release/`、`output/` 以及大体积归档文件（`*.zip`、`*.img`、`*.bin`）均在 `.gitignore` 中排除，提交前检查 `git status` 与 `git diff --check`。
- 不在 Git 中提交明文 Wi-Fi 密码或个人凭据。
