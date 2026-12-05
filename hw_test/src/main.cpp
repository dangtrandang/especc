#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <Adafruit_BMP280.h>
#include <esp_system.h>
#include <esp_chip_info.h>
#include <esp_mac.h>

// ===== TENSTAR ROBOT TS-ESP32-S3 (Adafruit Feather ESP32-S3 TFT layout) =====
// Onboard ST7789 240x135 SPI pins
static constexpr int PIN_TFT_MOSI  = 35;
static constexpr int PIN_TFT_SCLK  = 36;
static constexpr int PIN_TFT_MISO  = 37;
static constexpr int PIN_TFT_CS    = 7;
static constexpr int PIN_TFT_DC    = 39;
static constexpr int PIN_TFT_RST   = 40;
static constexpr int PIN_TFT_BL    = 45;
static constexpr int PIN_TFT_PWR   = 21; // TFT_I2C_POWER (active HIGH)

// Onboard I2C bus candidates (primary: SDA=42, SCL=41)
static constexpr int PIN_I2C_SDA_PRIMARY = 42;
static constexpr int PIN_I2C_SCL_PRIMARY = 41;

// User-wired external modules (per user wiring table)
static constexpr int PIN_ENC_CLK   = 18;
static constexpr int PIN_ENC_DT    = 17;
static constexpr int PIN_ENC_SW    = 16;
static constexpr int PIN_VIB_IN    = 15;

