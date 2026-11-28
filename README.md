<p align="center">
  <img src="app/assets/logo.png" width="320" alt="iDeskRemote">
</p>

<p align="center">
  <strong>Xem và điều khiển iPhone trên Windows qua cáp USB.</strong><br>
  Độ trễ thấp · Map phím cho game · Ứng dụng C++ gọn nhẹ · Mã nguồn mở
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-GPL--3.0--only-3DA639.svg" alt="GPL-3.0-only"></a>
  <img src="https://img.shields.io/badge/platform-Windows%2010%20%2F%2011%20x64-0078D4.svg" alt="Windows 10 / 11 x64">
  <img src="https://img.shields.io/badge/iOS-17.4%20%E2%80%93%2026-000000.svg" alt="iOS 17.4 – 26">
  <img src="https://img.shields.io/badge/C%2B%2B-20-00599C.svg" alt="C++20">
</p>

<p align="center">
  <a href="#tính-năng">Tính năng</a> ·
  <a href="#bắt-đầu-nhanh">Bắt đầu nhanh</a> ·
  <a href="#map-phím-cho-game">Map phím</a> ·
  <a href="#build-từ-mã-nguồn">Build</a> ·
  <a href="#kiến-trúc">Kiến trúc</a> ·
  <a href="#giấy-phép-và-ghi-nhận">Giấy phép</a>
</p>

<p align="center"><strong>Tiếng Việt</strong> · <a href="README.en.md">English</a></p>

![Trình sửa map phím của iDeskRemote](docs/editor.png)
<p align="center"><sub>Trình sửa map phím: kéo nút từ bảng bên trái thả vào đúng vị trí trên màn hình game.</sub></p>

iDeskRemote là công cụ mã nguồn mở để đưa màn hình và âm thanh iPhone lên máy tính Windows qua
cáp USB, rồi điều khiển máy bằng chuột và bàn phím. Trọng tâm của dự án là **độ trễ thấp** và
**map phím cho game** (bắn súng, MOBA…), trong một ứng dụng nhỏ viết bằng C++ thuần Win32.

