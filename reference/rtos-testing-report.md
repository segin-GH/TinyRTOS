# How 17 projects test embedded and real-time software

The most revealing comparison is what each test would accept. A lock can reject a request with the wrong error. It can protect data while leaving a high-priority thread waiting too long. Each of the first six examples catches a different problem.

These are short excerpts from public source files, with indentation adjusted. Some show only the condition that triggers a failure. Follow the source links for setup and cleanup. The links track upstream branches. I inspected the code without running the suites. The QNX entry covers a public diagnostic tool. CMSIS and ESP-IDF are frameworks, and the Linux example is a general kernel selftest.

## Six ways to test a mutex

### Zephyr asks whether a competing thread can get in

[test_mutex_apis.c](https://github.com/zephyrproject-rtos/zephyr/blob/main/tests/kernel/mutex/mutex_api/src/test_mutex_apis.c#L51-L51)

```c
zassert_true(k_mutex_lock((struct k_mutex *)p1, K_NO_WAIT) != 0);
```

A thread owns the mutex. A second thread calls the lock function with zero waiting time. Zero means success, so the assertion requires a nonzero result. An unexpected success fails immediately. A generic error would also satisfy this particular assertion. The next example shows how to distinguish errors.

### Xenomai checks the exact error on a second attempt

[posix-mutex.c](https://github.com/xenomai-ci/xenomai/blob/master/testsuite/smokey/posix-mutex/posix-mutex.c#L1255-L1256)

```c
if (!__Tassert(pthread_mutex_trylock(&mutex) == EBUSY))
	return -EINVAL;
```

The same thread already acquired a normal mutex configured with a priority ceiling. It tries again without waiting. The test requires EBUSY, meaning the mutex is busy. An unrelated error fails. Unlike Zephyr's competing thread, this caller already owns the lock. That distinction matters for mutexes that allow repeated acquisition by their owner.

### Apache NuttX checks what happens inside the protected region

[mutex.c](https://github.com/apache/nuttx-apps/blob/master/testing/ostest/mutex.c#L76-L76)

```c
if (*(args->mutex_value) == 1)
```

This is the failure condition. After locking, a worker looks at a shared flag. It expects zero, writes one, gives other threads ten chances to run, then clears the flag before unlocking. If a second worker gets through while the flag is one, the workers overlapped. A successful lock return alone would miss that defect. The yields increase the chance of overlap without guaranteeing it.

### RT-Thread checks priority inheritance

[mutex_tc.c](https://github.com/RT-Thread/rt-thread/blob/master/src/utest/mutex_tc.c#L313-L313)

```c
if (RT_SCHED_PRIV(tid2).current_priority != RT_SCHED_PRIV(tid3).current_priority)
```

Thread 3 holds the mutex. Higher-priority thread 2 wants it. Priority inheritance temporarily raises the owner's priority so it can run and release the resource. A third thread checks their effective priorities during the wait. Unequal values enter the failure branch. Both workers could finish and still fail this check. NuttX's occupancy flag would not reveal that scheduling defect.

### Arm CMSIS-RTOS2 checks who is allowed to release

[RV2_Mutex.c](https://github.com/ARM-software/CMSIS-RTOS2_Validation/blob/main/Source/RV2_Mutex.c#L605-L608)

```c
Isr_osStatus = osOK;
MutexId = id;
SetPendingIRQ(IRQ_A);
ASSERT_TRUE (Isr_osStatus == osErrorISR);
```

The test task owns the lock. Just above this excerpt the suite installs an interrupt handler that attempts to release it. SetPendingIRQ requests that interrupt. The handler stores the return code. The assertion requires the specific error for calling from interrupt context. Initializing the result to osOK also prevents a handler that never ran from accidentally passing.

### Apache Mynewt bounds how long a worker may take

[os_mutex_test_basic.c](https://github.com/apache/mynewt-core/blob/master/kernel/os/selftest/src/testcases/os_mutex_test_basic.c#L26-L28)

```c
taskpool_alloc_assert(mutex_test_basic_handler,
                      MYNEWT_VAL(OS_MAIN_TASK_PRIO) + 2);
taskpool_wait_assert(OS_TICKS_PER_SEC * 4);
```

The wrapper creates a task for the mutex test handler. Its priority comes from the main task configuration. The wrapper gives the task pool four seconds of kernel ticks to finish. A worker that hangs can fail this check even if every earlier assertion passed. This excerpt checks completion. The handler contains the mutex operations. If the kernel tick itself stops, this deadline loses its clock.

## What counts as evidence that a task ran?

### RTEMS identifies the setup operation that failed

[init.c](https://github.com/RTEMS/rtems/blob/main/testsuites/sptests/sp01/init.c#L72-L73)

```c
status = rtems_task_start( id, Task_1_through_3, 1 );
directive_failed( status, "rtems_task_start of TA1" );
```

The initialization task constructed TA1 earlier. It now supplies an entry function and argument to the start call. The helper checks the returned status and names TA1 on failure. This separates a failed start request from a later failure inside the task. The next test waits for output produced by the threads themselves.

### RIOT observes execution through the console

[01-run.py](https://github.com/RIOT-OS/RIOT/blob/master/tests/core/thread_basic/tests/01-run.py#L11-L12)

```python
child.expect('first thread\r\n')
child.expect('second thread\r\n')
```

The [firmware](https://github.com/RIOT-OS/RIOT/blob/master/tests/core/thread_basic/main.c) creates a higher-priority thread with THREAD_CREATE_WOUT_YIELD. That flag lets the creator print first. Python consumes the stream through the first match, then searches the remaining bytes for the second. Extra lines between matches are allowed. A stream containing second, first, second can still pass.

### FreeRTOS checks continuing progress

[main_full.c](https://github.com/FreeRTOS/FreeRTOS/blob/main/FreeRTOS/Demo/CORTEX_MPS2_QEMU_IAR_GCC/main_full.c#L222-L225)

```c
if( xAreStreamBufferTasksStillRunning() != pdTRUE )
{
    pcMessage = "xAreStreamBufferTasksStillRunning() returned false";
}
```

A periodic checker wakes and asks the stream buffer workload for its health result. If that result is false, the checker saves a diagnostic naming the workload. A thread that prints once and then stalls could satisfy a startup test. Repeated checks can expose the stall, provided the checker itself still runs.

### seL4 checks that progress stops on command

[scheduler.c](https://github.com/seL4/sel4test/blob/master/apps/sel4test-tests/src/tests/scheduler.c#L77-L83)

```c
/* Suspend the thread, and wait again. */
seL4_TCB_Suspend(get_helper_tcb(&t1));
sel4test_ntfn_timer_wait(env);
sel4test_ntfn_timer_wait(env);

/* Counter should not have moved. */
test_check(counter == old_counter);
```

The suite first verifies that a helper increments a counter. It then suspends the helper and waits for two timer notifications. The counter must stay unchanged. The earlier progress check matters because a helper that never started would also leave the counter unchanged. FreeRTOS wants continued progress. Here progress after suspension is the bug.

## What happens when a semaphore has no permits?

### Eclipse ThreadX checks the empty case

[threadx_semaphore_basic_test.c](https://github.com/eclipse-threadx/threadx/blob/master/test/tx/regression/threadx_semaphore_basic_test.c#L441-L444)

```c
status =  tx_semaphore_get(&semaphore_0, TX_NO_WAIT);

/* Check status.  */
if (status != TX_NO_INSTANCE)
```

The test has consumed the available permit. TX_NO_WAIT tells the kernel to return immediately. The condition catches success and every error except TX_NO_INSTANCE. This case asks what a caller learns when it refuses to wait. It creates no queue of waiting threads.

### ChibiOS checks which waiter wakes first

[rt_test_sequence_007.c](https://github.com/ChibiOS/ChibiOS/blob/master/test/rt/source/test/rt_test_sequence_007.c#L202-L206)

```c
#if CH_CFG_USE_SEMAPHORES_PRIORITY
    test_assert_sequence("ADCEB", "invalid sequence");
#else
    test_assert_sequence("ABCDE", "invalid sequence");
#endif
```

Five waiting threads each emit a letter when they run. The test signals the semaphore five times and waits for completion. The build configuration selects the expected order. With priority ordering enabled, D must run before B. With arrival ordering, B follows A. Seeing all five letters proves completion but a sequence such as ABCDE still fails the priority build.

## Three different meanings of a timeout

### Mbed OS checks a window around the requested time

[main.cpp](https://github.com/ARMmbed/mbed-os/blob/master/hal/tests/TESTS/mbed_hal/rtc/main.cpp#L86-L88)

```cpp
const auto stop = RealTimeClock::now();

TEST_ASSERT_DURATION_WITHIN(1s, 4s, stop - start);
```

The test reads the real-time clock around a sleep loop. The expected elapsed time is four seconds with a one-second tolerance. A two-second result is too early and six seconds is too late. The tolerance accommodates clock resolution. This is a device clock test.

### Linux checks that a sleep did not end early

[nanosleep.c](https://github.com/torvalds/linux/blob/master/tools/testing/selftests/timers/nanosleep.c#L66-L69)

```c
clock_gettime(clockid, &now);

if (!in_order(target, now))
	return KSFT_FAIL;
```

The test computes an absolute deadline and calls clock_nanosleep. After waking, it reads the same clock. If the observed time precedes the target, the test fails. A late wakeup can pass this check even when it would exceed Mbed's upper limit. This check cannot establish a worst-case scheduling delay.

### Contiki-NG limits how long the simulation may wait

[hello-world.js](https://github.com/contiki-ng/contiki-ng/blob/develop/tests/07-simulation-base/js/hello-world.js#L1-L8)

```javascript
TIMEOUT(5000);

while(true) {
  log.log("> " + msg + "\n");
  if (msg.equals('Hello, world')) {
    log.testOK();
  }
  YIELD();
```

The [simulation configuration](https://github.com/contiki-ng/contiki-ng/blob/develop/tests/07-simulation-base/01-hello-world-sky.csc) loads this Cooja script. It examines messages until one equals the expected greeting. YIELD hands control back to the simulator until another event arrives. The five-second simulation deadline bounds the search. A greeting after one second is fine. The test measures no sleep duration.

## Are we observing the intended program?

### ESP-IDF checks the identity of the running image

[pytest_hello_world.py](https://github.com/espressif/esp-idf/blob/master/examples/get-started/hello_world/pytest_hello_world.py#L44-L45)

```python
if not sha256_expected.startswith(sha256_reported):
    raise ValueError('ELF file SHA256 mismatch')
```

The Python helper reads the local ELF file and computes its SHA-256 digest. The application prints only the beginning of its digest. The helper compares that prefix with the local value. A stale image can print the same greeting as the current build and still fail here. A matching prefix alone cannot establish that every byte matches.

### QNX records the events behind an unexpected delay

[QNX tracelogger documentation](https://qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.utilities/topic/t/tracelogger.html)

```sh
tracelogger -r
```

This command illustrates documented ring mode. It requires an instrumented kernel. Events accumulate in a circular buffer. Stopping capture with SIGINT saves the recent history. Older events can be overwritten.

For example, suppose a trace shows a thread becoming ready at 10 ms and running at 14 ms. Those four milliseconds belong to the interval after the thread became eligible. Look at which thread occupied the CPU during that interval. The [QNX tracing tools](https://www.qnx.com/developers/docs/7.1/com.qnx.doc.sat/topic/introduction_Components.html) provide the evidence. A reviewer still needs a latency requirement to judge the result. This is a diagnostic example, not a claim about a private QNX regression test.
