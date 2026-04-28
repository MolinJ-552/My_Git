# 双SD卡读出 + CH346并口DMA传输 实现方案

## 背景

当前系统在 **记录模式** 下运行：ADC采样 → 4缓冲ping-pong → 双SD卡DMA写入。用户需要增加 **读取模式**：上电后通过USART接收上位机命令，MCU从两张SD卡顺序读出数据，经CH346并口传输给上位机。核心优化目标：**使用DMA将数据直接搬运到GPIO端口寄存器(PODRE)**，释放CPU。

## 关键发现

### 引脚复用关系（记录模式 vs 读取模式天然互斥）

| 引脚 | 记录模式 (ADC) | 读取模式 (CH346) |
|------|---------------|-----------------|
| PC1  | ADC CH11      | WR (写时钟)     |
| PC2  | ADC CH12      | A0 (地址)       |
| PC3  | ADC CH13      | RDNE (读非空)   |
| PA1  | USART1 TX     | RD (读时钟)     |
| PA0  | 擦除按键输入   | CS (片选)       |

> [!IMPORTANT]
> ADC和CH346共用PC1/PC2/PC3引脚，因此两个模式**不可同时运行**，这与用户的设计思路完全一致（先记录，断电后再读取）。

### DMA通道分配现状

| DMA单元 | 通道 | 用途 | 读取模式可用？ |
|---------|------|------|--------------|
| DMA1    | CH0  | SD1 TX (写SD) | ✅ 读模式不写卡 |
| DMA1    | CH1  | SD1 RX (读SD) | ✅ SD1读取使用 |
| DMA1    | CH2  | 空闲 | ✅ **可用于GPIO DMA** |
| DMA1    | CH3  | 空闲 | ✅ 备用 |
| DMA2    | CH0  | ADC  | ✅ 读模式无ADC |
| DMA2    | CH1  | 空闲 | ✅ 备用 |
| DMA2    | CH2  | SD2 TX | ✅ 读模式不写卡 |
| DMA2    | CH3  | SD2 RX | ✅ SD2读取使用 |

## User Review Required

> [!IMPORTANT]  
> **WR信号生成方式选择** — 此决策直接影响能否实现"全DMA零CPU"传输：
>
> - **方案A（推荐）**：Timer定时器产生PWM驱动WR + Timer触发DMA写PODRE，**完全无CPU参与**。但需要确认：**PC1引脚在读取模式下能否映射为某个定时器的PWM输出？** (如TMRA_x_PWMA/B)。请检查你的原理图/数据手册确认。
> - **方案B（保底）**：CPU直接寄存器写（跳过函数调用），用紧凑loop：大约 3~5 条指令/字节 @200MHz = ~50MB/s。SD读速度上限约12.5MB/s，CPU写GPIO**远超瓶颈**，实际不丢速度。

> [!WARNING]
> **PA1引脚冲突**：USART1 TX (PA1) 和 CH346 RD (PA1) 共用同一引脚。进入读取模式后将**无法使用DDL_Printf调试打印**。建议：用另一个USART或者用LED指示状态。

> [!IMPORTANT]
> **帧数记录问题**：当前记录模式下，`m_u32FrameCounter` 仅存在RAM中，掉电丢失。读取模式需要知道写了多少帧。建议在录制结束时将帧数写入SD卡Block 0作为元数据。或者让上位机命令中指定要读取的帧数。请确认你倾向哪种方式？

## Proposed Changes

### 1. 系统模式架构

#### [MODIFY] [main.c](file:///c:/Users/TEST03/Desktop/HC32_DaulSD_CH346/MDK/source/main.c)

新增系统模式状态机，`main()` 启动流程改为：

```
上电 → 初始化外设(时钟/GPIO/USART/SD) 
     → USART等候上位机命令(超时3秒)
     → 超时: 进入记录模式(现有逻辑)
     → 收到READ命令: 进入读取模式
```

新增枚举和全局变量：
```c
typedef enum {
    SYS_MODE_INIT = 0,
    SYS_MODE_RECORD,
    SYS_MODE_READOUT,
} en_sys_mode_t;

static volatile en_sys_mode_t m_enSysMode = SYS_MODE_INIT;
```

