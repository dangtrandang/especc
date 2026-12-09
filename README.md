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
│   ├── tools/
│   │   └── pack_game_art.py     # Đóng gói 11 ảnh Sepia Parchment (58×58 8-bit RGB565) → GameArt.h/.cpp
│   └── src/
│       ├── main.cpp             # Khởi tạo hệ thống, vòng lặp chính & Serial CLI
│       ├── drivers/             # DisplayDriver, InputManager, SensorManager, HapticManager, PowerManager
│       ├── core/                # SettingsManager (NVS), ClockManager (RTC/NTP), CalendarManager, WallpaperManager (LittleFS/GIF)
│       ├── net/                 # WiFiManager, BLEManager (NimBLE NUS + HID Media), HAManager (REST HTTPS)
│       ├── game/                # GameApp (Realchill Trạm 09: Core 0 TLS, Outbox LittleFS, 11 ảnh Sepia 58×58)
│       └── ui/                  # UIManager (2-tier App Icon Carousel 5 trang, Clock, Calendar, HA, Music Remote, Trạm 09, Menu)
├── firmware_pet/                # Bản tham chiếu độc lập Tamagotchi MVP (artwork PNG, tools đóng gói RLE & firmware standalone)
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
| **G4 – Home Assistant & Web Dashboard** | `HAManager` (REST HTTPS HTTP/1.1 chunked + WSS `state_changed` qua VPS/Cloudflare TLS 1.3, catalog 128 thiết bị + chọn lọc tối đa 32 thiết bị kích hoạt lưu NVS), `WebManager` (Dashboard, OTA, Wi-Fi 2.4GHz scan & trạng thái sóng) | **PASS** *(đã kiểm chứng thực tế qua VPS/Cloudflare: `WS OK`, tải 68 thiết bị, scan 12 mạng Wi-Fi 2.4GHz)* |
| **G5 – Hoàn thiện** | Tối ưu pin LiPo (Giai đoạn 1–3: Demand Sensors, Event HA/UI, Dim/BLE, USB/Battery Mode) | **PASS** |
| **G6 – Client Realchill (Trạm 09)** | `GameApp` (HTTPS/TLS 1.3 Cloudflare, LittleFS cache + Outbox, honest offline snapshot, 11 ảnh Sepia `58×58` qua `GameArt`, đã gỡ `PetApp` khỏi `firmware_v1`; giữ `firmware_pet/` độc lập) | **PASS** *(đã kiểm chứng thực tế `GET /api/v1/esp/state` HTTP 200 với `https://t09.hongngochuyenhoc.com`)* |

> **Phạm vi khóa chặt:** Chưa triển khai Game câu cá, Android BLE Gateway hay điều khiển HA qua điện thoại.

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
| `wifi ap` | Bật/tắt nhanh chế độ Phát Wi-Fi cấu hình (`TS-ESP32-S3-Setup`, `192.168.4.1`, 5 phút) |
| `wifi nap <sec>` | Đặt thời gian chờ vào Wi-Fi Nap khi chạy pin + tắt màn (`0 = TẮT`, mặc định `120s`) |
| `ntp sync` | Kích hoạt đồng bộ giờ NTP (GMT+7) |
| `ble on` / `ble off` / `ble status` | Bật/tắt và xem trạng thái BLE (`TS-ESP32-S3`) |
| `ble send <payload>` | Gửi `CMD#<seq>:<payload>` sang điện thoại và chờ `ACK` |
| `ha set_url <url>` | Lưu URL Home Assistant vào NVS |
| `ha set_token <token>` | Lưu HA Access Token vào NVS (ẩn khi hiển thị) |
| `ha status` | Xem trạng thái HA, WebSocket, URL, token đã che và danh sách thiết bị |
| `ha test` | Kiểm tra REST `/api/`, tải danh sách entity và kết nối WebSocket |
| `ha reload` | Tải lại danh sách entity (`light`, `switch`, `fan`, `cover`, `input_boolean`, `script`) |
| `ha toggle <idx>` | Bật/tắt nhanh entity theo chỉ số |
| `game set_url <url>` | Lưu URL server Realchill vào NVS (mặc định `https://t09.hongngochuyenhoc.com`) |
| `game set_token <token>` | Lưu Device Token Realchill vào NVS (ẩn khi hiển thị) |
| `game status` / `game sync` | Xem trạng thái Trạm 09 hoặc đồng bộ ngay qua Wi-Fi |
| `game clear_outbox` | Xóa hàng đợi lệnh offline trên LittleFS |
| `power off` | Đưa thiết bị vào chế độ Deep Sleep Power Off (đánh thức bằng nút nhấn `ENC_SW` GPIO 16) |

---

## 6. Nhật ký sửa lỗi & Nâng cấp (Wi-Fi 2.4GHz, Home Assistant Cloudflare TLS 1.3 & Chọn thiết bị)

### 6.1. Fix lỗi Home Assistant `OFFLINE` (`TLS -30592`) khi chạy qua VPS / Cloudflare
* **Nguyên nhân:** Core cũ `espressif32` (Arduino-ESP32 `2.0.14` / ESP-IDF 4.4 / mbedTLS 2.28) bị Cloudflare trả về `MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE (-30592)` trong quá trình bắt tay TLS. Ngoài ra `doRestFetchEntities()` trước đây ép dùng `http.useHTTP10(true)` dễ bị reverse proxy từ chối và chỉ tạm dừng WebSocket khi `freeHeap < 75KB`.
* **Cách khắc phục:**
  1. **Nâng cấp core sang Arduino-ESP32 3.1.1 (ESP-IDF 5.3 / mbedTLS 3.6 + TLS 1.3)** qua `pioarduino` (`53.03.11`) trong `firmware_v1/platformio.ini`.
  2. **Đổi bảng phân vùng sang `min_spiffs.csv`** (2 slot OTA × 1.9MB, firmware chiếm ~80.9%) để đủ dung lượng cho core 3.x và vẫn hỗ trợ cập nhật **OTA qua Wi-Fi** (lần đầu chuyển phân vùng cần nạp qua USB-C để cập nhật `bootloader.bin` và `partitions.bin`).
  3. **Tương thích API Arduino-ESP32 3.x:**
     * Thêm cờ **`-DUSE_FSPI_PORT=1`** cho `TFT_eSPI` trên ESP32-S3 (khắc phục lỗi crash `StoreProhibited` `EXCVADDR: 0x00000010` trong `TFT_eSPI::begin_tft_write()` vì `FSPI` đổi sang `0` ở IDF 5.x).
     * Cập nhật LEDC PWM (`ledcAttach` / `ledcWrite` theo pin) trong `DisplayDriver.cpp` và `HapticManager.cpp`, bổ sung `#include <string>` trong `BLEManager.h`.
  4. **Cải thiện luồng HTTP/HTTPS & chẩn đoán trong `HAManager.cpp`:**
     * Bỏ `useHTTP10(true)`, bổ sung `ChunkedHttpStream` giải mã chuẩn **HTTP/1.1 `Transfer-Encoding: chunked`**.
     * Thiết lập ALPN `http/1.1`, `User-Agent`, luôn tạm dừng WebSocket trước khi mở kết nối HTTPS REST để tránh phân mảnh heap TLS.
     * Trả về thông báo lỗi chi tiết (`ha.detail`: DNS / TLS / HTTP / số thiết bị) lên Web UI.

