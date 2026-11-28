# iDeskRemote

Xem màn hình iPhone trên Windows qua cáp USB và điều khiển bằng phím/chuột, có map phím
sang cảm ứng. Một file exe C++ (~500 KB) với giao diện tự vẽ, không cần .NET.

Đây là lớp vỏ mỏng quanh hai lõi lấy từ [iPhoneMirror](https://github.com/RayrenSX/iPhoneMirror)
(mã nguồn nằm trong `upstream/`):

| Phần | Nguồn | Vai trò |
|---|---|---|
| `dist/iDeskRemote.exe` | `app/` (viết mới) | Cửa sổ, bắt phím/chuột, map phím, hàng đợi cảm ứng |
| `dist/iPhoneMirror.Core.dll` | `upstream/src/Core` | Thu video qua USB (giao thức QuickTime), giải mã, vẽ D3D11, âm thanh |
| Bridge HID (Python) | `upstream/tools/usb_touch_bridge.py`, chạy qua `bridge/idesk_bridge.py` | Tunnel CoreDevice, gửi báo cáo cảm ứng/bàn phím tới iPhone. Lớp bọc tắt việc đọc clipboard của bridge gốc và ghi số đo độ trễ |

## Yêu cầu

- Windows 10/11 x64, đã cài Apple Devices hoặc iTunes (dịch vụ Apple Mobile Device đang chạy).
- iPhone iOS 17.4 trở lên, đã **Tin cậy máy tính này** và bật **Developer Mode**
  (Cài đặt > Quyền riêng tư & Bảo mật > Chế độ nhà phát triển).
- Để build: Visual Studio Build Tools 2022 (C++), CMake, Python 3.11+.

## Cài đặt lần đầu

1. Build: `.\scripts\build.ps1` (build lõi video, app, chạy test, tạo thư mục `dist\`).
2. Chạy `dist\iDeskRemote.exe`. Màn hình mở đầu kiểm tra những thứ còn thiếu và có nút cài cho
   từng mục (xem dưới).

Lần đầu bật điều khiển, bridge sẽ tải Developer Disk Image phù hợp (từ GitHub), xin Apple ký
cho thiết bị và mount lên iPhone; việc này có thể mất vài phút và cần mạng.

### Màn hình mở đầu

![Màn hình mở đầu](docs/setup.png)

**Mỗi lần mở app** đều kiểm tra ba mục; nếu cả ba đạt thì sau khoảng một giây app tự vào màn
hình chính, nếu không thì dừng lại và đưa nút sửa:

| Mục | Kiểm tra gì | Nút sửa |
|---|---|---|
| Dịch vụ Apple | Apple Mobile Device Service đã cài và đang chạy | Khởi động dịch vụ (cần quyền admin), hoặc mở Microsoft Store để cài Apple Devices |
| Driver thu hình USB | `libusb0` có trong Windows, và đã gắn cho iPhone đang cắm | **Cài driver**: chạy `setup\install-driver.ps1` với quyền admin; sau đó rút và cắm lại cáp |
| Bộ điều khiển | File bridge và môi trường Python của nó | **Cài bộ điều khiển**: chạy `setup\setup-bridge.ps1` (cần Python 3.11+ và mạng) |

Driver được gắn riêng cho từng iPhone (bộ lọc `libusb0` của libusb-win32 1.2.6.0; driver của
Apple được giữ nguyên), nên phải cắm iPhone trước khi bấm Cài driver. Gỡ bằng
`setup\install-driver.ps1 -Uninstall`.

**Với mỗi iPhone mới** (một lần cho mỗi máy) có thêm ba bước thiết lập, mỗi bước chưa xong
đều kèm khung hướng dẫn đánh số ngay bên dưới:

![Các bước thiết lập iPhone](docs/setup-steps.png)

1. **Kết nối iPhone**: cáp truyền dữ liệu, cắm vào máy tính, mở khoá.
2. **Tin cậy máy tính này**: chọn Tin cậy trong hộp thoại trên iPhone và nhập mật mã.
3. **Bật Chế độ nhà phát triển**: mục này mặc định bị ẩn trên iPhone, nên có nút **Hiện công
   tắc** để làm nó xuất hiện trong Cài đặt > Quyền riêng tư & Bảo mật; sau đó bật lên, khởi
   động lại máy, xác nhận, rồi bấm **Kiểm tra lại**. Chỉ cần cho việc điều khiển; xem hình thì
   không cần.

Xong thì bấm **Bắt đầu**: iPhone đó được ghi vào `known_devices` trong `idesk.cfg` và không bị
hỏi lại. **Bỏ qua** vào app ngay; lần mở sau sẽ hỏi lại. Các bước này tự hiện khi:

- mở app lần đầu, hoặc mở app khi đang cắm một iPhone chưa từng thiết lập;
- cắm một iPhone lạ trong lúc app đang mở;
- bấm **Xem hướng dẫn thiết lập** ở nhóm Điều khiển (hiện khi điều khiển không khởi động được
  vì iPhone chưa tin cậy hoặc chưa bật Chế độ nhà phát triển);
- Cài đặt > Cửa sổ > *Chạy lại thiết lập iPhone*, hoặc mở app với tham số `--setup`.

## Sử dụng

![Giao diện iDeskRemote](docs/ui.png)

Cửa sổ gồm bảng điều khiển bên trái và vùng xem bên phải. Bảng được vẽ riêng và không bao giờ
nhận tiêu điểm bàn phím, nên bấm nút xong phím vẫn tới iPhone ngay.

| Nhóm | Chức năng |
|---|---|
| Thiết bị | Tên máy, phiên bản iOS, trạng thái; **Kết nối / Ngắt kết nối** |
| Màn hình | **Tách cửa sổ**, toàn màn hình, chụp ảnh (PNG vào `Pictures\iDeskRemote`), kích thước cửa sổ (vừa màn hình / 50 / 75 / 100%), âm thanh trên PC và âm lượng |
| Điều khiển | Bật/tắt gửi chạm và phím; nút Home, Đa nhiệm, Khoá, Âm −, Âm +, Tắt tiếng (giữ nút trên bảng = giữ nút trên máy) |
| Map phím | Bật/tắt map, chọn/tạo hồ sơ, sửa map ngay trên vùng xem, nạp lại |

Hai nút tròn ở đầu bảng: bánh răng mở trang **Cài đặt**, mũi tên ẩn bảng (hoặc `F4`). Khi bảng
đang ẩn, một tab nhỏ có mũi tên nằm ở mép trái vùng xem; bấm vào đó để hiện lại bảng.

### Trang Cài đặt

![Theme sáng](docs/setting-ui.png)

| Nhóm | Thiết lập |
|---|---|
| Giao diện | Ngôn ngữ (Tiếng Việt / English); chủ đề (Tối, Sáng, Xanh đêm, Tím hoàng hôn, Rừng xanh, Kem ấm); màu nhấn (6 màu); bo góc hình như màn hình máy |
| Cửa sổ | Luôn trên cùng; tự kết nối khi mở app |
| Hiệu năng | Tần số báo cáo di chuyển; bộ giải mã |
| Cảm ứng | Xoay toạ độ chạm cho hình dọc / hình ngang |
| Tệp | Mở nhật ký, file cấu hình, thư mục app |

Logo ở đầu bảng được vẽ trực tiếp lên nền, không có khung. Ở chủ đề tối, phần chữ xanh đậm của
logo được vẽ bằng màu chữ sáng của chủ đề cho dễ đọc; chữ "i" xanh nhạt và các chủ đề sáng giữ
nguyên màu gốc.

Mọi lựa chọn được lưu vào `dist\idesk.cfg`.

### Tách cửa sổ xem để livestream

Nút **Tách cửa sổ xem** chuyển vùng xem sang một cửa sổ riêng tên `iDeskRemote View`; cửa sổ
chính thu lại thành bảng điều khiển. Trong OBS, thêm nguồn *Window Capture*, chọn cửa sổ
`[iDeskRemote.exe]: iDeskRemote View`, phương thức bắt *Windows 10 (1903 and up)*. Tên cửa sổ
cố định nên OBS tìm lại được ở những lần sau. Chuột và phím vẫn điều khiển iPhone trong cửa sổ
rời.

Cửa sổ rời không có viền, thanh tiêu đề hay nút nào, và hình được vẽ góc vuông (khi gắn trong
app, hình bo góc theo dáng màn hình iPhone), nên ảnh bắt được chỉ gồm màn hình máy. Vì không
có khung:

| Thao tác | Tác dụng |
|---|---|
| Giữ `Alt` + kéo chuột trái | Di chuyển cửa sổ rời (vị trí được nhớ cho lần sau) |
| Giữ `Alt` + cuộn chuột | Đổi kích thước; mục **Kích thước** trên bảng đặt lại về cỡ chuẩn |
| `Alt+F4` hoặc nút **Gắn lại vào app** | Đưa vùng xem về cửa sổ chính |

### Toạ độ chạm khi xoay máy

Tấm cảm ứng của iPhone luôn tính toạ độ theo chiều dọc của máy, dù hình đang hiển thị ngang.
Bridge báo hướng giao diện hiện tại của máy và app tự xoay toạ độ chạm cho khớp (mục **Xoay
chạm** ở nhóm Nâng cao để *Tự động*). Nếu ở một hướng nào đó điểm chạm vẫn lệch, chọn tay 0°,
90°, 180° hoặc 270° cho hướng đó; lựa chọn được nhớ riêng cho hình dọc và hình ngang.

### Chuột và phím tắt

| Thao tác | Tác dụng |
|---|---|
| Chuột trái trên vùng xem | Ngón tay: bấm, giữ, kéo |
| Bấm ở dải sát đáy hình rồi kéo lên | Kéo lên rồi thả: về Home; kéo lên rồi giữ yên khoảng 0,3 giây: mở đa nhiệm. iOS không nhận điểm chạm gửi từ máy tính làm cử chỉ vuốt mép dưới, nên app tự nhận ra cử chỉ và gửi lệnh nút Home thay cho điểm chạm (màn hình không trượt theo chuột; tắt được ở Cài đặt > Cảm ứng). Bấm tại chỗ hoặc kéo ngang ở dải đó vẫn là chạm bình thường |
| Cuộn chuột trên vùng xem | Vuốt: kéo một ngón từ vị trí con trỏ (cuộn ngang nếu chuột có) |
| `F1` | Bật/tắt map phím. Khi tắt (hoặc phím chưa gán), phím được gõ vào iPhone như bàn phím ngoài |
| `F2` | Chế độ sửa map: bấm vào một điểm trên vùng xem rồi nhấn phím muốn gán. Tại điểm vừa bấm: `F6` đặt cần WASD, `F7` đặt điểm neo ngắm chuột (bật/tắt bằng phím `` ` ``), `Del` xoá mục gần nhất |
| `F3` | Nút Home |
| `F4` | Ẩn/hiện bảng điều khiển |
| `F5` | Nạp lại hồ sơ map; kết nối lại khi đang báo lỗi |
| `F11` | Toàn màn hình |

Chạy `iDeskRemote.exe --demo` để xem giao diện mà không kết nối tới thiết bị nào.

### Logo và icon

Logo lấy từ `iDeskRemotelogo.png` ở thư mục gốc. `scripts\make-icon.ps1` tạo ra hai file trong
`app\assets`: `logo.png` (chữ logo đã cắt sát, hiện ở đầu bảng điều khiển) và `app.ico` (icon
vuông của exe và cửa sổ: phần "iD" của chính logo trên nền trắng bo góc, vì cả dòng chữ thu nhỏ
về cỡ icon sẽ không đọc được). Đổi logo thì chạy lại script rồi build lại.

### Map phím (`dist\keymaps\*.txt`)

Mỗi file trong `dist\keymaps` là một hồ sơ; chọn hồ sơ ở mục **Hồ sơ** trên bảng (trong đó có
cả "Hồ sơ mới" và "Mở file bằng Notepad").

Toạ độ là tỉ lệ trên khung hình (0 0 = góc trên trái, 1 1 = góc dưới phải), theo hướng màn hình
đang chơi.

```
tap   Space 0.93 0.82                    # giữ phím = giữ ngón tay tại đó
stick W A S D 0.15 0.72 0.06             # cần điều khiển ảo (bán kính theo chiều rộng)
look  Backtick 0.65 0.45 1.0             # ngắm bằng chuột: phím bật/tắt, điểm neo, độ nhạy
tap   MouseLeft 0.85 0.68                # chỉ có tác dụng khi đang ở chế độ ngắm
```

Phím gán theo vị trí vật lý (scan code) nên không đổi khi đổi layout bàn phím. Tối đa 5 điểm
chạm cùng lúc (giới hạn của thiết bị).

### Cấu hình (`dist\idesk.cfg`)

App tự ghi lại file này khi bạn đổi lựa chọn trên bảng. Hai mục chỉ sửa được bằng tay:
`bridge_python` / `bridge_script` (đường dẫn bridge) và `udid` (chỉ dùng một iPhone nhất định).

## Độ trễ

- **Input**: sự kiện nhấn/nhả được gửi ngay, không bị giới hạn tốc độ. Di chuyển được gộp lại
  (chỉ giữ vị trí mới nhất) nên không bao giờ dồn hàng đợi.
- **Video**: luồng H.264 thường của QuickTime, giải mã bằng GPU, trình diễn kiểu flip không xếp
  hàng. Phần trễ mã hoá trên iPhone không giảm được từ phía PC.
- Lớp phủ chế độ sửa chỉ hiện khi nhấn `F2`, để lúc chơi cửa sổ video không bị trình tổng hợp
  màn hình chen vào.

Số đo trên iPhone 14 (iOS 26.2), 2026-11-28, đọc từ log:

| Chặng | Kết quả | Nguồn |
|---|---|---|
| Chạm: app xếp hàng → báo cáo HID ghi vào tunnel thiết bị | trung vị ~2,0 ms, p95 ~2,7 ms, tối đa ~3,8 ms (480 khung) | `touch_latency_ms` trong `dist\bridge.log` |
| Video: nhận từ USB → hiện lên màn hình | ~21 ms, 53–57 khung/giây | `d3d_preview timing` trong log lõi video |

Hai chặng nằm trong iPhone (xử lý chạm rồi vẽ khung mới, mã hoá khung) không đo được từ PC.

### Một khung trễ trong bộ giải mã (đã sửa, chưa đo lại)

Trong số ~21 ms ở trên, khoảng 16,7 ms là do bộ giải mã H.264 của Windows giữ lại mỗi khung
cho tới khi khung kế tiếp tới (log: `video_output` luôn mang mốc thời gian của khung trước;
khi màn hình gần như đứng yên, độ trễ này bằng cả khoảng cách giữa hai khung, có lúc 50 ms).
Nguyên nhân: SPS của iPhone không khai báo `bitstream_restriction`, nên bộ giải mã phải giả
định khung có thể bị sắp xếp lại. Lõi video giờ ghi thêm khai báo `max_num_reorder_frames = 0`
vào SPS trước khi đưa cho bộ giải mã (`h264::sps_without_reordering`, có test trong
`tests/h264_tests.cpp`).

Bản sửa này đã build và qua test, nhưng **chưa được đo trên thiết bị**. Cách kiểm chứng: chạy
app, rồi trong `%TEMP%\iPhoneMirror-capture.log` so `timestamp` của hai dòng `video_decode` và
`video_output` cùng số `n`. Bằng nhau là đã hết trễ một khung; lệch 166666 là chưa. Đặt biến
môi trường `IDESK_H264_KEEP_SPS=1` trước khi chạy để quay về SPS gốc và so sánh.

## Thay đổi so với mã upstream

`upstream/` là bản sao iPhoneMirror tại commit `6ad13174` với hai chỗ sửa, đều có ghi chú
"iDeskRemote" trong mã:

- `src/Core/src/Media/H264.h`, `H264.cpp`: thêm `sps_without_reordering`.
- `src/Core/src/Media/MediaFoundationDecoder.cpp`: dùng SPS đã chỉnh cho luồng H.264.

Bridge Python không bị sửa; mọi điều chỉnh nằm trong `bridge/idesk_bridge.py`.

Đóng cửa sổ: app trả lại cấu hình USB cho iPhone, mất khoảng 15 giây chạy ngầm. Mở lại app
trong lúc đó thì cửa sổ mới sẽ chờ phiên cũ xong.

## Lưu ý khi dùng

- iPhone phải mở khoá và sáng màn hình: máy đang khoá vẫn kết nối và phát tiếng nhưng không
  gửi hình, app sẽ báo "sent no picture".
- Chỉ một cửa sổ chạy tại một thời điểm; mở lần hai sẽ đưa cửa sổ đang chạy lên trước.
- Nếu iPhone biến mất khỏi Windows sau khi đóng/mở app liên tục, rút và cắm lại cáp.

## Nhật ký khi có sự cố

- `dist\idesk.log`: trạng thái app và mọi sự kiện bridge trả về.
- `dist\bridge.log`: chẩn đoán của bridge (stderr).
- `%TEMP%\iPhoneMirror-capture.log`: lõi video.

## Kiểm thử

`scripts\build.ps1` chạy ba bài không cần thiết bị: `idesk_input_tests` (tên phím, đọc/ghi
map, engine map phím, hàng đợi cảm ứng), `h264_tests` (chỉnh SPS) và `bridge_smoke` (giao thức
đường ống với bridge giả, mỗi khung được kiểm bằng chính bộ giải mã của bridge thật).

## Giấy phép

iPhoneMirror là GPL-3.0-only; iDeskRemote liên kết và dùng mã đó nên cũng theo GPL-3.0-only.
Dùng cá nhân không ràng buộc gì thêm; nếu phát hành thì phải kèm mã nguồn theo GPL-3.0.
Xem `LICENSE` (toàn văn GPL-3.0) và `upstream/THIRD_PARTY_NOTICES.md`.
