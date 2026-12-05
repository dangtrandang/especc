# **Đặc tả FW ESP32-S3 – Phiên bản 1**

Phạm vi đã chốt

Chưa triển khai Game / Pet

## **1. Mục tiêu**

Xây dựng firmware cho thiết bị ESP32-S3 cầm tay, tập trung vào:

- Đồng hồ và lịch.
- Giao diện tùy chỉnh.
- Hiển thị thông tin cảm biến.
- Điều khiển và tương tác với Home Assistant.
- Kết nối BLE với điện thoại để truyền lệnh.

## **2. Phần cứng**

| Phần cứng      | Chức năng                             |
| -------------- | ------------------------------------- |
| ESP32-S3       | Bộ xử lý chính                        |
| ST7789 1.14"   | Màn hình 240 × 135                    |
| BMP280         | Nhiệt độ, áp suất                     |
| QMI8658C       | Cảm biến gia tốc, con quay hồi chuyển |
| HW-040 Encoder | Điều hướng, chọn, xác nhận            |
| Motor rung     | Phản hồi thao tác, thông báo          |
| LiPo 450mAh    | Nguồn pin                             |

### **Sơ đồ chân đã kiểm tra**

| GPIO | Chức năng     |
| ---- | ------------- |
| 15   | Motor rung IN |
| 16   | Encoder SW    |
| 17   | Encoder DT    |
| 18   | Encoder CLK   |
| 41   | I2C SCL       |
| 42   | I2C SDA       |

Các chân màn hình và cảm biến tích hợp đã được kiểm tra hoạt động trên board thực tế.

## **3. Chức năng firmware**

### **A. Màn hình chính**

- Hiển thị giờ, phút, ngày, thứ.
- Wallpaper.
- Hiển thị nhiệt độ và áp suất.
- Trạng thái Wi-Fi, BLE và pin.
- Giao diện gọn, ưu tiên thông tin dễ đọc.

### **B. Lịch**

- Lịch tháng.
- Xem ngày.
- Đánh dấu ngày hiện tại.
- Điều hướng bằng encoder.

### **C. Điều khiển giao diện**

Quy ước encoder:

| Thao tác       | Chức năng                   |
| -------------- | --------------------------- |
| Xoay trái/phải | Di chuyển, thay đổi giá trị |
| Nhấn           | Chọn, xác nhận              |
| Giữ            | Quay lại hoặc mở menu nhanh |

### **D. Home Assistant**

Chia thành hai phương thức kết nối:

**Ở nhà**

**ESP32-S3** -> **Wi-Fi** -> **Home Assistant**

- Kết nối Wi-Fi.
- Gửi lệnh tới HA.
- Nhận trạng thái thiết bị.

**Ở ngoài**

**ESP32-S3** -> **BLE** -> **Điện thoại**

- ESP32 kết nối điện thoại qua BLE.
- Gửi dữ liệu và lệnh sang điện thoại.
- Nhận ACK xác nhận điện thoại đã nhận dữ liệu.
- Chưa triển khai Android Gateway để chuyển tiếp lệnh tới HA.

**Lưu ý:** BLE giai đoạn này chỉ cần kết nối, truyền nhận dữ liệu và xác nhận ACK. Chưa cần MQTT, REST API hay xử lý lệnh HA qua Android.

### **E. Cảm biến và phản hồi**

- BMP280: đọc nhiệt độ, áp suất định kỳ.
- QMI8658C: khởi tạo và kiểm tra cảm biến, chưa triển khai game.
- Motor rung: tạo xung rung theo sự kiện.
- Có thể cấu hình thời gian và cường độ rung nếu module hỗ trợ điều khiển phù hợp.

### **F. Cài đặt**

- Cấu hình Wi-Fi.
- Bật/tắt BLE.
- Độ sáng màn hình.
- Cấu hình đồng hồ.
- Cấu hình phản hồi rung.
- Lưu thiết lập vào NVS.

## **4. Kiến trúc phần mềm**

| Module           | Trách nhiệm                   |
| ---------------- | ----------------------------- |
| Display Driver   | Điều khiển ST7789             |
| Input Manager    | Encoder                       |
| Sensor Manager   | BMP280, QMI8658C              |
| Haptic Manager   | Motor rung                    |
| Clock Manager    | Đồng hồ                       |
| Calendar Manager | Lịch                          |
| UI Manager       | Màn hình, menu                |
| WiFi Manager     | Kết nối Wi-Fi                 |
| BLE Manager      | Kết nối và truyền dữ liệu BLE |
| HA Manager       | Giao tiếp HA qua Wi-Fi        |
| Settings Manager | Lưu cấu hình                  |
| Power Manager    | Quản lý pin, tiết kiệm điện   |

Các module cần tách biệt, tránh viết toàn bộ chức năng vào một file `main.cpp`.

## **5. Thứ tự triển khai**

1. **Giai đoạn 1 – Nền tảng**

   Khởi tạo phần cứng, màn hình, encoder, cảm biến, motor rung.
2. **Giai đoạn 2 – Giao diện**

   Đồng hồ, wallpaper, lịch, menu, cài đặt.
3. **Giai đoạn 3 – Kết nối**

   Wi-Fi, BLE, trạng thái kết nối, truyền dữ liệu, ACK.
4. **Giai đoạn 4 – Home Assistant**

   Điều khiển HA trực tiếp qua Wi-Fi, hiển thị trạng thái thiết bị.
5. **Giai đoạn 5 – Hoàn thiện**

   Tối ưu pin, xử lý mất kết nối, khôi phục kết nối, kiểm tra hoạt động dài hạn.

## **6. Những thứ chưa triển khai**

| Chức năng                          | Trạng thái      |
| ---------------------------------- | --------------- |
| Game câu cá                        | Tạm hoãn        |
| Virtual Pet                        | Tạm hoãn        |
| Android BLE Gateway                | Tạm hoãn        |
| Điều khiển HA từ xa qua điện thoại | Tạm hoãn        |
| Đồng bộ dữ liệu VPS                | Chưa triển khai |

## **7. Tiêu chí hoàn thành FW phiên bản 1**

- Khởi động ổn định.
- Màn hình hiển thị đầy đủ.
- Encoder điều khiển chính xác.
- Đồng hồ và lịch hoạt động.
- Cảm biến đọc dữ liệu ổn định.
- Motor rung hoạt động.
- Wi-Fi kết nối HA và điều khiển được thiết bị.
- BLE ghép nối, truyền nhận dữ liệu và ACK với điện thoại.
- Lưu được cấu hình sau khi khởi động lại.
- Không treo hoặc mất kết nối khi hoạt động lâu.

**Kết luận:** Đây là phạm vi FW hiện tại. Nên lấy tài liệu này làm đặc tả gốc để triển khai code, tránh để Anti tự ý mở rộng sang game, pet hoặc Android Gateway khi chưa được yêu cầu.
