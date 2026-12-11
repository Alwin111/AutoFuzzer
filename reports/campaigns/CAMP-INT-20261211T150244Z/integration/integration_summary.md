# Integration summary (CAMP-INT-20261211T150244Z)

Combined firmware (`nucleo_all`: UART+SPI+I2C all resident) driven alternately over UART, SPI and I2C. **HARDWARE**.

Tests: **510**

| result | count |
|---|---|
| PASS | 294 |
| REJECTED | 11 |
| TIMEOUT | 205 |

| run | protocol | mode | seed | completed | tests | DUT boots |
|---|---|---|---|---|---|---|
| int_uart_a | uart | fuzz | 3235830001 | True | 60 | [] |
| int_spi_a | spi | fuzz | 3235830002 | False | 0 | [] |
| int_uart_b | uart | fuzz | 3235830003 | True | 60 | [] |
| int_spi_b | spi | fuzz | 3235830004 | False | 0 | [] |
| int_uart_c | uart | valid_only | 3235830005 | True | 30 | [] |
| int_spi_c | spi | valid_only | 3235830006 | False | 0 | [] |
| int_i2c_a | i2c | fuzz | 3235830007 | True | 120 | [1] |
| int_i2c_b | i2c | fuzz | 3235830008 | True | 120 | [1] |
| int_uart_d | uart | fuzz | 3235830009 | True | 60 | [] |
| int_spi_d | spi | fuzz | 3235830010 | False | 0 | [] |
| int_i2c_c | i2c | valid_only | 3235830011 | True | 60 | [1] |
