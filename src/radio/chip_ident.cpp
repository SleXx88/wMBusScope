#include "chip_ident.h"

#ifdef MS_BOARD_CUSTOM

#include <Arduino.h>
#include <string.h>

#include "spi_bus.h"

namespace radio {
namespace {

void transfer(SPIClass& spi, int cs, const uint8_t* tx, uint8_t* rx, size_t n) {
  spi.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));  // slow: also works with long wires
  digitalWrite(cs, LOW);
  delayMicroseconds(200);  // CC1101: crystal start after CSn low (CHIP_RDYn)
  for (size_t i = 0; i < n; ++i) rx[i] = spi.transfer(tx[i]);
  digitalWrite(cs, HIGH);
  spi.endTransaction();
  delayMicroseconds(50);
}

}  // namespace

// Order matters: 0xF0/0xF1 (CC1101 status reads) would be register writes on
// an SX127x, so that one is ruled out first.
hwcfg::Found identifyChip(const board::Profile& p) {
  SPIClass spi(kRadioSpiHost);
  pinMode(p.radio_cs, OUTPUT);
  digitalWrite(p.radio_cs, HIGH);
  spi.begin(p.radio_sck, p.radio_miso, p.radio_mosi, p.radio_cs);
  hwcfg::Found f = hwcfg::Found::Unknown;
  {
    const uint8_t tx[2] = {0x42, 0x00};  // RegVersion
    uint8_t rx[2];
    transfer(spi, p.radio_cs, tx, rx, sizeof(tx));
    if (rx[1] == 0x12) f = hwcfg::Found::Sx127x;
  }
  if (f == hwcfg::Found::Unknown) {
    const uint8_t tx[9] = {0x1D, 0x03, 0x20, 0x00};  // ReadRegister 0x0320: "SX126..."
    uint8_t rx[9];
    transfer(spi, p.radio_cs, tx, rx, sizeof(tx));
    if (memcmp(rx + 4, "SX126", 5) == 0) f = hwcfg::Found::Sx126x;
  }
  if (f == hwcfg::Found::Unknown) {
    uint8_t a[2], b[2];
    const uint8_t part[2] = {0xF0, 0x00}, ver[2] = {0xF1, 0x00};  // PARTNUM 0x00, VERSION 0x04 or 0x14
    transfer(spi, p.radio_cs, part, a, sizeof(a));
    transfer(spi, p.radio_cs, ver, b, sizeof(b));
    if (a[1] == 0x00 && (b[1] == 0x04 || b[1] == 0x14)) f = hwcfg::Found::Cc1101;
  }
  spi.end();
  return f;
}

}  // namespace radio

#endif