新增读取模式主循环函数 `App_ReadoutMode()`：
```c
static void App_ReadoutMode(void)
{
    // 1. 初始化CH346并口 GPIO (PC1/PC2/PC3重配为GPIO)
    // 2. 从SD1顺序读取所有帧 → 通过并口写给CH346
    // 3. 从SD2顺序读取所有帧 → 通过并口写给CH346
    // 4. 发送结束标记
}
```

---

### 2. USART命令接收

#### [MODIFY] [usart.c](file:///c:/Users/TEST03/Desktop/HC32_DaulSD_CH346/MDK/source/usart.c)
#### [MODIFY] [usart.h](file:///c:/Users/TEST03/Desktop/HC32_DaulSD_CH346/MDK/source/usart.h)

- 实现 `USART_RxFull_IrqCallback()` 中断接收
- 新增简单命令协议：
  - `0x52 0x44` ("RD") = 进入读取模式
  - `0x52 0x43` ("RC") = 进入记录模式（默认）
- 新增API：
  ```c
  uint8_t USART_HasCommand(void);     // 检查是否收到完整命令
  uint8_t USART_GetCommand(void);     // 获取命令类型
  void USART_EnableRxInt(void);       // 启用RX中断
  ```

---

### 3. SD卡读取封装

#### [MODIFY] [SD.c](file:///c:/Users/TEST03/Desktop/HC32_DaulSD_CH346/MDK/source/SD.c)
#### [MODIFY] [SD.h](file:///c:/Users/TEST03/Desktop/HC32_DaulSD_CH346/MDK/source/SD.h)

新增SD1 polling读取封装（读取模式用polling简化控制流）：
```c
int32_t SdCard_ReadBlocks(uint32_t u32BlockAddr, uint16_t u16BlockCount, 
                          uint8_t *pu8Data, uint32_t u32Timeout);
```

#### [MODIFY] [SDIOC_2.c](file:///c:/Users/TEST03/Desktop/HC32_DaulSD_CH346/MDK/source/SDIOC_2.c)
#### [MODIFY] [SDIOC_2.h](file:///c:/Users/TEST03/Desktop/HC32_DaulSD_CH346/MDK/source/SDIOC_2.h)

新增SD2 polling读取封装：
```c
int32_t Sd2Card_ReadBlocks(uint32_t u32BlockAddr, uint16_t u16BlockCount,
                           uint8_t *pu8Data, uint32_t u32Timeout);
```

---

### 4. CH346并口DMA高速写入

#### [MODIFY] [CH346.c](file:///c:/Users/TEST03/Desktop/HC32_DaulSD_CH346/MDK/hardware/CH346.c)
#### [MODIFY] [CH346.h](file:///c:/Users/TEST03/Desktop/HC32_DaulSD_CH346/MDK/hardware/CH346.h)

**4a. 方案A — Timer PWM + DMA（全硬件自动化）**

如果PC1可以映射为定时器PWM输出：

```
Timer (如TMRA1_CH1) → PWM输出到PC1(WR信号) 
                    → 同时触发DMA1_CH2
DMA1_CH2: 源=数据缓冲区(递增) → 目标=PODRE寄存器(固定)
每个Timer周期: DMA自动搬运1字节到数据总线, WR自动产生时钟脉冲
```

新增函数：
```c
void Para_DMA_Init(void);          // 初始化Timer + DMA通道
void Para_DMA_WriteBurst(const uint8_t *pu8Data, uint32_t u32Len);  // DMA批量写
uint8_t Para_DMA_IsDone(void);     // DMA传输完成检测
```

**4b. 方案B — 直接寄存器写（保底高效方案）**

绕过所有LL库函数调用，直接操作寄存器：

```c
/* 关键寄存器指针 - 编译期常量，零开销 */
#define PODRE_REG    (*((__IO uint16_t *)(&CM_GPIO->PODRE)))
#define POSRC_REG    (*((__IO uint16_t *)(&CM_GPIO->POSRC)))  /* Port C Set */
#define PORRC_REG    (*((__IO uint16_t *)(&CM_GPIO->PORRC)))  /* Port C Reset */
#define WR_PIN_MASK  (0x0002U)  /* PC1 */

/* 内联高速写：~3条ARM指令/字节 @200MHz ≈ 15ns/byte ≈ 66MB/s */
static inline void Para_FastWrite_Byte(uint8_t data)
{
    PODRE_REG = (uint16_t)data;     // 数据上总线
    PORRC_REG = WR_PIN_MASK;        // WR↓ (PORR写1=清零对应引脚)
    POSRC_REG = WR_PIN_MASK;        // WR↑ (POSR写1=置位对应引脚)
}
```