### 6.2. Cơ chế chọn thiết bị Home Assistant kích hoạt (Active Entity Picker)
* Tách dữ liệu trong `HAManager` thành 2 lớp:
  * **Catalog (`MAX_CATALOG = 160`):** Chứa toàn bộ thiết bị hỗ trợ (`light`, `switch`, `fan`, `cover`, `input_boolean`, `script`, `scene`, `button`) tải từ `/api/states`, phục vụ qua `GET /api/ha/catalog`.
  * **Danh sách kích hoạt (`MAX_ENTITIES = 32`):** Chỉ gồm các thiết bị người dùng tự tick chọn & sắp xếp thứ tự, lưu vĩnh viễn vào NVS (`ha_cache` / `sel_v1`).
* Trên Web Dashboard (`http://<ESP32-IP>/`), card **Home Assistant** có nút **Chọn thiết bị**, ô tìm kiếm, bộ lọc theo domain và checkbox chọn nhanh. Chỉ các thiết bị được kích hoạt mới hiển thị trên màn hình ESP32 và khung điều khiển nhanh.

### 6.3. Quét mạng Wi-Fi 2.4GHz & Hiển thị trạng thái sóng
* Bổ sung `WiFiManager::scanNetworks()` và endpoint `GET /api/wifi/scan` quét các mạng 2.4GHz xung quanh (lọc trùng SSID giữ RSSI mạnh nhất, sắp xếp theo độ mạnh sóng, đánh dấu `CONNECTED`).
* Card **Wi-Fi 2.4GHz (NVS)** trên Web Dashboard hiển thị trạng thái kết nối thực tế (`WiFi.SSID()`, kênh, IP, dBm + vạch sóng màu) và cho phép bấm trực tiếp vào mạng quét được để điền SSID.

### 6.4. Font tiếng Việt Smooth Font, Việt hóa toàn bộ & Tắt đèn RGB tím GPIO 33
* Bật `-DSMOOTH_FONT=1` cho `TFT_eSPI` và nhúng 3 bộ font khử răng cưa (`vn_font_14.h` Segoe UI Semibold 14px, `vn_font_16.h` Bold 16px đầy đủ 239 ký tự Việt/ASCII và `vn_clock_54.h` 54px cho đồng hồ số lớn). Dùng `setTextColor(fg, bg, false)` khớp màu nền thực tế để loại bỏ vỡ nét/khung viền.
* Tăng `HaEntity::friendlyName` lên `64` byte kèm cắt chuỗi an toàn theo biên UTF-8 và chiều rộng pixel; Việt hóa toàn bộ màn hình ESP32 và Web Dashboard.
* Tắt hẳn đèn WS2812 RGB tím trên `GPIO 33` bằng `rgbLedWrite(33, 0, 0, 0)` ngay sau khi cấp nguồn `GPIO 21` trong `DisplayDriver::begin()`.

### 6.5. Giao diện 3 trang chính & Bật/tắt HA 1 nhấn
* **Xoay encoder** chỉ xoay vòng qua **3 trang chính** (có 3 chấm chỉ báo `● ○ ○`):
  1. **Đồng hồ:** Giờ:phút lớn 54px (đã bỏ giây), thứ/ngày tiếng Việt, thanh trạng thái dùng icon **Wi-Fi 4 vạch / Ngôi nhà HA / BLE / Pin**, nhấn ngắn đổi hình nền.
  2. **Lịch tháng hiện tại:** Luôn hiển thị đúng tháng hiện tại, không bị kẹt khi xoay.
  3. **Thiết bị HA:** Xoay chọn thiết bị, **nhấn ngắn 1 cái bật/tắt ngay lập tức** (bỏ màn hình con trung gian); xoay vượt đầu/cuối danh sách sẽ tự chuyển sang Lịch hoặc Đồng hồ.
* **Nhấn giữ (`Hold`)** ở bất kỳ trang chính nào để mở **Menu nhanh**: *Lịch chi tiết (xem các tháng khác)*, *Tải lại thiết bị HA*, *Cảm biến chi tiết*, *Kết nối Wi-Fi & BLE*, *Cài đặt hệ thống*.

### 6.6. Thiết kế lại Web Dashboard (Responsive IoT UI), kéo thả sắp xếp HA & Tự tắt 5 giây
* Refactor toàn bộ giao diện Web (`WebManager.cpp`, giữ nguyên 100% API backend, không dùng CDN ngoài) sang bố cục IoT Dashboard hiện đại gồm **5 khu vực**: **Tổng quan**, **Home Assistant**, **Cảm biến** (kèm độ cao ước tính từ BMP280 & thanh 3 trục X/Y/Z cho QMI8658C), **Thiết bị** và **Cài đặt** — có Sidebar trên máy tính, Bottom Nav trên điện thoại và Toast thông báo tức thì.
* Mở rộng hỗ trợ **`scene.`** (`scene/turn_on`) và **`button.`** (`button/press`), tăng catalog lên `160` thiết bị.
* Danh sách *Thiết bị đang kích hoạt* trên Web hiển thị dạng hàng dọc toàn chiều rộng kèm **kéo thả (`⠿`)** và nút **`↑` / `↓`** để sắp xếp thứ tự ưu tiên lưu xuống NVS và đồng bộ thẳng lên màn hình ESP32.
* Bổ sung tùy chọn **5 giây** cho tính năng *Tự tắt màn hình* trên cả ESP32 và Web Dashboard.

