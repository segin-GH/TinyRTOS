import os
import subprocess
import time
from contextlib import contextmanager
from pathlib import Path
from selectors import DefaultSelector, EVENT_READ

KERNEL = Path(__file__).resolve().parents[1] / "rtos/build/kernel.elf"


@contextmanager
def uart_lines(kernel=KERNEL, timeout=3):
    """Yield a line iterator with one deadline for the entire boot."""
    command = [
        "qemu-system-arm", "-M", "mps2-an385",
        "-kernel", str(kernel),
        "-display", "none", "-monitor", "none", "-serial", "stdio",
    ]
    with subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE) as process:
        try:
            with DefaultSelector() as selector:
                selector.register(process.stdout, EVENT_READ)
                yield read_lines(process.stdout, selector, time.monotonic() + timeout)
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=1)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()


def read_lines(stream, selector, deadline):
    pending = bytearray()
    while True:
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not selector.select(remaining):
            raise TimeoutError(f"UART deadline expired. Partial line: {pending!r}")
        chunk = os.read(stream.fileno(), 4096)
        if not chunk:
            raise EOFError(f"QEMU closed UART. Partial line: {pending!r}")
        pending.extend(chunk)
        while b"\n" in pending:
            line, _, pending = pending.partition(b"\n")
            yield line.decode("ascii").rstrip()


if __name__ == "__main__":
    with uart_lines() as lines:
        for _ in range(10):
            print(next(lines))
