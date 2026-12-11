# Integration summary (CAMP-20261211T114824Z)

Combined firmware (`nucleo_all`: UART+SPI+I2C code resident, I2C bus electrically faulty - see issues) driven alternately over UART and SPI. **HARDWARE**.

Tests: **310**

| result | count |
|---|---|
| PASS | 305 |
| REJECTED | 5 |

| run | protocol | mode | seed | completed | tests | DUT boots |
|---|---|---|---|---|---|---|
| int_uart_a | uart | fuzz | 3235830001 | True | 60 | [1] |
| int_spi_a | spi | fuzz | 3235830002 | True | 60 | [1] |
| int_uart_b | uart | fuzz | 3235830003 | True | 60 | [1] |
| int_spi_b | spi | fuzz | 3235830004 | True | 60 | [1] |
| int_uart_c | uart | valid_only | 3235830005 | True | 30 | [1] |
| int_spi_c | spi | valid_only | 3235830006 | True | 40 | [1] |