### 6.7. Tối ưu lưu NVS khi reset & Chế độ Home Assistant thuần REST (Không chờ status)
* **Fix mất danh sách HA khi reset:** Chuyển danh sách thiết bị đã chọn sang định dạng chuỗi rút gọn `sel_str` (~200 byte) và cache biến thiên `ent_v3` (đúng số lượng thiết bị kích hoạt thay vì blob cố định > 4KB vượt 1 trang NVS), đồng thời tự xóa các key cũ (`entities_v1`, `entities_v2`, `sel_v1`) khi lưu.
* **Thuần REST API (bỏ WebSocket):** Gỡ thư viện `WebSockets` khỏi `platformio.ini` (giảm ~91KB Flash, tăng ~44KB RAM trống lên ~158KB), bỏ tự động tải `/api/states` lúc khởi động để bật mạch lên là điều khiển ngay từ NVS (chỉ tải `/api/states` khi bấm *Tải lại thiết bị* trên Web).
* **Gửi lệnh tường minh `turn_on` / `turn_off`:** Với `light/switch/fan/input_boolean/cover`, mỗi lần bấm tự đảo trạng thái cục bộ và bắn thẳng `turn_on` hoặc `turn_off` (tránh lỗi kẹt `toggle` trên một số công tắc cloud/Tuya); `scene/script` bắn `turn_on`, `button` bắn `press`.

### 6.8. Điều hướng 2 tầng chống xoay nhầm, BLE HID Media Remote & Đồng hồ toàn màn hình
* **Điều hướng 2 tầng (App Icon Carousel):**
  * **Tầng ngoài (Xoay encoder):** Chuyển qua lại giữa 4 trang chính: **Đồng hồ** ↔ **Icon Lịch** ↔ **Icon Nhà thông minh (HA)** ↔ **Icon Điều khiển nhạc**.
  * **Tầng trong (Nhấn ngắn `Enter` vào Icon):** Mở giao diện chi tiết của ứng dụng đó và **khóa hoàn toàn thao tác xoay** trong phạm vi ứng dụng (xoay lên/xuống danh sách HA, đổi tháng Lịch, hoặc điều khiển nhạc mà không bao giờ trượt nhầm sang trang khác). **Nhấn giữ (`Hold`)** để thoát về lại Icon.
* **Điều khiển nhạc điện thoại qua BLE HID (`BLEManager`):**
  * Bổ sung `NimBLEHIDDevice` chuẩn Consumer Control (`Next`, `Prev`, `Play/Pause`, `Vol+`, `Vol-`, `Mute`), ghép đôi trực tiếp Bluetooth `TS-ESP32-S3` trên điện thoại không cần cài app phụ.
  * Trong màn hình **Điều khiển nhạc**: xoay để chọn chức năng, nhấn ngắn để thực thi; hỗ trợ chế độ chỉnh âm lượng trực tiếp bằng vòng xoay encoder.
* **Giao diện Đồng hồ toàn màn hình (Minimalist):**
  * Ẩn mặc định thanh Topbar và thanh dưới (bỏ áp suất & chấm trang), đưa **nhiệt độ** lên chính giữa Topbar.
  * Tắt nhấn đơn đổi hình nền trên Đồng hồ để tránh bấm nhầm; **Nhấn đúp (`Double-Enter` ≤ 450ms)** để hiện tạm thanh Topbar trong 5 giây (giữ lại chấm nhỏ 3px ở góc khi pin yếu / đang sạc / mất Wi-Fi).

### 6.9. Hình nền tùy chỉnh (Ảnh tĩnh & GIF động) lưu trên `LittleFS`
* **Lưu trữ & Giải mã (`WallpaperManager` + `bitbank2/AnimatedGIF`):**
  * Mount phân vùng `LittleFS` (`128 KB` khả dụng trên `min_spiffs.csv`) để lưu hình nền cố định qua lần khởi động lại, nạp vào `PSRAM` khi hiển thị.
  * Hỗ trợ 2 chế độ: **Ảnh tĩnh `RGB565`** (`240×135`, `64.8 KB`) và **Ảnh động `.gif`** (`≤ 115 KB`, tự động chạy frame khi ở màn hình Đồng hồ), bật `setSwapBytes(true)` khi `pushImage` lên `TFT_eSprite` để hiển thị chuẩn màu ST7789.
  * Thêm mục hình nền thứ 5 (`Tùy chỉnh`) trong `SettingsManager`.
* **Web Dashboard (`POST /api/wallpaper`, `POST /api/wallpaper/delete`):**
  * Thẻ **Hình nền tùy chỉnh (Ảnh & GIF động)** trong tab **Thiết bị**: ảnh tĩnh (JPG/PNG/WebP) được trình duyệt tự cover-crop về `240×135`, có thanh chỉnh **độ tối nền (0–70%)** và khung xem trước trực tiếp cùng chữ đồng hồ; hỗ trợ upload file `.gif` và xóa hình nền tùy chỉnh.

### 6.10. Tối ưu năng lượng — Giai đoạn 1 & 2 (Power Management Refactoring)
* **Cảm biến theo nhu cầu (`SensorManager` Demand-Based):**
  * Mặc định đưa `BMP280` về `MODE_SLEEP` và `QMI8658C` về standby (`CTRL7 = 0x00`), chỉ đo (`MODE_FORCED` / bật 6 trục) khi có client yêu cầu (`acquire()`/`release()`/`requestTemporary()`), dễ mở rộng cho plugin tương lai.
  * Trang `Cảm biến chi tiết` trên màn hình hỗ trợ xoay chọn và **BẬT/TẮT độc lập từng cảm biến** (`BMP280` / `QMI8658C`), tự tắt khi thoát trang hoặc tắt màn hình.
  * Web `GET /api/status` chỉ đọc thuần túy (không tự đánh thức cảm biến), hiển thị trạng thái thực **`Đang ngủ` / `Đang đo`** và thêm nút **`Đo 10s`** (`POST /api/sensors`).
* **Home Assistant & UI Redraw hướng sự kiện:**
  * `HAManager` chuyển `ha_task` sang `ulTaskNotifyTake()` + `xTaskNotifyGive()`, đánh thức tức thì khi bấm lệnh thay vì polling `15 ms`.
  * `UIManager` bỏ cưỡng bức vẽ lại toàn khung hình mỗi `500 ms` ở `HOME` (chỉ vẽ khi đổi phút, có input, GIF frame hoặc thay đổi trạng thái Wi-Fi/Pin).
  * Trang `Kết nối Wi-Fi & BLE` hỗ trợ xoay chọn và **BẬT/TẮT trực tiếp Wi-Fi & BLE** không cần vào *Cài đặt hệ thống*.
* **Display Dim & BLE tiết kiệm pin (Giai đoạn 2):**
  * Thêm bước giảm sáng (`DisplayDriver::dim(20%)`) và tạm dừng GIF ở nửa thời gian timeout (`timeout ≥ 10s`) trước khi tắt hẳn `ST7789 SLPIN`.
  * `BLEManager` tách mục đích sử dụng (`USE_HID_MEDIA`, `USE_APP_COMM`, `USE_MANUAL`), hạ TX power từ `+6 dBm` xuống **`0 dBm`**, giãn advertising interval (`200–400 ms`), giới hạn cửa sổ quảng bá **60 giây** rồi tự chuyển sang `STANDBY`, và tối ưu connection params (`30–60 ms`, `slave latency = 4`).
