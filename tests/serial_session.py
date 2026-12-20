"""Byte-oriented QEMU serial sessions. Keep raw logs even on timeout."""
import os
from pathlib import Path
import select
import subprocess
import sys
import time


class Session:
    def __init__(self, command, log):
        self.log = Path(log)
        self.pending = bytearray()
        self.log.write_bytes(b"")
        self.process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=subprocess.STDOUT, bufsize=0)

    def __enter__(self):
        return self

    def __exit__(self, *args):
        if self.process.poll() is None:
            self.process.kill()
        tail, _ = self.process.communicate()
        with self.log.open("ab") as f:
            f.write(tail)

    def expect(self, marker, timeout=10):
        deadline = time.monotonic() + timeout
        while marker not in self.pending:
            remaining = deadline - time.monotonic()
            if remaining <= 0 or not select.select([self.process.stdout], [], [], remaining)[0]:
                raise TimeoutError(f"waiting for {marker!r}, see {self.log}")
            data = self.process.stdout.read(4096)
            if not data:
                raise EOFError(f"missing {marker!r}, see {self.log}")
            with self.log.open("ab") as f:
                f.write(data)
            self.pending.extend(data)
        end = self.pending.index(marker) + len(marker)
        received = bytes(self.pending[:end])
        del self.pending[:end]
        return received

    def send(self, data):
        self.process.stdin.write(data)

    def shutdown(self):
        self.expect(b"Shutdown.")
        if self.process.wait(timeout=5):
            raise RuntimeError(f"QEMU did not exit cleanly, see {self.log}")


def qemu(kernel, log, image=None, readonly=False, memory=128):
    args = [os.getenv("QEMU", "qemu-system-riscv64"), "-machine", "virt", "-smp", "1",
            "-m", str(memory), "-bios", os.environ["UCORE_BIOS"], "-display", "none",
            "-monitor", "none", "-serial", "stdio", "-kernel", kernel]
    if image:
        args += ["-global", "virtio-mmio.force-legacy=false", "-drive",
                 f"if=none,id=disk0,format=raw,file={image},readonly={'on' if readonly else 'off'}",
                 "-device", "virtio-blk-device,drive=disk0,bus=virtio-mmio-bus.0"]
    return Session(args, log)


if __name__ == "__main__":
    with qemu("build/kernel.elf", "build/serial.log") as guest:
        guest.expect(b"Privilege mode: S-mode")
        guest.shutdown()
    mock = "import sys; print('u',end='',flush=True); print('> ',end='',flush=True); " \
           "exec('for line in sys.stdin.buffer:\\n sys.stdout.buffer.write(line+b\"> \")')"
    with Session([sys.executable, "-u", "-c", mock], "build/serial-mock.log") as guest:
        guest.expect(b"u> ")
        guest.send(b"a\0b\nnext\n")
        guest.expect(b"a\0b\n> ")
        guest.expect(b"next\n> ")
        try:
            guest.expect(b"never", 0.05)
        except TimeoutError:
            pass
        else:
            raise AssertionError("missing timeout")
    assert guest.process.poll() is not None
