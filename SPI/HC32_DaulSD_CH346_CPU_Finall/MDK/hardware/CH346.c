#include "CH346.h"
#include "hc32_ll_fcg.h"
#include "hc32_ll_utility.h"
#include "string.h"
#include "usart.h"

static volatile uint8_t m_u8ParaDmaDone = 1U;
static uint8_t m_au8SpiTemp516[516];
static uint8_t m_u8SpiDmaDummyRx;
static uint8_t m_u8SpiDmaInitDone = 0U;

typedef struct
{
    uint32_t u32FrameCount;
    uint32_t u32ChunkCount;
    uint64_t u64TotalCycles;
    uint64_t u64WrnfWaitCycles;
    uint64_t u64SpiCycles;
} stc_ch346_prof_t;

static stc_ch346_prof_t m_stcCh346Prof = {0};

__attribute__((aligned(4))) slv_para_buf_t para_t[CH346_BLKNUM];
uint32_t load, deal;
uint8_t RD0_WR1;

#define CH346_CYCLES_TO_US(c)         ((uint32_t)((c) / (SystemCoreClock / 1000000UL)))
#define CH346_PROF_PRINT_INTERVAL     (100UL)

static void CH346_SpiWriteBuffer(const uint8_t *pu8Data, uint32_t u32Len)
{
    if ((pu8Data != NULL) && (u32Len > 0U))
    {
#if (CH346_SPI_USE_DMA_TX != 0U)
        m_u8ParaDmaDone = 0U;
        m_u8SpiDmaDummyRx = 0U;

        (void)DMA_ChCmd(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_CH, DISABLE);
        (void)DMA_ChCmd(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_RX_CH, DISABLE);
        DMA_ClearTransCompleteStatus(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_TC_FLAG | CH346_SPI_DMA_RX_TC_FLAG);

        (void)DMA_SetSrcAddr(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_CH, (uint32_t)pu8Data);
        (void)DMA_SetDestAddr(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_CH, (uint32_t)(&CH346_SPI_UNIT->DR));
        (void)DMA_SetBlockSize(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_CH, 1U);
        (void)DMA_SetTransCount(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_CH, (uint16_t)u32Len);

        (void)DMA_SetSrcAddr(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_RX_CH, (uint32_t)(&CH346_SPI_UNIT->DR));
        (void)DMA_SetDestAddr(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_RX_CH, (uint32_t)(&m_u8SpiDmaDummyRx));
        (void)DMA_SetBlockSize(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_RX_CH, 1U);
        (void)DMA_SetTransCount(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_RX_CH, (uint16_t)u32Len);

        (void)DMA_ChCmd(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_RX_CH, ENABLE);
        (void)DMA_ChCmd(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_CH, ENABLE);

        while ((RESET == DMA_GetTransCompleteStatus(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_TC_FLAG)) ||
               (RESET == DMA_GetTransCompleteStatus(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_RX_TC_FLAG)))
        {
        }

        while (RESET == SPI_GetStatus(CH346_SPI_UNIT, SPI_FLAG_IDLE))
        {
        }

        (void)DMA_ChCmd(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_CH, DISABLE);
        (void)DMA_ChCmd(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_RX_CH, DISABLE);
        DMA_ClearTransCompleteStatus(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_TC_FLAG | CH346_SPI_DMA_RX_TC_FLAG);
        m_u8ParaDmaDone = 1U;
#else
        (void)SPI_Trans(CH346_SPI_UNIT, pu8Data, u32Len, CH346_SPI_TIMEOUT);
#endif
    }
}

static void CH346_SpiReadBuffer(uint8_t *pu8Data, uint32_t u32Len)
{
    if ((pu8Data != NULL) && (u32Len > 0U))
    {
        (void)SPI_Receive(CH346_SPI_UNIT, pu8Data, u32Len, CH346_SPI_TIMEOUT);
    }
}

static void CH346_SpiEnterWriteMode(void)
{
    CH346_RWS_HIGH();
    RD0_WR1 = 1U;
}

