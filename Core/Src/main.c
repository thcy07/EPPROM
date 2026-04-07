/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : EEPROM read + write answer to Q1
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <string.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */
/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
SPI_HandleTypeDef hspi2;
UART_HandleTypeDef huart2;

/* USER CODE BEGIN PV */
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART2_UART_Init(void);
static void MX_SPI2_Init(void);
/* USER CODE BEGIN PFP */
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

static void print(const char *msg)
{
    HAL_UART_Transmit(&huart2, (uint8_t *)msg, (uint16_t)strlen(msg), 2000);
}

static void print_hex(uint8_t b)
{
    const char h[] = "0123456789ABCDEF";
    char buf[4] = { h[b >> 4], h[b & 0x0F], ' ', '\0' };
    print(buf);
}

static void CS_Low(void)  { HAL_GPIO_WritePin(GPIOA, CS_Pin, GPIO_PIN_RESET); }
static void CS_High(void) { HAL_GPIO_WritePin(GPIOA, CS_Pin, GPIO_PIN_SET);   }

/* ------------------------------------------------------------------
 * Read STATUS register
 * ------------------------------------------------------------------ */
static uint8_t EEPROM_ReadStatus(void)
{
    uint8_t tx[2] = { 0x05, 0xFF };
    uint8_t rx[2] = { 0x00, 0x00 };
    CS_Low();
    HAL_SPI_TransmitReceive(&hspi2, tx, rx, 2, 100);
    CS_High();
    return rx[1];
}

/* ------------------------------------------------------------------
 * Wait for the internal write cycle to finish.
 * Polls the WIP bit in the STATUS register.
 * The chip goes offline for up to 5ms after every write.
 * ------------------------------------------------------------------ */
static void EEPROM_WaitReady(void)
{
    uint8_t sr;
    do {
        sr = EEPROM_ReadStatus();
    } while (sr & 0x01);   /* WIP bit = 1 means still writing */
}

/* ------------------------------------------------------------------
 * Send WREN — Write Enable instruction.
 * MUST be called before every single write operation.
 * Must be its own CS cycle — CS goes low, send 0x06, CS goes high.
 * The latch is set when CS goes HIGH after the instruction.
 * ------------------------------------------------------------------ */
static void EEPROM_WriteEnable(void)
{
    uint8_t cmd = 0x06;
    CS_Low();
    HAL_SPI_Transmit(&hspi2, &cmd, 1, 100);
    CS_High();          /* latch sets HERE — do not skip this */
    HAL_Delay(1);       /* small settle time */
}

/* ------------------------------------------------------------------
 * Write up to 16 bytes to a single page.
 *
 * Rules from the datasheet:
 *   - All bytes must be within the same 16-byte page
 *   - Page boundaries are at every multiple of 16 (0x00, 0x10, 0x20...)
 *   - Writing across a boundary wraps around and corrupts data
 *   - WREN must be issued before this, and the latch resets after
 *   - CS high at the end triggers the internal 5ms write cycle
 *
 * @param addr  Start address (0x000-0x1FF)
 * @param data  Bytes to write
 * @param len   Number of bytes (max 16, must not cross page boundary)
 * ------------------------------------------------------------------ */
static void EEPROM_WritePage(uint16_t addr, const uint8_t *data, uint8_t len)
{
    /* Build tx buffer: [instruction] [addr_low] [data bytes] */
    uint8_t tx[18];   /* 2 header + max 16 data bytes */

    /* Write instruction — A8 in bit 3 if address >= 256 */
    tx[0] = 0x02;
    if (addr & 0x100) tx[0] |= (1 << 3);   /* becomes 0x0A */
    tx[1] = (uint8_t)(addr & 0xFF);

    memcpy(&tx[2], data, len);

    EEPROM_WriteEnable();       /* Step 1: WREN in its own CS cycle */

    CS_Low();                   /* Step 2: start WRITE transaction */
    HAL_SPI_Transmit(&hspi2, tx, len + 2, 200);
    CS_High();                  /* Step 3: CS high triggers internal write */

    EEPROM_WaitReady();         /* Step 4: wait up to 5ms for write to finish */
}

/* ------------------------------------------------------------------
 * Write a string to the EEPROM, splitting across pages as needed.
 *
 * Handles the case where your string spans multiple 16-byte pages
 * automatically. Each page gets its own WREN + WRITE + wait cycle.
 *
 * @param addr  Start address
 * @param str   Null-terminated string to write (do not write the null)
 * ------------------------------------------------------------------ */
