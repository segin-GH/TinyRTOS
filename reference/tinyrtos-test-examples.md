# How to test TinyRTOS

**Recommendation.** Run one scenario per QEMU boot. Let C code check facts that exist for only a few instructions. Let a host program start QEMU, enforce a deadline and save the result. Keep GDB available to explain failures. Start with the existing kernel image for the boot test.

This review covers public examples. Each example documents a particular practice. It does not establish how often a vendor runs a suite, what its private release criteria are, or whether a product meets a safety standard. We reviewed sources and did not run upstream suites. Development branch links can change.

## Four tests you can follow in code

These are original examples for TinyRTOS. The links point to the upstream tests that inspired them. The traces are predictions. I have not built or run these examples. Each example stands alone.

### 1. Can the host tell boot from task entry?

[RIOT's Python test](https://github.com/RIOT-OS/RIOT/blob/master/tests/core/thread_basic/tests/01-run.py) looks for messages from two threads. Here we can use two messages to locate a failure across `svc #0`. Keep the existing boot line in [main.c](../rtos/src/main.c). Add this line at the very start of `task_a`, before enabling SysTick.

```c
printk("ENTER A\n");
```

The Python code below runs on your development machine. Pass the path to the built ELF as its first argument. QEMU sends the first serial port to standard output. The reader waits for whole lines, so a partial message cannot pass. The three-second deadline covers both messages together.

```python
import asyncio
import sys

async def check_boot(elf):
    qemu = await asyncio.create_subprocess_exec(
        "qemu-system-arm", "-M", "mps2-an385",
        "-display", "none", "-monitor", "none",
        "-serial", "stdio", "-kernel", elf,
        stdout=asyncio.subprocess.PIPE,
    )
    expected = [b"TinyRTOS boot", b"ENTER A"]
    try:
        async with asyncio.timeout(3):  # Python 3.11 or later
            while expected:
                line = await qemu.stdout.readline()
                if not line:
                    raise RuntimeError(f"Serial stream ended before {expected[0]!r}")
                if not line.endswith(b"\n"):
                    raise RuntimeError(f"Incomplete line {line!r}")
                actual = line.rstrip(b"\r\n")
                print(actual)
                if actual != expected[0]:
                    raise AssertionError(f"Expected {expected[0]!r}, got {actual!r}")
                expected.pop(0)
    except TimeoutError:
        raise RuntimeError(f"Timed out waiting for {expected[0]!r}") from None
    finally:
        if qemu.returncode is None:
            qemu.kill()
        await qemu.wait()

asyncio.run(check_boot(sys.argv[1]))
```

**Walk through a failure.** The host reads `TinyRTOS boot` and removes it from the list. Suppose the processor then faults during exception return. The host still expects `ENTER A`. After three seconds it stops QEMU and names the missing line. The same failure could occur if A ran but its print failed. A breakpoint at `task_a` distinguishes those cases.

This version requires the first two lines to match exactly. Extra logging would fail it. Passing proves A reached its print call. At that point A has yet to enable SysTick, so the test says nothing about preemption.

### 2. Can two tasks make progress without yielding?

[FreeRTOS checks ongoing progress](https://github.com/FreeRTOS/FreeRTOS/blob/main/FreeRTOS/Demo/CORTEX_MPS2_QEMU_IAR_GCC/main_full.c). For this separate experiment, replace the two demonstration tasks in `main.c` with these bodies. Keep the existing stack setup. Each task writes only its own counter. The debugger can inspect both counters in RAM.

```c
static volatile uint32_t steps_a, steps_b;

void task_a(void)
{
    *systick_ctrl = 7u;
    for (;;) {
        ++steps_a;
    }
}

void task_b(void)
{
    for (;;) {
        ++steps_b;
    }
}
```

Neither loop calls `task_sleep`, requests a switch or waits for a mutex. A starts first. For B to increment its counter, something must interrupt A and let B run. For A to make further progress after that, the CPU must come back to A.

In GDB, pause **after both counters have started**, inspect them, resume, then interrupt again with Ctrl+C and repeat the two print commands.

```gdb
print steps_a
print steps_b
continue
```

| Sample | A | B | What we know |
|---|---:|---:|---|
| First pause | 820 | 340 | Both tasks ran at least once. |
| Second pause | 1770 | 340 | Only A advanced between observations. |
| Third pause | 2830 | 340 | B still shows no progress. Inspect B's eligibility and the tick handler. |

A short interval can fall within one time slice. Allow several ticks before diagnosing starvation. The counts need not match. The debugger pauses the processor, so these numbers cannot measure switch latency.

### 3. Does B block or just keep trying?

[Apache NuttX checks exclusive access](https://github.com/apache/nuttx-apps/blob/master/testing/ostest/mutex.c). [RT-Thread also examines state during contention](https://github.com/RT-Thread/rt-thread/blob/master/src/utest/mutex_tc.c). To see why both observations matter, return to the original TinyRTOS mutex demo. Put the following helper above `task_a` in `main.c`.

```c
static volatile bool a_owns, b_waits_here, b_blocked;

static void capture_wait(void)
{
    uint32_t mask = lk();
    a_owns = my_mut.owner == &task_a_record;
    b_waits_here = my_mut.waiter == &task_b_record;
    b_blocked = task_b_record.mut_state == BLOCKED;
    unlk(mask);
}
```

In A's successful lock path, capture the three facts after sleeping and before unlocking. Leave B's original task body in place.

```c
task_sleep(50);
capture_wait();
mut_unlock(&my_mut);
task_sleep(20);
```

A sleeps while it owns the mutex. B gets a chance to call [mut_lock](../rtos/src/mut.c). When A wakes, `lk()` saves the interrupt mask and temporarily prevents a normal tick from splitting the snapshot. `unlk(mask)` restores the previous mask. Set a breakpoint on A's first `mut_unlock` call and inspect the three saved values before another iteration overwrites them.

| A owns | B is this lock's waiter | B is blocked | Interpretation |
|---|---|---|---|
| Yes | Yes | Yes | The expected state exists at this instant. |
| Yes | Yes | No | The lock names B as waiter, but B's mutex state still permits scheduling. |
| Yes | No | No | B might be spinning, or B might never have attempted acquisition. |
| No | Any | Any | A lost ownership before its release call. Check the acquisition path first. |

The third row explains why a useful test records B's attempt too. Stop at B's call to `mut_lock` to establish that B reached it. Then inspect the contended branch. A snapshot alone cannot distinguish a missing attempt from a broken blocking path. The [full mutex scenario](#can-b-really-block) adds the wakeup check.

### 4. How can an ordering test reject a valid switch?

[ChibiOS records a sequence of events](https://github.com/ChibiOS/ChibiOS/blob/master/test/rt/source/test/rt_test_sequence_007.c#L145-L192). In TinyRTOS, the placement of each marker matters. Consider these two fragments from a one-shot test where A owns the mutex and B has already blocked. Assume `record` appends one character to a RAM buffer under a short interrupt mask. It is a test helper, not an existing TinyRTOS function.

```c
// A resumes while holding the mutex.
record('R');
bool released = mut_unlock(&my_mut);
record(released ? 'U' : 'F');
```

```c
// B called mut_lock while A held the mutex.
int result = mut_lock(&my_mut);
record(result == 0 ? 'B' : 'F');
```

`R` marks the start of release. `U` means A saw a successful return. `B` means B saw successful acquisition. The host can check a completed trace with a small Python function.

```python
def check_release(trace):
    if trace not in ("RBU", "RUB"):
        raise AssertionError(f"Unexpected release trace {trace!r}")
```

**Why accept RBU?** Inside `mut_unlock`, A clears the owner, makes B ready and requests PendSV. Restoring the interrupt mask can let PendSV run before A reaches its next line of C. B then acquires the mutex and records `B`. When A resumes it records `U`. A test demanding only `RUB` would reject that execution.

This check allows either order after `R`. It cannot prove exactly when ownership changed inside `mut_unlock`. Pair it with the previous snapshot and an ownership check in B. In a one-shot test, wait for both tasks to finish recording before evaluating the trace.

## Which projects answer which questions?

[The eight kernel case studies](rtos-test-survey-core.md) describe the tests behind the first eight rows. The sections below cover other systems and tools. The survey includes embedded operating systems, a microkernel and real-time Linux tools because they address different parts of the same testing problem.

| Project | Question to borrow for TinyRTOS |
|---|---|
| FreeRTOS | Can every workload still make progress after many switches? |
| Zephyr | Which configurations ran tests and which only compiled? |
| Apache NuttX | Can two tasks enter the protected region together? |
| ChibiOS | Can we check event order without printing during the switch? |
| RTEMS | Which setup call failed before the scenario began? |
| RIOT | What can a host establish from the order of console messages? |
| Eclipse ThreadX | Does an unavailable resource produce the exact expected error? |
| RT-Thread | What changes inside the kernel while a waiter is blocked? |
| Apache Mynewt | Which failures invalidate all subsequent checks? |
| Mbed OS | Which parts of a board run should the host automate? |
| Contiki-NG | What happens when the simulation stops making progress? |
| QNX | Which events explain the delay between waking and running? |
| Xenomai | How do we select a small subset of checks? |
| seL4 | How do we prevent one failed test from contaminating another? |
| Linux timerlat | How much delay occurs before interrupt handling and how much follows it? |

## Further examples and their limits

### Apache Mynewt and failed prerequisites

[Mynewt testutil](https://mynewt.apache.org/Mynewt.pdf#page=281) distinguishes fatal checks from checks that can continue. A failed setup operation can invalidate everything that depends on its output. In a mutex test, stop if A never acquired the mutex. Otherwise an apparent failure of B to block would obscure the first problem. Independent checks on a captured snapshot can all report their results.

### Mbed OS and physical boards

[Arm's Greentea documentation](https://os.mbed.com/docs/mbed-studio/current/terminal-tools/index.html) describes flashing boards, starting tests and generating reports. Borrow that division of work when moving to STM32. The board runner will need a board identifier, flash command, reset method and serial port. Record a failed flash separately from a kernel assertion. This is a historical design example, not a recommendation to adopt the Mbed toolchain.

### Contiki-NG and simulated time

[Contiki-NG's Cooja tutorial](https://github.com/contiki-ng/contiki-ng/blob/develop/doc/tutorials/Running-Contiki-NG-in-Cooja.md) shows how to run network simulations without a GUI and set a script timeout. TinyRTOS needs two clocks. Count kernel ticks to check sleep behavior. Use elapsed time on the host to terminate a stuck emulator. A guest tick counter cannot enforce the deadline if SysTick never starts. Cooja's network models do not validate our Cortex-M exception code.

### QNX and scheduler traces

[QNX System Analysis Toolkit](https://www.qnx.com/developers/docs/7.1/com.qnx.doc.sat/topic/introduction_Components.html) collects timestamped kernel events in buffers. A small equivalent for our two tasks could record the task, event and tick in RAM. Record when B becomes ready and when B runs separately. A long gap points toward task selection or dispatch. A missing ready event points toward release or wakeup. Report buffer overflow so a missing record cannot masquerade as a missing transition. Instrumentation itself costs time.

### Xenomai and small selectable tests

[Xenomai Smokey](https://doc.xenomai.org/v3/pdf/xeno3prm.pdf#page=388) provides a common framework for smoke tests across kernel configurations. Give each TinyRTOS scenario a stable name such as `mutex.non_owner`. Run that case alone during debugging and include the same case in the full suite. A short successful run says little about rare schedules.

### seL4 and isolation

[seL4Test](https://docs.sel4.systems/seL4Test) runs a BASIC test in its own process and can send results to a driver through interprocess communication. TinyRTOS tasks share kernel memory. Starting a fresh QEMU process per scenario gives each case clean RAM and a fresh CPU state without implementing process isolation. It costs startup time and cannot detect bugs that require long uptime. Use a separate sustained workload for those.

### Linux and latency measurement

[Linux timerlat](https://docs.kernel.org/tools/rtla/rtla-timerlat.html) measures timer latency at interrupt handling and again in the awakened thread. On STM32, choose a timer event with a known scheduled time. Record interrupt entry and the first instruction you can instrument in the awakened task. Subtract the scheduled time from each observation. The difference between observations includes handler work and dispatch. It cannot by itself isolate PendSV execution time. Report clock frequency, build options, load, sample count and largest observed delay. A measured maximum gives no guarantee about unobserved runs.

### Two useful test frameworks

[Arm CMSIS validation](https://arm-software.github.io/CMSIS_5/develop/RTOS/html/rtosValidation.html) organizes checks by API, including waits and calls from interrupt handlers. Borrow the categories. TinyRTOS defines its own return values and has no stated CMSIS compatibility goal.

[Espressif pytest-embedded](https://docs.espressif.com/projects/pytest-embedded/en/latest/concepts/services.html) connects host tests with device services and Unity tests written in C. Its [report options](https://docs.espressif.com/projects/pytest-embedded/en/latest/cli_options.html) show how individual device results can appear in a host test report. A small Python subprocess runner is enough for our first case.

## How this fits the current kernel

[The build](../rtos/CMakeLists.txt) links one executable. [main.c](../rtos/src/main.c) contains startup policy, task records, scheduling, countdown logic and both demonstration tasks. Replacing that entire file for each test would also replace the scheduler we want to exercise. Keep the boot test unchanged. For later scenarios, move the demonstration task bodies into a separate application file and link one pair of task bodies per image. Preserve the existing startup sequence, including the current decision to enable SysTick in task A.

| Approach | Benefit | Failure it can hide |
|---|---|---|
| Host matches serial lines | No changes for boot | A task can print before it later faults |
| Firmware checks state | Captures short transitions with C types | A hung kernel can silence its own checker |
| GDB reads memory at a breakpoint | Exposes internals without a UART driver | Halting execution changes timing and a late snapshot loses history |
| Native host unit test | Quickly enumerates scheduler inputs | Host execution skips Cortex-M exception entry and return |
| Board measurement | Exercises the physical clock and peripherals | One board and workload cover only those conditions |

### Can B really block?

[mut.c](../rtos/src/mut.c) clears the owner, marks the waiter ready and requests a switch. The waiter retries acquisition. The unlock operation does not directly assign ownership to B. [mut.h](../rtos/src/mut.h) stores one waiter. Keep the first test to two competing tasks.

1. A acquires the mutex and verifies ownership. A keeps the lock and sleeps for a bounded number of ticks.
2. B records an attempt in its own RAM slot and calls `mut_lock`. B records the return code and owner immediately on return. It keeps the lock until it has captured the evidence.
3. When A wakes, it checks that B attempted acquisition, B has not returned, A still owns the lock, the waiter points to B and B's mutex state is blocked. Capture a consistent snapshot before printing anything.
4. A records its intent to release, calls unlock and checks its result when it resumes. B may run before A returns from unlock. Requiring A's return message first would reject a valid switch.
5. Check both tasks' observations before declaring success. B must have acquired the lock and observed itself as owner. Use a bounded wait for completion. Keep the host deadline independent.

| Observation | Interpretation |
|---|---|
| B never attempted before A woke | The run failed to exercise contention. Fix the scenario before judging the lock. |
| B returned successfully while A still held the lock | Mutual exclusion failed. |
| B attempted but remained runnable throughout A's sleep | Investigate spinning or a missing block transition. |
| B was blocked and never resumed | Inspect wakeup, scheduler selection and PendSV in that order. |
| B acquired after release but no blocked state was recorded | The evidence supports eventual acquisition only. |

A stronger second test records the scheduler's choices while B is blocked. A single observation of the blocked flag cannot prove the scheduler respected it on every tick. For a deliberate check of the test itself, temporarily omit the wakeup in a disposable test build and confirm the runner fails. Never ship that change.

### First regression suite

| Case | Evidence needed for a pass | What remains untested |
|---|---|---|
| Boot | Exact complete boot line before host deadline | First task entry |
| First task | Marker inside A after exception return | Preemption |
| Preemption | Both CPU-bound tasks advance without yielding or sleeping | Register integrity |
| Context | Distinct known register patterns survive repeated switches in assembly | Every exception nesting case |
| Sleep | A stays ineligible before its requested tick count and becomes ready at expiry | Real elapsed milliseconds |
| Idle | Scheduler chooses idle while both tasks are ineligible, then runs a newly ready task | Power consumption |
| Non-owner unlock | B receives false and A remains owner | Contended release |
| Recursive acquisition | A's second blocking lock call returns 1 and ownership stays unchanged | Other mutex designs |
| Interrupt mask | Each tested lock path restores the incoming mask for both initial settings where legal | Interrupt latency |
| Semaphore | One release allows one waiting task to proceed under the agreed API contract | Maximum count and overflow |

### What the runner should save

For each scenario record the source revision, build flags, emulator version, machine, exact command, elapsed host time, raw serial output and matching ELF with debug symbols. Capture standard error separately. A boot test may stop on its line. A multi-step scenario needs an explicit final result for that case. Treat an unexpected exit, timeout, malformed result or failed prerequisite as an unsuccessful run. Preserve the reason.

Start with one command and one case. Check the runner against a deliberately wrong expected line and an emulator launch error. Then add first-task entry and preemption before the mutex case. If preemption fails, the mutex timeout already has a plausible explanation. Add board timing once the STM32 and its clock configuration are known.
