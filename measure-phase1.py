"""Read-only macOS guest measurement. Run with a continuously changing desktop."""
import plistlib
import subprocess
import time


def read_frame_counts():
    data = subprocess.check_output(["ioreg", "-a", "-r", "-c", "NMGopFB", "-d", "1"])
    panels = [p for p in plistlib.loads(data) if p.get("NMVirtioOutputV1")]
    if len(panels) != 1:
        raise SystemExit("Expected exactly one VirtIO NMGopFB")
    panel = panels[0]
    if panel.get("NMVirtioFailed"):
        raise SystemExit("Transfer/flush failed. Check kernel log.")
    flushed = panel.get("NMVirtioFrameFlushes", 0)
    if not flushed:
        raise SystemExit("No composed frame flushed yet. Check NMVirtioRender and head 4.")
    if panel.get("NMVirtioPresentRefused"):
        raise SystemExit("The panel rejected at least one frame. Check the kernel log.")
    ok = int(subprocess.check_output(["sysctl", "-n", "debug.nmhybrid_frames"]))
    iop = int(subprocess.check_output(["sysctl", "-n", "debug.nvaccel_iop_ok_h4"]))
    stats = {}
    for stage in ("swap", "wait", "ce", "present", "drop"):
        result = subprocess.run(["sysctl", "-n", "debug.nmvio_" + stage],
                                capture_output=True, text=True)
        if result.returncode == 0:
            stats[stage] = int(result.stdout)
    for name in ("nmhybrid_dma", "nmhybrid_dma_timeouts", "nvaccel_iop_copy_skip",
                 "nvaccel_iop_fail", "nvaccel_surface_gpu_timeouts", "nvaccel_vm_refused"):
        result = subprocess.run(["sysctl", "-n", "debug." + name],
                                capture_output=True, text=True)
        if result.returncode == 0:
            stats[name] = int(result.stdout)
    for stage in ("SampleUs", "SnapshotUs", "TransferUs", "FlushUs", "QueueUs",
                  "DmaUs", "DmaFrames", "DmaLate", "ReadyLate", "DoneLate", "WorkerLate",
                  "Overlaps", "Busy", "Ticks", "TickLate"):
        if "NMVirtio" + stage in panel:
            stats[stage] = int(panel["NMVirtio" + stage])
    return time.monotonic(), ok, flushed, panel["NMVirtioSequence"], iop, stats


if __name__ == "__main__":
    start, copied, sent, seq, iop, before = read_frame_counts()
    print("Keep the desktop in motion for 60 seconds...", flush=True)
    time.sleep(60)
    end, copied2, sent2, seq2, iop2, after = read_frame_counts()
    elapsed = end - start
    if min(copied2 - copied, sent2 - sent, seq2 - seq, iop2 - iop) < 0:
        raise SystemExit("Counters reset. Discard sample.")
    print(f"Hybrid copies/s (both paths): {(copied2-copied)/elapsed:.2f}")
    print(f"Head 4 IOP transactions/s: {(iop2-iop)/elapsed:.2f}")
    interval = after.get("SampleUs", 0) - before.get("SampleUs", 0)
    if interval > 0 and sent2 > sent:
        print(f"VirtIO completed flushes/s: {(sent2-sent)*1e6/interval:.2f} over {interval/1e6:.3f} s")
    else:
        print(f"VirtIO composed flushes/s (approx.): {(sent2-sent)/elapsed:.2f}")
    print(f"Coalesced frames between published samples: {(seq2-seq)-(sent2-sent)}")
    if before.keys() != after.keys() or any(after[k] < v for k, v in before.items()):
        raise SystemExit("Driver counters changed or reset. Discard sample.")
    drops = after.get("drop", 0) - before.get("drop", 0)
    if "drop" in after:
        print(f"Skipped swaps (including empty companions): {drops}")
    for key, value in before.items():
        if key.startswith(("nmhybrid_", "nvaccel_")):
            print(f"{key} delta: {after[key]-value}")
            continue
        if key in ("SampleUs", "drop"):
            continue
        if key == "DmaUs":
            frames = after["DmaFrames"] - before["DmaFrames"]
            if frames:
                print(f"DMA buffer held: {(after[key]-value)/frames/1000:.3f} ms per direct frame")
            continue
        if key.endswith("Late") or key in ("DmaFrames", "Overlaps", "Busy", "Ticks"):
            print(f"{key} delta: {after[key]-value}")
            continue
        count = sent2 - sent if key.endswith("Us") else copied2 - copied
        if key == "swap":
            count += drops
        if count and (key.endswith("Us") or iop2 == iop):
            unit = "flush" if key.endswith("Us") else "swap attempt" if key == "swap" else "accepted frame"
            print(f"{key}: {(after[key]-value)/count/1000:.3f} ms per {unit}")
    if iop2 == iop:
        print("Swap includes wait, CE and present. Worker counters are asynchronous.")
    print("These counters do not measure browser FPS or prove hardware rendering.")
