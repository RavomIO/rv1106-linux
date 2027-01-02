# 128MB SPI NAND 只读 rootfs、试用版安全加固与固件恢复流程

本文档对应 **Issue #16**（`feat(ota): 128MB SPI NAND 只读 rootfs、试用版安全加固与固件恢复流程`），基于本仓库当前已验证的板级配置、构建产物和脚本编写。

> **状态约定**：本文严格区分「已在仓库源码/宿主机产物核对」与「待物理开发板实测」。未经过真机执行的步骤一律标注 `[待真机验证]`，不作为已通过结论。

---

## 1. 现状与风险背景

当前 128MB SPI NAND 开发态镜像（`board/ido-evb1106-v1/configs/BoardConfig-SPI_NAND-Buildroot-IDO_EVB1106_V1-IPC.mk`）存在以下面向外部试用（如 12 人 × 4 周带回家试用）的风险：

1. **全分区可读写 UBIFS**：`rootfs`、`oem`、`userdata` 均配置为 `ubifs`（`lzo` 压缩），跑团现场突然断电或急停存在文件系统元数据/运行时写入损坏风险。
2. **默认弱口令与常驻 SSH**：沿用上游 `overlay-luckfox-buildroot-shadow` 的 `root` / `luckfox` 登录凭据，且 `board/ido-evb1106-v1/overlay/overlay-ido-evb1106-v1/etc/init.d/S50sshd` 开机无条件启动 `sshd` 并执行 `ssh-keygen -A`。
3. **缺少统一恢复手册**：目前部署回退逻辑分散在 `scripts/install-kernel61-modules.py`、`scripts/install-rknpu61.py`、`README.md` 和 `release/spi_nand/sd_update.txt` 中。

> **设计原则**：不直接修改仓库默认 `board/ido-evb1106-v1/overlay/.../S50sshd` 或 `BoardConfig-*.mk`，避免锁定开发者日常调试主机（`kunrv`）或破坏开发构建。试用加固统一通过独立 staging overlay（[scripts/prepare-trial-overlay.sh](../scripts/prepare-trial-overlay.sh)）生成。

---

## 2. 128MB SPI NAND 分区与容量核算（仓库实测）

数据来源（已在仓库核对）：
- `board/ido-evb1106-v1/configs/BoardConfig-SPI_NAND-Buildroot-IDO_EVB1106_V1-IPC.mk`：
  - `RK_PARTITION_CMD_IN_ENV="256K(env),1M@256K(idblock),1M(uboot),8M(boot),32M(rootfs),56M(oem),8M(userdata)"`
  - `RK_PARTITION_FS_TYPE_CFG=rootfs@IGNORE@ubifs,oem@/oem@ubifs,userdata@/userdata@ubifs`
  - `RK_UBIFS_COMP=lzo`
- `release/spi_nand/env.img`：`mtdparts=spi-nand0:256K(env),1M@256K(idblock),1M(uboot),8M(boot),32M(rootfs),56M(oem),8M(userdata)`
- `release/spi_nand/sd_update.txt` 与 `release/spi_nand/`、`release/spi_nand-k61/` 当前实际构建产物字节数。

| 分区 | 起始偏移 | 分配大小 (hex / MiB) | 结束偏移 | 当前镜像实测大小 | 分区占比 | 原始剩余空间 |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `env` | `0x0000000` | `0x0040000` (`0.25 MiB`) | `0x0040000` | `262,144 B` (`0.25 MiB`) | `100.0%` | `0.00 MiB` |
| `idblock` | `0x0040000` | `0x0100000` (`1.00 MiB`) | `0x0140000` | `188,416 B` (`0.18 MiB`) | `18.0%` | `0.82 MiB` |
| `uboot` | `0x0140000` | `0x0100000` (`1.00 MiB`) | `0x0240000` | `262,144 B` (`0.25 MiB`) | `25.0%` | `0.75 MiB` |
| `boot` | `0x0240000` | `0x0800000` (`8.00 MiB`) | `0x0A40000` | 5.10: `3,831,808 B` (`3.65 MiB`)<br>6.1: `3,310,080 B` (`3.16 MiB`) | `45.7%` (5.10)<br>`39.5%` (6.1) | `4.35 MiB` (5.10)<br>`4.84 MiB` (6.1) |
| `rootfs` | `0x0A40000` | `0x2000000` (`32.00 MiB`) | `0x2A40000` | `18,087,936 B` (`17.25 MiB`) | `53.9%` | `14.75 MiB` |
| `oem` | `0x2A40000` | `0x3800000` (`56.00 MiB`) | `0x6240000` | `12,845,056 B` (`12.25 MiB`) | `21.9%` | `43.75 MiB` |
| `userdata` | `0x6240000` | `0x0800000` (`8.00 MiB`) | `0x6A40000` | `1,966,080 B` (`1.88 MiB`) | `23.4%` | `6.12 MiB` |

