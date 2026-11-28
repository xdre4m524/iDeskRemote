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
tap    <key> <x> <y> [mode=hold|toggle|turbo|click] [rate=<per second>] [drag=1]
stick  <up> <left> <down> <right> <x> <y> <radius> [sprint=<key>] [boost=<factor>] [mouse=<key>]
look   <toggle-key> <x> <y> <sensitivity> [range=<size>] [free=<key>]
       [sens_y=<ratio>] [invert=1] [ads=<key>] [ads_sens=<factor>]
aim    <key> <x> <y> <radius> [reach=<size>] [cast=release|press]
cancel <key> <x> <y>
swipe  <key> <x1> <y1> <x2> <y2> <milliseconds>
scene  <key> <x> <y> <layer> [mode=hold|toggle]
macro  <key> <milliseconds> <x1> <y1> [<x2> <y2> ...] [loop=1]
pinch  <in-key> <out-key> <x> <y> <radius>
chat   <key> <x> <y>
origin <x> <y>
aspect <width/height>
```

`stick` còn nhận / also takes `[ramp=<ms>] [pad=left|right]`; `look` nhận / takes `[pad=left|right]`.

Tuỳ chọn chung / Options for every line: `layer=<1-4>`, `name=<text_with_underscores>`.
Trừ `stick` và `look` / except `stick` and `look`: `press=double|long|short`, và phím có thể là tổ
hợp / and the key may be a combination: `LCtrl+1`.

| Dòng / Line | Ý nghĩa / Meaning |
|---|---|
| `tap` | `hold`: giữ phím = giữ ngón (mặc định). `toggle`: nhấn để đặt, nhấn lại để nhấc. `turbo`: chạm lặp lại `rate` lần/giây khi giữ. `click`: một cú chạm ngắn. `drag=1`: khi đang ngắm bằng chuột, chuột kéo chính ngón này (nút bắn). / `hold` (default), `toggle`, `turbo` at `rate` taps per second, `click` one short tap. `drag=1`: in mouse look the mouse drags this finger (a fire button). |
| `stick` | Cần ảo tại `x y`, bán kính `radius`. Giữ `sprint` thì cần được kéo xa gấp `boost` lần. Giữ `mouse` thì cần chỉ từ `origin` về phía con trỏ. / Virtual stick; holding `sprint` multiplies the throw by `boost`; holding `mouse` points it from `origin` to the cursor. |
| `look` | Ngắm bằng chuột: `toggle-key` bật/tắt, ngón tay di chuyển quanh `x y` trong vùng `range`. Giữ `free` để tạm lấy lại con trỏ. `sens_y`: tỉ lệ độ nhạy dọc; `invert=1`: đảo trục dọc; giữ `ads` thì độ nhạy nhân với `ads_sens`. / Mouse look around `x y` within `range`; hold `free` to get the cursor back. `sens_y` scales vertical motion, `invert=1` reverses it, and holding `ads` multiplies sensitivity by `ads_sens`. |
| `aim` | Kỹ năng định hướng: giữ phím đặt ngón lên nút, ngón được kéo về phía con trỏ (tính từ `origin`), nhả phím để tung chiêu. `reach` là khoảng cách con trỏ ứng với tầm kéo tối đa. `cast=press`: tung ngay khi nhấn. / Aimed skill: the finger is pulled towards the cursor as seen from `origin`; release casts, or `cast=press` casts at once. |
| `scene` | Đổi lớp phím đang dùng sang `layer` (2–4): khi giữ (`hold`, mặc định) hoặc bật/tắt mỗi lần nhấn (`toggle`). Không chạm vào màn hình; `x y` chỉ là chỗ hiện dấu trong trình sửa. / Switches the active key layer to `layer` (2–4) while held, or on/off per press. Touches nothing; `x y` only places its marker in the editor. |
| `cancel` | Kéo các kỹ năng đang giữ vào `x y` rồi nhả. / Drags every held skill onto `x y` and lifts it. |
| `swipe` | Một lần nhấn vuốt từ điểm 1 tới điểm 2 trong số mili giây đã cho. / One press swipes from point 1 to point 2. |
| `macro` | Chạm lần lượt các điểm, mỗi điểm cách nhau số mili giây đã cho (tối đa 12 điểm). `loop=1`: lặp lại khi còn giữ phím. / Taps the points in turn, one every given number of milliseconds (up to 12). `loop=1` repeats while the key is held. |
| `pinch` | Cử chỉ hai ngón quanh `x y`: phím thứ nhất xoè ra (phóng to), phím thứ hai chụm lại (thu nhỏ). / A two-finger gesture around `x y`: the first key spreads (zoom in), the second pinches (zoom out). |
| `chat` | Chạm vào `x y` (ô chat) rồi để bàn phím gõ vào iPhone cho tới khi nhả `Enter` hoặc `Esc`. / Taps `x y` (the chat box) and lets the keyboard type into the iPhone until `Enter` or `Esc` is released. |
| `aspect` | Tỉ lệ rộng/cao của hình mà hồ sơ được xếp cho. Trên hình có tỉ lệ khác (cùng hướng), app xếp lại: nút ở một phần ba bên trái bám mép trái, bên phải bám mép phải, ở giữa bám tâm; kích thước giữ nguyên trên màn hình. / The picture shape the profile was arranged for. On another shape (same orientation) it is refitted: controls in the left third follow the left edge, in the right third the right edge, the rest the centre; sizes stay the same on screen. |
| `stick … ramp=` | Số mili giây để cần đi từ giữa ra hết tầm (0 = tới ngay). / Milliseconds for the stick to reach its full throw (0 = at once). |
| `… pad=left\|right` | Cần analog của tay cầm điều khiển cần ảo (`stick`) hoặc xoay góc nhìn (`look`). / A gamepad's analog stick drives the virtual stick, or turns the camera. |
| `origin` | Vị trí nhân vật trên màn hình (mặc định `0.5 0.5`). / Where the character stands. |

## Lớp phím và kiểu nhấn / Layers and press styles

- Lớp 1 là bố cục bình thường. Dòng không có `layer=` có tác dụng ở mọi lớp; có `layer=N` thì chỉ ở
  lớp đó. Mỗi lớp có thể có cần và vùng ngắm riêng. / Layer 1 is the normal layout. A line without
  `layer=` works in every layer; with `layer=N` only there. Each layer may have its own stick and look.
- `press=double`: nhấn hai lần trong 0,3 giây. `press=long`: giữ 0,3 giây mới có tác dụng.
  `press=short`: chỉ khi nhả ra trước 0,3 giây. / `double`: two presses within 0.3 s. `long`: acts
  once held for 0.3 s. `short`: only when released sooner than that.
- Tổ hợp `A+B`: phím `A` phải đang được giữ khi nhấn `B`; khi đó nút chỉ gán `B` không kích hoạt. /
  A combination `A+B` needs `A` held when `B` is pressed, and then the plain `B` binding stays quiet.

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
- Tay cầm / gamepad: `PadA` `PadB` `PadX` `PadY` `PadLB` `PadRB` `PadLT` `PadRT` `PadBack` `PadStart`
  `PadLS` `PadRS` `PadUp` `PadDown` `PadLeft` `PadRight`
- `SC<hex>`: scan code thô cho phím không có tên / raw scan code for unnamed keys
- `None`: chưa gán / not assigned

## Ví dụ / Example

```
# Bắn súng / shooter
stick W A S D 0.15 0.72 0.05 sprint=LShift boost=1.8
look  Backtick 0.62 0.45 1.00 range=0.22 free=LAlt ads=MouseRight ads_sens=0.60
tap   MouseLeft 0.86 0.66 drag=1 name=Fire
tap   MouseRight 0.93 0.49
tap   Space 0.94 0.70
tap   WheelUp 0.44 0.92 mode=click

# MOBA
origin 0.5 0.5
stick  W A S D 0.16 0.74 0.055 mouse=MouseRight
aim    Q 0.73 0.87 0.045 reach=0.25
aim    LShift+Q 0.73 0.87 0.045 cast=press name=Quick_cast
cancel X 0.92 0.26

# Lớp 2: lái xe / layer 2: driving
scene  V 0.05 0.50 2 mode=toggle name=Vehicle
stick  W A S D 0.20 0.80 0.06 layer=2
tap    F 0.30 0.30 layer=2 press=short name=Exit
```
