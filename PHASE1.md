# A16 渲染与 VirtIO 输出实验

**状态**　Sequoia 15.8.4 已验证单独 VirtIO 2D 桌面。使用原版 PVE QEMU，修改了测试 VM 的显示设备、OpenCore 启动盘及内核扩展。目标是单颗 A16 PF、2560×1440、60 Hz。尚未验证 macOS 26。

### 动态桌面复测和更正

在登录后移动窗口时，WindowServer 的主线程采样出现 CompositorSW::CompositeLayersToDestination 和 IOAccelWriteLockSurfaceWithOptions。CoreDisplay 反复记录 copy_forward_region 失败，错误码 0xe00002c7。启动时的 Metal compositor activated、A16 能做离屏绘制、复制引擎读回帧都不足以证明动态桌面持续硬件合成。下文首次测试的结果按此理解。

将这颗 PF 的 BAR1 从 256 MiB 调到 512 MiB，映射预算从 192 增到 384 MiB。映射拒绝计数归零，残影仍存在。只在实验 VM 的 OC 中给 VirtIO PCI 设备设置 class-code 字节 00 80 ff 00，配合仅按厂商和设备 ID 匹配的 NMVirtioTransport，让 AppleGPUWrangler 只列出 A16，原先约一分钟的等待消失。此改动仅用于混合模式，旧版会退回 IONDRVFramebuffer。保留原 CPU 标识。

| 构建 | 采样 | 成功提交 | 观测 |
|---|---:|---:|---|
| 50826276829，256 MiB | 60 秒 | 1198 | 19.97 次/秒，窗口退出有阴影 |
| 50826276829，512 MiB | 18 秒 | 480 | 26.67 次/秒，窗口退出有残影 |
| 50832744972，隔离软件写入，调回自动选择帧源 | 23 秒 | 492 | 另有 493 次跳过，固定单一帧源会黑屏 |
| 50834987375，直接写 VirtIO backing | 25 秒 | 562 | 另有 562 次跳过，22.48 次/秒 |

50834987375 样本中同步 swap 总耗时按有效帧分摊约 13.62 ms，包含 CE 调用 8.46 ms 和提交 4.01 ms。异步工作线程按 600 次已公布刷新计算，传输 4.38 ms、刷新 0.34 ms，不能与同步耗时直接相加。IORegistry 每 60 帧更新，短样本的统计窗口不完全一致。测试同时存在后台任务和采样开销。计数器没有测量物理 PCIe 吞吐量。

### 残影复现方法

在登录后的单屏 2560×1440、1× 缩放环境下，保持鼠标静止，保存一张原生尺寸的 QEMU 截图。运行 a16-motion，待窗口关闭约两秒再截图。运行 `python3 check-motion.py before.png after.png`，需安装 Pillow。脚本仅比较覆盖窗口轨迹的区域，忽略每个通道不超过 8 的差异。它不能判断运动时是否撕裂。

诊断构建 50836731339 中，一次 12 秒的测试有 487 次交换，244 次仅第二个资源包含有效采样，另 243 次两个资源的采样都为零。未做回写时，退出后有 185076 个像素不同。把第二个资源复制到第一个的实验仍残留 185076 个像素，且速度下降，已撤回。最终的内核补丁对应构建 50834987375。

可用以下命令编译两个无外部依赖的测试程序。a16-pulse 在左下角放置 4×4 像素、不接收鼠标的窗口，监测合成提交计数。画面更新停止约 90 ms 后，它尝试触发四次小范围重绘，再暂时忽略自身触发的提交。仅用于验证末帧滞留，不保证刷新同步或消除所有残影。默认运行 90 秒，参数 0 表示持续到退出。

```bash
clang -Os a16-motion.c -o a16-motion
clang -Os a16-pulse.c -o a16-pulse
./a16-pulse 120 &
sleep 3
./a16-motion 70 &
sleep 4
python3 measure-phase1.py
wait
```

### 末帧与吞吐量对照

在恢复 50834987375 后，使用默认带标题窗口的长测中，程序运行 68 秒，要求 4079 次位置更新。中段请求采样 60 秒，两端整数时间戳相差 61 秒。nmhybrid_frames 增加 1231，VirtIO 已公布刷新增加 1200。按 61 秒估算约 20.2 次提交/秒和 19.7 次刷新/秒。同步 swap 总计 22.38 秒，按每次有效提交分摊 18.18 ms，包含 CE 调用 13.37 ms 和写入面板 4.06 ms。异步传输 3.78 ms，刷新 0.23 ms。等待计数为零，不能证明已对所有非 IOSurface 写入建立完成栅栏。

长测和短测退出后的检查区域均为 0 个差异像素。终止 a16-pulse 后再测，差异为 185076 个像素，重新启动 a16-pulse 后回到 0。空闲连续 3 秒提交计数保持不变。这是用户态的末帧补刷，移动中的撕裂、帧序和每个浏览器实际看到的帧仍需独立验证。退出程序即可取消辅助刷新。

