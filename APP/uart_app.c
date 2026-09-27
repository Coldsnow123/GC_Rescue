#include "uart_app.h"

#include "protocol.h"
#include "usart.h"

#include <stdint.h>

#define UART_APP_RX_DMA_SIZE 256U /* 每路UART的DMA接收缓冲区大小，单位字节。 */

static uint8_t uart2_rx_dma[UART_APP_RX_DMA_SIZE];
static uint8_t uart3_rx_dma[UART_APP_RX_DMA_SIZE];

static void UartApp_StartReceive(UART_HandleTypeDef *huart, uint8_t *buffer)
{
    if (HAL_UARTEx_ReceiveToIdle_DMA(huart, buffer,
                                     UART_APP_RX_DMA_SIZE) == HAL_OK) {
        /* 只在空闲或满缓冲区时回调，避免半传输中断打断速度环。 */
        __HAL_DMA_DISABLE_IT(huart->hdmarx, DMA_IT_HT);
    }
}

void UartApp_Init(void)
{
    /* GPIO、DMA 和 NVIC 统一由 .ioc 生成的 MX 初始化函数配置。 */
    Protocol_Init();
    UartApp_StartReceive(&huart2, uart2_rx_dma);
    UartApp_StartReceive(&huart3, uart3_rx_dma);
}

void UartApp_Process(void)
{
    Protocol_Process();
}

void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t size)
{
    if (huart == &huart2) {
        Protocol_RxDma(PROTOCOL_PORT_DEBUG, uart2_rx_dma, size);
        UartApp_StartReceive(&huart2, uart2_rx_dma);
    } else if (huart == &huart3) {
        Protocol_RxDma(PROTOCOL_PORT_HOST, uart3_rx_dma, size);
        UartApp_StartReceive(&huart3, uart3_rx_dma);
    }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart == &huart2) {
        Protocol_NotifyRxError(PROTOCOL_PORT_DEBUG);
        HAL_UART_AbortReceive(huart);
        UartApp_StartReceive(&huart2, uart2_rx_dma);
    } else if (huart == &huart3) {
        Protocol_NotifyRxError(PROTOCOL_PORT_HOST);
        HAL_UART_AbortReceive(huart);
        UartApp_StartReceive(&huart3, uart3_rx_dma);
    }
}
