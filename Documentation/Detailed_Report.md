# EEPROM Lab Report

## STM32L476RG + 25AA040A SPI EEPROM Interface

**Course:** ECEN 321  
**Date:** April 2026  
**Student:** Cameron Samson  

---

## Table of Contents

1. [Objective](#objective)
2. [Hardware Overview](#hardware-overview)
3. [Wiring](#wiring)
4. [Software Architecture](#software-architecture)
5. [Roadblocks and Solutions](#roadblocks-and-solutions)
6. [SPI Protocol Deep Dive](#spi-protocol-deep-dive)
7. [EEPROM Memory Map](#eeprom-memory-map)
8. [Write Operations](#write-operations)
9. [Results](#results)
10. [Conclusion](#conclusion)

---

## Objective

The goal of this lab was to interface an STM32L476RG microcontroller with a Microchip 25AA040A SPI EEPROM chip. The EEPROM contained pre-programmed questions. The task was to:

- Configure SPI communication between the STM32 and the EEPROM
- Read the questions stored in the chip
- Write answers back to the chip in the appropriate memory locations
- Verify the written data by reading it back

The lab required careful attention to the chip's datasheet constraints including maximum clock speed, write enable sequencing, write cycle timing, and page boundary limitations.

---

## Hardware Overview

### Microcontroller — STM32L476RGTx

- **Package:** LQFP64
- **Core:** ARM Cortex-M4 with FPU
- **Clock:** 80 MHz (HSI PLL, PLLM=1, PLLN=10, PLLR=2)
- **Board:** Nucleo-L476RG
- **IDE:** STM32CubeIDE with HAL drivers
- **Debug:** ST-Link v2 (on-board), SWD interface

### EEPROM — Microchip 25AA040A

| Parameter | Value |
|---|---|
| Capacity | 4 Kbit (512 bytes) |
| Interface | SPI (Modes 0,0 and 1,1) |
| Max SPI Clock | 10 MHz @ 4.5–5.5V |
| Data frame | 8-bit, MSB first |
| Write cycle time (TWC) | 5 ms max |
| Page size | 16 bytes |
| Number of pages | 32 |
| Address width | 9 bits (A8 embedded in instruction byte) |
| Package | 8-pin DIP |
| VCC | 1.8V – 5.5V |

---

## Wiring

### Pin Assignment

The SPI2 peripheral was used after SPI1 was found to conflict with the on-board LED on PA5.

| EEPROM Pin | EEPROM Signal | Direction | Nucleo Pin | STM32 Function |
|---|---|---|---|---|
| 1 | CS (Chip Select) | STM32 → EEPROM | PA4 | GPIO Output |
| 2 | SO (Serial Out) | EEPROM → STM32 | PC2 | SPI2_MISO |
| 3 | WP (Write Protect) | — | 3.3V | Tied HIGH (disabled) |
| 4 | VSS (Ground) | — | GND | Power |
| 5 | SI (Serial In) | STM32 → EEPROM | PC3 | SPI2_MOSI |
| 6 | SCK (Clock) | STM32 → EEPROM | PB10 | SPI2_SCK |
| 7 | HOLD | — | 3.3V | Tied HIGH (disabled) |
| 8 | VCC | — | 3.3V | Power |

### Wiring Diagram

```
STM32L476RG Nucleo                    25AA040A EEPROM
+------------------+                  +---------------+
|                  |                  |               |
|  PA4 (GPIO OUT)  |---[CS]---------->| Pin 1  (CS)   |
|                  |                  |               |
|  PC2 (SPI2_MISO) |<--[MISO/SO]------| Pin 2  (SO)   |
|                  |                  |               |
|  3.3V            |---[3.3V]-------->| Pin 3  (WP)   |
|                  |                  |               |
|  GND             |---[GND]--------->| Pin 4  (VSS)  |
|                  |                  |               |
|  PC3 (SPI2_MOSI) |---[MOSI/SI]----->| Pin 5  (SI)   |
|                  |                  |               |
|  PB10 (SPI2_SCK) |---[SCK]--------->| Pin 6  (SCK)  |
|                  |                  |               |
|  3.3V            |---[3.3V]-------->| Pin 7  (HOLD) |
|                  |                  |               |
|  3.3V            |---[3.3V]-------->| Pin 8  (VCC)  |
|                  |                  |               |
+------------------+                  +---------------+
```

### Important Notes on WP and HOLD

- **WP (Write Protect, pin 3):** Tied to 3.3V to disable hardware write protection. If left floating or pulled low, the chip refuses all write operations silently.
- **HOLD (pin 7):** Tied to 3.3V to disable the pause function. If pulled low mid-transaction, the chip freezes the SPI bus, causing all subsequent reads to return garbage.

### SPI Configuration (CubeMX / HAL)

```c
hspi2.Instance               = SPI2;
hspi2.Init.Mode              = SPI_MODE_MASTER;
hspi2.Init.Direction         = SPI_DIRECTION_2LINES;
hspi2.Init.DataSize          = SPI_DATASIZE_8BIT;
hspi2.Init.CLKPolarity       = SPI_POLARITY_LOW;   // CPOL = 0
hspi2.Init.CLKPhase          = SPI_PHASE_1EDGE;    // CPHA = 0 → Mode 0
hspi2.Init.NSS               = SPI_NSS_SOFT;       // CS driven manually via GPIO
hspi2.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_16; // 80MHz/16 = 5MHz
hspi2.Init.FirstBit          = SPI_FIRSTBIT_MSB;
```

**Why prescaler 16?**  
The EEPROM's maximum SPI clock is 10 MHz. The STM32's APB1 bus (which SPI2 is on) runs at 80 MHz. Dividing by 16 gives 5 MHz — safely under the limit with margin for signal integrity on breadboard wires.

---

## Software Architecture

### File Structure

```
Core/
  Src/
    main.c          — All application logic, SPI functions, UART output
  Inc/
    main.h          — Pin definitions, HAL includes
```

### Key Functions

#### `EEPROM_ReadStatus()`

Reads the 8-bit STATUS register. This is the simplest possible SPI transaction (2 bytes) and is used as the first connectivity test. If it returns `0xFF`, MISO is floating. If it returns `0x00`, the chip is idle and wired correctly.

```
STATUS register bit layout:
  Bit 7-4: Reserved
  Bit 3:   BP1  — Block Protect 1
  Bit 2:   BP0  — Block Protect 0
  Bit 1:   WEL  — Write Enable Latch (1 = writes allowed)
  Bit 0:   WIP  — Write In Progress (1 = chip busy writing)
```

#### `EEPROM_Read256()`

Reads up to 256 bytes in a single SPI transaction. The entire operation — instruction byte, address byte, and all data bytes — is sent in one `HAL_SPI_TransmitReceive()` call. This is critical because splitting into separate HAL calls can cause the STM32 SPI peripheral to stall between calls.

The chip is called twice to read all 512 bytes — once for addresses 0x000–0x0FF and once for 0x100–0x1FF — because the 9-bit address space is split across two instruction variants.

#### `EEPROM_WriteEnable()`

Issues the WREN (Write Enable) instruction `0x06` in its own dedicated CS cycle. The write enable latch is set when CS transitions HIGH after the instruction. This must be called before every single write operation because the latch resets automatically after each write completes.

#### `EEPROM_WritePage()`

Writes up to 16 bytes to a single page. Handles the WREN → WRITE → wait sequence. CS going high after the data triggers the internal 5 ms write cycle. The function then polls the WIP bit in the STATUS register until the write is confirmed complete.

#### `EEPROM_WriteString()`

High-level function that writes a null-terminated string, automatically splitting across page boundaries. Each page chunk gets its own WREN → WritePage → WaitReady cycle.

---

## Roadblocks and Solutions

### Roadblock 1 — SPI1 Pin Conflict with LED

**Problem:** SPI1 was the first peripheral chosen in CubeMX. However, SPI1's default SCK pin on this board is PA5, which is also wired to the on-board green LED (LD2). CubeMX flagged this with a pink highlight, refusing to configure SPI1 without resolving the conflict.

**Solution:** Switched to SPI2, which has no conflicts with existing board peripherals. SPI2 was assigned to PC2 (MISO), PC3 (MOSI), and PB10 (SCK) — all free pins.

---

### Roadblock 2 — SPI Header Not Included

**Problem:** The first compile attempt produced 30+ errors including `unknown type name 'SPI_HandleTypeDef'` and `implicit declaration of function 'HAL_SPI_Transmit'`. The SPI HAL driver was not being compiled into the project.

**Root cause:** SPI was never enabled in the `.ioc` CubeMX file, so CubeMX never added `stm32l4xx_hal_spi.h` to the build or generated the MSP pin configuration in `stm32l4xx_hal_msp.c`.

**Solution:** Enabled SPI2 in CubeMX and regenerated the project. This automatically added the SPI HAL driver to the build system and generated `HAL_SPI_MspInit()` which configures the alternate function pin mapping for PC2, PC3, and PB10.

---

### Roadblock 3 — Missing `while(1)` Brace

**Problem:** After integrating the EEPROM code into the CubeMX-generated `main.c`, a compile error appeared: `error: expected identifier or '(' before '}' token`.

**Root cause:** The `while (1) {` opening brace was accidentally deleted during editing, leaving a lone closing `}` that the compiler could not match.

**Solution:** Restored the `while (1) {` line before the infinite loop body.

---

### Roadblock 4 — CS Pin Starting LOW

**Problem:** The CubeMX-generated `MX_GPIO_Init()` initialized both CS and LED to `GPIO_PIN_RESET` (LOW) in the same call:

```c
HAL_GPIO_WritePin(GPIOA, CS_Pin|LD2_Pin, GPIO_PIN_RESET);
```

This pulled CS low at power-on before the SPI peripheral was initialized, causing the EEPROM to think a transaction was starting with no valid clock or data.

**Solution:** Split into two separate calls — LED starts LOW, CS starts HIGH:

```c
HAL_GPIO_WritePin(GPIOA, LD2_Pin, GPIO_PIN_RESET);
HAL_GPIO_WritePin(GPIOA, CS_Pin,  GPIO_PIN_SET);
```

---

### Roadblock 5 — Wires Connected to Wrong Pins

**Problem:** Initial wiring followed the first set of instructions which targeted SPI1 pins (PA5, PA6, PA7). After switching to SPI2, the physical wires were never moved. The STM32 was driving PC2/PC3/PB10 but the EEPROM was listening on PA6/PA7/PA5. Every read returned `0x00` — not `0xFF` (which would indicate MISO floating) but solid zeros, suggesting MISO was being held low.

**Solution:** Identified the mismatch by cross-referencing the CubeMX pin diagram with the physical wiring. Moved the three SPI wires to PC2, PC3, and PB10 on the Nucleo board.

---

### Roadblock 6 — Split SPI Transactions Causing Incorrect Reads

**Problem:** The initial read function used two separate HAL calls — `HAL_SPI_Transmit()` for the header and `HAL_SPI_TransmitReceive()` for the data — while CS stayed low between them. This returned unreliable data.

**Root cause:** On some STM32 HAL implementations, switching between Transmit and TransmitReceive modes mid-transaction causes the SPI peripheral's internal state machine to glitch.

**Solution:** Rewrote the read function to perform the entire transaction in a single `HAL_SPI_TransmitReceive()` call. A transmit buffer of `[instruction, address, 0xFF, 0xFF, ...]` is sent, and the received data starts at `rx[2]` after the two echoed header bytes.

---

### Roadblock 7 — Answer Overwriting Q2

**Problem:** The answer to Q1 was written starting at address 0x090 (right after Q1 ends). The answer string was 68 characters long but only 52 bytes of space existed before Q2 started at 0x0C8. The excess 16 bytes overwrote the beginning of Q2.

**Root cause:** The answer string was not counted before writing. `strlen()` on the actual string returned 68, not 52.

**Solution:** The lab specification clarified that answers are allowed to overwrite the subsequent questions. The answer was extended to fill the space through Q2 and Q3, leaving only the ID region at 0x1F4–0x1FF untouched.

---

### Roadblock 8 — 9-bit Address Split

**Problem:** The 25AA040A has 512 bytes of memory requiring a 9-bit address (0x000–0x1FF). SPI only transfers 8 bits at a time. Reading addresses above 255 required special handling.

**Solution:** Per the datasheet, the 9th address bit (A8) is embedded in bit 3 of the instruction byte. For addresses 0x000–0x0FF, the READ instruction is `0x03`. For addresses 0x100–0x1FF, bit 3 is set making the instruction `0x0B`. The code handles this automatically:

```c
uint8_t instr = 0x03;
if (addr & 0x100) instr |= (1 << 3);  // becomes 0x0B
```

---

## SPI Protocol Deep Dive

### Write Sequence (WREN then WRITE)

Every write operation requires two separate CS cycles:

```
Cycle 1 — WREN (Write Enable):
  CS LOW
  Send: 0x06
  CS HIGH  ← latch sets HERE

  [small delay]

Cycle 2 — WRITE:
  CS LOW
  Send: [instruction] [address] [data bytes]
  CS HIGH  ← triggers internal write cycle (TWC)

  [poll WIP bit until clear, up to 5ms]
```

If CS does not go HIGH between WREN and WRITE, the latch is never set and the write silently fails.

### Read Sequence

```
CS LOW
Send: [instruction (0x03 or 0x0B)] [lower 8 bits of address] [0xFF × N]
      ← receive:  [echo]            [echo]                    [data × N]
CS HIGH

Data is in received bytes [2] onwards.
```

### Why the dummy 0xFF bytes?

SPI is full-duplex — the STM32 must clock out something on MOSI while reading from MISO. Sending `0xFF` during the data phase is conventional and harmless; the EEPROM ignores SI after receiving the instruction and address.

---

## EEPROM Memory Map

```
Address     Contents
---------   --------------------------------------------------------
0x000       Start of memory
  ...
0x064       Q1: "What are pull-up and pull-down resistors?"
0x08F       End of Q1 text (0x3F 0x0A 0x0D = "?\r\n")
0x090       Answer to Q1 (written by student)
  ...
0x0C8       Original Q2 start (overwritten by answer)
  ...
0x124       Original Q3 start (overwritten by answer)
  ...
0x1F3       Last writable byte
0x1F4       Reserved ID region start
  ...
0x1FF       Reserved ID region end — "ID:ES321-412"
```

---

## Write Operations

### Answer Written to Q1

The answer was written starting at address **0x090**, immediately after Q1's question text ends. The write covered the gap through Q2 and Q3 as permitted by the lab specification.

**Answer text:**

```
Q1: What are pull-up and pull-down resistors?
A pull-up resistor connects a signal line to high voltage, pulling it HIGH by default.
A pull-down resistor connects a signal line to GND, pulling it LOW by default.
```

**C string used:**

```c
const char *answer =
    " Q1: What are pull-up and pull-down resistors?\r\n"
    "A pull-up resistor connects a signal line to high voltage, "
    "pulling it HIGH by default.\r\n"
    "A pull-down resistor connects a signal line to GND, "
    "pulling it LOW by default.";
```

**Write address:** `0x090`  
**Total bytes written:** ~210  
**Pages touched:** ~14 pages of 16 bytes each, each with its own WREN + WRITE + 5ms wait cycle

### Verification

After writing, the code performed a full read-back of addresses 0x060–0x1F0 and printed both the hex dump and the ASCII text view. The answer was confirmed present and correct in the chip.

---

## Results

### PuTTY Output — Successful Read

```
STATUS register = 0x00
Chip is responding.

--- FULL CONTENT AS TEXT ---
        Q1: What are pull-up and pull-down resistors?
A pull-up resistor connects a signal line to high voltage, pulling it HIGH by default.
A pull-down resistor connects a signal line to GND, pulling it LOW by default.
--- END TEXT VIEW ---

--- ID REGION (addresses 500-511) ---
ID:ES321-412
--- END ID REGION ---
```

### STATUS Register Interpretation

| Bit | Name | Value | Meaning |
|---|---|---|---|
| 0 | WIP | 0 | No write in progress — chip idle |
| 1 | WEL | 0 | Write enable latch reset (normal after power-on) |
| 2 | BP0 | 0 | No block protection |
| 3 | BP1 | 0 | No block protection |

`STATUS = 0x00` at power-on confirms the chip is healthy and ready.

---

## Conclusion

This lab successfully demonstrated SPI communication between an STM32L476RG and a 25AA040A EEPROM. The key lessons learned were:

- **Pin conflicts must be resolved in CubeMX before writing any code.** SPI1's default pins conflicted with the on-board LED, requiring a switch to SPI2.
- **CS must start HIGH.** CubeMX's default behavior of initializing all output pins LOW at once is dangerous for SPI — the chip select must be explicitly set HIGH before the SPI peripheral is initialized.
- **SPI transactions must be atomic.** Splitting a read into separate Transmit and TransmitReceive calls caused unreliable data. Using a single TransmitReceive call for the entire transaction (header + data) solved this.
- **The WREN latch is not optional.** Every write — without exception — requires a WREN instruction in its own CS cycle immediately before the write. The latch resets after every successful write, so this cannot be done once at startup.
- **Page boundaries matter.** Writing across a 16-byte page boundary causes address wrap-around within the page, silently corrupting data in the wrong locations.
- **Count your string length before writing.** Writing more bytes than the available gap between questions overwrites subsequent data permanently.
- **The 9-bit address requires careful handling.** The A8 bit embedded in the instruction byte is easy to overlook but essential for accessing the upper half of the memory (addresses 256–511).