在 PVE 读取该 PF 及上游 PCIe 链路状态。移动窗口期间 4 次采到板内 2.5 GT/s ×4，板外主机侧读到 8 GT/s ×8。用独立的 Metal 负载做对照，期间每约 0.4 秒读一次该 PF 的 current_link_speed。额外负载会影响功耗和计算量，仅用于测试。

| 负载及窗口 | 采样时长 | 16 GT/s ×4 样本 | CE 每有效帧 | 桌面提交/秒 |
|---|---:|---:|---:|---:|
| 不加负载，带标题 | 22 秒 | 0/4 | 12.79 ms | 20.23 |
| Metal 每轮间隔 12 ms，带标题 | 32 秒 | 80/80 | 2.31 ms | 24.13 |
| Metal 每轮间隔 42 ms，带标题，另采样进程 | 32 秒 | 77/80 | 2.33 ms | 21.50 |
| Metal 每轮间隔 12 ms，无标题和阴影 | 32 秒 | 78/80 | 2.33 ms | 30.31 |

42 ms 组的 5 秒采样中，WindowServer 主线程 1458 个样本有 829 个位于 CompositorSW 的图层合成调用，193 个位于 IOAccelWriteLockSurfaceWithOptions。采样比例不能直接换算成每帧 GPU 耗时。后续应检查 CoreDisplay 的合成目标选择和 copy_forward_region 失败，验证能否进入 IOP 事务。单独加速传输不足以达到 60 fps。

复测时先编译 `clang -Os a16-load.c -o a16-load`。在另一个终端启动 `A16_DELAY_US=12000 ./a16-load --render`，持续约 44 秒，每 120 帧验证一次读回。同步启动 `./a16-motion 40`，简化窗口测试改用 `./a16-motion 40 plain`。在起动后约 4 秒和 36 秒取计数器差值。a16-load 报告的离屏速度不计入桌面成绩。

### 独立输出实测

