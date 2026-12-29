# IDO-EVB1106-V1 的 Linux 6.1 RKNPU 模块

本板使用 RV1106 设备树的 420 MHz 指定时钟。设备树没有为 NPU 提供电压频率表（OPP）或独立的 `rknpu-supply`。6.1 补丁在 RV1106 没有 OPP 属性时保留指定时钟，跳过动态调频初始化。带有 OPP 表的设备仍走原有流程。无调压器时，电压状态为 `unavailable`，电压查询接口返回 `-ENODATA`。没有改动 PMIC、引脚、电压或摄像头设备树。

## 编译和安装

在 RV1106 仓库根目录执行。先准备与目标内核匹配的 Linux 6.1 构建树和配置。首次完整构建可用 `./scripts/build-kernel61.sh all`。已有对应内核的 `Module.symvers` 时运行以下命令。

```sh
./scripts/build-kernel61.sh rknpu
./scripts/install-rknpu61.py kunrv --dry-run
./scripts/install-rknpu61.py kunrv
```

构建脚本只对 `sdk/kernel-6.1` 应用 [6.1 驱动补丁](../patches/kernel61/0001-rknpu-rv1106-fixed-clock.patch)，将模块输出到 `release/spi_nand-k61/rknpu.ko`。单独构建模块不会刷写 boot 分区。安装脚本经 SSH 校验板型和模块的内核版本，把变更前的文件备份到主机 `output/rknpu-backups/`，并在每个目标文件所在的文件系统中暂存、校验和改名。

原厂开机时由 `S21appinit` 启动 `RkLunch.sh`，后者调用 `/oem/usr/ko/insmod_ko.sh`。只修改其 RKNPU 选择分支。6.1 内核按完整版本号加载 `/lib/modules/$(cat /proc/sys/kernel/osrelease)/rknpu.ko`。5.10 保留出厂模块。升级内核或重新刷写 rootfs、OEM 后应重新检查模块与脚本。

## 验证和回退

安装脚本不会热卸载驱动或主动重启。开发板正常重启后，先确认自动加载，再启动推理。

```sh
ssh kunrv 'cat /proc/sys/kernel/osrelease; ls -l /dev/rknpu; cat /proc/rknpu/version /proc/rknpu/freq; dmesg | grep -i rknpu'
```

2026-12-29 在 Linux 6.1.172 启动后约 2.31 秒加载了 v0.9.8，日志显示 `fixed NPU clock: 420000000 Hz (no OPP table)`。非 IOMMU 模式符合此设备树。重启后用临时 RKNN Runtime 2.3.2 运行 SomaCore 宽度 128 的混合推理和 YOLOv5s-ReLU 640×640 样图推理。视觉并发 300 帧约 13.19 帧/秒，CPU 的 1,137 次 50 Hz 更新均在 20 ms 内完成。这些结果只覆盖短时推理。

回退启动选择可用 `./scripts/install-rknpu61.py kunrv --restore-loader`。该命令只还原 RKNPU 加载分支，保留安装的版本化模块。恢复原厂分支后 6.1 内核会再次遇到 5.10 驱动不匹配，回到原厂内核时无需该操作。