static void EEPROM_WriteString(uint16_t addr, const char *str)
{
    uint16_t len = (uint16_t)strlen(str);
    uint16_t written = 0;

    while (written < len) {
        uint16_t current_addr = addr + written;

        /* How many bytes fit before the next page boundary? */
        uint8_t offset_in_page = (uint8_t)(current_addr & 0x0F);
        uint8_t room = 16 - offset_in_page;

        /* Don't write more than what's left in the string */
        uint16_t remaining = len - written;
        uint8_t chunk = (remaining < room) ? (uint8_t)remaining : room;

        EEPROM_WritePage(current_addr, (const uint8_t *)&str[written], chunk);

        written += chunk;
    }
}

/* ------------------------------------------------------------------
 * Read 256 bytes in one SPI transaction
 * ------------------------------------------------------------------ */
static void EEPROM_Read256(uint16_t start_addr, uint8_t *out, uint16_t len)
{
    uint8_t tx[258];
    uint8_t rx[258];

    memset(tx, 0xFF, sizeof(tx));
    memset(rx, 0x00, sizeof(rx));

    tx[0] = 0x03;
    if (start_addr & 0x100) tx[0] |= (1 << 3);
    tx[1] = (uint8_t)(start_addr & 0xFF);

    CS_Low();
    HAL_SPI_TransmitReceive(&hspi2, tx, rx, len + 2, 500);
    CS_High();

    memcpy(out, &rx[2], len);
}

/* USER CODE END 0 */

int main(void)
{
  /* USER CODE BEGIN 1 */
  /* USER CODE END 1 */

  HAL_Init();

  /* USER CODE BEGIN Init */
  /* USER CODE END Init */

  SystemClock_Config();

  /* USER CODE BEGIN SysInit */
  /* USER CODE END SysInit */

  MX_GPIO_Init();
  MX_USART2_UART_Init();
  MX_SPI2_Init();

  /* USER CODE BEGIN 2 */

  HAL_Delay(3000);

  print("\r\n========================================\r\n");
  print("  EEPROM 25AA040A — write answer test\r\n");
  print("========================================\r\n\r\n");

  /* Check chip is alive */
  uint8_t status = EEPROM_ReadStatus();
  print("STATUS = 0x");
  print_hex(status);
  print("\r\n");
  if (status == 0xFF) {
      print("ERROR: MISO floating. Check wiring.\r\n");
      while (1) {
          HAL_GPIO_TogglePin(LD2_GPIO_Port, LD2_Pin);
          HAL_Delay(100);
      }
  }

  /* ------------------------------------------------------------------
   * YOUR ANSWER GOES HERE.
   *
   * Rules:
   *   - Maximum 52 characters (the gap between Q1 and Q2)
   *   - Write address is 0x090 (right after Q1 ends)
   *   - Just type plain text — no hex needed
   * ------------------------------------------------------------------ */
  const char *answer = " Q1: What are pull-up and pull-down resistors?"
		  "\r\nA pull-up resistor connects a signal line to high voltage, pulling it HIGH by default."
		  "A pull-down resistor connects a signal line to GND, pulling it LOW by default.";

  print("Writing answer...\r\n");
  EEPROM_WriteString(0x064, answer);
  print("Write complete.\r\n\r\n");

  /* ------------------------------------------------------------------
   * Read back and verify — should see your answer in the dump
   * ------------------------------------------------------------------ */
  print("Reading back to verify...\r\n\r\n");

  uint8_t mem[512];
  memset(mem, 0, sizeof(mem));
  EEPROM_Read256(0x000, &mem[0],   256);
  EEPROM_Read256(0x100, &mem[256], 256);

  /* Print just the region around Q1 and the answer (addresses 0x060-0x0D0) */
  print("--- REGION 0x060 to 0x0CF (Q1 + your answer) ---\r\n");
  for (int i = 0x060; i < 0x1F3; i++) {
      if (i % 16 == 0) {
          char addr_str[8];
          addr_str[0] = '0'; addr_str[1] = 'x';
          addr_str[2] = "0123456789ABCDEF"[(i >> 8) & 0xF];
          addr_str[3] = "0123456789ABCDEF"[(i >> 4) & 0xF];
          addr_str[4] = "0123456789ABCDEF"[i & 0xF];
          addr_str[5] = ':'; addr_str[6] = ' '; addr_str[7] = '\0';
          print(addr_str);
      }
      print_hex(mem[i]);
      if ((i + 1) % 16 == 0) print("\r\n");
  }

  print("\r\nAs text:\r\n  ");
  for (int i = 0x060; i < 0x1F3; i++) {
      uint8_t c = mem[i];
      if (c == '\r' || c == '\n') {
          HAL_UART_Transmit(&huart2, &c, 1, 50);
      } else if (c >= 32 && c <= 126) {
          HAL_UART_Transmit(&huart2, &c, 1, 50);
      } else {
          uint8_t dot = '.';
          HAL_UART_Transmit(&huart2, &dot, 1, 50);
      }
  }

  print("\r\n\r\n========================================\r\n");
  print("  Done. LED blinking = success.\r\n");
  print("========================================\r\n");

  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    HAL_GPIO_TogglePin(LD2_GPIO_Port, LD2_Pin);
    HAL_Delay(500);
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  if (HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1) != HAL_OK)
  {
    Error_Handler();
  }

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 1;
  RCC_OscInitStruct.PLL.PLLN = 10;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV7;
  RCC_OscInitStruct.PLL.PLLQ = RCC_PLLQ_DIV2;
  RCC_OscInitStruct.PLL.PLLR = RCC_PLLR_DIV2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV1;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_4) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief SPI2 Initialization Function
  * @retval None
  */
