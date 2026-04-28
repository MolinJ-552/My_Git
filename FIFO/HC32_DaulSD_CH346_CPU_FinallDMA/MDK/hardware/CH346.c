#include "CH346.h"
#include "hc32_ll_gpio.h"
#include "hc32_ll_utility.h"
#include "main.h"
#include "stdlib.h"
#include "string.h"
#include "usart.h"

static volatile uint8_t m_u8ParaDmaDone = 1U;
static volatile uint32_t m_u32ParaDmaTimeout = 0UL;
static volatile uint32_t m_u32ParaDmaReqErr = 0UL;
static volatile uint32_t m_u32ParaDmaTransErr = 0UL;
static volatile uint32_t m_u32ParaDmaStartErr = 0UL;

__attribute__((aligned(4))) slv_para_buf_t para_t[CH346_BLKNUM];
uint32_t load, deal;
uint8_t RD0_WR1;

static void Para_Host_Delay(void)
{
    __NOP();
    __NOP();
    __NOP();
    __NOP();
    __NOP();
}

static uint8_t Para_WaitWriteReady(void)
{
    uint32_t u32Timeout = CH346_WRNF_WAIT_TIMEOUT;

    while (WRNF_IS_HI())
    {
        if (0UL == u32Timeout--)
        {
            return 0U;
        }
    }

    return 1U;
}

static void Para_WR_SetGpioHigh(void)
{
    GPIO_REG_Unlock();
    GPIO_AnalogCmd(CH346_CTRL_PORT, CH346_WR_PIN, DISABLE);
    GPIO_SetFunc(CH346_CTRL_PORT, CH346_WR_PIN, GPIO_FUNC_0);
    GPIO_REG_Lock();
    WR_HIGH();
}

static void Para_WR_SetTmraOutput(void)
{
    GPIO_REG_Unlock();
    GPIO_AnalogCmd(CH346_CTRL_PORT, CH346_WR_PIN, DISABLE);
    GPIO_SetFunc(CH346_CTRL_PORT, CH346_WR_PIN, PARA_WR_PIN_FUNC);
    GPIO_REG_Lock();
}

static void Para_DmaTmra_Config(void)
{
    stc_dma_init_t stcDmaInit;
    stc_tmra_init_t stcTmraInit;
    stc_tmra_pwm_init_t stcPwmInit;

    PARA_DMA_CLK_ENABLE();
    PARA_WR_TMRA_CLK_ENABLE();

    TMRA_Stop(PARA_WR_TMRA_UNIT);
    TMRA_PWM_OutputCmd(PARA_WR_TMRA_UNIT, PARA_WR_TMRA_CH, DISABLE);

    (void)DMA_StructInit(&stcDmaInit);
    stcDmaInit.u32IntEn = DMA_INT_DISABLE;
    stcDmaInit.u32DataWidth = DMA_DATAWIDTH_8BIT;
    stcDmaInit.u32SrcAddrInc = DMA_SRC_ADDR_INC;
    stcDmaInit.u32DestAddrInc = DMA_DEST_ADDR_FIX;
    stcDmaInit.u32SrcAddr = 0UL;
    stcDmaInit.u32DestAddr = PARA_PODRE_ADDR;
    stcDmaInit.u32BlockSize = 1UL;
    stcDmaInit.u32TransCount = 0UL;
    if (LL_OK != DMA_Init(PARA_DMA_UNIT, PARA_DMA_CH, &stcDmaInit))
    {
        for (;;)
        {
        }
    }

    AOS_SetTriggerEventSrc(PARA_DMA_TRIG_CH, PARA_WR_TMRA_EVT_TRIG);
    DMA_ClearTransCompleteStatus(PARA_DMA_UNIT, DMA_FLAG_TC_CH2);
    DMA_ClearErrStatus(PARA_DMA_UNIT, DMA_FLAG_REQ_ERR_CH2 | DMA_FLAG_TRANS_ERR_CH2);
    DMA_Cmd(PARA_DMA_UNIT, ENABLE);

    (void)TMRA_StructInit(&stcTmraInit);
    stcTmraInit.u8CountSrc = TMRA_CNT_SRC_SW;
    stcTmraInit.sw_count.u8ClockDiv = TMRA_CLK_DIV1;
    stcTmraInit.sw_count.u8CountMode = TMRA_MD_SAWTOOTH;
    stcTmraInit.sw_count.u8CountDir = TMRA_DIR_UP;
    stcTmraInit.u32PeriodValue = PARA_WR_PERIOD_TICK;
    if (LL_OK != TMRA_Init(PARA_WR_TMRA_UNIT, &stcTmraInit))
    {
        for (;;)
        {
        }
    }

    (void)TMRA_PWM_StructInit(&stcPwmInit);
    stcPwmInit.u32CompareValue = PARA_WR_FALL_TICK;
    stcPwmInit.u16StartPolarity = TMRA_PWM_HIGH;
    stcPwmInit.u16StopPolarity = TMRA_PWM_HIGH;
    stcPwmInit.u16CompareMatchPolarity = TMRA_PWM_LOW;
    stcPwmInit.u16PeriodMatchPolarity = TMRA_PWM_HIGH;
    if (LL_OK != TMRA_PWM_Init(PARA_WR_TMRA_UNIT, PARA_WR_TMRA_CH, &stcPwmInit))
    {
        for (;;)
        {
        }
    }
}