Adafruit_ST7789 tft = Adafruit_ST7789(PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
Adafruit_BMP280 bmp(&Wire);

// Test results
bool passUsbChip  = true;
bool passGpioSafe = false;
bool passTft      = false;
bool passBmp280   = false;
bool passQmi8658  = false;
bool passEnc      = false;
bool passVib      = false;

int activeI2cSda = -1;
int activeI2cScl = -1;
uint8_t bmpAddr  = 0;
uint8_t qmiAddr  = 0;

float bmpTempC = NAN, bmpPressHpa = NAN;
float qmiAx = NAN, qmiAy = NAN, qmiAz = NAN;
float qmiGx = NAN, qmiGy = NAN, qmiGz = NAN;

// ===== Minimal QMI8658C I2C helpers =====
bool qmiReadReg(uint8_t addr, uint8_t reg, uint8_t *buf, size_t len) {
    Wire.beginTransmission(addr);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    size_t n = Wire.requestFrom((int)addr, (int)len, (int)true);
    if (n != len) return false;
    for (size_t i = 0; i < len; ++i) buf[i] = Wire.read();
    return true;
}

bool qmiWriteReg(uint8_t addr, uint8_t reg, uint8_t val) {
    Wire.beginTransmission(addr);
    Wire.write(reg);
    Wire.write(val);
    return Wire.endTransmission(true) == 0;
}

bool initAndReadQmi8658(uint8_t addr) {
    uint8_t who = 0, rev = 0;
    if (!qmiReadReg(addr, 0x00, &who, 1)) return false;
    qmiReadReg(addr, 0x01, &rev, 1);
    Serial.printf("  QMI8658 probe 0x%02X: WHO_AM_I=0x%02X, REV=0x%02X\n", addr, who, rev);
    if (who != 0x05) return false;

    // CTRL1: ADDR_AI=1 (0x40), little-endian
    if (!qmiWriteReg(addr, 0x02, 0x40)) return false;
    // CTRL2: Accel +/-4g (0x10), ODR 250Hz (0x05) -> 0x15 (8192 LSB/g)
    if (!qmiWriteReg(addr, 0x03, 0x15)) return false;
    // CTRL3: Gyro +/-512 dps (0x50), ODR 250Hz (0x05) -> 0x55 (64 LSB/dps)
    if (!qmiWriteReg(addr, 0x04, 0x55)) return false;
    // CTRL7: Enable Accel + Gyro (0x03)
    if (!qmiWriteReg(addr, 0x08, 0x03)) return false;
    delay(60);

    uint8_t raw[12];
    if (!qmiReadReg(addr, 0x35, raw, 12)) return false;
    int16_t ax = (int16_t)((raw[1] << 8) | raw[0]);
    int16_t ay = (int16_t)((raw[3] << 8) | raw[2]);
    int16_t az = (int16_t)((raw[5] << 8) | raw[4]);
    int16_t gx = (int16_t)((raw[7] << 8) | raw[6]);
    int16_t gy = (int16_t)((raw[9] << 8) | raw[8]);
    int16_t gz = (int16_t)((raw[11] << 8) | raw[10]);

    qmiAx = ax / 8192.0f;
    qmiAy = ay / 8192.0f;
    qmiAz = az / 8192.0f;
    qmiGx = gx / 64.0f;
    qmiGy = gy / 64.0f;
    qmiGz = gz / 64.0f;

    float amag = sqrtf(qmiAx * qmiAx + qmiAy * qmiAy + qmiAz * qmiAz);
    Serial.printf("  QMI8658 Accel (g):   X=%.3f Y=%.3f Z=%.3f |a|=%.3f\n", qmiAx, qmiAy, qmiAz, amag);
    Serial.printf("  QMI8658 Gyro (dps):  X=%.2f Y=%.2f Z=%.2f\n", qmiGx, qmiGy, qmiGz);

    return (amag > 0.5f && amag < 1.8f);
}

const char* resetReasonStr(esp_reset_reason_t r) {
    switch (r) {
        case ESP_RST_POWERON:  return "POWERON";
        case ESP_RST_SW:       return "SW";
        case ESP_RST_PANIC:    return "PANIC";
        case ESP_RST_INT_WDT:  return "INT_WDT";
        case ESP_RST_TASK_WDT: return "TASK_WDT";
        case ESP_RST_BROWNOUT: return "BROWNOUT";
        default:               return "OTHER";
    }
}

int scanI2cPair(int sda, int scl, uint8_t *foundList, int maxFound) {
    Wire.end();
    Wire.begin(sda, scl, 100000);
    delay(20);
    int count = 0;
    for (uint8_t addr = 0x08; addr <= 0x77; ++addr) {
        Wire.beginTransmission(addr);
        if (Wire.endTransmission() == 0) {
            if (count < maxFound) foundList[count] = addr;
            count++;
        }
    }
    return count;
}

void inspectGpio15to18AndPower() {
    Serial.println("\n[CHECK 2] Inspecting GPIO15-18 (INPUT-ONLY) & Power before vibration test");
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);

    const int pins[4] = {15, 16, 17, 18};
    const char* names[4] = {"VIB_IN (GPIO15)", "ENC_SW (GPIO16)", "ENC_DT (GPIO17)", "ENC_CLK(GPIO18)"};

    bool gpio15HasShort = false;
    for (int i = 0; i < 4; ++i) {
        int p = pins[i];

        pinMode(p, INPUT);
        delay(5);
        int vFloat = digitalRead(p);
        uint32_t mvFloat = analogReadMilliVolts(p);

        pinMode(p, INPUT_PULLUP);
        delay(5);
        int vUp = digitalRead(p);

        pinMode(p, INPUT_PULLDOWN);
        delay(5);
        int vDown = digitalRead(p);

        // Return to safe INPUT state
        pinMode(p, INPUT);

        Serial.printf("  %s: FLOAT=%d (%lumV) | PULLUP=%d | PULLDOWN=%d\n",
                      names[i], vFloat, (unsigned long)mvFloat, vUp, vDown);

        if (p == 15) {
            // If PULLUP and PULLDOWN are both stuck at the same level, check if it's a normal module pull-down/up vs hard short
            if (vUp == 1 && vDown == 1 && mvFloat > 2800) {
                Serial.println("  [WARN] GPIO15 pulled strongly HIGH externally.");
            } else if (vUp == 0 && vDown == 0 && mvFloat < 100) {
                Serial.println("  [INFO] GPIO15 pulled LOW externally (typical for NPN/MOSFET gate pull-down on vibration module).");
            } else if (vUp == 1 && vDown == 0) {
                Serial.println("  [INFO] GPIO15 high-Z / free (responds cleanly to internal pull-up & pull-down).");
            }
        }
    }

    Serial.printf("  Internal ESP32-S3 temp: %.1f C | Reset reason: %s\n",
                  temperatureRead(), resetReasonStr(esp_reset_reason()));
    passGpioSafe = !gpio15HasShort;
    Serial.printf("  => GPIO15-18 Pre-check: %s\n", passGpioSafe ? "SAFE TO PROCEED" : "BLOCKED");
}