Phần thu hình và phần gửi điều khiển dựa trên dự án
[iPhoneMirror](https://github.com/RayrenSX/iPhoneMirror); iDeskRemote là một giao diện gọn hơn,
tập trung vào chơi game và phát trực tiếp.

## Tính năng

**Hình và tiếng**

- Màn hình iPhone qua USB, giải mã bằng GPU, 60 khung/giây; âm thanh của máy phát trên PC.
- Chế độ giảm trễ hình: hiện mỗi khung ngay khi giải mã xong.
- Cửa sổ xem rời không viền, góc vuông, tên cố định, để bắt hình sạch trong OBS.
- Toàn màn hình, chụp ảnh PNG, tự xoay theo hướng máy.

**Điều khiển**

- Chuột trái là ngón tay: bấm, giữ, kéo. Con lăn để cuộn.
- Bàn phím gõ thẳng vào iPhone như bàn phím ngoài.
- Nút Home, Đa nhiệm, Khoá, Âm lượng trên bảng điều khiển; kéo chuột lên từ đáy hình để về Home.

**Map phím cho game**

- Trình sửa trực quan: kéo thả nút lên màn hình, kéo để dời, cuộn chuột để đổi cỡ, nhấn phím để gán.
- Mười ba loại nút: chạm/giữ, bật/tắt, bắn liên tục, bấm nhanh, cần di chuyển (có chạy nhanh),
  ngắm bằng chuột, kỹ năng định hướng, huỷ chiêu, vuốt, đổi lớp phím, chuỗi chạm, chụm/xoè hai
  ngón, gõ chữ (chat).
- Tay cầm (Xbox và loại tương thích XInput): nút là phím, cần analog điều khiển cần ảo và góc nhìn.
- Hồ sơ tự khớp khi sang máy có tỉ lệ màn hình khác; nhập, xuất và thư viện hồ sơ theo thể loại.
- Chế độ thử: hiện ngay trên hình những điểm chạm mà app đang gửi.
- Tổ hợp phím (Ctrl+1), nhấn đúp, nhấn giữ và nhấn nhanh cho những hành động khác nhau.
- Lớp phím: một phím đổi cả bố cục (lái xe, mở balo…), tối đa bốn lớp.
- Đặt tên cho từng nút; hoàn tác / làm lại trong trình sửa (Ctrl+Z / Ctrl+Y).
- Hồ sơ mẫu cho game bắn súng và MOBA; nhiều hồ sơ, đổi nhanh trên bảng.
- Gán được phím bàn phím, mọi nút chuột và con lăn.

**Ứng dụng**

- Một file exe dưới 1 MB, giao diện tự vẽ, không cần .NET.
- Tiếng Việt và tiếng Anh, sáu chủ đề sáng/tối, sáu màu nhấn.
- Màn hình kiểm tra khi khởi động: tự phát hiện phần còn thiếu và có nút cài cho từng mục.

<p align="center">
  <img src="docs/ui.png" height="520" alt="Giao diện chính">
  &nbsp;&nbsp;
  <img src="docs/setting-ui.png" height="520" alt="Trang Cài đặt">
</p>
<p align="center"><sub>Cửa sổ chính và trang Cài đặt (chủ đề Kem ấm).</sub></p>

## Yêu cầu

| | |
|---|---|
| Máy tính | Windows 10 / 11 x64, đã cài **Apple Devices** hoặc **iTunes** |
| iPhone | iOS 17.4 đến iOS 26, cáp truyền dữ liệu. **iOS 27 chưa được hỗ trợ** |
| Để điều khiển | Bật **Chế độ nhà phát triển** trên iPhone (ứng dụng có hướng dẫn từng bước). Chỉ xem hình thì không cần |
| Phần mềm đi kèm | Python 3.11+ cho bộ điều khiển (ứng dụng tự tạo môi trường riêng) |

## Bắt đầu nhanh

Dự án chưa phát hành bản dựng sẵn. Hiện tại bạn cần [build từ mã nguồn](#build-từ-mã-nguồn),
sau đó chạy `dist\iDeskRemote.exe`.

### Lần chạy đầu

Mỗi lần mở, ứng dụng kiểm tra ba thành phần và đưa nút sửa cho mục nào còn thiếu:

| Mục | Nội dung | Cách sửa trong ứng dụng |
|---|---|---|
| Dịch vụ Apple | Apple Mobile Device Service đang chạy | Khởi động dịch vụ, hoặc cài Apple Devices từ Microsoft Store |
| Driver thu hình USB | Bộ lọc `libusb0` đã gắn cho iPhone đang cắm | **Cài driver** (cần quyền quản trị), sau đó rút và cắm lại cáp |
| Bộ điều khiển | Môi trường Python của bộ gửi chạm và phím | **Cài bộ điều khiển** (cần mạng) |

Với mỗi iPhone mới, ứng dụng dẫn qua ba bước, mỗi bước có hướng dẫn ngay bên dưới:

![Các bước thiết lập iPhone](docs/setup-steps.png)

1. **Kết nối iPhone** bằng cáp và mở khoá máy.
2. **Tin cậy máy tính này** trên iPhone.
3. **Bật Chế độ nhà phát triển.** Mục này mặc định bị ẩn; nút *Hiện công tắc* làm nó xuất hiện
   trong Cài đặt > Quyền riêng tư & Bảo mật. Bật lên, khởi động lại máy rồi bấm *Kiểm tra lại*.

Lần đầu bật điều khiển, bộ điều khiển tải Developer Disk Image phù hợp với iPhone; việc này cần
mạng và có thể mất vài phút.

### Dùng hằng ngày

- Cắm iPhone, mở khoá, mở ứng dụng: hình tự lên.
- Bấm chuột vào vùng xem để chạm; gõ phím để nhập chữ.
- `F1` bật/tắt map phím, `F2` mở trình sửa map.

## Map phím cho game

Nhấn `F2` (hoặc **Sửa map** trên bảng). Bảng bên trái đổi thành bảng nút:

1. **Thêm nút:** giữ chuột trên một loại nút rồi kéo thả vào vị trí của nó trên màn hình game.
2. **Gán phím:** bấm vào nút vừa đặt rồi nhấn phím (kể cả chuột phải, chuột giữa, nút cạnh).
   Giữ Ctrl, Shift hoặc Alt rồi nhấn phím để gán tổ hợp. Chuột trái và con lăn chọn trong mục
   *Gán chuột / con lăn*.
3. **Chỉnh:** kéo để dời, cuộn chuột để đổi cỡ, `Del` để xoá, `Ctrl+Z` để hoàn tác. Các thông số
   khác (kiểu nhấn, lớp, tên…) nằm trên bảng.
4. `F2` lần nữa để xong. Thay đổi được lưu tự động.

### Các loại nút

| Loại | Hoạt động | Dùng cho |
|---|---|---|
| Chạm / giữ | Giữ phím = giữ ngón tay tại đó. Bật *Kéo theo chuột khi giữ* thì khi đang ngắm, chuột kéo chính ngón đó | Nhảy, ngồi, nạp đạn, đánh thường; nút bắn có ghìm tâm |
| Bật / tắt | Nhấn một lần để đặt ngón, nhấn lần nữa để nhấc | Giữ ngắm, giữ chạy |
| Bắn liên tục | Tự chạm lặp lại khi giữ phím (2–20 lần/giây) | Súng bắn phát một |
| Bấm nhanh | Luôn là một cú chạm ngắn dù giữ phím bao lâu | Nâng kỹ năng, đổi súng bằng con lăn |
| Cần di chuyển | Bốn phím hướng điều khiển cần ảo; phím chạy nhanh kéo cần ra xa hơn; phím *đi theo chuột* cho cần chỉ về phía con trỏ | Di chuyển (WASD, hoặc giữ chuột phải như MOBA trên máy tính) |
| Ngắm bằng chuột | Chuột kéo một ngón tay trong vùng ngắm để xoay góc nhìn; một phím bật/tắt, một phím giữ để tạm lấy lại con trỏ. Độ nhạy dọc riêng, đảo trục dọc, và độ nhạy riêng khi giữ phím ngắm kỹ | Game bắn súng |
| Kỹ năng định hướng | Giữ phím rồi rê chuột để chọn hướng, nhả để tung chiêu; hoặc tung ngay khi nhấn | Kỹ năng trong MOBA |
| Huỷ chiêu | Kéo kỹ năng đang giữ vào vùng huỷ rồi nhả | MOBA |
| Vuốt | Một lần nhấn = một cú vuốt từ điểm đầu đến điểm cuối | Lướt, mở bảng |
| Đổi lớp | Không chạm vào màn hình: chuyển sang lớp phím khác khi giữ, hoặc bật/tắt mỗi lần nhấn | Lái xe, bơi, mở balo |
| Chuỗi chạm | Một lần nhấn chạm lần lượt nhiều điểm, cách nhau một nhịp; có thể lặp khi giữ | Mua đồ, combo nhiều nút |
| Chụm / xoè | Hai ngón xoè ra hoặc chụm lại quanh một điểm; mặc định gắn vào con lăn | Phóng to bản đồ, ống ngắm |
| Gõ chữ | Chạm vào ô chat rồi để bàn phím gõ vào iPhone; `Enter` gửi và quay lại map | Chat trong trận |
| Chữ thập | Thêm một lúc bốn nút chạm xếp hình chữ thập, gán sẵn bốn phím mũi tên | Game dùng bốn nút hướng rời |

Cần di chuyển còn có **Tăng dần** (cần đi từ từ ra hết tầm, cho game đua xe) và **Cần tay cầm**
(cần analog của tay cầm điều khiển theo lực đẩy). Nút tay cầm được gán như phím: chọn ô phím trong
trình sửa rồi bấm nút trên tay cầm.

Các nút chạm, kỹ năng, huỷ chiêu, vuốt và đổi lớp còn có **kiểu nhấn**: thường, nhấn đúp, nhấn giữ
(khoảng 0,3 giây) hoặc nhấn nhanh. Một phím có thể mang hai hành động, ví dụ nhấn nhanh `F` để nhặt
đồ và giữ `F` để mở cửa.

### Hồ sơ mẫu

Trong trình sửa, **Hồ sơ mẫu…** tạo sẵn bố cục cho hai thể loại:

- **Bắn súng** (PUBG Mobile, Free Fire…): WASD + Shift chạy nhanh, ngắm bằng chuột (phím `` ` ``
  bật/tắt, giữ `Alt` để lấy lại con trỏ), chuột trái bắn và ghìm tâm, chuột phải ngắm kỹ với độ
  nhạy thấp hơn, các phím hành động.
- **MOBA** (Liên Quân…): WASD hoặc giữ chuột phải để di chuyển, `Q` `E` `R` là kỹ năng định hướng
  theo con trỏ, `X` huỷ chiêu, `Space` đánh thường.

Vị trí nút trong hồ sơ mẫu chỉ là điểm khởi đầu. Mỗi game, mỗi máy và mỗi người chơi có bố cục
khác nhau, nên bạn cần kéo từng nút cho khớp với màn hình của mình.

Thư mục [`profiles/`](profiles/) chứa thêm hồ sơ theo thể loại (bắn súng, MOBA, đua xe); mục
**Hồ sơ > Nhập hồ sơ từ file…** mở thẳng thư mục đó, và **Xuất hồ sơ này…** lưu hồ sơ của bạn ra
file để chia sẻ. Hồ sơ ghi lại tỉ lệ màn hình nó được xếp cho; mở trên máy có tỉ lệ khác (iPhone
đời khác, iPad), app tự xếp lại để mỗi nút giữ nguyên khoảng cách tới mép màn hình.

### Thử hồ sơ không cần vào trận

Bật **Hiện điểm chạm (thử map)** ở nhóm Map phím: mỗi ngón tay app đang gửi hiện thành một chấm
ngay trên hình, nên có thể bấm phím và xem nó chạm vào đâu. Chạy được cả khi chưa kết nối iPhone
(`iDeskRemote.exe --demo --landscape`).

![Chế độ thử điểm chạm](docs/touch-test.png)
<p align="center"><sub>Giữ W, Space và Q với con trỏ ở phía trên bên phải nhân vật: ba chấm xanh là ba ngón tay đang được gửi.</sub></p>

Hồ sơ là file văn bản trong `dist\keymaps`, có thể sửa tay hoặc chia sẻ cho người khác. Định dạng
chi tiết: [docs/KEYMAP.md](docs/KEYMAP.md).

> **Lưu ý về điều khoản của game.** Một số game không cho phép chơi bằng chuột và bàn phím, hoặc
> xếp người chơi như vậy vào nhóm riêng. Bạn tự chịu trách nhiệm với tài khoản của mình khi dùng
> map phím trong game trực tuyến.

## Phím tắt

| Phím | Tác dụng |
|---|---|
| `F1` | Bật / tắt map phím |
| `F2` | Mở / đóng trình sửa map |
| `F3` | Nút Home |
| `F4` | Ẩn / hiện bảng điều khiển |
| `F5` | Nạp lại hồ sơ map; kết nối lại khi đang báo lỗi |
| `F11` | Toàn màn hình |
| Kéo chuột lên từ đáy hình | Thả: về Home. Giữ yên một chút: mở đa nhiệm |
| `Alt` + kéo / `Alt` + cuộn | Di chuyển / đổi cỡ cửa sổ xem rời |

## Phát trực tiếp với OBS

**Tách cửa sổ** chuyển vùng xem sang một cửa sổ riêng tên `iDeskRemote View`, không viền và góc
vuông. Trong OBS, thêm nguồn *Window Capture*, chọn `[iDeskRemote.exe]: iDeskRemote View` với
phương thức *Windows 10 (1903 and up)*. Chuột và phím vẫn điều khiển iPhone trong cửa sổ rời.

## Độ trễ

Thiết kế hướng tới việc không thêm độ trễ nào ở phía máy tính:

- Nhấn và nhả được gửi ngay; di chuyển được gộp lại nên không bao giờ dồn hàng đợi.
- Khi ngắm bằng chuột, hai ngón tay luân phiên nhau nên góc nhìn không bị khựng khi ngón chạm
  mép vùng ngắm.
- Luồng xử lý điều khiển và bộ điều khiển chạy với mức ưu tiên cao hơn bình thường.
- Hình được giải mã bằng GPU và hiển thị không xếp hàng.

Số đo tham khảo trên một máy thử (iPhone 14, iOS 26.2):

| Chặng | Kết quả |
|---|---|
| Chạm: từ lúc ứng dụng nhận đến lúc báo cáo được ghi vào đường truyền tới iPhone | trung vị khoảng 2 ms |
| Hình: từ lúc nhận qua USB đến lúc hiện lên màn hình (chế độ mặc định cũ, trễ một khung) | khoảng 18–21 ms |

Tuỳ chọn **Giảm trễ hình** (bật sẵn) bỏ một khung chờ ở bước đọc ảnh từ GPU, tức khoảng 17 ms ở
60 khung/giây. Nếu hình bị giật khi GPU đang bận (quay, phát trực tiếp), hãy tắt nó trong
Cài đặt > Hiệu năng. Thời gian iPhone xử lý chạm và mã hoá hình không đo được và không giảm
được từ phía máy tính.

## Build từ mã nguồn

Cần Visual Studio 2022 Build Tools (C++), CMake và Python 3.11+.

```powershell
git clone https://github.com/xdre4m524/iDeskRemote.git
cd iDeskRemote
.\scripts\build.ps1
```

Script build lõi video, ứng dụng, chạy bộ kiểm thử và tạo thư mục `dist\`. Sau đó:

```powershell
.\dist\iDeskRemote.exe
```

Các tham số hữu ích: `--demo` (xem giao diện, không kết nối thiết bị), `--demo --landscape`,
`--setup` (chạy lại các bước thiết lập iPhone).

## Kiến trúc

```
Bàn phím / chuột ──► iDeskRemote.exe ──► hàng đợi chạm ──► bộ điều khiển (Python) ──► iPhone
                          ▲                                   (CoreDevice, Universal HID)
iPhone ──USB──► iPhoneMirror.Core.dll (thu hình, giải mã, vẽ D3D11, âm thanh)
```

| Thư mục | Nội dung |
|---|---|
| `app/` | Ứng dụng: cửa sổ, bảng điều khiển, trình sửa map, engine map phím, hàng đợi chạm |
| `bridge/` | Lớp bọc quanh bộ điều khiển của upstream (tắt đọc clipboard, báo hướng máy, đo độ trễ) |
| `upstream/` | Bản sao iPhoneMirror: lõi video và bộ điều khiển HID. Các thay đổi: [docs/UPSTREAM_CHANGES.md](docs/UPSTREAM_CHANGES.md) |
| `profiles/` | Thư viện hồ sơ map phím theo thể loại |
| `scripts/` | Build, cài driver, tạo môi trường bộ điều khiển, tạo icon |
| `tests/` | Kiểm thử không cần thiết bị: engine map phím, hàng đợi chạm, H.264, giao thức bộ điều khiển |

## Khắc phục sự cố

| Hiện tượng | Cách xử lý |
|---|---|
| Có tiếng nhưng không có hình | iPhone đang khoá: mở khoá và giữ màn hình sáng |
| Báo "chưa hỗ trợ iOS 27" | Ứng dụng chưa thu được hình từ máy chạy iOS 27 nên không kết nối. Muốn tự thử, đặt `allow_unsupported_ios = 1` trong `dist\idesk.cfg` |
| Báo iPhone "không trả lời" khi kết nối | Khởi động lại iPhone, mở khoá rồi cắm lại; nếu vẫn vậy, đổi sang cáp Apple/MFi hoặc cổng USB khác |
| Điều khiển không khởi động | Bấm *Xem hướng dẫn thiết lập* ở nhóm Điều khiển; kiểm tra Tin cậy và Chế độ nhà phát triển |
| Điểm chạm lệch khi xoay ngang | Cài đặt > Cảm ứng > *Xoay chạm*: chọn tay 0°, 90°, 180° hoặc 270° |
| iPhone biến mất khỏi Windows sau khi đóng/mở liên tục | Rút và cắm lại cáp |

Nhật ký: `dist\idesk.log` (ứng dụng), `dist\bridge.log` (bộ điều khiển),
`%TEMP%\iPhoneMirror-capture.log` (lõi video). Khi báo lỗi, vui lòng xoá UDID và thông tin cá
nhân khỏi nhật ký trước khi đính kèm.

## Đóng góp

Báo lỗi và đề xuất tính năng qua [Issues](https://github.com/xdre4m524/iDeskRemote/issues);
pull request luôn được hoan nghênh. Hồ sơ map phím cho từng game cũng là một đóng góp hữu ích.
Trước khi gửi, hãy chạy `.\scripts\build.ps1` để chắc bộ kiểm thử vẫn qua.

## Giấy phép và ghi nhận

iDeskRemote được phát hành theo giấy phép [GPL-3.0-only](LICENSE): bạn được tự do dùng, nghiên
cứu, sửa đổi và phân phối lại, với điều kiện giữ nguyên giấy phép và công bố mã nguồn của bản
sửa đổi.

Dự án đứng trên vai của:

- [iPhoneMirror](https://github.com/RayrenSX/iPhoneMirror) của RayrenSX (GPL-3.0-only): lõi thu
  hình qua USB và bộ điều khiển HID.
- [pymobiledevice3](https://github.com/doronz88/pymobiledevice3): giao tiếp với thiết bị iOS.
- [libusb-win32](https://github.com/mcuee/libusb-win32): driver lọc USB.

Danh sách đầy đủ: [upstream/THIRD_PARTY_NOTICES.md](upstream/THIRD_PARTY_NOTICES.md).

iPhone, iOS và AirPlay là nhãn hiệu của Apple Inc. Dự án này không liên kết với Apple và không
được Apple bảo trợ.