汇总：
- **已分配分区总计**：`0x6A40000` = `111,411,200 B`（`106.25 MiB`）
- **128 MiB SPI NAND 标称容量**：`0x8000000` = `134,217,728 B`（`128.00 MiB`）
- **未分配尾部空间**：`0x15C0000` = `22,806,528 B`（**`21.75 MiB`**），用于 SPI NAND 坏块保留（BBT）与余量缓冲。

> **关键实测差异提示**：仓库精简 5.10 构建输出的 `oem.img` 仅 `12.25 MiB`，但 [board/ido-evb1106-v1/kernel/kernel61-migration.md](../board/ido-evb1106-v1/kernel/kernel61-migration.md) 记录真机 `kunrv` 当前运行系统的 `/oem` 分区已使用 **99%**（仅剩 `588 KiB`）。任何重新分区或 OTA 方案落地前，必须在目标板上执行 `cat /proc/mtd` 与 `df -h` 实测实际占用，**不得默认假设真机 `/oem` 有 `43.75 MiB` 空闲**。

---

## 3. 128MB 容量下的只读与 OTA 方案对比

| 方案 | 空间核算 | 抗断电能力 | 防变砖/回滚 | 结论与限制 |
| :--- | :--- | :--- | :--- | :--- |
| **A. 单槽只读 SquashFS `rootfs` + 可写 `userdata` + USB-C Loader / SD 恢复** | 沿用现有分区总计 `106.25 MiB`，保留 `21.75 MiB` 尾部余量；上游 SDK `BoardConfig-SPI_NAND-*.mk` 注释已列出 `nand: squashfs/ubifs`（SquashFS 实测镜像体积 `[待构建验证]`） | **高**：`rootfs` 只读挂载，断电不会损坏系统文件；可写状态收口至 `/userdata/config/*` | 依赖 USB-C Loader (`update.img`) 或 Micro-SD (`sd_update.txt`) 重刷恢复 | **试用 V1 推荐**：改动最小、坏块余量最充裕；需先核对内核 `CONFIG_SQUASHFS` 并验证只读启动及 `S45ro_mount_check` |
| **B. 双槽 A/B（`boot` + `rootfs` + `oem`）** | 仅按仓库精简 5.10 镜像估下限：`env+idblock+uboot = 2.25 MiB`，若单槽按 `boot 8M + rootfs 24M + oem 18M = 50 MiB`，双槽 `100 MiB` + `userdata 8M` = **`110.25 MiB`**，全盘仅剩 `17.75 MiB` 坏块/UBI 余量；若保留原厂大体积 `/oem` 则**物理溢出** | 中~高（若叠加只读 SquashFS） | **高**：支持槽位切换与回滚 | **当前 128MB 不可直接上全量 A/B**。仅当未来裁减/合并 `oem` 且只做 `boot+rootfs` 双槽、同时评估 SPI NAND 坏块率并实现 U-Boot `bootcount` 回滚逻辑后才可行 `[待专项评估]` |
| **C. 单槽 + 独立 `recovery` 分区** | 若从 `21.75 MiB` 尾部挤压 `recovery`（内核 + 最小 initramfs），会显著削减 SPI NAND 坏块余量；若从 `oem` 划拨则须先解决真机 `kunrv` `/oem` 99% 占用的问题 | 取决于 `rootfs` 是否改只读 | 中：可做现场卡刷/轻量修复，但不能替代 Loader 救砖 | 暂不建议在未核实坏块余量前强划 `recovery`；优先以 USB-C Loader + SD `sd_update.txt` 作为底线 |

说明：
- 仓库 `scripts/install-fedora-deps.sh` 已包含 `squashfs-tools`。
- 当前 `board/ido-evb1106-v1/configs/BoardConfig-SPI_NAND-Buildroot-IDO_EVB1106_V1-IPC.mk` 仍为 `rootfs@IGNORE@ubifs`。切换 SquashFS 时，必须在独立试用分支/配置中把 `rootfs` 改为 `squashfs` 并同步确认内核配置启用 `CONFIG_SQUASHFS`、检查 `bootargs`（当前 `env.img` 为 `ubi.mtd=4 root=ubi0:rootfs rootfstype=ubifs rk_dma_heap_cma=66M`）`[待真机验证]`。
- 若启用 6.1 模块目录 `/lib/modules/6.1.172/`，改为只读 `rootfs` 后模块也随镜像固化，无法再运行 `install-kernel61-modules.py` 直接原地覆写；届时 6.1 模块应直接打包进镜像构建流程。

---

## 4. 试用版安全加固清单与脚本用法

### 4.1 生成独立试用 overlay（不污染开发态）