void Para_GPIO_Init(void)
{
    stc_gpio_init_t stcGpioInit;
    (void)GPIO_StructInit(&stcGpioInit);

    GPIO_REG_Unlock();

    /* 解除模拟功能: PC0~PC7 (数据总线), PE8~PE14 (控制总线) */
    GPIO_AnalogCmd(GPIO_PORT_C, PC_DATA_PINS, DISABLE);
    GPIO_AnalogCmd(GPIO_PORT_E,
                   CH346_CS_PIN | CH346_RD_PIN | CH346_WR_PIN | CH346_A0_PIN |
                   CH346_RDNE_PIN | CH346_WRNF_PIN | CH346_LED_PIN,
                   DISABLE);

    /* 设置为 GPIO 功能 */
    GPIO_SetFunc(GPIO_PORT_C, PC_DATA_PINS, GPIO_FUNC_0);
    GPIO_SetFunc(GPIO_PORT_E,
                 CH346_CS_PIN | CH346_RD_PIN | CH346_WR_PIN | CH346_A0_PIN |
                 CH346_RDNE_PIN | CH346_WRNF_PIN | CH346_LED_PIN,
                 GPIO_FUNC_0);

    /* 输出引脚: PE8(CS) PE9(RD) PE10(WR) PE11(A0) PE14(LED), PC0~PC7(DATA) */
    stcGpioInit.u16PinState = PIN_STAT_SET;
    stcGpioInit.u16PinDir = PIN_DIR_OUT;
    stcGpioInit.u16PinOutputType = PIN_OUT_TYPE_CMOS;
    stcGpioInit.u16PinDrv = PIN_HIGH_DRV;
    stcGpioInit.u16Latch = PIN_LATCH_OFF;
    stcGpioInit.u16PullUp = PIN_PU_OFF;
    stcGpioInit.u16Invert = PIN_INVT_OFF;
    stcGpioInit.u16ExtInt = PIN_EXTINT_OFF;
    stcGpioInit.u16PinAttr = PIN_ATTR_DIGITAL;
    (void)GPIO_Init(GPIO_PORT_E,
                    CH346_CS_PIN | CH346_RD_PIN | CH346_WR_PIN | CH346_A0_PIN | CH346_LED_PIN,
                    &stcGpioInit);
    (void)GPIO_Init(GPIO_PORT_C, PC_DATA_PINS, &stcGpioInit);

    /* 输入引脚: PE12(RDNE) PE13(WRNF) */
    stcGpioInit.u16PinState = PIN_STAT_SET;
    stcGpioInit.u16PinDir = PIN_DIR_IN;
    stcGpioInit.u16PinOutputType = PIN_OUT_TYPE_CMOS;
    stcGpioInit.u16PinDrv = PIN_HIGH_DRV;
    stcGpioInit.u16Latch = PIN_LATCH_OFF;
    stcGpioInit.u16PullUp = PIN_PU_OFF;
    stcGpioInit.u16Invert = PIN_INVT_OFF;
    stcGpioInit.u16ExtInt = PIN_EXTINT_OFF;
    stcGpioInit.u16PinAttr = PIN_ATTR_DIGITAL;
    (void)GPIO_Init(GPIO_PORT_E, CH346_RDNE_PIN | CH346_WRNF_PIN, &stcGpioInit);

    LED_HI();
    GPIO_REG_Lock();
}

