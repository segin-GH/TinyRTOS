cmake_minimum_required(VERSION 3.16)
project(TinyRTOS LANGUAGES C ASM)

add_library(rtos OBJECT
    src/startup.S
    src/kernel.c
    src/lk.c
    src/tsk.c
    src/sem.c
    src/mut.c
    src/printk.c
    src/hal/uart/uart.c
)

target_include_directories(rtos PUBLIC src)

target_compile_options(rtos PUBLIC
    -mcpu=cortex-m3
    -mthumb
    -g
    $<$<COMPILE_LANGUAGE:C>:-O0>
    $<$<COMPILE_LANGUAGE:C>:-ffreestanding>
)

target_link_options(rtos INTERFACE
    -mcpu=cortex-m3
    -mthumb
    -nostdlib
    -T "${CMAKE_CURRENT_SOURCE_DIR}/linker.ld"
)

function(add_firmware name source)
    add_executable(${name}.elf ${source})
    target_link_libraries(${name}.elf PRIVATE rtos)
    set_property(TARGET ${name}.elf PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/linker.ld")
endfunction()

add_firmware(kernel app/main.c)
foreach(scenario tsk sleep mut sem)
    add_firmware(test_${scenario} test/test_${scenario}.c)
endforeach()
