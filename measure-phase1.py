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
    ok = int(subprocess.check_output(["sysctl", "-n", "debug.nvaccel_iop_ok_h4"]))
    return time.monotonic(), ok, flushed, panel["NMVirtioSequence"]


if __name__ == "__main__":
    start, copied, sent, seq = read_frame_counts()
    print("Keep the desktop in motion for 60 seconds...", flush=True)
    time.sleep(60)
    end, copied2, sent2, seq2 = read_frame_counts()
    elapsed = end - start
    if min(copied2 - copied, sent2 - sent, seq2 - seq) < 0:
        raise SystemExit("Counters reset. Discard sample.")
    print(f"Head 4 copies/s: {(copied2-copied)/elapsed:.2f}")
    print(f"VirtIO composed flushes/s (approx.): {(sent2-sent)/elapsed:.2f}")
    print(f"Coalesced frames between published samples: {(seq2-seq)-(sent2-sent)}")
    print("These counters do not measure browser FPS or prove hardware rendering.")