* **USB Mode vs Battery Mode (Giai đoạn 3 & A2):**
  * `PowerManager` tự phân biệt `USB_MODE` và `BATTERY_MODE` (debounce `1.5s` theo USB SOF): cắm USB chạy `240 MHz` + Web/OTA luôn bật; chạy pin hạ CPU xuống **`160 MHz`** (`ACTIVE`/`DIM`) và **`80 MHz`** khi `SCREEN_OFF` (giữ `APB = 80 MHz`, đã kiểm thử ổn định Wi-Fi/BLE/HA/Encoder), giãn nhịp `loop()` (`10 ms` khi `DIM`, `25 ms` khi `SCREEN_OFF`), vẫn giữ ngắt cứng Encoder đánh thức tức thì.
  * `WiFiManager` bật `WIFI_PS_MAX_MODEM` khi màn hình tắt trên pin (giữ kết nối AP cho HA phản hồi tức thì) và thêm retry backoff (`15s → 60s → 300s`) khi mất sóng.
  * Tự động dừng `WebServer` và `ArduinoOTA` khi rút cáp USB; bổ sung mục **`Web UI (5 phút)`** ngay trong màn hình `Cài đặt` (và CLI `web temp`, `power status`) để bật tạm Web Dashboard/OTA 5 phút khi đang chạy pin mà không cần cắm USB.

### 6.11. Battery Monitor & Usage Statistics (`BatteryLogger`)
* **Theo dõi phiên & Thống kê theo ngày (`NVS` namespace riêng `"bat_log"`):**
  * Tự động ghi nhận phiên xả pin khi chuyển sang `BATTERY_MODE` (rút USB → cắm USB), lưu tối đa **12 phiên** (≥ 60 giây) và **7 ngày** tổng hợp vào NVS (checkpoint tự động mỗi 10 phút khi chạy pin để không mất dữ liệu nếu cạn pin).
  * Nâng cấp `PowerManager::voltageToPercent()` sang đường cong xả **LiPo 1S phi tuyến 11 điểm** (`3.30V–4.20V`) thay cho nội suy tuyến tính.
  * Lấy mẫu điện áp/% pin mỗi **5 phút** vào ring buffer RAM (`96` điểm ≈ 8 giờ) để vẽ biểu đồ.
* **Web Dashboard — Trang thống nhất `System & Power` (`GET /api/status` chỉ đọc + `GET /api/battery`, `POST /api/battery/clear`):**
  * Gom 4 card rõ ràng trên 1 trang responsive: **Battery** (`%`, `V`, ước tính `mA` ADC, biểu đồ SVG, bảng ngày & phiên), **CPU & Memory** (xung CPU thực tế `MHz`, **CPU Load thật Core 0 / Core 1** đo bằng FreeRTOS `uxTaskGetSystemState()`, Free Heap / Min Free Heap, Uptime), **Power Management** (`USB_MODE`/`BATTERY_MODE`, `ACTIVE`/`DIM`/`SCREEN_OFF`, Wi-Fi Modem Sleep, BLE, cảm biến, Auto Deep Sleep / Wi-Fi Nap) và **Điều khiển Nguồn & Ngủ sâu** (điều khiển trực tiếp Auto Deep Sleep, Wi-Fi Nap, đồng bộ giờ, Reboot & Deep Sleep).
* **Xem nhanh trên màn hình mạch (`Menu nhanh → Hệ thống & Pin`, ngang hàng Cảm biến & Wi-Fi/BLE):**
  * Giao diện **2 trang** (xoay encoder lật trang `1/2 ↔ 2/2`): Trang 1 hiển thị thanh tiến trình pin, `%`, `V`, phiên hiện tại/gần nhất & tổng ngày; Trang 2 hiển thị xung CPU, thanh **CPU Load Core 0 / Core 1**, RAM Free/Min và trạng thái Wi-Fi/BLE/Sleep.

### 6.12. Power Tier 1, Tier 1.1 & Wi-Fi Nap (Tối ưu hoạt động nền trên Arduino-ESP32 3.1.1)
* **Encoder hoàn toàn hướng sự kiện (`InputManager` + `main.cpp`):**
  * Gắn ngắt `CHANGE` cho nút nhấn `ENC_SW` (`GPIO 16`) bên cạnh `ENC_CLK`/`ENC_DT` (`GPIO 18/17`); ISR chỉ cập nhật bước xoay / cờ cạnh và gửi `vTaskNotifyGiveFromISR()` (không xử lý UI hay debounce trong ISR).
  * Thay `delay()` trong `loop()` bằng `input.waitForEvent()`, giảm nhịp đánh thức `loopTask` ở `BATTERY_MODE + SCREEN_OFF` từ **40 Hz (`25 ms`) xuống 4 Hz (`250 ms`)** nhưng vẫn đánh thức tức thì khi xoay hoặc nhấn encoder.
* **Giảm tác vụ định kỳ khi `BATTERY_MODE + SCREEN_OFF` (Tier 1.1):**
  * `PowerManager`: tạm dừng `updateCpuLoad()` (`uxTaskGetSystemState`) khi màn hình tắt và Web UI tắt, đặt `-1` (`--` / `Đang đo...`) tránh số liệu cũ và chỉ lấy mốc baseline mới khi thức dậy / cắm USB / mở Web UI.
  * `BatteryLogger`: giãn chu kỳ đọc ADC từ **2 giây → 30 giây** khi `BATTERY_MODE + SCREEN_OFF`, tự refresh ngay khi thức màn hình, bật Web UI hoặc chuyển đổi nguồn USB ↔ Pin (`modeChanged`), và giữ nguyên mức `%`/`mV` cuối lúc chạy pin trong `finishSession()` (không bị ghi đè bởi điện áp tăng khi cắm sạc USB).
  * `WebManager`: loại bỏ lần đọc ADC trùng trong `GET /api/status`.
* **Wi-Fi Nap (`WiFiManager` + `HAManager`):**
  * Sau khoảng chờ cấu hình được (`wifiNapTimeoutSec`, mặc định **120 giây**, lưu NVS key `"w_nap"`, chỉnh qua CLI `wifi nap <sec>`, `0 = TẮT`) ở trạng thái `BATTERY_MODE + SCREEN_OFF` và không bận mạng (`!allowRemoteServices()` và `!haMgr.isBusy()`), chuyển sang `WiFiState::NAPPING` (`WiFi.disconnect(true, false)` + `WiFi.mode(WIFI_OFF)`, giữ nguyên cấu hình Wi-Fi và BLE).
  * Xoay/nhấn encoder, cắm USB hoặc bật `Web UI (5 phút)` lập tức gọi `wakeFromNap()` kết nối lại Wi-Fi; `HAManager` giữ lệnh toggle đang chờ trong cửa sổ kết nối lại (`8s`) và tự thực thi ngay khi `WL_CONNECTED`.
  * `ArduinoOTA` tự dừng sạch (`ArduinoOTA.end()`) khi mất Wi-Fi / vào Nap và khởi tạo lại UDP/mDNS khi Wi-Fi + `allowRemoteServices()` sẵn sàng trở lại.