void Para_DMA_Init(void)
{
    Para_DmaTmra_Config();
    Para_WR_SetGpioHigh();
    m_u8ParaDmaDone = 1U;

    /* 确保 PE10(WR) 为 GPIO 模式并输出高电平 */
    GPIO_REG_Unlock();
    GPIO_AnalogCmd(CH346_CTRL_PORT, CH346_WR_PIN, DISABLE);
    GPIO_SetFunc(CH346_CTRL_PORT, CH346_WR_PIN, GPIO_FUNC_0);
    GPIO_REG_Lock();

    WR_HIGH();
}

void Para_DMA_WriteBurst(const uint8_t *pu8Data, uint32_t u32Len)
{
    volatile uint32_t u32Delay;
    uint32_t i;
    uint8_t u8DmaOk;
    uint32_t u32ReqErrBefore;
    uint32_t u32TransErrBefore;
    uint32_t u32TimeoutBefore;

    if ((NULL == pu8Data) || (0U == u32Len))
    {
        return;
    }

    if (1U == u32Len)
    {
        Para_FastWrite_Byte(pu8Data[0]);
        return;
    }

    DATA_BUS_SET_OUTPUT();
    m_u8ParaDmaDone = 0U;
    u32ReqErrBefore = m_u32ParaDmaReqErr;
    u32TransErrBefore = m_u32ParaDmaTransErr;
    u32TimeoutBefore = m_u32ParaDmaTimeout;

    TMRA_Stop(PARA_WR_TMRA_UNIT);
    TMRA_PWM_OutputCmd(PARA_WR_TMRA_UNIT, PARA_WR_TMRA_CH, DISABLE);
    DMA_ChCmd(PARA_DMA_UNIT, PARA_DMA_CH, DISABLE);

    DATA_BUS_WRITE(pu8Data[0]);
    if ((LL_OK != DMA_SetSrcAddr(PARA_DMA_UNIT, PARA_DMA_CH, (uint32_t)&pu8Data[1])) ||
        (LL_OK != DMA_SetDestAddr(PARA_DMA_UNIT, PARA_DMA_CH, PARA_PODRE_ADDR)) ||
        (LL_OK != DMA_SetBlockSize(PARA_DMA_UNIT, PARA_DMA_CH, 1U)) ||
        (LL_OK != DMA_SetTransCount(PARA_DMA_UNIT, PARA_DMA_CH, (uint16_t)(u32Len - 1U))))
    {
        m_u32ParaDmaStartErr++;
        for (i = 0U; i < u32Len; i++)
        {
            Para_FastWrite_Byte(pu8Data[i]);
        }
        return;
    }
    DMA_ClearTransCompleteStatus(PARA_DMA_UNIT, DMA_FLAG_TC_CH2);
    DMA_ClearErrStatus(PARA_DMA_UNIT, DMA_FLAG_REQ_ERR_CH2 | DMA_FLAG_TRANS_ERR_CH2);

    TMRA_ClearStatus(PARA_WR_TMRA_UNIT, TMRA_FLAG_ALL);
    TMRA_SetCountValue(PARA_WR_TMRA_UNIT, 0UL);
    Para_WR_SetTmraOutput();
    TMRA_PWM_OutputCmd(PARA_WR_TMRA_UNIT, PARA_WR_TMRA_CH, ENABLE);
    if (LL_OK != DMA_ChCmd(PARA_DMA_UNIT, PARA_DMA_CH, ENABLE))
    {
        m_u32ParaDmaStartErr++;
        Para_DMA_Stop();
        for (i = 0U; i < u32Len; i++)
        {
            Para_FastWrite_Byte(pu8Data[i]);
        }
        return;
    }
    TMRA_Start(PARA_WR_TMRA_UNIT);

    u8DmaOk = Para_DMA_WaitDone();
    for (u32Delay = 0UL; u32Delay < 160UL; u32Delay++)
    {
        __NOP();
    }
    Para_DMA_Stop();

    if (0U == u8DmaOk)
    {
        printf("FIFO DMA wait failed, req+%lu trans+%lu timeout+%lu start=%lu total=%lu/%lu/%lu\r\n",
               m_u32ParaDmaReqErr - u32ReqErrBefore,
               m_u32ParaDmaTransErr - u32TransErrBefore,
               m_u32ParaDmaTimeout - u32TimeoutBefore,
               m_u32ParaDmaStartErr,
               m_u32ParaDmaReqErr,
               m_u32ParaDmaTransErr,
               m_u32ParaDmaTimeout);
    }
}

