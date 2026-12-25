#include "xaxidma.h"
#include "xil_cache.h"
#include "xil_io.h"
#include "xil_printf.h"
#include "xil_types.h"
#include "xparameters.h"
#include "xstatus.h"

#include <stdint.h>

#define QEC_BASE 0x80010000
#define QEC_CTRL 0x000U
#define QEC_STATUS 0x004U
#define QEC_ID 0x008U
#define QEC_D 0x010U
#define QEC_ROUNDS 0x014U
#define QEC_NZDET 0x018U
#define QEC_BEATS 0x01CU
#define QEC_BATCH_LEN 0x020U
#define QEC_RES_BEATS 0x02CU
#define QEC_NEDGE 0x030U
#define QEC_CTRL_ENABLE 1U
#define QEC_CTRL_CLEAR 2U
#define QEC_STATUS_BUSY 1U

typedef struct { uint64_t correction; uint32_t prediction; } model_result_t;

/* C reference oracle for the current d=3, ROUNDS=1 bitstream. */
static model_result_t model_decode(uint64_t syndrome)
{
    /* All 16 syndromes, from the RTL simulation of commit a76cdba, which matches model/qec_model.py. */
    static const model_result_t table[16] = {
        /* 0x0 */ {0x000U, 0U},
        /* 0x1 */ {0x040U, 0U},
        /* 0x2 */ {0x001U, 1U},
        /* 0x3 */ {0x008U, 0U},
        /* 0x4 */ {0x080U, 0U},
        /* 0x5 */ {0x0C0U, 0U},
        /* 0x6 */ {0x010U, 0U},
        /* 0x7 */ {0x0C1U, 1U},
        /* 0x8 */ {0x004U, 1U},
        /* 0x9 */ {0x044U, 1U},
        /* 0xA */ {0x005U, 0U},
        /* 0xB */ {0x00CU, 1U},
        /* 0xC */ {0x020U, 0U},
        /* 0xD */ {0x060U, 0U},
        /* 0xE */ {0x085U, 0U},
        /* 0xF */ {0x028U, 0U},
    };
    return table[syndrome & 0xFU];
}

static uint32_t qec_read(uint32_t offset) { return Xil_In32(QEC_BASE + offset); }
static void qec_write(uint32_t offset, uint32_t value) { Xil_Out32(QEC_BASE + offset, value); }

static int wait_qec_idle(void)
{
    uint32_t i;
    for (i = 0U; i < 100000000U; ++i)
        if ((qec_read(QEC_STATUS) & QEC_STATUS_BUSY) == 0U) return 1;
    return 0;
}

static int check_qec_identity(void)
{
    uint32_t id = qec_read(QEC_ID);
    uint32_t d = qec_read(QEC_D);
    uint32_t rounds = qec_read(QEC_ROUNDS);
    uint32_t nzdet = qec_read(QEC_NZDET);
    uint32_t beats = qec_read(QEC_BEATS);
    uint32_t res_beats = qec_read(QEC_RES_BEATS);
    uint32_t nedge = qec_read(QEC_NEDGE);
    xil_printf("QEC ID=%08x D=%d R=%d NZDET=%d BEATS=%d RES_BEATS=%d NEDGE=%d\r\n",
               id, d, rounds, nzdet, beats, res_beats, nedge);
    return id == 0x51454344U && d == 3U && rounds == 1U && nzdet == 4U &&
           beats == 1U && res_beats == 2U && nedge == 9U;
}

static int run_case(XAxiDma *dma, uint64_t syndrome)
{
    static uint64_t input __attribute__((aligned(64)));
    static uint64_t output[2] __attribute__((aligned(64)));
    model_result_t expected = model_decode(syndrome);
    uint32_t header;
    uint64_t correction;
    uint32_t i;
    int status, tx_done = 0, rx_done = 0, pass;

    input = syndrome;
    output[0] = UINT64_MAX;
    output[1] = UINT64_MAX;
    Xil_DCacheFlushRange((UINTPTR)&input, sizeof(input));
    Xil_DCacheFlushRange((UINTPTR)output, sizeof(output));

    qec_write(QEC_CTRL, 0U);
    if (!wait_qec_idle()) return 0;
    qec_write(QEC_CTRL, QEC_CTRL_CLEAR);
    qec_write(QEC_BATCH_LEN, 1U);

    status = XAxiDma_SimpleTransfer(dma, (UINTPTR)output, sizeof(output),
                                    XAXIDMA_DEVICE_TO_DMA);
    if (status != XST_SUCCESS) { xil_printf("S2MM setup failed: %d\r\n", status); return 0; }
    qec_write(QEC_CTRL, QEC_CTRL_ENABLE);
    status = XAxiDma_SimpleTransfer(dma, (UINTPTR)&input, sizeof(input),
                                    XAXIDMA_DMA_TO_DEVICE);
    if (status != XST_SUCCESS) {
        xil_printf("MM2S setup failed: %d\r\n", status);
        qec_write(QEC_CTRL, 0U);
        return 0;
    }

    for (i = 0U; i < 100000000U; ++i) {
        tx_done = !XAxiDma_Busy(dma, XAXIDMA_DMA_TO_DEVICE);
        rx_done = !XAxiDma_Busy(dma, XAXIDMA_DEVICE_TO_DMA);
        if (tx_done && rx_done) break;
    }
    Xil_DCacheInvalidateRange((UINTPTR)output, sizeof(output));
    qec_write(QEC_CTRL, 0U);

    header = (uint32_t)output[0];
    correction = output[1];
    pass = tx_done && rx_done && (header & 1U) == expected.prediction &&
           correction == expected.correction && (header & 7U) == expected.prediction;
    xil_printf("CASE syn=%02x header=%08x corr=%08x%08x exp=%08x%08x %s\r\n",
               (unsigned)syndrome, header, (uint32_t)(correction >> 32),
               (uint32_t)correction, (uint32_t)(expected.correction >> 32),
               (uint32_t)expected.correction, pass ? "PASS" : "FAIL");
    return pass;
}