### 6.13. Deep Sleep Power Off (Tắt nguồn sâu độc lập với Screen Off)
* **Kiến trúc 2 tầng ngủ tách biệt (`DeepSleepManager`):**
  * **Screen Off (+ Wi-Fi Nap):** Ngủ nhanh khi tạm không dùng — giữ BLE, xoay/nhấn encoder đánh thức tức thì, Wi-Fi tự Nap sau 120s.
  * **Deep Sleep Power Off:** Tắt nguồn sâu khi cất máy nhiều giờ/nhiều ngày — kích hoạt thủ công qua **`Cài đặt → Tắt nguồn (Sleep)`** (có hộp thoại xác nhận 2 bước mặc định trỏ **`Hủy`**) hoặc lệnh Serial CLI **`power off`**, hỗ trợ **Auto Deep Sleep** trong **`Cài đặt → Tự tắt sâu`** (`Tắt` / `30 phút` / `1 giờ` / `2 giờ` / `6 giờ`, lưu NVS key `"ads_min"`, tự migrate từ `"ads_hr"` cũ, hiển thị `power.autoDeepSleepMinutes` trong `/api/status`), và **Bảo vệ pin yếu (`LOW_BATTERY`)** tự vào Deep Sleep khi pin `≤ 5%` liên tục suốt `3 phút` trên pin để tránh kiệt LiPo. Bộ đếm `autoDeepSleepSinceMs` chỉ đếm khi `BATTERY_MODE + SCREEN_OFF` và tự reset khi có thao tác encoder, cắm USB, mở Web UI, HA đang bận, motor rung hoặc Wi-Fi đang wake từ Nap.
* **Trình tự shutdown an toàn (`executePowerOffDeepSleep`):**
  * Dừng `ArduinoOTA`, `WebManager`, chờ `HAManager` hoàn tất tác vụ REST đang chạy (tối đa 1.5s), flush phiên pin đang chạy trong `BatteryLogger` xuống NVS.
  * Tắt `WiFi.disconnect(true, false)` + `WiFi.mode(WIFI_OFF)` (giữ nguyên cấu hình NVS) và `NimBLEDevice::deinit(false)` (kiểm tra `!NimBLEDevice::getInitialized()`).
  * Ngủ `BMP280`/`QMI8658C` + `Wire.end()`, tắt `Haptic` (`GPIO 15 = LOW`), tắt `WS2812` (`GPIO 33 = LOW`), tắt `ST7789` (`DISPOFF` + `SLPIN`), đưa toàn bộ chân SPI/I2C về LOW/Hi-Z chống dòng rò ngược rồi **cắt rail nguồn phần cứng `PIN_TFT_I2C_POWER (GPIO 21 = LOW)`**.
  * Chờ nhả hẳn nút `ENC_SW (GPIO 16)`, ghi **RTC Journal** (`RTC_NOINIT_ATTR`, `magic/version/FNV-1a checksum`, bảo vệ torn-write) + đánh dấu quyền sở hữu pad hold, khóa `GPIO 21` & `GPIO 15` ở mức `LOW` (`gpio_hold_en` + `gpio_deep_sleep_hold_en`), bật `RTC_PERIPH` và nguồn đánh thức **`EXT1 ANY_LOW` trên `GPIO 16`** rồi gọi `esp_deep_sleep_start()`.
* **Phục hồi khi thức dậy (`earlyBootRecovery` ngay đầu `setup()`):**
  * Nhả sạch `gpio_hold_dis()` / `gpio_deep_sleep_hold_dis()` / `rtc_gpio_deinit()` trước khi khởi tạo ngoại vi; phân biệt `DEEP_SLEEP_EXT1_GPIO16`, `POWER_ON`, `SOFTWARE_RESET` và `ABNORMAL_RESET`.
  * Nếu người dùng vẫn đang giữ nút `GPIO 16` lúc đánh thức, tự chờ nhả ổn định trước khi nhận input thường; đã kiểm chứng thực tế hoạt động ổn định cả khi cắm USB lẫn khi rút USB.

### 6.14. Tối ưu dung lượng Flash (`88.4% → 83.7%`, tiết kiệm ~90 KB)
* **Nén Gzip Web Dashboard (`WebManager` + `tools/gen_web_index.py`):**
  * Tách giao diện Web nguồn ra [firmware_v1/src/net/web_index.html](firmware_v1/src/net/web_index.html), nén gzip mức 9 (`mtime=0`) thành [firmware_v1/src/net/WebIndexHtmlGz.h](firmware_v1/src/net/WebIndexHtmlGz.h) (`~73.3 KB → ~18.5 KB`, tiết kiệm **~54.8 KB** Flash) và phục vụ trực tiếp với header `Content-Encoding: gzip`, `Cache-Control: no-cache` trong `WebManager::handleRoot()`.
* **Tắt font bitmap `TFT_eSPI` không dùng ([firmware_v1/platformio.ini](firmware_v1/platformio.ini)):**
  * Gỡ `-DLOAD_FONT2=1`, `-DLOAD_FONT4=1`, `-DLOAD_FONT6=1`, `-DLOAD_GFXFF=1` (toàn bộ UI chỉ dùng Smooth Font tiếng Việt `vn_font_14/16`, `vn_clock_54`; giữ `-DLOAD_GLCD=1` theo yêu cầu của `SMOOTH_FONT`) → tiết kiệm **14.3 KB** Flash.
* **Tắt vai trò BLE Central & Observer không dùng trong `NimBLE-Arduino`:**
  * Thêm `-DCONFIG_BT_NIMBLE_ROLE_CENTRAL_DISABLED` và `-DCONFIG_BT_NIMBLE_ROLE_OBSERVER_DISABLED` (giữ nguyên 100% BLE HID Media Keys, NUS UART, Bonding/Reconnect và `NimBLEDevice::deinit(false)` cho Deep Sleep) → tiết kiệm **27.7 KB** Flash (`11.3 KB` từ `libNimBLE-Arduino.a` + `15.9 KB` cụm `sscanf` từ `libc.a`).

