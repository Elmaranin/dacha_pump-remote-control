#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H

// Low-power field transmitter FreeRTOS config (RP2350, Cortex-M33).
//
// DIFFERS from the root SMP config on purpose — CMake puts this target's board
// dir first on the include path, so this file overrides ../../FreeRTOSConfig.h
// for the transmitter-lp build ONLY (receiver/transmitter keep SMP).
//
//   * SINGLE CORE — SMP tickless idle is barely supported on RP2350; single-core
//     tickless is well-trodden. A pump remote doesn't need the second core.
//   * TICKLESS IDLE ON — the idle task suppresses the SysTick and sleeps between
//     the (rare) transmit wakeups, the way STM32 tickless + STOP does. Deeper
//     SLEEP/DORMANT via a custom portSUPPRESS_TICKS_AND_SLEEP is a later stage.

// ---- single core ---------------------------------------------------------
#define configNUMBER_OF_CORES                   1

// ---- Cortex-M33 port (RP2350, non-TrustZone, secure-only) ----------------
#define configENABLE_FPU                        1
#define configENABLE_MPU                        0
#define configENABLE_TRUSTZONE                  0
#define configRUN_FREERTOS_SECURE_ONLY          1
#define configMINIMAL_SECURE_STACK_SIZE         1024
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    16

// Let FreeRTOS objects interoperate with Pico SDK sync/time primitives.
#define configSUPPORT_PICO_SYNC_INTEROP         1
#define configSUPPORT_PICO_TIME_INTEROP         1

// ---- scheduler -----------------------------------------------------------
#define configUSE_PREEMPTION                    1
#define configUSE_TICKLESS_IDLE                 1
#define configEXPECTED_IDLE_TIME_BEFORE_SLEEP   2
#define configCPU_CLOCK_HZ                      48000000   // LP runs the core at 48 MHz (see main: set_sys_clock_khz)
#define configTICK_RATE_HZ                      1000
#define configMAX_PRIORITIES                    32
#define configMINIMAL_STACK_SIZE                256
#define configTOTAL_HEAP_SIZE                   (64 * 1024)
#define configMAX_TASK_NAME_LEN                 16
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_TIME_SLICING                  1
#define configSTACK_DEPTH_TYPE                  uint32_t

// ---- synchronisation -----------------------------------------------------
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             1
#define configUSE_COUNTING_SEMAPHORES           1
#define configUSE_QUEUE_SETS                    1
#define configUSE_TASK_NOTIFICATIONS            1
#define configQUEUE_REGISTRY_SIZE               8

// ---- memory --------------------------------------------------------------
#define configSUPPORT_STATIC_ALLOCATION         0
#define configSUPPORT_DYNAMIC_ALLOCATION        1
#define configUSE_NEWLIB_REENTRANT              0

// ---- assert --------------------------------------------------------------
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