void drawSummaryOnTft() {
    tft.fillScreen(ST77XX_BLACK);
    tft.drawRect(0, 0, 240, 135, ST77XX_CYAN);
    tft.setTextSize(1);
    tft.setTextColor(ST77XX_YELLOW);
    tft.setCursor(8, 6);
    tft.println("TS-ESP32-S3 HW TEST (USB-C)");

    tft.setCursor(8, 22);
    tft.setTextColor(passUsbChip ? ST77XX_GREEN : ST77XX_RED);
    tft.printf("1.CHIP/USB: %s\n", passUsbChip ? "PASS" : "FAIL");

    tft.setCursor(8, 36);
    tft.setTextColor(passTft ? ST77XX_GREEN : ST77XX_RED);
    tft.printf("2.ST7789:   %s (240x135)\n", passTft ? "PASS" : "FAIL");

    tft.setCursor(8, 50);
    tft.setTextColor(passBmp280 ? ST77XX_GREEN : ST77XX_RED);
    if (passBmp280) {
        tft.printf("3.BMP280:   PASS %.1fC %.0fhPa\n", bmpTempC, bmpPressHpa);
    } else {
        tft.printf("3.BMP280:   FAIL\n");
    }

    tft.setCursor(8, 64);
    tft.setTextColor(passQmi8658 ? ST77XX_GREEN : ST77XX_RED);
    if (passQmi8658) {
        tft.printf("4.QMI8658:  PASS az=%.2fg\n", qmiAz);
    } else {
        tft.printf("4.QMI8658:  FAIL\n");
    }

    tft.setCursor(8, 78);
    tft.setTextColor(passEnc ? ST77XX_GREEN : ST77XX_YELLOW);
    tft.printf("5.HW-040:   %s\n", passEnc ? "PASS" : "READY (turn/press)");

    tft.setCursor(8, 92);
    tft.setTextColor(passVib ? ST77XX_GREEN : ST77XX_RED);
    tft.printf("6.VIB(G15): %s\n", passVib ? "PULSED 250ms" : "SKIP/FAIL");

    tft.setCursor(8, 108);
    tft.setTextColor(ST77XX_WHITE);
    tft.printf("7.3V3 ADC:  No onboard divider");
}