static void CH346_SpiEnterReadMode(void)
{
    CH346_RWS_LOW();
    if (RD0_WR1 != 0U)
    {
        DDL_DelayUS(10U);
    }
    RD0_WR1 = 0U;
}

void Para_GPIO_Init(void)
{
    stc_gpio_init_t stcGpioInit;
    stc_spi_init_t stcSpiInit;
    stc_spi_delay_t stcSpiDelayCfg;
    stc_dma_init_t stcDmaInit;

    (void)GPIO_StructInit(&stcGpioInit);
    GPIO_REG_Unlock();

    GPIO_AnalogCmd(CH346_FLOW_PORT,
                   CH346_SPI_RDNE_PIN | CH346_SPI_WRNF_PIN | CH346_SPI_CS_PIN | CH346_SPI_SCK_PIN,
                   DISABLE);
    GPIO_AnalogCmd(CH346_SPI_IO_PORT, CH346_SPI_MOSI_PIN | CH346_SPI_MISO_PIN, DISABLE);
    GPIO_AnalogCmd(CH346_CTRL_PORT, CH346_SPI_RWS_PIN | CH346_LED_PIN, DISABLE);

    GPIO_SetFunc(CH346_FLOW_PORT, CH346_SPI_RDNE_PIN | CH346_SPI_WRNF_PIN | CH346_SPI_CS_PIN, GPIO_FUNC_0);
    GPIO_SetFunc(CH346_CTRL_PORT, CH346_SPI_RWS_PIN | CH346_LED_PIN, GPIO_FUNC_0);
    GPIO_SetFunc(CH346_SPI_SCK_PORT, CH346_SPI_SCK_PIN, CH346_SPI_SCK_FUNC);
    GPIO_SetFunc(CH346_SPI_IO_PORT, CH346_SPI_MOSI_PIN, CH346_SPI_MOSI_FUNC);
    GPIO_SetFunc(CH346_SPI_IO_PORT, CH346_SPI_MISO_PIN, CH346_SPI_MISO_FUNC);

    stcGpioInit.u16PinState = PIN_STAT_SET;
    stcGpioInit.u16PinDir = PIN_DIR_OUT;
    stcGpioInit.u16PinOutputType = PIN_OUT_TYPE_CMOS;
    stcGpioInit.u16PinDrv = PIN_HIGH_DRV;
    stcGpioInit.u16Latch = PIN_LATCH_OFF;
    stcGpioInit.u16PullUp = PIN_PU_OFF;
    stcGpioInit.u16Invert = PIN_INVT_OFF;
    stcGpioInit.u16ExtInt = PIN_EXTINT_OFF;
    stcGpioInit.u16PinAttr = PIN_ATTR_DIGITAL;
    (void)GPIO_Init(CH346_CS_PORT, CH346_SPI_CS_PIN, &stcGpioInit);
    (void)GPIO_Init(CH346_CTRL_PORT, CH346_SPI_RWS_PIN | CH346_LED_PIN, &stcGpioInit);
    (void)GPIO_Init(CH346_SPI_SCK_PORT, CH346_SPI_SCK_PIN, &stcGpioInit);
    (void)GPIO_Init(CH346_SPI_IO_PORT, CH346_SPI_MOSI_PIN, &stcGpioInit);

    stcGpioInit.u16PinDir = PIN_DIR_IN;
    stcGpioInit.u16PullUp = PIN_PU_OFF;
    (void)GPIO_Init(CH346_FLOW_PORT, CH346_SPI_RDNE_PIN | CH346_SPI_WRNF_PIN, &stcGpioInit);
    (void)GPIO_Init(CH346_SPI_IO_PORT, CH346_SPI_MISO_PIN, &stcGpioInit);

    CH346_CS_HIGH();
    CH346_SpiEnterWriteMode();
    LED_HI();

    (void)SPI_StructInit(&stcSpiInit);
    (void)SPI_DelayStructInit(&stcSpiDelayCfg);
    CH346_SPI_CLK_ENABLE();
    (void)SPI_DeInit(CH346_SPI_UNIT);

    stcSpiInit.u32WireMode = SPI_4_WIRE;
    stcSpiInit.u32TransMode = SPI_FULL_DUPLEX;
    stcSpiInit.u32MasterSlave = SPI_MASTER;
    stcSpiInit.u32ModeFaultDetect = SPI_MD_FAULT_DETECT_DISABLE;
    stcSpiInit.u32Parity = SPI_PARITY_INVD;
    stcSpiInit.u32SpiMode = SPI_MD_3;
    stcSpiInit.u32BaudRatePrescaler = SPI_BR_CLK_DIV4;
    stcSpiInit.u32DataBits = SPI_DATA_SIZE_8BIT;
    stcSpiInit.u32FirstBit = SPI_FIRST_MSB;
    (void)SPI_Init(CH346_SPI_UNIT, &stcSpiInit);

    stcSpiDelayCfg.u32IntervalDelay = SPI_INTERVAL_TIME_8SCK;
    stcSpiDelayCfg.u32ReleaseDelay = SPI_RELEASE_TIME_8SCK;
    stcSpiDelayCfg.u32SetupDelay = SPI_SETUP_TIME_1SCK;
    (void)SPI_DelayTimeConfig(CH346_SPI_UNIT, &stcSpiDelayCfg);
    SPI_Cmd(CH346_SPI_UNIT, ENABLE);

    CH346_SPI_DMA_CLK_ENABLE();
    (void)DMA_StructInit(&stcDmaInit);

    stcDmaInit.u32IntEn = DMA_INT_DISABLE;
    stcDmaInit.u32DataWidth = DMA_DATAWIDTH_8BIT;
    stcDmaInit.u32SrcAddrInc = DMA_SRC_ADDR_INC;
    stcDmaInit.u32DestAddrInc = DMA_DEST_ADDR_FIX;
    stcDmaInit.u32SrcAddr = 0UL;
    stcDmaInit.u32DestAddr = (uint32_t)(&CH346_SPI_UNIT->DR);
    stcDmaInit.u32BlockSize = 1U;
    stcDmaInit.u32TransCount = 0U;
    (void)DMA_Init(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_CH, &stcDmaInit);

    stcDmaInit.u32SrcAddrInc = DMA_SRC_ADDR_FIX;
    stcDmaInit.u32DestAddrInc = DMA_DEST_ADDR_FIX;
    stcDmaInit.u32SrcAddr = (uint32_t)(&CH346_SPI_UNIT->DR);
    stcDmaInit.u32DestAddr = (uint32_t)(&m_u8SpiDmaDummyRx);
    (void)DMA_Init(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_RX_CH, &stcDmaInit);

    AOS_SetTriggerEventSrc(CH346_SPI_DMA_TX_TRIG_CH, CH346_SPI_DMA_TX_TRIG_SRC);
    AOS_SetTriggerEventSrc(CH346_SPI_DMA_RX_TRIG_CH, CH346_SPI_DMA_RX_TRIG_SRC);
    DMA_Cmd(CH346_SPI_DMA_UNIT, ENABLE);
    m_u8SpiDmaInitDone = 1U;

    GPIO_REG_Lock();
}