使用 [scripts/prepare-trial-overlay.sh](../scripts/prepare-trial-overlay.sh) 生成独立的 staging overlay 目录（默认 dry-run，拒绝写入 `board/` 或 `sdk/` 内）：

```bash
# 1. Dry-run 预检（不写任何文件）
./scripts/prepare-trial-overlay.sh --out /tmp/rv1106-trial-overlay

# 2. 方式 A：锁定 root 密码登录（无明文密码，适合纯串口/密钥调试）
./scripts/prepare-trial-overlay.sh --apply --lock-root --out /tmp/rv1106-trial-overlay

# 3. 方式 B：从外部受控哈希文件写入 root 密码（仅接受单行 $5$/$6$/$y$ 哈希，建议 chmod 0600）
./scripts/prepare-trial-overlay.sh --apply --shadow-hash-file /path/to/root.hash --out /tmp/rv1106-trial-overlay

# 4. 方式 C：交互式运行，现场隐藏输入密码并通过 openssl passwd -6 -stdin 生成 SHA-512 哈希
./scripts/prepare-trial-overlay.sh --apply --out /tmp/rv1106-trial-overlay
```

脚本生成的文件：
- `etc/init.d/S45ro_mount_check`（`0755`）：开机检查 `/` 是否为只读挂载、验证 `/userdata` 是否以 `rw` 挂载，并在 `/userdata/config/{wifi,pairing,ssh}` 下准备可写配置目录（不向 `/` 写入）。
- `etc/init.d/S50sshd`（`0755`）：默认**不启动** `sshd`；仅当存在 `/userdata/.enable_debug_ssh` 标志文件时启动。当 `/` 只读且 `/etc/ssh` 不可写时，将主机密钥生成并存放在 `/userdata/config/ssh/`。
- `etc/shadow`（`0600`）：移除上游 `luckfox` 默认口令，替换为 `--shadow-hash-file`、交互输入生成的 `$6$` 哈希或锁定值 `!`；保留原 `shadow` 中其余系统账号行。
- `README.trial-overlay.txt`（`0644`）：说明如何在独立试用 `BoardConfig` 中追加 overlay（勿覆写 `board/ido-evb1106-v1/overlay/`）。

### 4.2 试用前安全核对清单

- [ ] 确认试用镜像未使用 `root` / `luckfox` 默认口令（`etc/shadow` 为锁定 `!` 或强哈希）。
- [ ] 确认开机默认未监听 TCP/22（`/userdata/.enable_debug_ssh` 默认不存在）。
- [ ] 现场需要临时调试 SSH 时，通过 `UART2_M1` 串口（`115200`）执行：
  ```sh
  touch /userdata/.enable_debug_ssh
  /etc/init.d/S50sshd start
  ```
  调试结束后立即关闭并清理：
  ```sh
  /etc/init.d/S50sshd stop
  rm -f /userdata/.enable_debug_ssh
  ```
- [ ] 确认仓库内无明文 Wi-Fi 密码、SSH 私钥、签名私钥或密码哈希文件。
- [ ] 确认可写业务数据（Wi-Fi 配置、BLE 配对、运行时日志）仅落在 `/userdata/config/`，不依赖向 `/` 或已近满的 `/oem` 写入。
- [ ] `[待真机验证]` 在实机启动时确认 `S45ro_mount_check`、`S50sshd` 与现有 `S60micinit`、`S60wifi_init`、`S99rtcinit` 启动顺序无冲突。

---

## 5. 可复现的固件恢复与回退流程

### 路径 1：Linux 6.1 模块/启动脚本原子回退至原厂 5.10（脚本能力已在仓库核对）

若只是 6.1 驱动或启动脚本异常（系统仍可通过 SSH/串口访问）：

```bash
# 预检将还原的 /oem/usr/ko/insmod_ko.sh 与 /etc/init.d/S60wifi_init
./scripts/install-kernel61-modules.py kunrv --dry-run --restore

# 执行原子回退（被覆盖文件自动备份至 output/k61-backups/<timestamp>/，回读校验后生效）
./scripts/install-kernel61-modules.py kunrv --restore
```

`install-kernel61-modules.py --restore` 的实际行为（已核对源码）：
- 移除 `/oem/usr/ko/insmod_ko.sh` 中 `# BEGIN IDO-K61-MANAGED ... # END IDO-K61-MANAGED` 区块。
- 将 `/etc/init.d/S60wifi_init` 还原为原厂加载 `/oem/usr/ko/{plat_soc,wifi_soc,ble_soc,sle_soc}.ko` 的脚本。
- 通过 `sh -n` 远程语法校验、同文件系统临时文件写入、`chmod`、回读校验后原子 `mv` 并 `sync`。
- 重启后生效（`[待真机验证：本轮未在物理板执行回退]`）。

