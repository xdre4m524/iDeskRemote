# Định dạng hồ sơ map phím / Key map profile format

Mỗi hồ sơ là một file văn bản trong `dist\keymaps\*.txt`. Trình sửa trong ứng dụng (`F2`) đọc và
ghi đúng định dạng này, nên bạn có thể sửa tay, sao chép hoặc chia sẻ file.

Each profile is a plain-text file in `dist\keymaps\*.txt`. The in-app editor (`F2`) reads and
writes this same format, so files can be edited by hand, copied and shared.

## Quy ước / Conventions

- Mỗi dòng một nút; `#` bắt đầu chú thích. / One control per line; `#` starts a comment.
- Toạ độ là tỉ lệ trên khung hình: `0 0` = góc trên trái, `1 1` = góc dưới phải, theo hướng màn
  hình đang chơi. / Coordinates are fractions of the picture: `0 0` top-left, `1 1` bottom-right,
  in the orientation the game is played in.
- Kích thước (bán kính, vùng) là tỉ lệ theo **chiều rộng** khung hình. / Sizes are fractions of
  the picture **width**.
- Tuỳ chọn `tên=giá_trị` đặt ở cuối dòng. / `name=value` options go at the end of the line.
- Tối đa năm ngón chạm cùng lúc (giới hạn của thiết bị). / At most five simultaneous contacts.

## Các dòng / Lines

```
tap    <key> <x> <y> [mode=hold|toggle|turbo|click] [rate=<per second>]
stick  <up> <left> <down> <right> <x> <y> <radius> [sprint=<key>] [boost=<factor>]
look   <toggle-key> <x> <y> <sensitivity> [range=<size>] [free=<key>]
aim    <key> <x> <y> <radius> [reach=<size>]
cancel <key> <x> <y>
swipe  <key> <x1> <y1> <x2> <y2> <milliseconds>
origin <x> <y>
```

| Dòng / Line | Ý nghĩa / Meaning |
|---|---|
| `tap` | `hold`: giữ phím = giữ ngón (mặc định). `toggle`: nhấn để đặt, nhấn lại để nhấc. `turbo`: chạm lặp lại `rate` lần/giây khi giữ. `click`: một cú chạm ngắn. / `hold` (default), `toggle`, `turbo` at `rate` taps per second, `click` one short tap. |
| `stick` | Cần ảo tại `x y`, bán kính `radius`. Giữ `sprint` thì cần được kéo xa gấp `boost` lần. / Virtual stick; holding `sprint` multiplies the throw by `boost`. |
| `look` | Ngắm bằng chuột: `toggle-key` bật/tắt, ngón tay di chuyển quanh `x y` trong vùng `range`. Giữ `free` để tạm lấy lại con trỏ. / Mouse look around `x y` within `range`; hold `free` to get the cursor back. |
| `aim` | Kỹ năng định hướng: giữ phím đặt ngón lên nút, ngón được kéo về phía con trỏ (tính từ `origin`), nhả phím để tung chiêu. `reach` là khoảng cách con trỏ ứng với tầm kéo tối đa. / Aimed skill: the finger is pulled towards the cursor as seen from `origin`; release casts. |
| `cancel` | Kéo các kỹ năng đang giữ vào `x y` rồi nhả. / Drags every held skill onto `x y` and lifts it. |
| `swipe` | Một lần nhấn vuốt từ điểm 1 tới điểm 2 trong số mili giây đã cho. / One press swipes from point 1 to point 2. |
| `origin` | Vị trí nhân vật trên màn hình (mặc định `0.5 0.5`). / Where the character stands. |

## Tên phím / Key names

Phím được gán theo vị trí vật lý (scan code), không đổi khi đổi layout bàn phím.
Keys are bound by physical position (scan code), independent of the keyboard layout.

- Chữ và số / letters and digits: `A`–`Z`, `0`–`9`
- `Space` `Enter` `Tab` `Esc` `Backspace` `CapsLock` `Backtick`
- `LShift` `RShift` `LCtrl` `RCtrl` `LAlt` `RAlt`
- `Up` `Down` `Left` `Right` `Home` `End` `PageUp` `PageDown` `Insert` `Delete`
- `F6`–`F10`, `F12` (`F1`–`F5`, `F11` dành cho ứng dụng / are reserved by the app)
- `Num0`–`Num9` `NumPlus` `NumMinus` `NumMul` `NumDiv` `NumDot` `NumEnter`
- `Minus` `Equals` `LBracket` `RBracket` `Semicolon` `Quote` `Backslash` `Comma` `Period` `Slash`
- Chuột / mouse: `MouseLeft` `MouseRight` `MouseMiddle` `MouseX1` `MouseX2` `WheelUp` `WheelDown`
- `SC<hex>`: scan code thô cho phím không có tên / raw scan code for unnamed keys
- `None`: chưa gán / not assigned

## Ví dụ / Example

```
# Bắn súng / shooter
stick W A S D 0.15 0.72 0.05 sprint=LShift boost=1.8
look  Backtick 0.62 0.45 1.00 range=0.22 free=LAlt
tap   MouseLeft 0.86 0.66
tap   MouseRight 0.93 0.49
tap   Space 0.94 0.70
tap   WheelUp 0.44 0.92 mode=click

# MOBA
origin 0.5 0.5
aim    Q 0.73 0.87 0.045 reach=0.25
cancel X 0.92 0.26
```