void Para_DMA_Init(void)
{
    if (0U == m_u8SpiDmaInitDone)
    {
        Para_GPIO_Init();
    }
    m_u8ParaDmaDone = 1U;
}

void Para_DMA_WriteBurst(const uint8_t *pu8Data, uint32_t u32Len)
{
    if ((pu8Data == NULL) || (u32Len == 0U))
    {
        return;
    }

    CH346_SpiWriteBuffer(pu8Data, u32Len);
    m_u8ParaDmaDone = 1U;
}

uint8_t Para_DMA_IsDone(void)
{
    if (0U == m_u8ParaDmaDone)
    {
        if ((SET == DMA_GetTransCompleteStatus(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_TC_FLAG)) &&
            (SET == DMA_GetTransCompleteStatus(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_RX_TC_FLAG)))
        {
            m_u8ParaDmaDone = 1U;
        }
    }
    return m_u8ParaDmaDone;
}

void Para_DMA_WaitDone(void)
{
    while (0U == Para_DMA_IsDone())
    {
    }
}

void Para_DMA_Stop(void)
{
    (void)DMA_ChCmd(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_CH, DISABLE);
    (void)DMA_ChCmd(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_RX_CH, DISABLE);
    DMA_ClearTransCompleteStatus(CH346_SPI_DMA_UNIT, CH346_SPI_DMA_TX_TC_FLAG | CH346_SPI_DMA_RX_TC_FLAG);
    CH346_CS_HIGH();
    CH346_SpiEnterWriteMode();
    m_u8ParaDmaDone = 1U;
}