### 6.15. Điều khiển đầy đủ từ Web Dashboard (`System & Power` + `BLE HID`)
* **Card 4 — Điều khiển Nguồn & Ngủ sâu (`POST /api/system`):**
  * Thay thế khung placeholder cũ bằng điều khiển trực tiếp lưu NVS: **Tự tắt sâu (`Auto Deep Sleep`: `Tắt` / `30 phút` / `1 giờ` / `2 giờ` / `6 giờ`)**, **Wi-Fi Nap (`Tắt` / `60s` / `120s` / `300s`)**, **Đồng bộ giờ trình duyệt** (`datetime`), **Đồng bộ NTP**, **Khởi động lại** và **Đưa vào Deep Sleep** (có hộp thoại xác nhận, thực thi trình tự shutdown an toàn qua `webMgr.consumePowerOffRequest()`).
  * Cập nhật Card 3 (`3. Power Management`) hiển thị động trạng thái thực tế của `Auto Deep Sleep / Wi-Fi Nap`.
* **Tab `Thiết bị → Bluetooth BLE` (`POST /api/ble`):**
  * Bổ sung nút **Quảng bá 60s** (`advertise`) và 5 nút điều khiển nhạc **BLE HID Media Keys** (`⏮ Trước`, `⏯ Phát/Dừng`, `⏭ Tiếp`, `🔉 Vol-`, `🔊 Vol+`) trực tiếp từ trình duyệt.

### 6.16. Tích hợp Thú cưng ảo Orange Cat Tamagotchi (`PetApp`) vào `firmware_v1`
* **Đồ họa & Animation Engine (`SpriteBank` + `AnimPlayer`):**
  * Artwork mèo cam phong cách **High-color Kawaii Pixel Art** (`72×72`, 253 màu, 5 animation / 18 frame: `Idle`, `Blink`, `Happy`, `Walk` + `flipX`, `Sleep`) đóng gói **`Indexed 8-bit + PackBits RLE`** (`51.3 KB` Flash, tiết kiệm ~72.5% so với RGB565 raw) kèm bộ đệm giải mã 1 frame trên SRAM (`5.1 KB`) tránh giải mã RLE lặp lại mỗi khung hình.
* **Mô phỏng & Hành vi (`PetModel` + `PetBrain`):**
  * Quản lý 5 chỉ số `0–100` (`Hunger`, `Happiness`, `Energy`, `Cleanliness`, `Affection`) cập nhật theo `dt` thực tế (không phụ thuộc FPS, tiếp tục sống ở nền khi mở app khác), kèm cooldown chống spam và hành vi tự động (tự chớp mắt, đi dạo, ngủ khi cạn năng lượng).
* **Giao diện & Tương tác phần cứng (`PetUI` + `PetApp` + `SensorManager::CLIENT_PET`):**
  * Tích hợp thành trang thứ 5 trên **App Icon Carousel** (**Đồng hồ** ↔ **Lịch** ↔ **Home Assistant** ↔ **Điều khiển nhạc** ↔ **Thú cưng**); `Enter` vào app, `Hold` thoát về Carousel (đồng nhất toàn hệ thống), Việt hóa 100% bằng Smooth Font `vn_font_14` có sẵn.
  * Top HUD (`No`, `Vui`, `NL`), thanh menu đáy 5 nút (`Ăn | Vuốt | Chơi | Ngủ/Dậy | Xem`), trang `Xem` hiển thị đủ 5 chỉ số (`Độ no`, `Vui vẻ`, `Năng lượng`, `Sạch sẽ`, `Thân thiết`) + pin + nhiệt độ `BMP280` on-demand, toast phản hồi tiếng Việt và phản hồi rung Haptic phân biệt thao tác & lắc.
  * `QMI8658C` chạy **25 Hz** qua `CLIENT_PET` (lọc nghiêng trái/phải & lắc) **chỉ khi đang mở Pet và màn hình sáng**. Nếu người dùng quên thoát khỏi app Thú cưng (miễn *Tự tắt màn hình* `> 0`), hệ thống vẫn tự `release()` đưa `QMI8658C` về standby ngay từ lúc màn giảm sáng (`DIM`), dừng animation/render và hạ `loop()` về nhịp tiết kiệm pin (`250 ms` / `80 MHz` trên pin) khi `SCREEN_OFF`, đồng thời giữ nguyên `Auto Deep Sleep` bình thường; chỉ bật lại `QMI8658C` 25 Hz khi đánh thức màn hình trong lúc vẫn ở màn Thú cưng.
* **Lưu trữ NVS + RTC & Tài nguyên (`PetStorage`):**
  * Dùng namespace NVS riêng `"pet_v1"` (debounce 60s + exponential backoff khi lỗi, checkpoint 15 phút) kết hợp `RTC_NOINIT_ATTR` (magic `PETS` + FNV-1a checksum) để giữ trạng thái và mô phỏng thời gian offline (clamp tối đa 24h) qua mọi đường Deep Sleep của `firmware_v1` mà không ghi đè đồng hồ `ClockManager`.
  * **Tài nguyên sau tích hợp (`min_spiffs.csv`):** Flash **`87.1%`** (`1,712 KB / 1,966 KB`, còn trống **`~248 KB`** trên cả 2 OTA slot), RAM tĩnh **`29.6%`** (`97.1 KB`), giữ nguyên 100% Wi-Fi, BLE HID/NUS, HA REST, Web Dashboard, OTA và LittleFS Wallpaper. Giữ nguyên thư mục `firmware_pet/` làm bản tham chiếu độc lập.

### 6.17. Automatic Light Sleep + giữ BLE kết nối (`feat/auto-light-sleep-idf` — Giai đoạn A–D)
* **Mục tiêu:** Chuyển sang nền `framework = arduino, espidf` (ESP-IDF 5.3.2 + Arduino-ESP32 3.1.1 trên `pioarduino 53.03.11`) để mở khóa `CONFIG_PM_ENABLE`, `CONFIG_FREERTOS_USE_TICKLESS_IDLE` và `CONFIG_BT_CTRL_MODEM_SLEEP` nhằm triển khai **Automatic Light Sleep trong khi vẫn giữ BLE kết nối điện thoại**.
* **Giai đoạn A (`a85c74c` — Build nền & kiểm chứng phần cứng):**
  * Giữ nguyên `[env:ts_esp32s3_fw_v1]` làm fallback, tạo environment mới `[env:ts_esp32s3_fw_v1_idf]` dùng [firmware_v1/sdkconfig.defaults](firmware_v1/sdkconfig.defaults), [firmware_v1/CMakeLists.txt](firmware_v1/CMakeLists.txt), [firmware_v1/src/CMakeLists.txt](firmware_v1/src/CMakeLists.txt) và [firmware_v1/min_spiffs.csv](firmware_v1/min_spiffs.csv).
  * Bật `CONFIG_BT_CONTROLLER_ONLY=y` (tắt Bluedroid/BLE Mesh thừa) tương thích hoàn toàn với `NimBLE-Arduino 1.4.3`, bật `CONFIG_ARDUINO_SELECTIVE_COMPILATION=y`, tắt `flash_extra_images` (`tinyuf2.bin`) cho riêng env IDF và tránh xung đột macro `PIN_RGB_LED` trong [board_pins.h](firmware_v1/include/board_pins.h).