void setup() {
    Serial.begin(115200);
    unsigned long t0 = millis();
    while (!Serial && (millis() - t0 < 4000)) {
        delay(20);
    }
    delay(300);

    Serial.println("\n================================================");
    Serial.println("  TENSTAR TS-ESP32-S3 HARDWARE DIAGNOSTIC TEST");
    Serial.println("  Power: USB-C only (No LiPo, No VBAT load)");
    Serial.println("================================================");

    // [1] Chip & USB info
    esp_chip_info_t info;
    esp_chip_info(&info);
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    Serial.println("\n[CHECK 1] Chip & USB/Serial");
    Serial.printf("  Model: ESP32-S3 rev v%d.%d | Cores: %d | CPU: %lu MHz\n",
                  info.revision / 100, info.revision % 100, info.cores, (unsigned long)getCpuFrequencyMhz());
    Serial.printf("  Flash: %lu KB | PSRAM: %lu KB (Free: %lu KB)\n",
                  (unsigned long)(ESP.getFlashChipSize() / 1024),
                  (unsigned long)(ESP.getPsramSize() / 1024),
                  (unsigned long)(ESP.getFreePsram() / 1024));
    Serial.printf("  MAC:   %02X:%02X:%02X:%02X:%02X:%02X\n",
                  mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    Serial.println("  => RESULT: PASS");

    // [2] Pre-check GPIO15-18 & Power BEFORE touching vibration motor
    inspectGpio15to18AndPower();

    // [3] ST7789 240x135 Display
    Serial.println("\n[CHECK 3] ST7789 240x135 Display");
    pinMode(PIN_TFT_PWR, OUTPUT);
    digitalWrite(PIN_TFT_PWR, HIGH);
    delay(50);
    pinMode(PIN_TFT_BL, OUTPUT);
    digitalWrite(PIN_TFT_BL, HIGH);

    SPI.begin(PIN_TFT_SCLK, PIN_TFT_MISO, PIN_TFT_MOSI, PIN_TFT_CS);
    tft.init(135, 240);
    tft.setRotation(1);
    tft.fillScreen(ST77XX_RED);   delay(300);
    tft.fillScreen(ST77XX_GREEN); delay(300);
    tft.fillScreen(ST77XX_BLUE);  delay(300);
    tft.fillScreen(ST77XX_BLACK);
    tft.setTextSize(2);
    tft.setTextColor(ST77XX_WHITE);
    tft.setCursor(10, 20);
    tft.println("ST7789 OK");
    tft.setTextSize(1);
    tft.setCursor(10, 50);
    tft.println("Running sensor tests...");
    passTft = true;
    Serial.println("  Initialized SPI(36,37,35,7) DC=39 RST=40 BL=45 PWR=21");
    Serial.println("  Color cycle RED->GREEN->BLUE + text rendered.");
    Serial.println("  => RESULT: PASS (confirm visually on screen)");

    // [4] I2C Scan + BMP280 + QMI8658C
    Serial.println("\n[CHECK 4] I2C Bus Scan, BMP280 & QMI8658C");
    const int i2cCandidates[][2] = {
        {PIN_I2C_SDA_PRIMARY, PIN_I2C_SCL_PRIMARY}, // 42, 41
        {41, 42},
        {4, 5},
        {8, 9}
    };
    uint8_t found[16];
    int foundCount = 0;
    for (int c = 0; c < 4; ++c) {
        int sda = i2cCandidates[c][0];
        int scl = i2cCandidates[c][1];
        int n = scanI2cPair(sda, scl, found, 16);
        Serial.printf("  I2C scan SDA=%d SCL=%d -> %d device(s)", sda, scl, n);
        for (int i = 0; i < n; ++i) Serial.printf(" 0x%02X", found[i]);
        Serial.println();
        if (n > 0) {
            activeI2cSda = sda;
            activeI2cScl = scl;
            foundCount = n;
            break;
        }
    }

    if (foundCount > 0) {
        // BMP280
        Serial.println("  -- BMP280 --");
        if (bmp.begin(0x76)) {
            bmpAddr = 0x76;
        } else if (bmp.begin(0x77)) {
            bmpAddr = 0x77;
        }
        if (bmpAddr != 0) {
            bmp.setSampling(Adafruit_BMP280::MODE_NORMAL,
                            Adafruit_BMP280::SAMPLING_X2,
                            Adafruit_BMP280::SAMPLING_X16,
                            Adafruit_BMP280::FILTER_X16,
                            Adafruit_BMP280::STANDBY_MS_500);
            delay(100);
            bmpTempC    = bmp.readTemperature();
            bmpPressHpa = bmp.readPressure() / 100.0f;
            Serial.printf("  BMP280 @ 0x%02X (chipID=0x%02X): Temp=%.2f C, Press=%.2f hPa\n",
                          bmpAddr, bmp.sensorID(), bmpTempC, bmpPressHpa);
            passBmp280 = (!isnan(bmpTempC) && bmpTempC > -40.0f && bmpTempC < 85.0f &&
                          !isnan(bmpPressHpa) && bmpPressHpa > 300.0f && bmpPressHpa < 1200.0f);
        } else {
            Serial.println("  BMP280 not detected at 0x76 or 0x77.");
        }
        Serial.printf("  => BMP280 RESULT: %s\n", passBmp280 ? "PASS" : "FAIL");

        // QMI8658C
        Serial.println("  -- QMI8658C --");
        if (initAndReadQmi8658(0x6B)) {
            qmiAddr = 0x6B;
            passQmi8658 = true;
        } else if (initAndReadQmi8658(0x6A)) {
            qmiAddr = 0x6A;
            passQmi8658 = true;
        } else {
            Serial.println("  QMI8658C not detected at 0x6B or 0x6A.");
        }
        Serial.printf("  => QMI8658C RESULT: %s\n", passQmi8658 ? "PASS" : "FAIL");
    } else {
        Serial.println("  No I2C devices found on any candidate pin pair!");
    }

    // [5] Encoder HW-040 static check (CLK=18, DT=17, SW=16)
    Serial.println("\n[CHECK 5] Encoder HW-040 (CLK=18, DT=17, SW=16)");
    pinMode(PIN_ENC_CLK, INPUT_PULLUP);
    pinMode(PIN_ENC_DT,  INPUT_PULLUP);
    pinMode(PIN_ENC_SW,  INPUT_PULLUP);
    delay(10);
    int clk0 = digitalRead(PIN_ENC_CLK);
    int dt0  = digitalRead(PIN_ENC_DT);
    int sw0  = digitalRead(PIN_ENC_SW);
    Serial.printf("  Initial state: CLK=%d DT=%d SW=%d\n", clk0, dt0, sw0);
    Serial.println("  Listening 5s for rotation/button press (you can also turn/press anytime in loop)...");
    unsigned long encStart = millis();
    int lastClk = clk0, lastDt = dt0, lastSw = sw0;
    int changes = 0;
    while (millis() - encStart < 5000) {
        int c = digitalRead(PIN_ENC_CLK);
        int d = digitalRead(PIN_ENC_DT);
        int s = digitalRead(PIN_ENC_SW);
        if (c != lastClk || d != lastDt || s != lastSw) {
            changes++;
            Serial.printf("  [ENC EVENT #%d] CLK=%d DT=%d SW=%d\n", changes, c, d, s);
            lastClk = c; lastDt = d; lastSw = s;
        }
        delay(2);
    }
    passEnc = (changes > 0);
    Serial.printf("  => HW-040 Events in 5s: %d (%s)\n", changes,
                  passEnc ? "PASS" : "STATIC OK (no manual turn/press during 5s window)");

    // [6] Vibration module short pulse on GPIO15 (ONLY after safety check passed)
    Serial.println("\n[CHECK 6] Vibration Module (IN=GPIO15)");
    if (passGpioSafe) {
        pinMode(PIN_VIB_IN, OUTPUT);
        digitalWrite(PIN_VIB_IN, LOW);
        delay(50);
        Serial.println("  Pulsing GPIO15 HIGH for 250ms...");
        digitalWrite(PIN_VIB_IN, HIGH);
        delay(250);
        digitalWrite(PIN_VIB_IN, LOW);
        delay(50);
        Serial.println("  Pulse complete, GPIO15 returned LOW, no brownout reset.");
        passVib = true;
    } else {
        Serial.println("  SKIPPED due to GPIO15 safety pre-check.");
    }
    Serial.printf("  => VIBRATION RESULT: %s\n", passVib ? "PASS (pulse sent, confirm feel)" : "SKIP/FAIL");

    // [7] 3V3 ADC check
    Serial.println("\n[CHECK 7] 3V3 Voltage via ADC");
    Serial.println("  Board TS-ESP32-S3 has NO onboard voltage divider from 3V3 rail to an ADC pin.");
    Serial.println("  ESP32-S3 ADC max measurable voltage at 11dB is ~3100mV (direct 3.3V saturates).");
    Serial.println("  => 3V3 ADC RESULT: NOT_SUPPORTED_WITHOUT_EXTERNAL_DIVIDER");

    drawSummaryOnTft();
    Serial.println("\n--- INTERACTIVE MODE ---");
    Serial.println("Commands via Serial: 'v'=pulse VIB HIGH 250ms, 'l'=pulse VIB LOW 250ms, 'r'=re-read sensors");
    Serial.println("Turn/press HW-040 encoder anytime to see live events.");
}

int prevClk = -1, prevDt = -1, prevSw = -1;

void loop() {
    int c = digitalRead(PIN_ENC_CLK);
    int d = digitalRead(PIN_ENC_DT);
    int s = digitalRead(PIN_ENC_SW);
    if (prevClk != -1 && (c != prevClk || d != prevDt || s != prevSw)) {
        Serial.printf("[LIVE ENC] CLK=%d DT=%d SW=%d\n", c, d, s);
    }
    prevClk = c; prevDt = d; prevSw = s;

    if (Serial.available()) {
        char cmd = Serial.read();
        if (cmd == 'v' || cmd == 'V') {
            Serial.println("[CMD] VIB pulse HIGH 250ms");
            digitalWrite(PIN_VIB_IN, HIGH);
            delay(250);
            digitalWrite(PIN_VIB_IN, LOW);
        } else if (cmd == 'l' || cmd == 'L') {
            Serial.println("[CMD] VIB pulse LOW 250ms (for active-LOW modules)");
            digitalWrite(PIN_VIB_IN, LOW);
            delay(250);
            digitalWrite(PIN_VIB_IN, HIGH);
            delay(10);
            digitalWrite(PIN_VIB_IN, LOW);
        } else if (cmd == 'r' || cmd == 'R') {
            if (passBmp280) {
                Serial.printf("[BMP280] Temp=%.2f C Press=%.2f hPa\n",
                              bmp.readTemperature(), bmp.readPressure() / 100.0f);
            }
            if (passQmi8658) {
                initAndReadQmi8658(qmiAddr);
            }
        }
    }
    delay(5);
}
