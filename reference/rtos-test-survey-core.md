# What eight RTOS projects check

This review follows one question through eight upstream examples. What observation would distinguish a working kernel from a broken one? I inspected the linked sources without running the suites. The links follow development branches. These examples describe individual tests, not each project's entire verification process.

## Boot and task entry

### RTEMS checks each setup call

In [SP 1](https://github.com/RTEMS/rtems/blob/main/testsuites/sptests/sp01/init.c#L60-L92), the initialization task constructs TA1 with supplied storage, creates TA2 and TA3, and starts each task. After each operation it passes the status and operation name to `directive_failed`. A failure identifies both the operation and the task.

A successful start request alone cannot show which instruction the CPU executed next. TinyRTOS can record a marker inside the first task. A boot line followed by a missing marker narrows the investigation to the interval between those observations, which includes the supervisor call and exception return.

### RIOT checks what the host sees

The [thread test](https://github.com/RIOT-OS/RIOT/blob/master/tests/core/thread_basic/main.c) creates a higher priority thread with `THREAD_CREATE_WOUT_YIELD`. That flag lets the creator continue before handing over the CPU. The [Python test](https://github.com/RIOT-OS/RIOT/blob/master/tests/core/thread_basic/tests/01-run.py) searches the serial stream for `first thread`, then `second thread`.

The two searches allow intervening output. Even an earlier occurrence of the second line could escape detection if another appears later. For TinyRTOS, decide whether a test requires eventual arrival or strict order. To test which task ran first, check the first task marker the host receives.

## Progress under preemption

### FreeRTOS checks that tasks keep running

The [MPS2 QEMU demo](https://github.com/FreeRTOS/FreeRTOS/blob/main/FreeRTOS/Demo/CORTEX_MPS2_QEMU_IAR_GCC/main_full.c) runs a periodic check task alongside workloads that include register checks. Its pass line includes a tick count and information about interrupt nesting. A workload can start successfully and stall before a later check.

The checker also needs CPU time. For TinyRTOS, sample each task's progress counter twice and require both to advance across the observation interval. Give the host an independent deadline so a frozen scheduler cannot leave the test waiting forever. This establishes progress over that interval. To isolate timer preemption, use tasks that never voluntarily yield, sleep or wait on a lock.

## Mutex behavior

### Apache NuttX looks for simultaneous entry

The [ostest mutex worker](https://github.com/apache/nuttx-apps/blob/master/testing/ostest/mutex.c) repeats its critical section 32 times. After taking the lock, it checks a shared occupancy value, sets it, yields ten times, clears it and releases the lock. An occupied region after successful acquisition indicates interference. The yields give another worker opportunities to run during the protected operation.

A spinning contender could still respect exclusion. TinyRTOS needs a separate observation to show that B stopped competing for CPU time. While A owns the mutex, inspect B's state and the mutex's wait list. Preserve the observation before A releases the lock.

### Zephyr separates different ways to acquire a lock

The [Ztest mutex suite](https://github.com/zephyrproject-rtos/zephyr/blob/main/tests/kernel/mutex/mutex_api/src/test_mutex_apis.c) uses C assertions around immediate, timed and indefinite lock requests. A competing thread can fail an immediate attempt and later succeed when the owner releases the lock. [Twister](https://docs.zephyrproject.org/latest/develop/twister/index.html) selects applications and configurations and distinguishes a successful build from an executed test.

For TinyRTOS, give an immediate attempt and a blocking attempt separate cases. In the first, check that B returns failure while A remains owner. In the second, check that B waits and eventually acquires. Use only the wait modes TinyRTOS implements. A host timeout diagnoses a missing result but cannot establish that the kernel implements timed waits correctly.

### RT-Thread inspects the scheduler's state

In the [priority inheritance test](https://github.com/RT-Thread/rt-thread/blob/master/src/utest/mutex_tc.c#L290-L316), thread 2 waits on a mutex held by thread 3. The test compares the threads' current priorities. This checks whether the owner temporarily inherits the waiting thread's priority so it can finish its critical section sooner.

The comparison depends on internal scheduler fields. It also needs distinct starting priorities to demonstrate a change. TinyRTOS can borrow the inspection technique now for a blocked waiter. Reserve priority inheritance checks for a scheduler that promises that behavior.

## Semaphore results and ordering

### Eclipse ThreadX checks the exact reason for failure

The [semaphore regression test](https://github.com/eclipse-threadx/threadx/blob/master/test/tx/regression/threadx_semaphore_basic_test.c#L403-L428) consumes an available token, then requests another with `TX_NO_WAIT`. The second call must return `TX_NO_INSTANCE`. A different error triggers a numbered failure and returns control to the test driver.

For TinyRTOS, start with one token and check both calls. Follow the failed attempt with one release and another acquisition to detect damage to the count. If the API exposes only a Boolean, record the count separately. A Boolean alone cannot distinguish an empty semaphore from an invalid argument.

### ChibiOS records who woke up

The [semaphore sequence](https://github.com/ChibiOS/ChibiOS/blob/master/test/rt/source/test/rt_test_sequence_007.c#L145-L192) releases five waiters one at a time. Each records a character. The expected sequence is `ADCEB` for priority ordering or `ABCDE` for first in, first out. Both policies can produce five completions, so counting completions would miss an ordering defect.

For TinyRTOS, first establish that all intended waiters have queued. Release one token and wait for one acknowledgment before releasing the next. Releasing all tokens at once can make the trace reflect which ready task ran first. Require a specific order only when the kernel promises one.

## A first test design for TinyRTOS

Use a fresh QEMU process for each case. Let the host keep the serial log, enforce the deadline and report the last observation. Let the firmware record facts that disappear during a context switch. A debugger can read those records at a completion breakpoint.

| Question | Evidence required | A misleading pass |
| --- | --- | --- |
| Did startup reach the print call? | The complete boot line arrives. | An old log contains the line. |
| Did the first task execute? | The task writes its own entry marker. | Startup announces the task before launching it. |
| Did the timer preempt a running task? | Both CPU-bound tasks advance without voluntary switches. Confirm the tick requested the switch in a trace. | Both tasks call sleep. |
| Did B block on A's mutex? | A still owns the mutex when B appears blocked on that mutex. B acquires after release. | A and B alternate without contention. |

If B never attempts the lock while A holds it, report that the scenario missed its precondition. Keep that result separate from a kernel assertion failure. Neither result should pass the test.