若仅单独安装了 `rknpu.ko`（通过 `install-rknpu61.py`），对应回退命令为：

```bash
./scripts/install-rknpu61.py kunrv --dry-run --restore-loader
./scripts/install-rknpu61.py kunrv --restore-loader
```

### 路径 2：USB-C Loader 模式全量恢复（防变砖兜底，`[待真机验证]`）

适用场景：内核/根文件系统无法启动、掉电损坏、错误刷入分区导致变砖。

依据 `README.md` 与瑞芯微常规流程：
1. **核对固件完整性**（宿主机执行）：
   ```bash
   ls -lh release/spi_nand/update.img
   sha256sum release/spi_nand/update.img release/spi_nand/*.img
   ```
   若使用发行包/外部归档固件，请与对应的 `.sha256` 校验文件比对一致后再烧录。
2. **进入 Loader 模式**：断开电源，按住开发板背面 `Recovery` 键，插入 USB Type-C 连接宿主机后上电。
3. **识别设备与确认介质**：在宿主机使用瑞芯微 `upgrade_tool`（Linux）或 `RKDevTool`（Windows）读取设备与 Flash 信息，确认识别为 **128MB SPI NAND**（参考 `README.md`「如何分辨板载是 eMMC 还是 SPI NAND」）。
4. **烧录全量固件**：使用 `upgrade_tool` / `RKDevTool` 刷入 `release/spi_nand/update.img`（或按第 2 节偏移刷入各分区镜像）。
   > 注：具体 `upgrade_tool` 命令行参数未在本机无真机环境下实测，请以本机安装版本 `upgrade_tool -h` 输出为准 `[待真机验证]`。
5. **硬件切换提醒**（源自 `README.md`）：Type-C 插入时，板载 USB-A、Wi-Fi 与 4G 均被硬件切换断开；恢复完成并验证基础启动后，需拔除 Type-C 并切回独立供电验证 `WS73V100` 无线与 USB Host 功能。

### 路径 3：Micro-SD 卡 U-Boot `sd_update.txt` 恢复（参数源自 `release/spi_nand/sd_update.txt`，`[待真机验证]`）

仓库构建产物 `release/spi_nand/sd_update.txt` 给出了完整的 U-Boot 分区擦写指令，逐项偏移与第 2 节完全一致：

| 镜像 | `sd_update.txt` 写入偏移 | 分区擦除长度 | 本次构建写入长度 |
| :--- | :--- | :--- | :--- |
| `env.img` | `0x0` | `0x40000` | `0x40000` |
| `idblock.img` | `0x40000` | `0x100000` | `0x2E000` |
| `uboot.img` | `0x140000` | `0x100000` | `0x40000` |
| `boot.img` | `0x240000` | `0x800000` | `0x3A7800` |
| `rootfs.img` | `0xA40000` | `0x2000000` | `0x1140000` |
| `oem.img` | `0x2A40000` | `0x3800000` | `0xC40000` |
| `userdata.img` | `0x6240000` | `0x800000` | `0x1E0000` |

> 重编固件后，镜像写入长度（`sd_update.txt` 第三列）会随新镜像变化，必须始终使用与待刷入 `.img` 同一次构建生成的 `sd_update.txt`。本路径需在插有 Micro-SD 卡的物理开发板上验证触发流程 `[待真机验证]`。

---

## 6. 物理真机验收测试矩阵（待执行）

| 验收项 | 步骤 | 预期结果 | 状态 |
| :--- | :--- | :--- | :--- |
| 分区与 `/oem` 实际占用核对 | 在目标板运行 `cat /proc/mtd` 与 `df -h` | 确认 `oem` 与 `rootfs` 真实剩余空间，修正方案选型 | `[待真机验证]` |
| SquashFS 只读 `rootfs` 启动 | 独立试用分支启用 `squashfs`，确认 `/` 为 `ro` 挂载 | 正常进系统；`S45ro_mount_check` 输出 `OK: / is mounted read-only` 并建立 `/userdata/config/*` | `[待真机验证]` |
| 连续断电重启压力测试 | 对只读 `rootfs` + 可写 `userdata` 执行多次（例如 20~50 次）突发断电再上电 | 无 `UBIFS`/文件系统损坏，配置与配对信息不丢失 | `[待真机验证]` |
| 试用安全加固验证 | 烧录挂载试用 staging overlay 的镜像，测试 SSH 与 `root` 登录 | 默认 `22` 端口未监听；`root/luckfox` 无法登录；串口创建 `/userdata/.enable_debug_ssh` 后 SSH 正常可用 | `[待真机验证]` |
| 恢复流程演练 | 分别演练 `install-kernel61-modules.py --restore`、USB-C Loader `update.img` 与 SD `sd_update.txt` | 均能完整恢复到可启动状态并通过校验 | `[待真机验证]` |
