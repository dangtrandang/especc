# ESP32-S3 Handheld Firmware v1 (`especc`)

Firmware cầm tay cho board **TENSTAR ROBOT TS-ESP32-S3** (`ESP32-S3FH4R2` — 4MB Flash, 2MB PSRAM, màn hình ST7789 1.14" 240×135), phát triển bám sát đặc tả gốc tại [firmware_v1/SPEC_V1.md](firmware_v1/SPEC_V1.md).

---

## 1. Phần cứng & Sơ đồ chân đã kiểm chứng

| Thành phần | Giao tiếp / Chân | Ghi chú |
| :--- | :--- | :--- |
| **MCU** | `ESP32-S3 (QFN56) rev v0.2` | 240MHz, 4MB Flash, 2MB PSRAM |
| **Màn hình ST7789 240×135** | `MOSI=35`, `SCLK=36`, `MISO=37`, `CS=7`, `DC=39`, `RST=40` | `TFT_I2C_POWER=GPIO21` (Active HIGH), `BL=GPIO45` (LEDC PWM CH0) |
| **BMP280** (Nhiệt độ, Áp suất) | I2C `SDA=42`, `SCL=41` | Địa chỉ `0x77` (`chipID = 0x58`) |
| **QMI8658C** (6-axis IMU) | I2C `SDA=42`, `SCL=41` | Địa chỉ `0x6B` (`WHO_AM_I = 0x05`) |
| **Encoder HW-040** | `CLK=18`, `DT=17`, `SW=16` | Nguồn `3V3` + `GND`, đọc ISR Gray-code + nhấn ngắn/giữ |
| **Motor rung** | `IN=15` | Nguồn `3V3` + `GND`, điều khiển LEDC PWM CH1 |
| **Nguồn** | USB-C (chưa lắp pin LiPo) | Hiển thị trung thực `USB / --%`, không giả lập phần trăm pin |

---

## 2. Cấu trúc thư mục

```text
especc/
├── firmware_v1/                 # Firmware chính (PlatformIO / Arduino / TFT_eSPI)
│   ├── SPEC_V1.md               # Đặc tả gốc FW phiên bản 1
│   ├── platformio.ini           # Cấu hình board, TFT_eSPI & thư viện
│   ├── include/
│   │   └── board_pins.h         # Định nghĩa chân phần cứng đã kiểm chứng
│   └── src/
│       ├── main.cpp             # Khởi tạo hệ thống, vòng lặp chính & Serial CLI
│       ├── drivers/             # DisplayDriver, InputManager, SensorManager, HapticManager, PowerManager
│       ├── core/                # SettingsManager (NVS), ClockManager (RTC/NTP), CalendarManager
│       ├── net/                 # WiFiManager, BLEManager (NimBLE NUS + ACK), HAManager (REST + WSS)
│       └── ui/                  # UIManager (Home, Wallpaper, Calendar, Sensors, Connect, HA, Menu, Settings)
├── hw_test/                     # Chương trình kiểm tra phần cứng độc lập
└── backup/                      # Bản sao lưu 4MB flash gốc (chỉ lưu cục bộ, bỏ qua trong git)
```

---

## 3. Trạng thái triển khai theo từng giai đoạn

| Giai đoạn | Nội dung | Trạng thái |
| :--- | :--- | :--- |
| **G1 – Nền tảng** | `TFT_eSPI` + Sprite, PWM `GPIO45`/`GPIO15`, Encoder ISR, BMP280, QMI8658C, `USB / --%` | **PASS** |
| **G2 – Giao diện** | Đồng hồ, 4 Wallpaper, Lịch tháng, Trang cảm biến, Menu, Cài đặt & Chỉnh đồng hồ lưu NVS | **PASS** |
| **G3 – Kết nối** | Wi-Fi lưu NVS, đồng bộ giờ NTP (GMT+7), BLE (`TS-ESP32-S3`, NUS UUID, gửi/nhận + ACK) | **Wi-Fi/NTP: PASS** · **BLE RX/TX: đã kiểm thử** |
| **G4 – Home Assistant** | `HAManager` (REST HTTPS/HTTP streaming lọc `light/switch/fan/cover`, cache NVS, WSS `state_changed`, UI & CLI che token) | **Đã build & test CLI/NVS** *(chưa kiểm chứng REST/WSS qua Cloudflare ECDSA do mbedTLS trên Arduino-ESP32 2.x tắt `ECDHE-ECDSA`)* |
| **G5 – Hoàn thiện** | Tối ưu pin LiPo, kiểm thử dài hạn | Chưa triển khai |

> **Phạm vi khóa chặt:** Chưa triển khai Game câu cá, Virtual Pet, Android BLE Gateway hay điều khiển HA qua điện thoại.

---

## 4. Build & Nạp firmware

Yêu cầu cài đặt [PlatformIO CLI](https://platformio.org/).

```bash
# Biên dịch firmware chính
pio run -d firmware_v1

# Nạp lên ESP32-S3 (thay COM11 bằng cổng thực tế)
pio run -d firmware_v1 -t upload --upload-port COM11
```

---

## 5. Lệnh Serial CLI (`115200 baud`)

Tất cả thông tin nhạy cảm (mật khẩu Wi-Fi, URL & Long-Lived Access Token của Home Assistant) đều được cấu hình qua Serial và lưu trong **NVS** trên chip, **không hardcode trong mã nguồn** và **không in token ra Serial/màn hình**.

| Lệnh | Chức năng |
| :--- | :--- |
| `help` | Hiển thị danh sách lệnh |
| `wifi set <ssid>\|<pass>` | Lưu SSID/Password (hỗ trợ SSID có dấu cách) vào NVS và kết nối |
| `wifi on` / `wifi off` / `wifi status` | Bật/tắt và xem trạng thái Wi-Fi, IP, RSSI, NTP |
| `ntp sync` | Kích hoạt đồng bộ giờ NTP (GMT+7) |
| `ble on` / `ble off` / `ble status` | Bật/tắt và xem trạng thái BLE (`TS-ESP32-S3`) |
| `ble send <payload>` | Gửi `CMD#<seq>:<payload>` sang điện thoại và chờ `ACK` |
| `ha set_url <url>` | Lưu URL Home Assistant vào NVS |
| `ha set_token <token>` | Lưu HA Access Token vào NVS (ẩn khi hiển thị) |
| `ha status` | Xem trạng thái HA, WebSocket, URL, token đã che và danh sách thiết bị |
| `ha test` | Kiểm tra REST `/api/`, tải danh sách entity và kết nối WebSocket |
| `ha reload` | Tải lại danh sách entity (`light`, `switch`, `fan`, `cover`) |
| `ha toggle <idx>` | Bật/tắt nhanh entity theo chỉ số |
