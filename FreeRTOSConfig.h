#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

// SMP FreeRTOS config for the RP2350 (dual Cortex-M33).
// Adapted from the raspberrypi/pico-examples FreeRTOS SMP sample. If you hit
// build/link issues, the canonical copy in pico-examples is the reference.

// ---- SMP -----------------------------------------------------------------
#define configNUMBER_OF_CORES                   2
#define configTICK_CORE                         0
#define configRUN_MULTIPLE_PRIORITIES           1
#define configUSE_CORE_AFFINITY                 1
#define configUSE_PASSIVE_IDLE_HOOK             0

// ---- Cortex-M33 port (RP2350, non-TrustZone) -----------------------------
#define configENABLE_FPU                        1
#define configENABLE_MPU                        0
#define configENABLE_TRUSTZONE                  0
// RP2350 with PICO_PLATFORM=rp2350-arm-s boots and stays in the SECURE state,
// so FreeRTOS must run secure-only. Without this (default 0) the ARMv8-M port
// builds its context switch / exception return for the non-secure side and
// vTaskStartScheduler() faults on the first task — scheduler never runs.
#define configRUN_FREERTOS_SECURE_ONLY          1
#define configMINIMAL_SECURE_STACK_SIZE         1024

// Interrupt priority threshold for kernel-safe ISRs. RP2350's M33 uses the
// top nibble for priority; 16 == priority level 1.
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    16

// Let FreeRTOS objects interoperate with Pico SDK sync/time primitives.
#define configSUPPORT_PICO_SYNC_INTEROP         1
#define configSUPPORT_PICO_TIME_INTEROP         1

// ---- scheduler -----------------------------------------------------------
#define configUSE_PREEMPTION                    1
#define configUSE_TICKLESS_IDLE                 0
#define configCPU_CLOCK_HZ                      150000000
#define configTICK_RATE_HZ                      1000
#define configMAX_PRIORITIES                    32
#define configMINIMAL_STACK_SIZE                256
#define configTOTAL_HEAP_SIZE                   (128 * 1024)
#define configMAX_TASK_NAME_LEN                 16
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_TIME_SLICING                  1
#define configSTACK_DEPTH_TYPE                  uint32_t

// ---- synchronisation primitives -----------------------------------------
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configUSE_QUEUE_SETS                    1
#define configQUEUE_REGISTRY_SIZE               8

// ---- memory --------------------------------------------------------------
#define configSUPPORT_STATIC_ALLOCATION         0
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configUSE_NEWLIB_REENTRANT              0

// ---- assert --------------------------------------------------------------
// Spin on a failed assertion so you can catch it in the debugger. (Kept free
// of taskDISABLE_INTERRUPTS, which isn't resolvable from portmacro.h.)
#define configASSERT(x) if ((x) == 0) { for (;;) { } }

// ---- hooks / checks ------------------------------------------------------
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configUSE_MALLOC_FAILED_HOOK            0
#define configCHECK_FOR_STACK_OVERFLOW          0

// ---- software timers -----------------------------------------------------
#define configUSE_TIMERS                        1
#define configTIMER_TASK_PRIORITY               (configMAX_PRIORITIES - 1)
#define configTIMER_QUEUE_LENGTH                10
#define configTIMER_TASK_STACK_DEPTH            1024

// ---- optional API --------------------------------------------------------
#define INCLUDE_vTaskPrioritySet                1
#define INCLUDE_uxTaskPriorityGet               1
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_xResumeFromISR                  1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1
#define INCLUDE_xTaskGetCurrentTaskHandle       1
#define INCLUDE_uxTaskGetStackHighWaterMark     1
#define INCLUDE_xTaskGetIdleTaskHandle          1
#define INCLUDE_eTaskGetState                   1
#define INCLUDE_xTimerPendFunctionCall          1
#define INCLUDE_xTaskAbortDelay                 1
#define INCLUDE_xTaskGetHandle                  1
#define INCLUDE_xSemaphoreGetMutexHolder        1

#endif // FREERTOS_CONFIG_H
