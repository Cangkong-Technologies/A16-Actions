# A16 渲染与 VirtIO 输出实验

**状态**　源码原型，尚未在 macOS 编译、装载或实测。目标是单颗 A16 PF、macOS 15.5+ 或 26、2560×1440、60 Hz。没有改动 PVE、QEMU、虚拟机配置或 EFI。保留已有的可用系统和 SSH 通路，仅在可回滚的测试克隆中试验。

## 选择与源码

- [NullMoth v3.4.1](https://github.com/nullmoth/nvidia-macos-driver/tree/f2ca179bedcfb96eeff35aec2947648a434850c2) 与 [laapiece/VirtioGPU](https://github.com/laapiece/VirtioGPU/tree/d8cfd502984ed91ec5e1a6b8ae193d61f5939967) 分别在 NullMoth、VirtioGPU 两个目录。工作分支均为 a16-virtio-phase1。压缩包只含源码和测试，省略 .git。
- 两份 NVIDIA PCI 匹配表按厂商和 03 大类匹配，涵盖 A16 的 0302。保留真实设备身份，核对单颗 PF 的 10de:25b6 和子系统，未仿冒 RTX 3050。这个匹配并不能保证 GSP 和 KAPI 成功初始化。
- 原版 VirtioGPU 的复制循环依赖 1080p BAR0。原版 NVRMFB 在 getDisplays 返回空或没有已连接显示器时退出。NVAccel 的显存申请和 RM 句柄查询又依赖 NVIDIA 主显示头。仅放开 PCI ID 或改分辨率无法消除这些依赖。

## 三个组件

1. [NVRMFB](NullMoth/kexts/NVRMFB/fb/nvrm-fb.cpp) 新增 NMVirtioRender，在 NVRMDisplay 的 0 号节点上取得 KAPI 设备，复用原分配器的 BAR1 信息、显存申请、释放和句柄查询。它不向 WindowServer 注册实体屏，不枚举连接器。依赖 NVRM 发布 display nub、KAPI 支持无显示分配，以及未启动为实体屏的分配器能独立工作。任何一项失败都可能需要继续拆分 RM 和 NVKMS。
2. [NVAccel](NullMoth/kexts/NVRM/accel/nvrm-accel.cpp) 先读 nmhybrid，再监听服务。等 NMVirtioRender 和带标记的 NMGopFB 都出现，才把 0x10 置入已发布掩码。只将 head 4 交给显示管线，显存请求单独路由。performTransaction 沿用 IOSurface 就绪检查，把可读合成帧同步交给 [像素转换](NullMoth/kexts/NVRM/accel/nm_virtio_frame.h)，支持 BGRA、l10r 和 RGhA，输出 8 位 BGRX。
3. [NMGopFB](NullMoth/kexts/NMGopFB/gopfb.cpp) 的专用构建只接管 1af4:1050。复用 [VirtioGPU 的 2D 队列](VirtioGPU/src/VirtioGPUDevice.cpp)，[输出线程](VirtioGPU/src/NMScanout.hpp) 每个软件 VBL 最多取一次最新快照，串行执行 TRANSFER_TO_HOST_2D、RESOURCE_FLUSH 到 scanout 0。在收到第一幅合成帧之前同步软件屏幕，之后无新帧则跳过。超时或设备错误会停止提交。没有改宿主端，不涉及视频编解码、VirGL、DMA 跨卡共享或零拷贝。

**容量和延迟**　每帧 14.0625 MiB，60 帧每秒的单向像素量约 885 MB/s。两次整帧复制的读写合计约 3.54 GB/s，另有 QEMU 和 VNC 开销。实际 PCIe 流量取决于 IOSurface 所在内存。每帧预算 16.67 ms，等待下一次 VBL 还会增加延迟。当前要在客户机 4 GiB 以下申请两块各 14.0625 MiB 的连续内存。碎片化、BAR1 映射、颜色转换和 VNC 编码都可能限制结果。

## 构建和回滚

在 macOS 上解压源码包，进入包含 build-phase1.sh 的目录。用完整 Xcode 和带 Kernel.framework 头文件的 SDK，按 [上游构建说明](NullMoth/README.md) 准备 620.70.06 的 OGKM，NVAccel 需要其 Darwin 编译记录。示例路径需换成实际路径。

```bash
xcrun clang++ -std=c++17 -O2 test-phase1.cpp -o /tmp/test-phase1 && /tmp/test-phase1
bash build-phase1.sh panel
export OGKM="$HOME/open-gpu-kernel-modules"
bash build-phase1.sh
```

panel 只构建输出模块。完整脚本在新目录生成 panel/NMGopFB.kext、render/NVRMFB.kext 和 accel/{15,26}/NVAccel.kext。三者都是实验构建，未签名，脚本不安装。与同版本 NullMoth 的 NVRM、固件、Metal 插件等配套，用目标系统对应的 NVAccel。同一包标识只保留一个版本，不同时加载原版 NMGopFB、独立 VirtioGPU.kext 或 NMIntelFB。不要直接覆盖生产 EFI。

确认虚拟机已有标准 VirtIO GPU 2D 设备，通常为 vga: virtio，客户机实际 ID 以 1af4:1050 为准。只直通一颗 A16，保留 VirtIO 作为启动显示，勿将直通卡设为主 VGA。若当前是 std 或 QXL，这版不会接管，需在测试克隆中另选显示设备。建议先单独用原版驱动和 a16-metal.swift 验证 A16 基线。

测试克隆沿用上游已验证的启动环境，合并下面的参数，去除重复项。nvfbheads=1 只请求一个 NVRMDisplay 节点，head 4 属于 NVAccel 的逻辑槽，无需五颗 GPU。实验路径对启用这些参数的 NVIDIA 设备生效，限单卡测试。

```text
nvfb=1 nvaccel=1 nvfbheads=1 -nvkmsnosmooth -nvrmnoflip nmhybrid=1 nmvirtio=1
```

可加 nmv1080=1 降至 1920×1080 排查。黑屏优先从保留的 EFI 或快照回滚。-nmgopfboff 禁用实验桥，-nvoff 关闭 NVIDIA 驱动。移除实验参数并还原原版组件。不要在线卸载、热拔、睡眠唤醒或迁移，尚未实现这些场景的完整设备生命周期。

## 验收顺序

```bash
ioreg -r -c NMVirtioRender -l -d 1
ioreg -r -c NMGopFB -l -d 1 | grep -E 'NMVirtio|IOFBDependent'
sysctl debug.nvaccel_heads_published debug.nvaccel_heads_registered debug.nvaccel_heads_piped
sysctl debug.nvaccelfb debug.nvaccel_iop debug.nvaccel_headless debug.nvaccel_vm_alloc debug.nvaccel_vm_refused
sysctl debug.nvaccel_iop_ok_h4 debug.nmhybrid_frames
xcrun swift a16-metal.swift --test
python3 measure-phase1.py
```

| 观察 | 判断 |
|---|---|
| 只有 NMVirtioTransfers 增长 | 软件图像能传输，仍未证明 NVIDIA 参与 |
| 无 NMVirtioRender | 查 GSP、NVRMDisplay、BAR1、KAPI allocateDevice 日志，先排渲染端 |
| 无 NMVirtioOutputV1 | 查 PCI ID、组件冲突、连续内存与 virtqueue 初始化 |
| 三个掩码都含 16，nvaccelfb 和 nvaccel_iop 为 1，headless 为 0 | head 4 已接入，继续验证真实事务 |
| vm_refused 持续增加 | 检查 BAR1 与 KAPI 显存映射。Metal 计算 PASS 仅说明应用计算可用 |
| iop_ok_h4、NMVirtioSequence 和 NMVirtioFrameFlushes 同时增加 | 有显示事务且 VirtIO 已确认刷新。再核对 WindowServer 所用 GPU、GPU 负载和画面正确性 |
| NMVirtioFailed 为真 | 传输或刷新失败，采集内核日志后回滚 |

持续播放带递增帧号的 60 fps 动态画面，预热后运行测量脚本 60 秒。FrameFlushes 每 60 次更新，平均值约有 1 帧/秒的采样误差。用浏览器端录像逐帧核对不同帧号，分别记录客户机复制率、VirtIO 刷新率与 noVNC 可见帧率。固定 60 Hz 模式、VBL 次数、应用 Metal 测试都不能单独证明 2K60 桌面流畅。

## 本地验证边界

Windows 上 MSVC 已运行 test-phase1.cpp，真实像素转换和快照工作函数通过模拟设备测试。上游 test_headless_early.py、test_gopfb_wiring.py、check_accel_resolution.py 通过，构建脚本通过 Bash 语法检查。模拟测试没有运行 macOS 内核、真实队列、并发调度或 A16。未提供可直接安装的二进制文件。
