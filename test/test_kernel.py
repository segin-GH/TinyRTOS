import unittest

from qemu import KERNEL, uart_lines


class KernelTests(unittest.TestCase):
    def check_firmware(self, image, scenario):
        with uart_lines(KERNEL.with_name(image)) as lines:
            self.assertEqual(next(lines), f"[PASS] {scenario}")

    def test_preemption(self):
        self.check_firmware("test_tsk.elf", "preemption")

    def test_sleep(self):
        self.check_firmware("test_sleep.elf", "sleep")

    def test_mutex(self):
        self.check_firmware("test_mut.elf", "mutex")

    def test_semaphore(self):
        self.check_firmware("test_sem.elf", "semaphore")
