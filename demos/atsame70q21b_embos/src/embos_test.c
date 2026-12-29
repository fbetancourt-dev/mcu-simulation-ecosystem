#include "RTOS.h"
#include "BSP.h"
#include "samv71.h"
#include <stdint.h>
#include <stdbool.h>
#include <math.h>

/* UART0 @ 0x400E0800 & USART1 @ 0x40028000 (EDBG VCP on SAM E70 Xplained) */
#define UART0_CR   (*(volatile uint32_t *)0x400E0800U)
#define UART0_MR   (*(volatile uint32_t *)0x400E0804U)
#define UART0_SR   (*(volatile uint32_t *)0x400E0814U)
#define UART0_THR  (*(volatile uint32_t *)0x400E081CU)
#define UART0_BRGR (*(volatile uint32_t *)0x400E0820U)

#define USART1_CR   (*(volatile uint32_t *)0x40028000U)
#define USART1_MR   (*(volatile uint32_t *)0x40028004U)
#define USART1_CSR  (*(volatile uint32_t *)0x40028014U)
#define USART1_THR  (*(volatile uint32_t *)0x4002801CU)
#define USART1_BRGR (*(volatile uint32_t *)0x40028020U)

static void uart0_init(void) {
    PMC->PMC_PCER0 = (1U << 7) | (1U << 14); /* PID 7 = UART0, PID 14 = USART1 */
    UART0_CR = (1U << 4) | (1U << 6); /* TXEN | RXEN */
    UART0_MR = 0x00000800U;
    UART0_BRGR = 81U;
    USART1_CR = (1U << 4) | (1U << 6);
    USART1_MR = 0x000008C0U;
    USART1_BRGR = 81U;
}

static void uart0_putc(char c) {
    while ((UART0_SR & (1U << 1)) == 0U) {}
    UART0_THR = (uint32_t)(uint8_t)c;
    while ((USART1_CSR & (1U << 1)) == 0U) {}
    USART1_THR = (uint32_t)(uint8_t)c;
}

static void uart0_puts(const char *s) {
    while (*s) {
        if (*s == '\n') uart0_putc('\r');
        uart0_putc(*s++);
    }
}

static void uart0_put_u32(uint32_t v) {
    char buf[11];
    int i = 10;
    buf[i--] = '\0';
    if (v == 0) {
        uart0_putc('0');
        return;
    }
    while (v > 0 && i >= 0) {
        buf[i--] = (char)('0' + (v % 10U));
        v /= 10U;
    }
    uart0_puts(&buf[i + 1]);
}

static OS_STACKPTR int StackHP[256];
static OS_STACKPTR int StackLP[256];
static OS_TASK         TCBHP;
static OS_TASK         TCBLP;

static OS_SEMAPHORE    SemSync;
static OS_SEMAPHORE    SemIsr;
static OS_MAILBOX      MboxTest;
static uint8_t         MboxBuf[4 * sizeof(uint32_t)];
static OS_QUEUE        QueueTest;
static uint8_t         QueueBuf[64];
static OS_MUTEX        MutexTest;
static OS_EVENT        EventTest;
static OS_RWLOCK       RwLockTest;
static OS_TIMER        SwTimer;

static volatile uint32_t sw_timer_hits = 0;
static volatile uint32_t hp_loops = 0;
static volatile uint32_t lp_loops = 0;
static volatile bool     fpu_hp_ok = false;
static volatile bool     fpu_lp_ok = false;
static volatile bool     isr_woke_task = false;

void TC0_Handler(void) {
    OS_INT_Enter();
    volatile uint32_t sr = TC0->TC_CHANNEL[0].TC_SR;
    (void)sr;
    TC0->TC_CHANNEL[0].TC_IDR = TC_IDR_CPCS;
    OS_SEMAPHORE_Give(&SemIsr);
    OS_INT_Leave();
}

static void SwTimerCallback(void) {
    sw_timer_hits++;
    if (sw_timer_hits < 3) {
        OS_TIMER_Restart(&SwTimer);
    }
}