void Para_Host_WriteBulkCPU(const uint8_t *pu8Data, uint32_t u32Len)
{
    if ((pu8Data == NULL) || (u32Len == 0U))
    {
        return;
    }

    CH346_SpiWriteBuffer(pu8Data, u32Len);
}

void Para_Host_WriteSDFrame(const uint8_t *pu8FrameData, uint32_t u32FrameLen)
{
    uint32_t u32Offset = 0U;
    uint32_t u32ChunkLen;
    uint32_t u32FrameStartCyc;
    uint32_t u32WrnfWaitCyc = 0U;
    uint32_t u32SpiCyc = 0U;
    uint32_t u32ChunkCount = 0U;

    if ((pu8FrameData == NULL) || (u32FrameLen == 0U))
    {
        return;
    }

    u32FrameStartCyc = DWT->CYCCNT;
    CH346_SpiEnterWriteMode();
    while (u32Offset < u32FrameLen)
    {
        uint32_t u32WaitStartCyc;
        uint32_t u32SpiStartCyc;

        u32ChunkLen = u32FrameLen - u32Offset;
        if (u32ChunkLen > 512U)
        {
            u32ChunkLen = 512U;
        }

        u32WaitStartCyc = DWT->CYCCNT;
        while (WRNF_IS_HI())
        {
        }
        u32WrnfWaitCyc += DWT->CYCCNT - u32WaitStartCyc;

        CH346_CS_LOW();
        u32SpiStartCyc = DWT->CYCCNT;
        CH346_SpiWriteBuffer(&pu8FrameData[u32Offset], u32ChunkLen);
        u32SpiCyc += DWT->CYCCNT - u32SpiStartCyc;
        CH346_CS_HIGH();

        deal++;
        u32ChunkCount++;
        u32Offset += u32ChunkLen;
    }

    m_stcCh346Prof.u32FrameCount++;
    m_stcCh346Prof.u32ChunkCount += u32ChunkCount;
    m_stcCh346Prof.u64TotalCycles += (uint64_t)(DWT->CYCCNT - u32FrameStartCyc);
    m_stcCh346Prof.u64WrnfWaitCycles += (uint64_t)u32WrnfWaitCyc;
    m_stcCh346Prof.u64SpiCycles += (uint64_t)u32SpiCyc;

    if ((m_stcCh346Prof.u32FrameCount % CH346_PROF_PRINT_INTERVAL) == 0UL)
    {
        uint32_t u32AvgTotalCyc;
        uint32_t u32AvgWaitCyc;
        uint32_t u32AvgSpiCyc;
        uint32_t u32AvgOtherCyc;

        u32AvgTotalCyc = (uint32_t)(m_stcCh346Prof.u64TotalCycles / m_stcCh346Prof.u32FrameCount);
        u32AvgWaitCyc = (uint32_t)(m_stcCh346Prof.u64WrnfWaitCycles / m_stcCh346Prof.u32FrameCount);
        u32AvgSpiCyc = (uint32_t)(m_stcCh346Prof.u64SpiCycles / m_stcCh346Prof.u32FrameCount);
        u32AvgOtherCyc = u32AvgTotalCyc - u32AvgWaitCyc - u32AvgSpiCyc;

        DDL_Printf("CH346 prof: F=%lu avg_total=%lu us avg_wait_WRNF=%lu us avg_spi=%lu us avg_other=%lu us avg_chunks=%lu\r\n",
                   m_stcCh346Prof.u32FrameCount,
                   CH346_CYCLES_TO_US(u32AvgTotalCyc),
                   CH346_CYCLES_TO_US(u32AvgWaitCyc),
                   CH346_CYCLES_TO_US(u32AvgSpiCyc),
                   CH346_CYCLES_TO_US(u32AvgOtherCyc),
                   m_stcCh346Prof.u32ChunkCount / m_stcCh346Prof.u32FrameCount);

        m_stcCh346Prof.u32FrameCount = 0UL;
        m_stcCh346Prof.u32ChunkCount = 0UL;
        m_stcCh346Prof.u64TotalCycles = 0UL;
        m_stcCh346Prof.u64WrnfWaitCycles = 0UL;
        m_stcCh346Prof.u64SpiCycles = 0UL;
    }
}

