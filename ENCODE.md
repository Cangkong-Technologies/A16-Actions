# A16 硬件编码测试

Sequoia 15.8.4，单颗 A16，NullMoth v3.4.1 用户态插件。测试程序在进程内调用 MTLCopyAllDevices，再通过 VideoToolbox 请求硬件编码，默认指定 NVMTL 的 H.264 或 HEVC 编码器。每个进程只测一个会话。编码耗时从送帧前到回调入口，包含排队。CPU 取测试进程用户和内核时间之和，100% 相当于一个逻辑核。每次只预生成最多 60 帧，循环使用这些不可变缓冲，统计不含准备输入的时间。没有抓取桌面。

```sh
clang -O2 a16-vt.c -o a16-vt
./a16-vt h264 60 60 test.h264
./a16-vt hevc 60 60 test.hevc
python3 verify-vt.py test.h264 test.hevc
AUTO_VT=1 A16_PATTERN=1 ./a16-vt h264 3600 60 - nv12
```

输出文件须为新路径。验证脚本依赖 OpenCV 和 NumPy，可在另一台机器运行。默认 NV12 灰底移动亮条在 Windows 上解码，两种格式各 60 帧，逐帧检查 2560×1440 和 12 条水平采样线的平均亮度轮廓，均符合预期。AUTO_VT=1 允许系统选择硬件编码器。实际回报 hardware=1，以及 com.nvmtl.videoencoder.avc.nvenc 或 com.nvmtl.videoencoder.hevc.nvenc。

| 编码 | 输入 | 帧数 | 帧/秒 | CPU | P50 ms | P95 ms | P99 ms | 超过 16.67 ms |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| H.264 | NV12 亮条 | 1800 | 60.01 | 78.5% | 13.02 | 14.63 | 37.45 | 25 |
| HEVC | NV12 亮条 | 1800 | 60.00 | 93.9% | 16.82 | 22.62 | 30.84 | 981 |
| H.264 | BGRA 滚动图案 | 1800 | 60.00 | 118.6% | 13.40 | 15.18 | 62.69 | 44 |
| HEVC | BGRA 滚动图案 | 1800 | 59.99 | 127.1% | 16.51 | 26.13 | 38.78 | 766 |
| H.264 | NV12 滚动图案 | 3600 | 60.00 | 66.0% | 10.60 | 14.44 | 16.25 | 31 |

全部收到编码回调。设置目标 40 Mbps，简单图案的实际码率可能更低。不限速亮条测试每次 300 帧，第三个参数设为 0。NV12 下 H.264 和 HEVC 分别为 99.53 和 127.56 帧/秒，BGRA 为 81.07 和 90.58 帧/秒。不可据此推算捕获、网络或最终显示帧率。

## Sunshine 兼容性实验

本地录屏自检已经通过。[构建 50952132048](https://github.com/Cangkong-Technologies/A16-Actions/actions/runs/50952132048) 在启用 SUNSHINE_VT_SKIP_LLRC=1 时，先枚举 Metal 设备，再向已创建的 VideoToolbox 会话查询支持的属性。FFmpeg-A16.patch 对应 FFmpeg bf1b838f2ab88b4f8fd83443325c782ea0e0f7fa。工作流从固定子模块重新编译 videotoolboxenc.o，替换 Sunshine 预编译依赖中的同名模块并检查文件一致性。未启用该选项时保留原来的查询方式。

实验副本在虚拟机中单独签名并经系统设置授予录屏权限。2560×1440 桌面，encoder = videotoolbox，vt_software = disabled。录屏授权更新后第一次运行在 dummy_img 等待捕获帧，结束进程后重新启动。随后两次探测都找到 h264_videotoolbox 和 hevc_videotoolbox，属性查询均返回 0。进程加载了 libnvenc_h264_ga10x.dylib 和 libnvenc_hevc_ga10x.dylib。第二次约 10.5 秒完成探测。AV1 探测和局域网 DNS 服务注册失败。仅监听回环地址，未进行 Moonlight 配对。没有测量网络传输或客户端帧率。

### 早期版本与故障复现

以下为获得桌面录制权限及修改 FFmpeg 之前的结果。

- [仅移除 LOW_DELAY](https://github.com/Cangkong-Technologies/A16-Actions/actions/runs/50882056550) 后，关闭实验开关时创建 H.264 会话返回 -12902。打开后变成 -12908，并且进程未打印 NVRM 初始化记录。
- [增加 Metal 初始化](https://github.com/Cangkong-Technologies/A16-Actions/actions/runs/50885127172) 后，日志确认枚举成功。H.264 不再报创建会话失败，随后 FFmpeg 在获取支持的属性字典时返回 -12908，Sunshine 编码器探测未通过。没有启用远程控制。
- 使用 `A16_QUERY=1 AUTO_VT=1 ./a16-vt h264 60 60` 和对应 HEVC 命令，在同一测试进程对比。VTSessionCopySupportedPropertyDictionary 使用已打开的编码会话，返回 0 且字典非空。VTCopySupportedPropertyDictionaryForEncoder 使用相同的硬件要求、尺寸和编码，返回 -12908 且字典为空。两个会话随后均成功编码 60 帧。下一步应在 [FFmpeg 的 VideoToolbox 编码器](https://github.com/FFmpeg/FFmpeg/blob/master/libavcodec/videotoolboxenc.c) 上验证会话属性查询，仍需验证编码器要求的各个属性。当前 Sunshine 补丁不包含 FFmpeg 改动。

[官方 Intel 版](https://github.com/LizardByte/Sunshine/releases/tag/v2026.914.233613) 的进程已加载 GA10x 编码库，但报告没有屏幕录制授权，且创建 H.264 会话出现 -12902。以下对照不依赖录屏。

```sh
AUTO_VT=1 ./a16-vt h264 120 60
AUTO_VT=1 A16_LLRC=1 ./a16-vt h264 120 60
AUTO_VT=1 A16_LLRC=1 NVMTL_ENCODER_LLRC=1 ./a16-vt h264 120 60
```

后两种请求 EnableLowLatencyRateControl 的方式均返回 -12902。NO_METAL=1 AUTO_VT=1 的单独进程不主动初始化 Metal，返回 -12908。Sunshine-A16-llrc.patch 针对 [Sunshine 63d35f7](https://github.com/LizardByte/Sunshine/blob/63d35f702ee9e362e43263742981836ec0710384/src/video.cpp#L2078)，仅在 macOS 的 videotoolbox 编码器和环境变量 SUNSHINE_VT_SKIP_LLRC=1 同时满足时，移除 FFmpeg 的 LOW_DELAY 标志。保留闭合 GOP 和 realtime 设置。可能影响延迟，仍需实际串流测试。官方二进制没有这个选项。