uint8_t Para_DMA_IsDone(void)
{
    if (SET == DMA_GetTransCompleteStatus(PARA_DMA_UNIT, DMA_FLAG_TC_CH2))
    {
        DMA_ChCmd(PARA_DMA_UNIT, PARA_DMA_CH, DISABLE);
        m_u8ParaDmaDone = 1U;
    }
    return m_u8ParaDmaDone;
}

uint8_t Para_DMA_WaitDone(void)
{
    uint32_t u32Timeout = PARA_DMA_WAIT_TIMEOUT;

    while (0U == Para_DMA_IsDone())
    {
        if (SET == DMA_GetErrStatus(PARA_DMA_UNIT, DMA_FLAG_TRANS_ERR_CH2))
        {
            m_u32ParaDmaTransErr++;
            return 0U;
        }

        if (SET == DMA_GetErrStatus(PARA_DMA_UNIT, DMA_FLAG_REQ_ERR_CH2))
        {
            m_u32ParaDmaReqErr++;
            DMA_ClearErrStatus(PARA_DMA_UNIT, DMA_FLAG_REQ_ERR_CH2);
        }

        if (0UL == u32Timeout--)
        {
            m_u32ParaDmaTimeout++;
            return 0U;
        }
    }

    return 1U;
}

void Para_DMA_Stop(void)
{
    TMRA_PWM_OutputCmd(PARA_WR_TMRA_UNIT, PARA_WR_TMRA_CH, DISABLE);
    TMRA_Stop(PARA_WR_TMRA_UNIT);
    DMA_ChCmd(PARA_DMA_UNIT, PARA_DMA_CH, DISABLE);
    Para_WR_SetGpioHigh();
    m_u8ParaDmaDone = 1U;
}

void Para_Host_WriteBulkCPU(const uint8_t *pu8Data, uint32_t u32Len)
{
    if ((NULL == pu8Data) || (0U == u32Len))
    {
        return;
    }

    Para_DMA_WriteBurst(pu8Data, u32Len);
}

void Para_Host_WriteSDFrame(const uint8_t *pu8FrameData, uint32_t u32FrameLen)
{
    uint32_t u32Offset = 0U;
    uint32_t u32ChunkLen;
    uint16_t ofs;
    uint8_t *p;
    uint8_t au8Header[4];

    DATA_BUS_SET_OUTPUT();

    while (u32Offset < u32FrameLen)
    {
        u32ChunkLen = u32FrameLen - u32Offset;
        if (u32ChunkLen > 512U)
        {
            u32ChunkLen = 512U;
        }

        if (0U == Para_WaitWriteReady())
        {
            return;
        }

        para_t[deal & CH346_BLKMASK].len = u32ChunkLen;

        p = (uint8_t *)&(para_t[deal & CH346_BLKMASK].len);
        ofs = (uint16_t)((uint32_t)p - (uint32_t)(uint8_t *)para_t);

        Para_Host_Write_CMD(DEF_CMD_SLV_PARA_WR);

        Para_FastWrite_Byte((uint8_t)ofs);
        Para_FastWrite_Byte((uint8_t)(ofs >> 8));
        Para_FastWrite_Byte((uint8_t)(u32ChunkLen + 4U));
        Para_FastWrite_Byte((uint8_t)((u32ChunkLen + 4U) >> 8));

        //Para_Host_Delay();

        au8Header[0] = (uint8_t)(u32ChunkLen & 0xFFU);
        au8Header[1] = (uint8_t)((u32ChunkLen >> 8) & 0xFFU);
        au8Header[2] = (uint8_t)((u32ChunkLen >> 16) & 0xFFU);
        au8Header[3] = (uint8_t)((u32ChunkLen >> 24) & 0xFFU);

        Para_FastWrite_Byte(au8Header[0]);
        Para_FastWrite_Byte(au8Header[1]);
        Para_FastWrite_Byte(au8Header[2]);
        Para_FastWrite_Byte(au8Header[3]);

        Para_Host_WriteBulkCPU(&pu8FrameData[u32Offset], u32ChunkLen);

        CS_HIGH_FAST();
        deal++;
        u32Offset += u32ChunkLen;
    }
}