void Para_Host_Write_CMD(uint8_t cmd)
{
    CH346_CS_LOW();
    CH346_SpiWriteBuffer(&cmd, 1U);
    CH346_CS_HIGH();
}

void Para_Host_Write_Data(uint8_t data)
{
    CH346_CS_LOW();
    CH346_SpiWriteBuffer(&data, 1U);
    CH346_CS_HIGH();
}

void Para_Host_ResetOfs(void)
{
    load = 0U;
    deal = 0U;
    memset(para_t, 0, sizeof(para_t));

    DDL_DelayMS(20U);
    CH346_SpiEnterReadMode();
    DDL_DelayMS(10U);
    CH346_SpiEnterWriteMode();
    DDL_DelayMS(10U);

    DDL_Printf("CH346 SPI mode ready\r\n");
}

void Para_Host_Read(void)
{
    uint16_t u16Len;
    uint16_t u16LenMirror;
    uint8_t *pu8Dst = (uint8_t *)&para_t[load & CH346_BLKMASK].len;

    CH346_SpiEnterReadMode();
    while (RDNE_IS_HI())
    {
    }

    CH346_CS_LOW();
    CH346_SpiReadBuffer((uint8_t *)&para_t[load & CH346_BLKMASK].len, 4U);
    CH346_CS_HIGH();

    u16Len = (uint16_t)((uint16_t)pu8Dst[0] | ((uint16_t)pu8Dst[1] << 8U));
    u16LenMirror = (uint16_t)((uint16_t)pu8Dst[2] | ((uint16_t)pu8Dst[3] << 8U));
    if ((u16Len == 0U) || (u16Len > 512U) || (u16Len != u16LenMirror))
    {
        para_t[load & CH346_BLKMASK].len = 0U;
        return;
    }

    DDL_DelayUS(10U);
    CH346_CS_LOW();
    CH346_SpiReadBuffer(m_au8SpiTemp516, (uint32_t)u16Len + 4U);
    CH346_CS_HIGH();

    memcpy((uint8_t *)&para_t[load & CH346_BLKMASK].len, m_au8SpiTemp516, 4U);
    memcpy(para_t[load & CH346_BLKMASK].buf, &m_au8SpiTemp516[4], u16Len);
    para_t[load & CH346_BLKMASK].len = u16Len;
    load++;
}

void Para_Host_Write(void)
{
    uint16_t u16Len;

    u16Len = (uint16_t)para_t[deal & CH346_BLKMASK].len;
    if ((0U == u16Len) || (u16Len > 512U))
    {
        return;
    }

    CH346_SpiEnterWriteMode();
    while (WRNF_IS_HI())
    {
    }

    CH346_CS_LOW();
    CH346_SpiWriteBuffer(para_t[deal & CH346_BLKMASK].buf, u16Len);
    CH346_CS_HIGH();
}