/* All 16 syndromes in one transfer. The DMA raises TLAST once, so this only works with the MM2S framer. */
static int run_batch(XAxiDma *dma)
{
    static uint64_t input[16] __attribute__((aligned(64)));
    static uint64_t output[32] __attribute__((aligned(64)));
    uint32_t i, good = 0U;
    int status, tx_done = 0, rx_done = 0;

    for (i = 0U; i < 16U; ++i) input[i] = i;
    for (i = 0U; i < 32U; ++i) output[i] = UINT64_MAX;
    Xil_DCacheFlushRange((UINTPTR)input, sizeof(input));
    Xil_DCacheFlushRange((UINTPTR)output, sizeof(output));

    qec_write(QEC_CTRL, 0U);
    if (!wait_qec_idle()) return 0;
    qec_write(QEC_CTRL, QEC_CTRL_CLEAR);
    qec_write(QEC_BATCH_LEN, 16U);

    status = XAxiDma_SimpleTransfer(dma, (UINTPTR)output, sizeof(output),
                                    XAXIDMA_DEVICE_TO_DMA);
    if (status != XST_SUCCESS) { xil_printf("S2MM setup failed: %d\r\n", status); return 0; }
    qec_write(QEC_CTRL, QEC_CTRL_ENABLE);
    status = XAxiDma_SimpleTransfer(dma, (UINTPTR)input, sizeof(input),
                                    XAXIDMA_DMA_TO_DEVICE);
    if (status != XST_SUCCESS) {
        xil_printf("MM2S setup failed: %d\r\n", status);
        qec_write(QEC_CTRL, 0U);
        return 0;
    }

    for (i = 0U; i < 100000000U; ++i) {
        tx_done = !XAxiDma_Busy(dma, XAXIDMA_DMA_TO_DEVICE);
        rx_done = !XAxiDma_Busy(dma, XAXIDMA_DEVICE_TO_DMA);
        if (tx_done && rx_done) break;
    }
    Xil_DCacheInvalidateRange((UINTPTR)output, sizeof(output));
    qec_write(QEC_CTRL, 0U);

    for (i = 0U; i < 16U; ++i) {
        model_result_t expected = model_decode(i);
        if (((uint32_t)output[2U * i] & 7U) == expected.prediction &&
            output[2U * i + 1U] == expected.correction) ++good;
    }
    xil_printf("BATCH of 16 in one transfer: %d of 16 right %s\r\n", (int)good,
               (tx_done && rx_done && good == 16U) ? "PASS" : "FAIL");
    return tx_done && rx_done && good == 16U;
}

int main(void)
{
#ifndef XPAR_XAXIDMA_0_BASEADDR
    xil_printf("XPAR_XAXIDMA_0_BASEADDR is not defined\r\n");
    return 1;
#else
    XAxiDma dma;
    XAxiDma_Config *config;
    unsigned i;
    int status, pass = 1;

    xil_printf("qec_hw_test: ALINX 4EV standalone C smoke test\r\n");
    config = XAxiDma_LookupConfig(XPAR_XAXIDMA_0_BASEADDR);
    if (config == NULL) { xil_printf("XAxiDma configuration not found\r\n"); return 1; }
    status = XAxiDma_CfgInitialize(&dma, config);
    if (status != XST_SUCCESS) { xil_printf("XAxiDma initialization failed: %d\r\n", status); return 1; }
    if (XAxiDma_HasSg(&dma)) { xil_printf("Scatter-gather DMA enabled; simple mode required\r\n"); return 1; }
    XAxiDma_IntrDisable(&dma, XAXIDMA_IRQ_ALL_MASK, XAXIDMA_DMA_TO_DEVICE);
    XAxiDma_IntrDisable(&dma, XAXIDMA_IRQ_ALL_MASK, XAXIDMA_DEVICE_TO_DMA);
    XAxiDma_Reset(&dma);
    while (!XAxiDma_ResetIsDone(&dma)) { }

    /* Reported, not fatal: the log then shows which build was tested. */
    xil_printf("identity: %s\r\n", check_qec_identity() ? "PASS" : "FAIL");
    for (i = 0U; i < 16U; ++i)
        pass = run_case(&dma, i) && pass;
    pass = run_batch(&dma) && pass;
    qec_write(QEC_CTRL, 0U);
    xil_printf("qec_hw_test: %s\r\n", pass ? "PASS" : "FAIL");
    return pass ? 0 : 3;
#endif
}