* **Giai đoạn B (`1074a41` — Power Management & BLE Controller Modem Sleep):**
  * Bật `CONFIG_PM_ENABLE=y`, `CONFIG_FREERTOS_USE_TICKLESS_IDLE=y`, `CONFIG_BT_CTRL_MODEM_SLEEP=y`, `CONFIG_BT_CTRL_MODEM_SLEEP_MODE_1=y`, `CONFIG_BT_CTRL_LPCLK_SEL_MAIN_XTAL=y`, `CONFIG_BT_CTRL_MAIN_XTAL_PU_DURING_LIGHT_SLEEP=y` (xác nhận hiệu lực `SLEEP_MODE_EFF = 1`, `SLEEP_CLOCK_EFF = 1` trong `sdkconfig.h`).
  * Tích hợp `esp_pm_configure()` trong [PowerManager.cpp](firmware_v1/src/drivers/PowerManager.cpp) (`240/160/80 MHz`, `min = 80 MHz`); đã kiểm chứng thực tế BLE giữ kết nối liên tục >32 phút không rớt, HID & Wi-Fi Nap hoạt động ổn định.
* **Giai đoạn C (`ae4d8b6` — Automatic Light Sleep + PM Lock):**
  * Bật `light_sleep_enable = true` kèm `ESP_PM_NO_LIGHT_SLEEP` lock `"app_no_ls"`, chỉ nhả lock khi đồng thời thỏa `BATTERY_MODE + SCREEN_OFF` và không có tác vụ nền/ngoại vi (Web/OTA, HA, Haptic, cảm biến, Wi-Fi connecting/waking); bổ sung `LS=ALLOW/LOCK/OFF` vào `power status` và `power.lightSleep` thực trong `/api/status`.
  * Kiểm chứng thực tế >31 phút: BLE/HID/HA giữ ổn định (0 reset), độ dốc sụt áp đoạn chờ phẳng giảm từ `~7.4 mV/5 phút` (Giai đoạn B) xuống `~3–4.5 mV/5 phút`.
* **Giai đoạn D (GPIO Level Wake-up cho Encoder `CLK=18`, `DT=17`, `SW=16`):**
  * Trong [InputManager.cpp](firmware_v1/src/drivers/InputManager.cpp) và [main.cpp](firmware_v1/src/main.cpp): đặt cực `gpio_wakeup_enable()` ngược với mức nghỉ hiện tại của `CLK/DT` và `LOW_LEVEL` cho `SW` trước khi nhả PM lock (kèm `WAKE_GRACE_MS = 200 ms`).
  * Trong ISR (`isrEncoder`/`isrButton`) cắt ngay bão ngắt mức bằng `gpio_ll_intr_disable()` (IRAM-safe), `loopTask` khôi phục `GPIO_INTR_ANYEDGE` trong ~20 µs, và đánh thức màn hình + rung click tức thì ngay **1 nấc xoay đầu tiên** hoặc nhấn `SW` (không mất nấc, không trượt nhầm trang, 0 wake giả trong 5 phút thử nghiệm thực tế).
* **Nhật ký ngủ nông & ngủ sâu (`BatteryLogger` + `DeepSleepManager` + TFT + Web):**
  * **Ngủ nông (`Screen-Off Sleep Log`):** Ghi riêng khoảng thời gian `BATTERY_MODE + SCREEN_OFF` sau khi ổn định **3 phút đầu** (`SLEEP_SETTLE_MS`), **đóng băng mốc cuối trước khi đánh thức màn hình/Wi-Fi/Web**, lưu 8 phiên gần nhất vào key NVS riêng `"sleep_v1"` (Thời gian ngủ, Pin `%`, Điện áp `V`, Sụt áp `mV/h`).
  * **Ngủ sâu (`Deep Sleep: Tắt → Dậy`):** `DeepSleepManager` lưu thêm `sleepPct`, `sleepMv`, `sleepEpoch` vào `RTC_NOINIT_ATTR` (`JOURNAL_VERSION = 2`) trước khi tắt sâu; khi nhấn `Enter` đánh thức lại, `BatteryLogger::recordDeepSleepWake()` tự ghi chênh lệch Pin `%`, Điện áp `V`, `deltaMv`, thời gian ngủ sâu và lý do tắt (`AUTO_IDLE` / `USER_MENU` / `LOW_BATTERY`) vào key NVS riêng `"deep_v1"` (8 lần gần nhất).
  * Mở rộng màn hình **`Hệ thống & Pin`** trên mạch thành **4 trang** (`1/4 Pin & Thời lượng` · `2/4 Ngủ nông` · `3/4 Ngủ sâu` · `4/4 CPU & Hệ thống`) và bổ sung bảng **`Lịch sử ngủ sâu (Deep Sleep: Tắt → Dậy)`** trên Web Dashboard (`GET /api/battery` → `deepLogs`).
  * **Kiểm chứng thực tế, Fix lỗi `Auto Deep Sleep` tự thức dậy & Bảo vệ pin yếu:**
    * Phát hiện & sửa triệt để lỗi `Auto Deep Sleep` tự wake ngay lập tức do FreeRTOS Tickless Idle kích hoạt lại `ESP_SLEEP_WAKEUP_TIMER` trong `delay(20)` khi `noLightSleepLock_` còn đang nhả: khóa ngay `power.setLightSleepAllowed(false)` + `input.disarmLightSleepWakeup()` đầu `executePowerOffDeepSleep()` và đưa `esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL)` + `esp_sleep_enable_ext1_wakeup_io()` xuống **sau** `Serial.flush(); delay(20);` ngay trước `esp_deep_sleep_start()`.
    * Mở rộng Auto Deep Sleep thêm mốc **`30 phút`** (`Tắt / 30 phút / 1 giờ / 2 giờ / 6 giờ`, key `"ads_min"` tự migrate từ `"ads_hr"`), bổ sung bảo vệ **`LOW_BATTERY`** (pin `≤ 5%` liên tục 3 phút trên pin tự vào Deep Sleep), và đã xác nhận nạp **OTA Wi-Fi (`POST /api/ota`) PASS** (`autoDeepSleepMinutes=60`, `lightSleep=True`, `ble=OK`).
  * **Tài nguyên hiện tại (`min_spiffs.csv`):** `ts_esp32s3_fw_v1_idf` Flash `88.2%` (`1,734 KB / 1,966 KB`), RAM `29.8%`; fallback `ts_esp32s3_fw_v1` biên dịch sạch (`Flash 87.3%`, `RAM 29.7%`).