新增批量写函数（循环展开优化）：
```c
void Para_Host_WriteBulk(const uint8_t *pu8Data, uint32_t u32Len);
```

同时新增面向SD读出的高级写入函数：
```c
void Para_Host_WriteSDFrame(const uint8_t *pu8FrameData, uint32_t u32FrameLen);
```
该函数封装：命令头+ 批量数据写入 + CS控制

---

### 5. 记录模式元数据保存

#### [MODIFY] [main.c](file:///c:/Users/TEST03/Desktop/HC32_DaulSD_CH346/MDK/source/main.c)

在 `system_stop()` 或达到 `MAX_FRAME_COUNT` 时，将帧计数写入两张SD卡的Block 0：

```c
static void Save_RecordMetadata(void)
{
    uint8_t au8Meta[512] = {0};
    uint32_t *pu32 = (uint32_t *)au8Meta;
    pu32[0] = 0x48433332UL;             // 魔数 "HC32"
    pu32[1] = m_u32FrameCounter;        // 总帧数
    pu32[2] = SD_BUFFER_SIZE;           // 每帧字节数
    pu32[3] = SD_BLOCK_COUNT_PER_FRAME; // 每帧block数
    
    SD_WriteBlocks(SdioCard_GetHandle(), 0, 1, au8Meta, 2000);
    SD_WriteBlocks(Sdio2Card_GetHandle(), 0, 1, au8Meta, 2000);
}
```

---

## 读取模式数据流总览

```mermaid
sequenceDiagram
    participant Host as 上位机
    participant MCU as HC32F460
    participant SD1 as SD卡1
    participant SD2 as SD卡2
    participant CH346 as CH346

    Host->>MCU: USART发送"RD"命令
    MCU->>MCU: 切换到读取模式
    MCU->>MCU: 读Block 0元数据 → 获取总帧数N
    
    Note over MCU,CH346: === 读取SD1 ===
    loop 帧 1..N (SD1)
        MCU->>SD1: SD_ReadBlocks(block_addr, 63blocks, buf)
        SD1-->>MCU: 32256字节数据
        MCU->>CH346: Para_Host_WriteSDFrame(buf, 32256)
        CH346-->>Host: USB传输数据
    end
    
    Note over MCU,CH346: === 读取SD2 ===
    loop 帧 1..N (SD2)
        MCU->>SD2: SD_ReadBlocks(block_addr, 63blocks, buf)
        SD2-->>MCU: 32256字节数据
        MCU->>CH346: Para_Host_WriteSDFrame(buf, 32256)
        CH346-->>Host: USB传输数据
    end
    
    MCU->>Host: 传输完成信号
```

## Open Questions

> [!IMPORTANT]
> 1. **PC1能否映射为定时器输出？** 这决定能否用方案A（全DMA）。请查看HC32F460数据手册中PC1的复用功能表。如果可以用Timer PWM，速率可以完全由Timer控制，DMA无需CPU干预。
> 
> 2. **PA1冲突如何解决？** 读取模式无法用USART1打印调试信息。是否可以接受用LED指示？或者硬件上是否有第二个串口可用？
>
> 3. **帧数传递方式？** 推荐方案：录制结束写入Block 0。备选：上位机命令中携带帧数参数。
>
> 4. **读取顺序？** 目前方案是先完整读完SD1所有帧，再读SD2。是否需要交替读取（SD1帧1, SD2帧1, SD1帧2, SD2帧2...）？

## Verification Plan

### Automated Tests
1. 编译验证：`Keil MDK Build` 确保无编译/链接错误
2. 记录模式回归：写入10帧 → Block 0元数据校验
3. 读取模式：10帧数据 → CH346输出 → 上位机接收比对

### Manual Verification
1. 示波器测量WR信号频率和数据建立时间
2. 用CH346上位机工具抓取并口数据，与SD卡原始数据逐字节比对
3. 测量完整读出速率（帧/秒 × 32KB = MB/s）
