import unittest

from qemu import uart_lines


class BootTests(unittest.TestCase):
    def test_boot_banner(self):
        with uart_lines() as lines:
            self.assertEqual(next(lines), "(0)[main] TinyRTOS boot")

    def test_both_tasks_make_progress(self):
        expected = {"[task_a] Hello From task A.", "[task_b] Hello From task b."}
        with uart_lines() as lines:
            self.assertEqual(next(lines), "(0)[main] TinyRTOS boot")
            observed = []
            for _ in range(10):
                line = next(lines)
                self.assertRegex(line, r"^\([0-9]+\)\[")
                observed.append(line.split(")", 1)[1])
            for message in expected:
                self.assertGreaterEqual(observed.count(message), 2, observed)
            self.assertNotIn("[main] TinyRTOS boot", observed)


if __name__ == "__main__":
    unittest.main()