void Para_Host_Write_CMD(uint8_t cmd)
{
    DATA_BUS_SET_OUTPUT();
    DATA_BUS_WRITE(cmd);
    A0_HIGH_FAST();
    CS_LOW_FAST();

    //Para_Host_Delay();
    //Para_Host_Delay();

    WR_LOW_FAST();
    __NOP();
    __NOP();
    __NOP();
    __NOP();
    __NOP();
    __NOP();
//    __NOP();
//    __NOP();
//    __NOP();
//    __NOP();
    //__NOP();
    //__NOP();
    //__NOP();
    WR_HIGH_FAST();
//    __NOP();
//    __NOP();
    A0_LOW_FAST();
}

void Para_Host_Write_Data(uint8_t data)
{
    DATA_BUS_WRITE(data);
    __NOP();
    __NOP();
    WR_LOW_FAST();
    __NOP();
    WR_HIGH_FAST();
    __NOP();
    __NOP();
}

void Para_Host_ResetOfs(void)
{
    uint8_t retry;
    uint8_t temp8;

    retry = 0U;
    do
    {
        Para_Host_Write_CMD(DEF_CMD_SLV_PARA_RD);
        Para_Host_Write_Data(0x00);
        Para_Host_Write_Data(0x00);
        Para_Host_Write_Data(0x01);
        Para_Host_Write_Data(0x00);

        Para_Host_Delay();
        DATA_BUS_SET_INPUT();

        RD_LOW_FAST();
        __NOP();
        __NOP();
        __NOP();
        __NOP();
        __NOP();
        RD_HIGH_FAST();
        __NOP();
        __NOP();
        __NOP();
        __NOP();
        __NOP();
        temp8 = DATA_BUS_READ();

        CS_HIGH_FAST();

        printf("%d : %d\n", retry, temp8);
        if ((retry > 0U) && (temp8 == 0U))
        {
            break;
        }

        DDL_DelayMS(10);
        retry++;
    } while (retry < RESET_RETRY_MAX);

    if (retry >= RESET_RETRY_MAX)
    {
        while (1)
        {
        }
    }

    printf("CH346 Reset OK\r\n");
}

void Para_Host_Read(void)
{
    uint32_t i;
    uint8_t *p;
    uint16_t ofs;
    uint16_t len;

    p = (uint8_t *)&(para_t[load & CH346_BLKMASK].len);
    ofs = (uint16_t)((uint32_t)p - (uint32_t)(uint8_t *)para_t);
    len = 512U;

    Para_Host_Write_CMD(DEF_CMD_SLV_PARA_RD);
    Para_Host_Write_Data((uint8_t)ofs);
    Para_Host_Write_Data((uint8_t)(ofs >> 8));
    Para_Host_Write_Data((uint8_t)(len + 4U));
    Para_Host_Write_Data((uint8_t)((len + 4U) >> 8));

    Para_Host_Delay();
    DATA_BUS_SET_INPUT();

    i = 0U;
    while (i < 516U)
    {
        RD_LOW_FAST();
        RD_HIGH_FAST();
        p[i] = DATA_BUS_READ();
        i++;
    }

    CS_HIGH_FAST();
}

void Para_Host_Write(void)
{
    uint32_t i;
    uint8_t *p;
    uint16_t ofs;
    uint16_t len;

    p = (uint8_t *)&(para_t[deal & CH346_BLKMASK].len);
    ofs = (uint16_t)((uint32_t)p - (uint32_t)(uint8_t *)para_t);
    len = (uint16_t)para_t[deal & CH346_BLKMASK].len;

    Para_Host_Write_CMD(DEF_CMD_SLV_PARA_WR);
    Para_Host_Write_Data((uint8_t)ofs);
    Para_Host_Write_Data((uint8_t)(ofs >> 8));
    Para_Host_Write_Data((uint8_t)(len + 4U));
    Para_Host_Write_Data((uint8_t)((len + 4U) >> 8));

    Para_Host_Delay();

    i = 0U;
    while (i < (len + 4U))
    {
        Para_FastWrite_Byte(p[i]);
        i++;
    }

    CS_HIGH_FAST();
}