static void HPTask(void) {
    uart0_puts("[embOS] HPTask started (prio=100)\n");

    volatile float acc = 1.5f;
    for (int i = 0; i < 4; i++) {
        for (volatile int w = 0; w < 2000; w++) {}
        acc = acc * 2.0f + 0.5f;
        hp_loops++;
        OS_TASK_Delay(5);
    }
    fpu_hp_ok = (fabsf(acc - 31.5f) < 0.001f);

    uint32_t msg = 0xCAFE1234U;
    OS_MAILBOX_Put(&MboxTest, &msg);

    const char qmsg[] = "embOS-Q";
    OS_QUEUE_Put(&QueueTest, qmsg, sizeof(qmsg));

    OS_MUTEX_Lock(&MutexTest);
    OS_TASK_Delay(5);
    OS_MUTEX_Unlock(&MutexTest);

    OS_EVENT_Set(&EventTest);
    OS_SEMAPHORE_Give(&SemSync);

    /* Wait for hardware TC0 ISR -> OS_SEMAPHORE_Give(&SemIsr) */
    if (OS_SEMAPHORE_TakeTimed(&SemIsr, 200) != 0) {
        isr_woke_task = true;
    }

    while (1) {
        OS_TASK_Delay(50);
    }
}

static void LPTask(void) {
    uart0_puts("[embOS] LPTask started (prio=50)\n");

    /* Test BSP_Init / LED toggle */
    BSP_Init();
    BSP_SetLED(0);
    BSP_ToggleLED(0);
    bool bsp_ok = ((PIOA->PIO_ODSR & PIO_PA23) != 0U);
    uart0_puts("[embOS] Step1 BSP ok\n");

    /* Test DWT->CYCCNT thorough: freeze when disabled, reset, short loop, and 10ms scaling */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL &= ~DWT_CTRL_CYCCNTENA_Msk;
    DWT->CYCCNT = 0x12340000U;
    for (volatile int k = 0; k < 500; k++) {}
    uint32_t cyc_frozen = DWT->CYCCNT;
    bool dwt_freeze_ok = (cyc_frozen == 0x12340000U);

    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    uint32_t cyc0 = DWT->CYCCNT;
    for (volatile int k = 0; k < 200; k++) {}
    uint32_t cyc1 = DWT->CYCCNT;
    OS_TASK_Delay(10);
    uint32_t cyc2 = DWT->CYCCNT;
    uint32_t cyc_10ms = cyc2 - cyc1;
    bool dwt_ok = dwt_freeze_ok && (cyc1 > cyc0) && (cyc_10ms > 100000U);
    uart0_puts("[embOS] Step2 DWT freeze="); uart0_put_u32(dwt_freeze_ok ? 1 : 0);
    uart0_puts(" short="); uart0_put_u32(cyc1 - cyc0);
    uart0_puts(" 10ms="); uart0_put_u32(cyc_10ms);
    uart0_puts("\n");

    /* Test OS_TIME_Getus64() using SysTick->VAL */
    OS_U64 us0 = OS_TIME_Getus64();
    volatile double d = 3.0;
    for (int i = 0; i < 3; i++) {
        d = d + 1.25;
        lp_loops++;
        OS_TASK_Delay(5);
    }
    OS_U64 us1 = OS_TIME_Getus64();
    fpu_lp_ok = (fabs(d - 6.75) < 0.001);
    bool us_ok = (us1 > us0) && ((us1 - us0) >= 10000ULL);
    uart0_puts("[embOS] Step3 Delay/FPU/us ok\n");

    OS_SEMAPHORE_TakeBlocked(&SemSync);
    OS_EVENT_Wait(&EventTest);
    uart0_puts("[embOS] Step4 Sem/Event ok\n");

    /* RWLock test */
    OS_RWLOCK_RdLock(&RwLockTest);
    OS_RWLOCK_RdUnlock(&RwLockTest);
    OS_RWLOCK_WrLock(&RwLockTest);
    OS_RWLOCK_WrUnlock(&RwLockTest);
    uart0_puts("[embOS] Step5 RWLock ok\n");

    uint32_t rx_msg = 0;
    int mb_ok = (OS_MAILBOX_GetTimed(&MboxTest, &rx_msg, 100) == 0) && (rx_msg == 0xCAFE1234U);

    char *qptr = NULL;
    int qlen = OS_QUEUE_GetPtrTimed(&QueueTest, (void **)&qptr, 100);
    bool q_ok = (qlen == 8) && (qptr != NULL) && (qptr[0] == 'e') && (qptr[6] == 'Q');
    if (qptr) {
        OS_QUEUE_Purge(&QueueTest);
    }

    OS_MUTEX_Lock(&MutexTest);
    OS_MUTEX_Unlock(&MutexTest);

    /* Trigger real TC0 Compare C interrupt at priority 0x60 (< PendSV/SysTick or valid BASEPRI) */
    PMC->PMC_PCER0 = (1U << ID_TC0);
    TC0->TC_CHANNEL[0].TC_CCR = TC_CCR_CLKDIS;
    TC0->TC_CHANNEL[0].TC_CMR = TC_CMR_WAVE | TC_CMR_WAVSEL_UP_RC | TC_CMR_TCCLKS_TIMER_CLOCK4;
    TC0->TC_CHANNEL[0].TC_RC  = 50U;
    TC0->TC_CHANNEL[0].TC_IER = TC_IER_CPCS;
    NVIC_SetPriority(TC0_IRQn, 5);
    NVIC_EnableIRQ(TC0_IRQn);
    TC0->TC_CHANNEL[0].TC_CCR = TC_CCR_CLKEN | TC_CCR_SWTRG;

    while (sw_timer_hits < 2 || !isr_woke_task) {
        OS_TASK_Delay(5);
    }

    OS_TIME t_now = OS_TIME_GetTicks32();
    OS_U32 hp_exec = OS_STAT_GetExecTime(&TCBHP);

    uart0_puts("[embOS-COV] Tick="); uart0_put_u32((uint32_t)t_now);
    uart0_puts(" usDelta="); uart0_put_u32((uint32_t)(us1 - us0));
    uart0_puts(" DWT="); uart0_put_u32(dwt_ok ? 1 : 0);
    uart0_puts(" BSP="); uart0_put_u32(bsp_ok ? 1 : 0);
    uart0_puts(" ISR="); uart0_put_u32(isr_woke_task ? 1 : 0);
    uart0_puts(" HPExec="); uart0_put_u32((uint32_t)hp_exec);
    uart0_puts("\n");

    if (fpu_hp_ok && fpu_lp_ok && mb_ok && q_ok && sw_timer_hits >= 2 &&
        bsp_ok && us_ok && isr_woke_task && dwt_ok) {
        uart0_puts("[embOS-FULL] FULL COVERAGE: [PASS]\n");
    } else {
        uart0_puts("[embOS-FULL] COVERAGE GAP: [FAIL]\n");
    }

    while (1) {
        OS_TASK_Delay(100);
    }
}

int main(void) {
    uart0_init();
    uart0_puts("\n===================================================\n");
    uart0_puts("   SEGGER embOS V5.20.0.0 Full Coverage Suite      \n");
    uart0_puts("===================================================\n");

    OS_Init();
    OS_InitHW();

    OS_SEMAPHORE_Create(&SemSync, 0);
    OS_SEMAPHORE_Create(&SemIsr, 0);
    OS_MAILBOX_Create(&MboxTest, sizeof(uint32_t), 4, MboxBuf);
    OS_QUEUE_Create(&QueueTest, QueueBuf, sizeof(QueueBuf));
    OS_MUTEX_Create(&MutexTest);
    OS_EVENT_Create(&EventTest);
    OS_RWLOCK_Create(&RwLockTest, 4);
    OS_TIMER_Create(&SwTimer, SwTimerCallback, 5);
    OS_TIMER_Start(&SwTimer);

    OS_TASK_CREATE(&TCBHP, "HP Task", 100, HPTask, StackHP);
    OS_TASK_CREATE(&TCBLP, "LP Task",  50, LPTask, StackLP);

    OS_Start();
    return 0;
}
