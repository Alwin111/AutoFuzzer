# Accept / reject reasons per protocol

The parsing rules are the same for UART, SPI and I2C (shared parser), but the maximum payload, how a frame ends and how the reply is returned differ, so there is one document per protocol:

- [UART](uart_accept_reject.md)
- [SPI](spi_accept_reject.md)
- [I2C](i2c_accept_reject.md)

Source data: `reports/final/complete_campaign_results.csv`.
