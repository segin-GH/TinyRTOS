# How RTOS projects test kernel behavior

This source review covers examples from eight RTOS projects and three related test environments. I read the tests and documentation without running the upstream suites. The links to development branches can change.

## How the tests detect failures

### FreeRTOS

The [semaphore demo](https://github.com/FreeRTOS/FreeRTOS/blob/main/FreeRTOS/Demo/Common/Minimal/semtest.c) gives two tasks a shared variable. Each task takes the semaphore, checks the value, and compares the increments against its own count. Unexpected values expose interference. The [MPS2 QEMU check task](https://github.com/FreeRTOS/FreeRTOS/blob/main/FreeRTOS/Demo/CORTEX_MPS2_QEMU_IAR_GCC/main_full.c) periodically checks progress and errors across several workloads, including register tests. An external deadline still matters because a stalled scheduler can stop the checker too.

FreeRTOS also runs [host unit tests with CMock](https://github.com/FreeRTOS/FreeRTOS/blob/main/FreeRTOS/Test/CMock/Readme.md) and uses [CBMC](https://github.com/FreeRTOS/FreeRTOS/blob/main/FreeRTOS/Test/CBMC/README.md) to check memory safety for selected functions under specified assumptions and bounds.

### Zephyr

The [Ztest mutex suite](https://github.com/zephyrproject-rtos/zephyr/blob/main/tests/kernel/mutex/mutex_api/src/test_mutex_apis.c) controls which threads compete for a lock. C assertions check immediate attempts, timed waits, and priority changes during contention. [Twister](https://docs.zephyrproject.org/latest/develop/twister/index.html) builds and runs selected scenarios. Its [result parser](https://github.com/zephyrproject-rtos/zephyr/blob/main/scripts/pylib/twister/twisterlib/harness.py) recognizes individual pass, fail and skip records. The [console option](https://docs.zephyrproject.org/latest/develop/twister/harness/console.html) can instead check output patterns.

### Apache NuttX

The [ostest mutex test](https://github.com/apache/nuttx-apps/blob/master/testing/ostest/mutex.c) sets an occupancy flag inside the critical section and yields repeatedly while holding the mutex. A thread that acquires the mutex and finds the flag set reports an error. The [timed semaphore test](https://github.com/apache/nuttx-apps/blob/master/testing/ostest/semtimed.c) exercises both outcomes. With no poster, the wait must fail with ETIMEDOUT. With a poster, it must succeed.

### ChibiOS

The [semaphore suite](https://github.com/ChibiOS/ChibiOS/blob/master/test/rt/source/test/rt_test_sequence_007.c) has threads emit single characters. After releasing five waiters, the test compares the sequence with `ADCEB` for priority ordering or `ABCDE` for FIFO. This small record captures exactly the order the test needs. A [separate suite](https://github.com/ChibiOS/ChibiOS/blob/master/test/rt/source/test/rt_test_sequence_006.c) checks timed operations against an allowed time window.

### Four more kernel suites

RTEMS checks return codes in [SP 1](https://github.com/RTEMS/rtems/blob/main/testsuites/sptests/sp01/init.c#L60-L92). The test constructs one task with caller-supplied storage, creates two more and starts all three. Each call must return `RTEMS_SUCCESSFUL` or `directive_failed` reports which operation failed.

RIOT's [thread test](https://github.com/RIOT-OS/RIOT/blob/master/tests/core/thread_basic/main.c) creates a higher-priority thread with `THREAD_CREATE_WOUT_YIELD`. The [Python runner](https://github.com/RIOT-OS/RIOT/blob/master/tests/core/thread_basic/tests/01-run.py) waits for `first thread` and then `second thread` on the console. If either line fails to appear in that order, the runner times out.

ThreadX's [semaphore regression test](https://github.com/eclipse-threadx/threadx/blob/master/test/tx/regression/threadx_semaphore_basic_test.c#L415-L514) tries to take an empty semaphore with `TX_NO_WAIT`. The check passes only if the call returns `TX_NO_INSTANCE`. Any other result triggers a numbered error and `test_control_return(1)`. The test returns zero after all checks pass.

RT-Thread's [mutex test](https://github.com/RT-Thread/rt-thread/blob/master/src/utest/mutex_tc.c#L290-L316) checks priority inheritance while thread 2 waits for a mutex that thread 3 holds. The owner must inherit the waiter's priority. If their current priorities differ, the test fails an assertion.

## Related test environments

* [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/contribute/esp-idf-tests-with-pytest.html) uses Python to match serial output or collect tests run on the device. Its [multistage tests](https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-guides/unit-tests.html) can verify behavior across resets.
* [Arm's CMSIS-RTOS validation suite](https://arm-software.github.io/CMSIS_5/5.8.0/RTOS2/html/rtosValidation.html) checks implementations against a common API, including invalid parameters, interrupt context and wait durations.
* [seL4Test](https://docs.sel4.systems/seL4Test.html) illustrates isolation in a microkernel. A BASIC test runs in a separate process and can send its result to the driver through interprocess communication.

## First TinyRTOS experiment

Use a fresh QEMU run for each scenario. Let Python enforce a wall-clock deadline and inspect RAM through GDB. The two tasks should write separate observations so they do not need a shared event writer.

1. A acquires the mutex, marks the protected region occupied and sleeps while holding it.
2. B records that it is about to attempt the lock. If it acquires it, B saves the occupancy value before changing anything.
3. When A wakes, it records whether B is blocked on this mutex while A still owns it. A clears the occupancy flag and unlocks.
4. At a completion breakpoint after B records its observation, Python checks the lock results, the evidence of contention, and the saved occupancy value. A missing attempt makes this run inconclusive. A host timeout fails the run.

Checking only the final owner or the cleared flag loses evidence of earlier overlap. Checking only the occupancy value also misses a lock that spins until release. The blocked-state observation distinguishes those cases. This checks one execution. Repeat with other schedules for broader coverage.