static void MX_SPI2_Init(void)
{
  /* USER CODE BEGIN SPI2_Init 0 */
  /* USER CODE END SPI2_Init 0 */
  /* USER CODE BEGIN SPI2_Init 1 */
  /* USER CODE END SPI2_Init 1 */

  hspi2.Instance = SPI2;
  hspi2.Init.Mode = SPI_MODE_MASTER;
  hspi2.Init.Direction = SPI_DIRECTION_2LINES;
  hspi2.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi2.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi2.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi2.Init.NSS = SPI_NSS_SOFT;
  hspi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_16;
  hspi2.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi2.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi2.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi2.Init.CRCPolynomial = 7;
  hspi2.Init.CRCLength = SPI_CRC_LENGTH_DATASIZE;
  hspi2.Init.NSSPMode = SPI_NSS_PULSE_ENABLE;
  if (HAL_SPI_Init(&hspi2) != HAL_OK)
  {
    Error_Handler();
  }

  /* USER CODE BEGIN SPI2_Init 2 */
  /* USER CODE END SPI2_Init 2 */
}

/**
  * @brief USART2 Initialization Function
  * @retval None
  */
static void MX_USART2_UART_Init(void)
{
  /* USER CODE BEGIN USART2_Init 0 */
  /* USER CODE END USART2_Init 0 */
  /* USER CODE BEGIN USART2_Init 1 */
  /* USER CODE END USART2_Init 1 */

  huart2.Instance = USART2;
  huart2.Init.BaudRate = 115200;
  huart2.Init.WordLength = UART_WORDLENGTH_8B;
  huart2.Init.StopBits = UART_STOPBITS_1;
  huart2.Init.Parity = UART_PARITY_NONE;
  huart2.Init.Mode = UART_MODE_TX_RX;
  huart2.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart2.Init.OverSampling = UART_OVERSAMPLING_16;
  huart2.Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
  huart2.AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;
  if (HAL_UART_Init(&huart2) != HAL_OK)
  {
    Error_Handler();
  }

  /* USER CODE BEGIN USART2_Init 2 */
  /* USER CODE END USART2_Init 2 */
}

/**
  * @brief GPIO Initialization Function
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */
  /* USER CODE END MX_GPIO_Init_1 */

  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();

  /* LED starts OFF, CS starts HIGH (chip deselected) */
  HAL_GPIO_WritePin(GPIOA, LD2_Pin, GPIO_PIN_RESET);
  HAL_GPIO_WritePin(GPIOA, CS_Pin,  GPIO_PIN_SET);

  /* B1 user button */
  GPIO_InitStruct.Pin = B1_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(B1_GPIO_Port, &GPIO_InitStruct);

  /* CS and LED pins — push-pull outputs */
  GPIO_InitStruct.Pin = CS_Pin|LD2_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */
  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */
/* USER CODE END 4 */

void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  __disable_irq();
  while (1) { }
  /* USER CODE END Error_Handler_Debug */
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