[构建 50816724457](https://github.com/Cangkong-Technologies/A16-Actions/actions/runs/50816724457) 将 NMGopFB 的 IOFBDependentIndex 改为 0，仅在 NVAccel 内部映射到逻辑槽位 4。此前索引为 4 时，唯一的屏幕在 WindowServer 查询属性时触发 IOFramebuffer::extGetAttribute 崩溃。使用 OSBundleRequired Root、IONameMatch pci1af4,1050 和本地签名的辅助内核集合启动。独立测试阶段移除 hostpci0，只装 panel，保留原版 NVRMFB 和 NVAccel。

系统报告 2560×1440、ARGB8888、主屏在线，QEMU 截图同尺寸，Finder 可操作。60 秒内 NMVirtioTransfers 从 2160 增至 5580，平均 57 次/秒。无 A16 时 NMVirtioFrameFlushes 和 NMVirtioSequence 均为零。此处统计软件扫描输出传输，不能推断 VNC 客户端显示帧率。冷快照为 `virtio-qhd`。

### 混合模式第一次测试

同一构建的 NVRMFB 和 macOS 15 版 NVAccel 配合原版 NVRM 3.4.1。A16 的 BAR1 为 256 MiB。NMVirtioRender 返回 KAPI ready，NVAccel 的 published、registered 和 piped 均为 16。普通进程调用 MTLCopyAllDevices 枚举到一颗 NVIDIA A16，系统报告 Metal 3。标准 API 的计算和 2560×1440 离屏绘制读回均通过。

NMGopFB 位于 VirtIO PCI 节点时，WindowServer 加载了 NVMTLDriver，但 CoreDisplay 报告 Unable to find display pipe for IOFB service。屏幕黑屏，nvaccel_iop_ok_h4、nmhybrid_frames 和 NMVirtioFrameFlushes 都为零。重启 WindowServer 未能恢复。仅凭 Metal 枚举、驱动加载或管线掩码无法判定桌面已加速。

### 将显示器注册到 NVIDIA 显示节点

在 `virtio-controller` 分支中，`nmpipe=1` 让 NMVirtioTransport 占用 VirtIO PCI 设备，NMGopFB 则匹配 NVRMDisplay 的 0 号节点，借用已保留的 VirtIO 设备进行 2D 传输。NVAccel 内部仍使用逻辑槽位 4。独立输出时必须省略 `nmpipe=1`。

AppleGPUWrangler 的 debug-gpus 显示同一颗 GPU 具有加速器和帧缓冲。改造后的 NVRMAGDC 在此模式下仅接受 NVRMDisplay 下标记为 NMVirtioOutputV1 的帧缓冲。AGDC 状态从 -1 变为 1，日志出现 display armed。补齐 13 字长的 NVRMTiming 后，K5 link 和 caps 均应答成功，k5_why 从 49 变为 0。WindowServer 记录 Metal compositor activated，单凭这条日志还不能确认最终输出。

### 显存和交换路径

在 `nmpipe=1` 下，NVAccel 预先通过渲染服务取得一块持久显存供显示管线使用。实测分配 16 MiB 后，管线 active 从 0 变为 1。VirtIO 仍使用系统内存作为扫描输出，不能把系统内存地址当作 A16 显存地址。

Sequoia 上的内核日志显示 NVSurface::submitSwapCopy 收到了 2560×1440、每行 10240 字节的缓冲区，原始 copyToScanout 遇到空的物理主屏指针会直接退出。新路径复用 NVIDIA 复制引擎和已有的连续暂存区，在调用返回前把 BGRA8 色彩数据交给 NMGopFB。仅处理明确识别的单个虚拟屏、紧密排列的 32 位像素及支持的两种尺寸。虚拟屏不执行物理翻页。

### 单颗 A16 读回与桌面输出初测

Sequoia 15.8.4 (24H326) 上，系统把在线的 2560×1440 主屏列在 NVIDIA A16 下。WindowServer 启用了 Metal 合成，内核记录了 VirtIO swap submitted 和 first NVAccel frame flushed to virtio scanout 0。登录后可以在 QEMU 控制台操作 Finder。标准 Metal API 枚举一颗 A16，计算测试通过 1024/1024，简单离屏绘制与同步读回约 296 fps。

在图形会话中运行 a16-motion，移动带帧号的 512×320 窗口。取中间 60 秒计数，nmhybrid_frames 从 452 增至 1541，平均 18.15 次/秒。NMVirtioFrameFlushes 从 420 增至 1500，约 18 次/秒。NMVirtioSequence 从 426 增至 1507。未测 noVNC 可见帧率。当前未达到 2K60。

局部重绘出现旧窗口残影，进出 Mission Control 后消失。一次执行 sync 和关机后 SSH 中断但虚拟机未退出，PVE 正常关机超时，最终强制停机。磁盘快照 `a16-virtio-qhd-test` 保留此状态。宿主机重启后请在启动虚拟机前复查直通 PF 的 BAR1，实验中临时调为 256 MiB。

分步替换的组件分别来自 NVRMFB 50816724457、NVRMAGDC 50821260214、NMGopFB 50823571955 和 NVAccel 15 [50826276829](https://github.com/Cangkong-Technologies/A16-Actions/actions/runs/50826276829)。基础 NVRM 为 3.4.1。最后一次完整构建包含上述改动，未单独验证整包全新安装。

冷启动复测约两分钟后出现 QHD 登录画面。GPUWranglerWaitForPublish 超时后约两秒，WindowServer 记录 Metal compositor activated，随后 VirtIO 刷新计数达到 60。标准 Metal 计算和离屏绘制复测通过。

## 选择与源码

- [NullMoth v3.4.1](https://github.com/nullmoth/nvidia-macos-driver/tree/f2ca179bedcfb96eeff35aec2947648a434850c2) 与 [laapiece/VirtioGPU](https://github.com/laapiece/VirtioGPU/tree/d8cfd502984ed91ec5e1a6b8ae193d61f5939967) 分别在 NullMoth、VirtioGPU 两个目录。在对应目录应用同名补丁，详见 Actions 工作流。
- 两份 NVIDIA PCI 匹配表按厂商和 03 大类匹配，涵盖 A16 的 0302。保留真实设备身份，核对单颗 PF 的 10de:25b6 和子系统，未仿冒 RTX 3050。这个匹配并不能保证 GSP 和 KAPI 成功初始化。
- 原版 VirtioGPU 的复制循环依赖 1080p BAR0。原版 NVRMFB 在 getDisplays 返回空或没有已连接显示器时退出。NVAccel 的显存申请和 RM 句柄查询又依赖 NVIDIA 主显示头。仅放开 PCI ID 或改分辨率无法消除这些依赖。

## 四个组件

1. [NVRMFB](NullMoth.patch) 新增 NMVirtioRender，在 NVRMDisplay 的 0 号节点上取得 KAPI 设备，复用原分配器的 BAR1 信息、显存申请、释放和句柄查询。它不向 WindowServer 注册实体屏，不枚举连接器。依赖 NVRM 发布 display nub、KAPI 支持无显示分配，以及未启动为实体屏的分配器能独立工作。任何一项失败都可能需要继续拆分 RM 和 NVKMS。
2. [NVAccel](NullMoth.patch) 先读 nmhybrid，再监听服务。等 NMVirtioRender 和带标记的 NMGopFB 都出现，才把 0x10 置入已发布掩码。只将 head 4 交给显示管线，显存请求单独路由。performTransaction 沿用 IOSurface 就绪检查，把可读合成帧同步交给 [像素转换](NullMoth.patch)，支持 BGRA、l10r 和 RGhA，输出 8 位 BGRX。
3. [NMGopFB](NullMoth.patch) 的专用构建只接管 1af4:1050。复用 [VirtioGPU 的 2D 队列](VirtioGPU.patch)，[输出线程](VirtioGPU.patch) 每个软件 VBL 最多取一次最新快照，串行执行 TRANSFER_TO_HOST_2D、RESOURCE_FLUSH 到 scanout 0。在收到第一幅合成帧之前同步软件屏幕，之后无新帧则跳过。超时或设备错误会停止提交。没有改宿主端，不涉及视频编解码、VirGL、DMA 跨卡共享或零拷贝。

4. NVRMAGDC 在混合模式下识别虚拟屏，供 AppleGPUWrangler 建立显示器与加速器的关联。

**容量和延迟**　每帧 14.0625 MiB，60 帧每秒的单向像素量约 885 MB/s。两次整帧复制的读写合计约 3.54 GB/s，另有 QEMU 和 VNC 开销。实际 PCIe 流量取决于 IOSurface 所在内存。每帧预算 16.67 ms，等待下一次 VBL 还会增加延迟。当前要在客户机 4 GiB 以下申请两块各 14.0625 MiB 的连续内存。碎片化、BAR1 映射、颜色转换和 VNC 编码都可能限制结果。

## 构建和回滚

在 macOS 上准备上述两个目录并应用补丁，进入包含 build-phase1.sh 的目录。用完整 Xcode 和带 Kernel.framework 头文件的 SDK，按 [上游构建说明](https://github.com/nullmoth/nvidia-macos-driver/tree/f2ca179bedcfb96eeff35aec2947648a434850c2) 准备 620.70.06 的 OGKM，NVAccel 需要其 Darwin 编译记录。示例路径需换成实际路径。

```bash
xcrun clang++ -std=c++17 -O2 test-phase1.cpp -o /tmp/test-phase1 && /tmp/test-phase1
bash build-phase1.sh panel
export OGKM="$HOME/open-gpu-kernel-modules"
bash build-phase1.sh
```

panel 构建 panel/NMGopFB.kext 与 agdc/NVRMAGDC.kext。完整构建还生成 render/NVRMFB.kext 和 accel/{15,26}/NVAccel.kext。产物未签名，脚本不安装。与同版本 NullMoth 的 NVRM、固件、Metal 插件等配套，用目标系统对应的 NVAccel。同一包标识只保留一个版本，不同时加载原版 NMGopFB、独立 VirtioGPU.kext 或 NMIntelFB。不要直接覆盖生产 EFI。

确认虚拟机已有标准 VirtIO GPU 2D 设备，通常为 vga: virtio，客户机实际 ID 以 1af4:1050 为准。只直通一颗 A16，保留 VirtIO 作为启动显示，勿将直通卡设为主 VGA。若当前是 std 或 QXL，这版不会接管，需在测试克隆中另选显示设备。建议先单独用原版驱动和 a16-metal.swift 验证 A16 基线。

测试克隆沿用上游已验证的启动环境，合并下面的参数，去除重复项。nvfbheads=1 只请求一个 NVRMDisplay 节点，head 4 属于 NVAccel 的逻辑槽，无需五颗 GPU。实验路径对启用这些参数的 NVIDIA 设备生效，限单卡测试。

```text
nvfb=1 nvaccel=1 nvfbheads=1 -nvkmsnosmooth -nvrmnoflip nmhybrid=1 nmvirtio=1 nmpipe=1 nvrmsettle=10000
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
| nmhybrid_frames、NMVirtioSequence 和 NMVirtioFrameFlushes 同时增加 | 有合成帧且 VirtIO 已确认刷新。再核对 WindowServer 所用 GPU、GPU 负载和画面正确性。iop_ok_h4 仅统计 performTransaction，submitSwapCopy 不会增加它。 |
| NMVirtioFailed 为真 | 传输或刷新失败，采集内核日志后回滚 |

持续播放带递增帧号的 60 fps 动态画面，预热后运行测量脚本 60 秒。FrameFlushes 每 60 次更新，平均值约有 1 帧/秒的采样误差。用浏览器端录像逐帧核对不同帧号，分别记录客户机复制率、VirtIO 刷新率与 noVNC 可见帧率。固定 60 Hz 模式、VBL 次数、应用 Metal 测试都不能单独证明 2K60 桌面流畅。

## 本地验证边界

Windows 上 MSVC 已运行 test-phase1.cpp，真实像素转换和快照工作函数通过模拟设备测试。上游 test_headless_early.py、test_gopfb_wiring.py、check_accel_resolution.py 通过，构建脚本通过 Bash 语法检查。模拟测试与上文的虚拟机实测分别记录。
