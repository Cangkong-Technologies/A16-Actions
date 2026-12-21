# A16 与 VirtIO 显示实验

PVE 上的 macOS Sequoia 15.8.4 已用单颗 NVIDIA A16 完成 WindowServer Metal 桌面合成，通过 VirtIO 2D 输出 2560×1440。开启直接 DMA 和双缓冲后，移动窗口三分钟内平均每秒完成 59.66 次 VirtIO 刷新，仍存在长帧。VNC 交付速率单独统计。直接 DMA 为实验选项，默认关闭。详见[测试记录](PHASE1.md)。

在 Actions → A16 Phase 1 → Run workflow 手动选择 all 或 panel。panel 构建 NMGopFB 和 NVRMAGDC。all 额外构建 NVRMFB 和两个版本的 NVAccel。工作流锁定上游提交和 Xcode 16.4，在 macos-15 上交叉编译 x86_64，若 runner 移除该版本需更新 DEVELOPER_DIR。

成功时从 Artifacts 下载 unsigned 压缩包，解压后执行 `tar -xzf phase1.tar.gz`，用 `shasum -a 256 -c SHA256SUMS` 核验。编译错误见 A16-build-logs 和工作流日志。产物保存 7 天。仅执行手动构建，未配置发布、签名、安装或远程部署。

这些是实验组件，需配套 NullMoth v3.4.1。编译通过不代表能加载、识别 A16 或达到 2K60。详见 PHASE1.md。

上游 [NullMoth](https://github.com/nullmoth/nvidia-macos-driver) 对应代码受 PolyForm Noncommercial 1.0.0 约束。Required Notice: Copyright (c) 2026 NullMoth Systems (https://nullmothsystems.com)。[VirtioGPU](https://github.com/laapiece/VirtioGPU) 采用 MIT 许可。详见 [licenses](licenses)。
