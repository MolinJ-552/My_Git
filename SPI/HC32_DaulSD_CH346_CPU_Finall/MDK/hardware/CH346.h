#ifndef CH346_H
#define CH346_H

#include "main.h"
#include "hc32_ll_aos.h"
#include "hc32_ll_dma.h"
#include "hc32_ll_gpio.h"
#include "hc32_ll_spi.h"

#define HOST_RD_TYPE                1U
#define BLOCK_NUM                   1U

#define CH346_BLKNUM                16U
#define CH346_BLKMASK               (CH346_BLKNUM - 1U)
#define GET_REMAIN()                (load - deal)
#define GET_FREE()                  (BLOCK_NUM - GET_REMAIN())

typedef struct {
    uint32_t len;
    uint8_t buf[512];
} slv_para_buf_t;

extern slv_para_buf_t para_t[CH346_BLKNUM];
extern uint32_t load, deal;
extern uint8_t RD0_WR1;

/*
 * CH346 passive SPI wiring assumption for this board:
 * PC2  -> SPI_RDNE (CH346 D2)
 * PC3  -> SPI_WRNF (CH346 D3)
 * PC5  -> SCS
 * PC6  -> SPI3_SCK  (Function43)
 * PE12 -> SPI3_MOSI (Function40)
 * PE13 -> SPI3_MISO (Function41)
 * PE11 -> SPI_RWS  (requires routing/jumper to CH346 TXD0/SPI_RWS pin)
 * PE14 -> LED      (kept as status output)
 */
#define CH346_FLOW_PORT             GPIO_PORT_C
#define CH346_CS_PORT               GPIO_PORT_C
#define CH346_SPI_SCK_PORT          GPIO_PORT_C
#define CH346_SPI_IO_PORT           GPIO_PORT_E
#define CH346_CTRL_PORT             GPIO_PORT_E

#define CH346_SPI_RDNE_PIN          GPIO_PIN_02
#define CH346_SPI_WRNF_PIN          GPIO_PIN_03
#define CH346_SPI_CS_PIN            GPIO_PIN_05
#define CH346_SPI_SCK_PIN           GPIO_PIN_06
#define CH346_SPI_MOSI_PIN          GPIO_PIN_12
#define CH346_SPI_MISO_PIN          GPIO_PIN_13

#define CH346_SPI_RWS_PIN           GPIO_PIN_11
#define CH346_LED_PIN               GPIO_PIN_14

#define CH346_SPI_SCK_FUNC          GPIO_FUNC_43
#define CH346_SPI_MOSI_FUNC         GPIO_FUNC_40
#define CH346_SPI_MISO_FUNC         GPIO_FUNC_41
#define CH346_SPI_UNIT              CM_SPI3
#define CH346_SPI_CLK_ENABLE()      FCG_Fcg1PeriphClockCmd(FCG1_PERIPH_SPI3, ENABLE)
#define CH346_SPI_TIMEOUT           (SystemCoreClock / 100U)
#define CH346_SPI_USE_DMA_TX        0U

#define CH346_SPI_DMA_UNIT          CM_DMA1
#define CH346_SPI_DMA_CLK_ENABLE()  FCG_Fcg0PeriphClockCmd(FCG0_PERIPH_DMA1 | FCG0_PERIPH_AOS, ENABLE)
#define CH346_SPI_DMA_TX_CH         DMA_CH2
#define CH346_SPI_DMA_RX_CH         DMA_CH3
#define CH346_SPI_DMA_TX_TRIG_CH    AOS_DMA1_2
#define CH346_SPI_DMA_RX_TRIG_CH    AOS_DMA1_3
#define CH346_SPI_DMA_TX_TRIG_SRC   EVT_SRC_SPI3_SPTI
#define CH346_SPI_DMA_RX_TRIG_SRC   EVT_SRC_SPI3_SPRI
#define CH346_SPI_DMA_TX_TC_FLAG    DMA_FLAG_TC_CH2
#define CH346_SPI_DMA_RX_TC_FLAG    DMA_FLAG_TC_CH3

#define CH346_CS_HIGH()             GPIO_SetPins(CH346_CS_PORT, CH346_SPI_CS_PIN)
#define CH346_CS_LOW()              GPIO_ResetPins(CH346_CS_PORT, CH346_SPI_CS_PIN)
#define CH346_RWS_HIGH()            GPIO_SetPins(CH346_CTRL_PORT, CH346_SPI_RWS_PIN)
#define CH346_RWS_LOW()             GPIO_ResetPins(CH346_CTRL_PORT, CH346_SPI_RWS_PIN)
#define RDNE_IS_LO()                (GPIO_ReadInputPins(CH346_FLOW_PORT, CH346_SPI_RDNE_PIN) == PIN_RESET)
#define WRNF_IS_LO()                (GPIO_ReadInputPins(CH346_FLOW_PORT, CH346_SPI_WRNF_PIN) == PIN_RESET)
#define RDNE_IS_HI()                (GPIO_ReadInputPins(CH346_FLOW_PORT, CH346_SPI_RDNE_PIN) == PIN_SET)
#define WRNF_IS_HI()                (GPIO_ReadInputPins(CH346_FLOW_PORT, CH346_SPI_WRNF_PIN) == PIN_SET)
#define LED_HI()                    GPIO_SetPins(CH346_CTRL_PORT, CH346_LED_PIN)
#define LED_LO()                    GPIO_ResetPins(CH346_CTRL_PORT, CH346_LED_PIN)

void Para_GPIO_Init(void);
void Para_Host_Write_CMD(uint8_t cmd);
void Para_Host_Write_Data(uint8_t data);
void Para_Host_ResetOfs(void);
void Para_Host_Read(void);
void Para_Host_Write(void);
void Para_Host_LoopTest(void);
void Para_Host_Test(void);

void Para_DMA_Init(void);
void Para_DMA_WriteBurst(const uint8_t *pu8Data, uint32_t u32Len);
uint8_t Para_DMA_IsDone(void);
void Para_DMA_WaitDone(void);
void Para_DMA_Stop(void);

void Para_Host_WriteSDFrame(const uint8_t *pu8FrameData, uint32_t u32FrameLen);
void Para_Host_WriteBulkCPU(const uint8_t *pu8Data, uint32_t u32Len);

#endif
