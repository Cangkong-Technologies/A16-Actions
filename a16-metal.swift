// 在 macOS 虚拟机中用 xcrun swift a16-metal.swift 列出设备。加 --test 才执行计算。
import Foundation
import Metal
import Darwin

func stop(_ message: String) -> Never {
    FileHandle.standardError.write(Data((message + "\n").utf8))
    exit(1)
}

let devices = MTLCopyAllDevices()
for d in devices {
    print("Metal  \(d.name)  registryID=0x\(String(d.registryID, radix: 16))")
}
let candidates = devices.filter { d in
    let n = d.name.lowercased()
    return n.contains("nvidia") || n.contains("ga107")
}
guard candidates.count == 1, let device = candidates.first else {
    stop("按名称识别到 \(candidates.count) 个 NVIDIA/GA107 设备。需要唯一目标，停止测试。请用 IORegistry 核对 PCI 设备。")
}
guard CommandLine.arguments.contains("--test") else {
    print("仅枚举。确认虚拟机内只有目标 NVIDIA GPU 后，可加 --test。")
    exit(0)
}

let source = """
#include <metal_stdlib>
using namespace metal;
kernel void checkA16(device uint *values [[buffer(0)]], uint id [[thread_position_in_grid]]) {
    values[id] = values[id] * 7u + 13u;
}
"""
let count = 1024
do {
    let library = try device.makeLibrary(source: source, options: nil)
    guard let function = library.makeFunction(name: "checkA16") else {
        stop("找不到计算函数。")
    }
    let pipeline = try device.makeComputePipelineState(function: function)
    guard let buffer = device.makeBuffer(length: count * MemoryLayout<UInt32>.stride,
                                         options: .storageModeShared),
          let queue = device.makeCommandQueue(),
          let command = queue.makeCommandBuffer(),
          let encoder = command.makeComputeCommandEncoder() else {
        stop("无法分配 Metal 缓冲区或创建命令。")
    }
    let values = buffer.contents().bindMemory(to: UInt32.self, capacity: count)
    for i in 0..<count { values[i] = UInt32(i) }
    encoder.setComputePipelineState(pipeline)
    encoder.setBuffer(buffer, offset: 0, index: 0)
    encoder.dispatchThreadgroups(MTLSize(width: count / 32, height: 1, depth: 1),
                                 threadsPerThreadgroup: MTLSize(width: 32, height: 1, depth: 1))
    encoder.endEncoding()
    command.commit()
    command.waitUntilCompleted()
    guard command.status == .completed else {
        stop("Metal 提交失败。\(String(describing: command.error))")
    }
    for i in 0..<count where values[i] != UInt32(i * 7 + 13) {
        stop("结果错误。索引 \(i)，读到 \(values[i])，预期 \(i * 7 + 13)。")
    }
    print("PASS  \(device.name)  \(count) 个整数计算结果全部正确。此测试只验证应用 Metal 计算。")
} catch {
    stop("Metal 编译或创建管线失败。\(error)")
}