### 6.18. Chế độ Phát Wi-Fi cấu hình (Setup AP) & Lưu nhiều mạng Wi-Fi (5 mạng NVS)
* **Màn hình riêng ngay ngoài `Menu nhanh → Phát Wi-Fi (AP)` ([UIManager.cpp](firmware_v1/src/ui/UIManager.cpp)):**
  * Nằm ngang hàng với `Kết nối Wi-Fi & BLE` để thao tác nhanh khi ra ngoài không có Wi-Fi quen; hiển thị đầy đủ tên sóng **`TS-ESP32-S3-Setup`** (mạng mở), địa chỉ Web **`http://192.168.4.1`**, bộ đếm ngược **5 phút**, số thiết bị đang kết nối (`WiFi.softAPgetStationNum()`) và nút Enter bật/tắt trực tiếp.
* **Cơ chế SoftAP ổn định & Quét mạng tức thì ([WiFiManager.cpp](firmware_v1/src/net/WiFiManager.cpp), [WebManager.cpp](firmware_v1/src/net/WebManager.cpp)):**
  * Khi bật AP: chủ động tắt `autoReconnect` và gọi `WiFi.disconnect(false, false)` (tạm ngắt router cũ mà **không** xóa NVS và **không** hủy `STA netif` gây crash mDNS/ArduinoOTA), **quét sẵn mạng 2.4GHz (`pre-scan`) trước khi mở SoftAP** trên kênh `6` (`WIFI_AP_STA`) để bấm **Quét mạng 2.4GHz** trên `http://192.168.4.1` trả kết quả ngay lập tức không bị rớt TCP.
  * Tự động mở Web Server khi ở chế độ AP (kể cả lúc đang chạy pin), chặn Wi-Fi Nap / Light Sleep / Auto Deep Sleep trong lúc phát AP, và tự tắt AP để nối sang Wi-Fi mới ngay sau khi bấm **Lưu & Kết nối** (hoặc tự tắt & nối lại Wi-Fi cũ sau 5 phút).
* **Lưu tối đa 5 mạng Wi-Fi trong NVS ([SettingsManager.cpp](firmware_v1/src/core/SettingsManager.cpp), [web_index.html](firmware_v1/src/net/web_index.html)):**
  * Lưu danh sách `5` cặp SSID/Password (`w_cnt`, `ws0..ws4`, `wp0..wp4` trong NVS, tự động giữ lại mạng hiện có). Khi nạp mạng mới không ghi đè mất mạng cũ.
  * Khi khởi động hoặc thức dậy từ Wi-Fi Nap, ưu tiên nối slot 1 trước (`12s` timeout); nếu không có sóng sẽ tự xoay vòng sang các mạng đã lưu còn lại rồi tự đẩy mạng nối thành công lên ưu tiên 1 (hết danh sách mới vào backoff tiết kiệm pin).
  * Web Dashboard (tab **Cài đặt**) hiển thị badge **`Chế độ AP`** khi đang phát AP và danh sách **Wi-Fi đã lưu (`X/5`)** (ẩn mật khẩu) kèm nút **Nối** nhanh và **Xóa** từng mạng.
  * **Tài nguyên hiện tại (`min_spiffs.csv`):** `ts_esp32s3_fw_v1_idf` Flash `88.8%` (`1,746 KB / 1,966 KB`), RAM `30.3%`; fallback `ts_esp32s3_fw_v1` biên dịch sạch (`Flash 87.9%`, `RAM 30.2%`).

### 6.19. Tích hợp Client Game Realchill — Trạm 09 (`GameApp`) & Gỡ `PetApp` khỏi `firmware_v1`
* **Gỡ `PetApp` khỏi `firmware_v1`:** Xóa `firmware_v1/src/pet/` và `CLIENT_PET` (giữ nguyên thư mục tham chiếu độc lập `firmware_pet/`), trả Carousel tầng ngoài về **5 trang** gọn nhẹ (**Đồng hồ** ↔ **Lịch** ↔ **Home Assistant** ↔ **Điều khiển nhạc** ↔ **Trạm 09**).
* **Kiến trúc Client Realchill (`GameModel.h`, `GameApp.h/.cpp`):**
  * **Task Core 0 HTTPS/TLS 1.3 (`game_task`):** Đồng bộ `GET /api/v1/esp/state` và đẩy hàng đợi qua `POST /api/v1/esp/sync` theo pattern `WiFiClientSecure` + ALPN `http/1.1` qua Cloudflare (`X-Device-Id: esp32-ts-s3`, `Bearer <token>` lưu NVS `"fw_v1_cfg"`).
  * **Honest Offline & Outbox (`LittleFS`):** Lưu snapshot cuối (`/rc_snap.bin`) và hàng đợi tối đa 6 lệnh (`/rc_obx.bin`) trên LittleFS (giải phóng vùng NVS 20KB). Khi mất Wi-Fi tuyệt đối **không giả lập đếm ngược** (hiển thị `MẤT SÓNG HH:MM`), tự đồng bộ lại hàng đợi (`REPLY_EVENT`, `USE_ITEM`, `EQUIP_GEAR`) khi có Wi-Fi và khóa lệnh `online_only`.
  * **Giao diện Sepia Parchment `240×135` & 11 Ảnh Minh Họa (`GameArt.h/.cpp`):** Đóng gói 11 ảnh từ `Realchill/web/public/art/` (Trạm 09, Chân dung Scavenger, Tín hiệu Radio & 8 khu vực `K01`–`K08`) về `58×58` 8-bit indexed với bảng màu chung 256 màu RGB565 pre-swapped (`37.5 KB` dữ liệu ảnh trong Flash). Chia 5 sub-view điều khiển bằng 1 Encoder (`HUD`, `BỘ ĐÀM`, `CHỈ THỊ`, `TRANG BỊ`, `NHẬT KÝ`) kèm rung Haptic theo `CONFIRM` / `ALERT` / `DANGER`.
* **Tài nguyên sau build `ts_esp32s3_fw_v1` (`min_spiffs.csv`):** RAM **`30.0%`** (`98,380 / 327,680` bytes), Flash **`88.4%`** (`1,737,568 / 1,966,080` bytes, còn trống `~228 KB`). Đã nạp lên `COM11` và kiểm chứng sync `HTTP 200` thành công với `https://t09.hongngochuyenhoc.com`.
