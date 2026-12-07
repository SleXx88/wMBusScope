#include "chip_ident.h"

#ifdef MS_BOARD_CUSTOM

#include <Arduino.h>
#include <string.h>

#include "cc1101.h"
#include "spi_bus.h"

namespace radio {
namespace {

void transfer(SPIClass& spi, int cs, const uint8_t* tx, uint8_t* rx, size_t n) {
  spi.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));  // slow: also works with long wires
  digitalWrite(cs, LOW);
  for (size_t i = 0; i < n; ++i) rx[i] = spi.transfer(tx[i]);
  digitalWrite(cs, HIGH);
  spi.endTransaction();
  delayMicroseconds(50);
}

}  // namespace

// Order matters: the status reads of the CC1101 probe would be register writes
// on an SX127x, so that one is ruled out first.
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
  spi.end();
  if (f == hwcfg::Found::Unknown && Cc1101(p).probe().family_ok) f = hwcfg::Found::Cc1101;
  return f;
}

}  // namespace radio

#endif
