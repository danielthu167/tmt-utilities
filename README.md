# TMT Utilities

**[Tiếng Việt](#tiếng-việt) · [English](#english)**

<p align="center">
  <img src="docs/screenshots/menubar.png" width="430" alt="TMT Pulse in the menu bar: memory, CPU and network speed, next to the Hub robot icon">
</p>
<p align="center">
  <img src="docs/screenshots/hub-apps.png" width="820" alt="The TMT Utilities Hub listing every TMT app with its state, Open and Quit buttons">
</p>
<p align="center">
  <img src="docs/screenshots/cal-month.png" height="330" alt="TMT Cal: month calendar with the lunar day under each date">
  <img src="docs/screenshots/break.png" height="330" alt="TMT Break: time worked today, breaks taken and reminder settings">
</p>
<p align="center">
  <img src="docs/screenshots/pulse.png" height="300" alt="TMT Pulse settings: which metrics show in the menu bar">
  <img src="docs/screenshots/hub-about.png" height="300" alt="TMT Utilities About tab with the app logo and version">
</p>
<p align="center"><sub>
  Thanh menu Pulse · Hub · Cal · Break · Pulse — ảnh chụp trên macOS<br>
  The Pulse menu bar item · Hub · Cal · Break · Pulse — screenshots on macOS
</sub></p>

## Tiếng Việt

**Bộ tiện ích nhỏ, chạy native cho macOS (và Windows, ở giai đoạn sớm hơn): mỗi việc một app, viết bằng C với AppKit hoặc Win32.**

Một app theo dõi hệ thống, một app quản lý clipboard, một công cụ chụp màn hình, một app gỡ cài
đặt, một terminal serial/SSH, một app quay màn hình và vài tiện ích khác trên thanh menu. Mỗi
tiện ích là một app nhỏ riêng, và app Hub (không bắt buộc) liệt kê và mở các app đó.

> 🚧 **Còn sớm.** Đây là dự án cá nhân đang được phát triển liên tục. Mọi thứ thay đổi thường
> xuyên, còn chỗ chưa trơn tru, và các app Windows có ít tính năng hơn bản macOS.
> Rất hoan nghênh góp ý, báo lỗi và pull request.

> 🪟 **Dùng Windows?** Tác giả dùng các app này hằng ngày trên Mac và hiếm khi dùng trên Windows,
> nên các app Windows được dùng thực tế ít hơn nhiều và chất lượng có thể thấp hơn. Nếu có gì
> không chạy, hãy mở issue hoặc gửi bản sửa.

> 🤝 **Cùng nhau xây dựng.** Đây là dự án mã nguồn mở và ai cũng có thể viết code cho nó:
> fork repo, sửa trên một nhánh, mở pull request, người bảo trì sẽ review và merge.
> Xem [Đóng góp](#đóng-góp) để biết nên bắt đầu từ đâu.

### Các app

| App | Làm gì | Điểm nổi bật |
|---|---|---|
| **TMT Utilities** (Hub) | Nhà chung của các app còn lại | Cho biết app TMT nào đã cài và đang chạy, có Open/Quit và Start All. Hiện hoặc ẩn icon thanh menu của từng app, và hiện trạng thái Mic/Cam trên icon robot của nó. |
| **TMT Pulse** | Theo dõi hệ thống trên thanh menu | CPU, bộ nhớ, tốc độ tải lên/tải xuống và nhiệt độ CPU (Apple Silicon). Các app dùng nhiều CPU, bộ nhớ và mạng nhất. Dung lượng mạng đã dùng hôm nay, 7 ngày và 30 ngày. IP công khai (tắt được). |
| **TMT Clip** | Lịch sử clipboard | Nhấn ⌘⇧V để mở bảng các thẻ văn bản, liên kết, hình ảnh và tệp; ← → rồi Return để dán. Lưu 30 ngày. Mật khẩu sao chép từ trình quản lý mật khẩu được lưu mã hóa, hoặc không lưu nếu bạn tắt mục đó. |
| **TMT Snap** | Chụp màn hình | ⌘⇧S để kéo chọn một vùng trên màn hình đã đóng băng, ⌘⇧F để chụp cả màn hình. Lưu PNG ra Desktop và sao chép vào clipboard. Đóng khung ảnh hóa đơn hoặc báo giá thành tờ biên lai từ dòng lệnh hoặc liên kết `tmt-snap://receipt`. |
| **TMT Sweep** | Gỡ cài đặt app | Chọn hoặc thả một app vào. Sweep tìm các phần còn sót (cache, preferences, container…) và chuyển vào Thùng rác. Mục Keychain và quyền riêng tư bị xóa hẳn, và chỉ khi bạn đánh dấu chọn. |
| **TMT Term** | Terminal serial, SSH và SFTP | Serial: baud/parity/flow, chế độ xem ASCII/HEX, dấu thời gian, ghi log, đồ thị trực tiếp, macro. SSH: host đã lưu, khóa/agent, jump host, kho mật khẩu Keychain với Touch ID tùy chọn. SFTP: trình duyệt tệp hai khung, có tải lên và tải xuống. |
| **TMT Rec** | Quay màn hình | Quay một màn hình, một cửa sổ hoặc một vùng ra HEVC `.mov` hoặc H.264 `.mp4`, kèm âm thanh hệ thống và micro tùy chọn. ⌘⇧E để dừng. |
| **TMT Mic** | Tắt tiếng micro toàn hệ thống | ⌘⇧M tắt tiếng cùng lúc mọi micro có nút tắt tiếng hoặc chỉnh âm lượng. Icon thanh menu cho biết micro có đang thu hay không. |
| **TMT Cam** | Báo camera đang dùng | Icon thanh menu chuyển đỏ khi có camera đang được dùng, kèm thông báo tùy chọn. |
| **TMT Wave** | Hiển thị âm thanh | Đồng hồ bass/mid/treble nổi (⌘⇧8) và màn hình hiển thị toàn màn hình (⌘⇧0) với peak, RMS, dBFS và BPM. |
| **TMT Break** | Nhắc nghỉ giải lao | Đếm thời gian làm việc thực; sau 50 phút icon thanh menu chuyển cam, rồi một banner nhẹ, rồi màn hình tối dần với Break Now, Snooze 5 min và Skip. Chờ khi đang gọi, chia sẻ màn hình hoặc có app toàn màn hình. Màn hình nghỉ có đếm ngược, hướng dẫn hít thở, nghỉ mắt 20-20-20 và gợi ý giãn cơ; nhạc tùy chọn. |
| **TMT Cal** | Lịch âm | Ngày dương và ngày âm lịch Việt Nam hôm nay trên thanh menu (bốn định dạng, giờ tùy chọn). Bấm để xem lịch tháng có ngày âm dưới mỗi ngày, ngày lễ được tô nổi, chi tiết ngày (can chi, tiết khí, giờ hoàng đạo) và bộ đổi ngày dương↔âm. Chạy không cần mạng. |

Bảng trên mô tả các app macOS; xem [Windows](#bản-windows) để biết các app Windows làm được gì.
Nhiều phím tắt có lựa chọn khác trong phần cài đặt của app. Giao diện có tiếng Anh và
tiếng Việt.

#### Snap từ dòng lệnh

```sh
TMT="/Applications/TMT Snap.app/Contents/MacOS/TMT Snap"
"$TMT" receipt --in bill.png --out receipt.png   # đóng khung một tệp
"$TMT" receipt --copy                            # đóng khung ảnh trong clipboard, lưu ra Desktop, sao chép lại
"$TMT" help
```

`receipt` đặt ảnh lên một dải giấy có mép trên và mép dưới xé răng cưa, bóng đổ nhẹ và lề trung
tính, rồi in ra đường dẫn đã lưu. `tools/cli/tmt` là một wrapper nhỏ (`tmt snap receipt …`) bạn
có thể liên kết vào `PATH`.

Một trang web có thể đưa ảnh cho Snap theo cách tương tự: đặt một ảnh PNG vào clipboard, rồi mở
`tmt-snap://receipt` (bản beta: `tmt-snap-beta://receipt`). Snap đóng khung ảnh trong clipboard,
lưu ra Desktop và sao chép ảnh đã đóng khung trở lại. Liên kết không mang dữ liệu nào; trình
duyệt hỏi một lần trước khi mở Snap.

### Vì sao

- **Native và nhẹ.** Logic lõi viết bằng C thuần, giao diện bằng Objective-C và AppKit. Không
  Electron, không web view, không thư viện bên thứ ba. Các app nhỏ và cố gắng không chiếm CPU
  của bạn.
- **Riêng tư.** Không telemetry, không analytics. Lệnh gọi mạng duy nhất các app tự thực hiện là
  tra IP công khai (tùy chọn) của Pulse (HTTPS tới `smartconnect.tmtelectronic.com`, không gửi
  dữ liệu người dùng), và có cài đặt để tắt. Term kết nối tới các host bạn chọn.
- **Mỗi app một việc.** Chỉ cài những gì bạn cần.

### Yêu cầu

- macOS 13 Ventura trở lên, Apple Silicon. Snap và Rec cần macOS 14, Wave cần 14.2.
- Để build: Xcode Command Line Tools và CMake ≥ 3.20.
- Windows 10 hoặc 11 (x64): mọi app đều build thành app khay hệ thống với bộ tính năng nhỏ hơn,
  xem [Windows](#bản-windows).

### Build từ mã nguồn

```sh
git clone https://github.com/danielthu167/tmt-utilities.git
cd tmt-utilities

# Hub (TMT Utilities)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build

# Một app, ví dụ TMT Clip. Dùng thư mục build riêng cho mỗi app.
cmake -S . -B build-clip -DCMAKE_BUILD_TYPE=Release -DTMT_PRODUCT=clip
cmake --build build-clip
open "build-clip/app/macos/TMT Clip.app"   # "TMT Clip Beta.app" khi là bản build beta, xem bên dưới
```

`TMT_PRODUCT` là một trong `hub` (mặc định), `pulse`, `clip`, `snap`, `sweep`, `term`,
`rec`, `mic`, `cam`, `wave`, `break` hoặc `cal`.

**Bản beta và bản phát hành.** Một checkout sạch của `main` build ra app phát hành
(`TMT Clip.app`, bundle id `com.tmt.utilities.clip`). Nhánh khác, hoặc có thay đổi cục bộ, build
ra app **Beta** riêng (`TMT Clip Beta.app`, `….beta`) với cài đặt và quyền riêng, nên bản build
khi phát triển không bao giờ đụng tới bản phát hành đã cài. Bạn có thể ép kênh bằng
`-DTMT_RELEASE_CHANNEL=prod|beta`.

**Ký app.** Mặc định bản build được ký ad-hoc, đủ để chạy trên máy Mac của bạn. macOS gắn quyền
Accessibility và Screen Recording với chữ ký, và chữ ký ad-hoc thay đổi sau mỗi lần build lại.
Nếu một quyền ngừng hoạt động sau khi build lại, hãy xóa app khỏi danh sách trong System Settings
rồi thêm lại. Để tránh việc này, tạo một lần danh tính ký cục bộ ổn định bằng
`tools/signing/setup-local-identity.sh` (nó hỏi mật khẩu của bạn), rồi configure lại.

**Cài đặt** là tùy chọn và làm bằng tay. `cmake --install build` chép app vào `/Applications` và
ký lại. `cmake --build build --target release` tạo một DMG trong `release/`.

### Quyền truy cập

| App | Quyền | Để làm gì |
|---|---|---|
| Clip | Accessibility | Để dán mục bạn chọn giúp bạn. |
| Clip | Full Disk Access | Để đọc tệp và ảnh sao chép từ thư mục được bảo vệ. Clip chờ đến khi cả hai quyền được cấp. |
| Snap, Rec | Screen Recording | Để chụp và quay màn hình. |
| Rec | Microphone (tùy chọn) | Để thu giọng nói của bạn. |
| Wave | Screen & System Audio Recording | Để đọc âm thanh hệ thống cho phần hiển thị. |
| Sweep | Full Disk Access (tùy chọn) | Để tìm phần còn sót trong thư mục được bảo vệ. |
| Sweep | Automation: Finder (tùy chọn) | Để chuyển vào Thùng rác một app mà Sweep không tự chuyển được (thuộc root, App Store). |
| Term | Local Network | Để kết nối tới các host SSH trong mạng của bạn. |
| Cam | Notifications (tùy chọn) | Cho thông báo "camera vừa bật". |

Mỗi app lưu dữ liệu trong `~/Library/Application Support/<bundle id>/`, cài đặt trong
preferences riêng của nó và các bí mật trong login Keychain.

### Bản Windows

Mọi app đều build cho Windows 10/11 (x64) thành app khay hệ thống từ cùng mã nguồn. Các app
Windows ra đời sau bản macOS và làm được ít hơn. Tác giả làm việc chủ yếu trên Mac và hiếm khi
dùng Windows, nên ở đây sẽ có nhiều lỗi hơn trên macOS:

| App | Trên Windows |
|---|---|
| Hub | Các app đã cài và đang chạy, Open/Quit, Start All, hiện hoặc ẩn icon khay của từng app, chấm Mic đang tắt tiếng / Cam đang dùng trên icon của nó, Reset to Defaults (chỉ cài đặt; dữ liệu người dùng được giữ lại). |
| Pulse | CPU, bộ nhớ, mạng, nhiệt độ (khi máy có báo), các tiến trình và app dùng mạng nhiều nhất, tổng dung lượng mạng đã dùng, IP công khai (tắt được). Không có đồ thị. |
| Clip | Một dải thẻ cho văn bản, liên kết, danh sách tệp và hình ảnh, có tìm kiếm, lọc theo loại, ghim và ghi chú (Ctrl+Alt+V, hoặc phím tắt khác từ menu khay). Bỏ qua mục từ trình quản lý mật khẩu, không có mục Password mã hóa, mỗi lần một thẻ. Lịch sử được lưu không mã hóa trong `%LOCALAPPDATA%`. |
| Snap | Vùng chọn (trên màn hình đã đóng băng, có kính lúp và hiển thị kích thước), cửa sổ và toàn màn hình ra PNG trên Desktop hoặc trong Pictures và clipboard; có lựa chọn phím tắt (mặc định Ctrl+Alt+S / Ctrl+Alt+F) và kích thước ảnh ra; `"TMT Snap.exe" receipt` và liên kết `tmt-snap://receipt`. Không có chọn vùng trực tiếp (Dynamic) và không chọn được một panel bên trong cửa sổ. |
| Sweep | Một cửa sổ liệt kê các chương trình đã cài (tìm kiếm, thả một app hoặc shortcut vào). Chạy trình gỡ cài đặt của chính chương trình khi bạn xác nhận (chỉ `.exe` thuần trên máy này hoặc Windows Installer; trường hợp khác để cho Windows Settings), rồi liệt kê những gì còn sót: thư mục trong AppData và ProgramData, shortcut Start Menu, khóa registry theo người dùng và mục tự khởi động của nó. Chỉ những dòng có tên trùng chính xác với chương trình đã gỡ, và không trùng với chương trình đã cài nào khác, mới được đánh dấu sẵn; app được chọn dưới dạng tệp thì không dòng nào được đánh dấu sẵn. Mọi dòng đều được nêu tên trước khi xóa. Tệp vào Recycle Bin; mục registry được lưu ra tệp `.reg` trong Documents rồi mới xóa. Không hỗ trợ app Store, không dọn registry toàn máy (HKLM). |
| Term | cmd/PowerShell cục bộ, cổng serial (xem dạng text/hex/hỗn hợp, dấu thời gian, ô gửi, macro, đồ thị trực tiếp), phiên SSH tới host đã lưu và trình duyệt tệp SFTP, cả hai qua OpenSSH client của Windows. Mỗi phiên một cửa sổ: không có tab hay thanh bên. Không có cổng Windows Hello cho mật khẩu đã lưu. |
| Rec | Một màn hình, một cửa sổ hoặc một vùng ra H.264/HEVC `.mp4` kèm âm thanh hệ thống và micro tùy chọn trong một track AAC; bảng bắt đầu, đếm ngược, 30/60 fps (Ctrl+Alt+5 hoặc Ctrl+Alt+R, Ctrl+Alt+E để dừng). Cửa sổ được quay dưới dạng vùng màn hình mà nó chiếm. Phím R trong chế độ toàn màn hình của Wave bắt đầu và dừng quay màn hình đó. Không có `.mov`, không có khung vùng chọn co giãn được. |
| Mic | Tắt tiếng mọi micro thật (Ctrl+Alt+M, hoặc Ctrl+Shift+M / Win+Alt+M từ menu khay). |
| Cam | Báo camera đang dùng, thông báo tùy chọn, và một công tắc chặn camera. |
| Wave | Đồng hồ bass/mid/treble nổi (Ctrl+Alt+8) và màn hình hiển thị toàn màn hình (Ctrl+Alt+0) với peak, RMS, dBFS và BPM. Khi có cài Rec, phím R trong chế độ toàn màn hình quay màn hình đó qua Rec. |
| Break | Bộ đếm giờ, banner, lớp phủ và màn hình nghỉ. Chờ khi camera hoặc micro đang được dùng, có app toàn màn hình, Presentation Settings đang bật hoặc phiên đang được điều khiển từ xa; Windows không biết được có app khác đang quay màn hình hay không. |
| Cal | Lịch tháng, ngày lễ, chi tiết ngày và bộ đổi ngày; số ngày âm (hoặc dương) được vẽ trên icon khay và ngày đầy đủ hiện trong tooltip. |

Để build bạn cần Visual Studio 2022 (hoặc Build Tools) với workload C++ và CMake đi kèm, và
Python 3 với Pillow cho các icon, vốn được sinh ra chứ không lưu trong repo. Từ
"x64 Native Tools Command Prompt":

```bat
pip install pillow
python tools/brand/make_app_icon.py --windows
python tools/brand/make_app_icon.py --windows --module clip

cmake -S . -B build-clip -G Ninja -DCMAKE_BUILD_TYPE=Release -DTMT_PRODUCT=clip
cmake --build build-clip
ctest --test-dir build-clip
```

Lệnh icon đầu tiên tạo icon của Hub, bản build nào cũng cần; chạy lệnh thứ hai một lần cho mỗi
app bạn build. `python tools/windows/install_apps.py --allow-unreleased` build, test và cài mọi
app vào `%LOCALAPPDATA%\Programs\TMT Utilities`. Tệp exe không cần trình cài đặt và không cần gói
runtime nào.

### Hạn chế đã biết

- Một số tính năng dùng API riêng (private) của macOS: nhiệt độ CPU, dung lượng mạng theo từng
  app, một chi tiết con trỏ của Snap và phần kiểm tra chia sẻ màn hình của Break. Chúng được nạp
  lúc chạy và hỏng thì tự tắt an toàn, nghĩa là các app không thể phát hành trên Mac App Store.
- Hiện các app chỉ build cho Apple Silicon (arm64). Nhiệt độ CPU chưa hỗ trợ Intel. Bản phát
  hành chưa được notarize. Lần đầu mở một bản tải về, hãy dùng chuột phải → Open.
- Các app Windows đang ở giai đoạn đầu và chưa được thử nghiệm rộng rãi; tác giả hiếm khi dùng
  Windows hằng ngày.

### Đóng góp

Ai cũng có thể đóng góp: sửa lỗi, tính năng mới, bản dịch hoặc tài liệu.

1. **Fork** repo và tạo một nhánh từ `main`.
2. Thực hiện thay đổi, rồi build và test.
3. Mở **pull request** vào `main`. Người bảo trì review mọi PR và merge khi nó sẵn sàng. Người
   đóng góp được ghi nhận trong changelog.

Những chỗ nên bắt đầu:

- Thử các app Windows trên máy của bạn và báo hoặc sửa những gì không chạy: đây là phần ít được
  thử nghiệm nhất của dự án.
- Đưa một tính năng macOS còn thiếu sang app Windows tương ứng (xem bảng [Windows](#bản-windows)).
- Nhiệt độ CPU trên Mac Intel.
- Câu chữ tiếng Anh hoặc tiếng Việt rõ ràng hơn, và tài liệu tốt hơn.

Vui lòng đọc [CONTRIBUTING.md](CONTRIBUTING.md) trước (tiếng Anh); với thay đổi lớn, hãy mở issue
để thống nhất hướng làm. Về lỗi bảo mật, xem [SECURITY.md](SECURITY.md).

### Giấy phép

[Apache License 2.0](LICENSE). Bản quyền 2026 Thu Tran (TMT Electronic).
Tên và logo TMT không thuộc phạm vi giấy phép; xem [NOTICE](NOTICE).

---

## English

**Small, native utilities for macOS (and, at an earlier stage, Windows): one app per job, written in C with AppKit or Win32.**

A system monitor, a clipboard manager, a screenshot tool, an uninstaller, a serial/SSH
terminal, a screen recorder and a few more menu bar helpers. Each one is its own small app,
and an optional Hub app lists and launches them.

> 🚧 **Early days.** This is a personal project that is still in active development. Things
> change often, there are rough edges, and the Windows apps have fewer features than the macOS ones.
> Feedback, bug reports and pull requests are very welcome.

> 🪟 **On Windows?** The author uses these apps every day on a Mac and rarely on Windows, so the
> Windows apps get much less real-world use and their quality may be lower. If something does not
> work, please open an issue or send a fix.

> 🤝 **Let's build it together.** This is an open source project and anyone can write code for it:
> fork the repo, make your change on a branch, open a pull request, and the maintainer reviews
> and merges it. See [Contributing](#contributing) for ideas on where to start.

### The apps

| App | What it does | Highlights |
|---|---|---|
| **TMT Utilities** (Hub) | Home for the other apps | Shows which TMT apps are installed and running, with Open/Quit and Start All. Shows or hides each app's menu bar icon, and shows Mic/Cam state on its robot icon. |
| **TMT Pulse** | System monitor in the menu bar | CPU, memory, upload/download and CPU temperature (Apple Silicon). Top apps by CPU, memory and network. Data usage for today, 7 days and 30 days. Public IP (can be turned off). |
| **TMT Clip** | Clipboard history | Press ⌘⇧V for a panel of text, link, image and file cards; ← → then Return pastes. Keeps 30 days. A password copied from a password manager is kept encrypted, or not at all when you turn that off. |
| **TMT Snap** | Screenshots | ⌘⇧S to drag a region on a frozen screen, ⌘⇧F for the full display. Saves a PNG to the Desktop and copies it. Frames a bill or quote image as a receipt from the command line or a `tmt-snap://receipt` link. |
| **TMT Sweep** | App uninstaller | Pick or drop an app. Sweep finds its leftovers (caches, preferences, containers…) and moves them to the Trash. Keychain items and privacy permissions are removed for good, and only when you tick them. |
| **TMT Term** | Serial, SSH and SFTP terminal | Serial: baud/parity/flow, ASCII/HEX views, timestamps, logging, live plot, macros. SSH: saved hosts, keys/agent, jump hosts, a Keychain vault with optional Touch ID. SFTP: a two-pane file browser with uploads and downloads. |
| **TMT Rec** | Screen recorder | Records a screen, a window or an area to HEVC `.mov` or H.264 `.mp4`, with system audio and an optional microphone. ⌘⇧E stops. |
| **TMT Mic** | Global mic mute | ⌘⇧M mutes every microphone that has a mute or volume control at once. The menu bar icon shows whether you are live. |
| **TMT Cam** | Camera indicator | The menu bar icon turns red while any camera is in use, with an optional notification. |
| **TMT Wave** | Audio visualizer | A floating bass/mid/treble meter (⌘⇧8) and a fullscreen visualizer (⌘⇧0) with peak, RMS, dBFS and BPM. |
| **TMT Break** | Break reminders | Counts real active time; after 50 minutes the menu bar icon turns orange, then a soft banner, then a dimmed screen with Break Now, Snooze 5 min and Skip. Waits during calls, screen sharing and fullscreen apps. Break screen with a countdown, breathing guide, 20-20-20 eye rest and stretch tips; optional music. |
| **TMT Cal** | Lunar calendar | Today's solar and Vietnamese lunar date in the menu bar (four formats, optional time). Click for a month calendar with the lunar day under each date, holidays highlighted, day details (can chi, solar term, auspicious hours) and a solar↔lunar converter. Works offline. |

The table describes the macOS apps; see [Windows](#windows) for what the Windows apps do.
Several hotkeys have alternatives in the app's settings. The UI is available in
English and Vietnamese.

#### Snap from the command line

```sh
TMT="/Applications/TMT Snap.app/Contents/MacOS/TMT Snap"
"$TMT" receipt --in bill.png --out receipt.png   # frame a file
"$TMT" receipt --copy                            # frame the clipboard image, save to the Desktop, copy it
"$TMT" help
```

`receipt` puts the image on a strip of paper with torn zig-zag top and bottom edges, a soft
shadow and a neutral margin, and prints the saved path. `tools/cli/tmt` is a small wrapper
(`tmt snap receipt …`) you can link onto your `PATH`.

A web page can hand Snap an image the same way: put a PNG on the clipboard, then open
`tmt-snap://receipt` (beta builds: `tmt-snap-beta://receipt`). Snap frames the clipboard image,
saves it to the Desktop and copies the framed picture back. The link carries no data; the
browser asks once before it opens Snap.

### Why

- **Native and light.** Plain C for the core logic, Objective-C and AppKit for the UI. No
  Electron, no web views, no third-party libraries. The apps are small and try hard to stay
  out of your CPU's way.
- **Private.** No telemetry and no analytics. The only network call the apps make on their
  own is Pulse's optional public-IP lookup (HTTPS to `smartconnect.tmtelectronic.com`, sending
  no user data), and a setting turns it off. Term connects to the hosts you choose.
- **One job per app.** Install only what you need.

### Requirements

- macOS 13 Ventura or later, Apple Silicon. Snap and Rec need macOS 14, and Wave needs 14.2.
- To build: Xcode Command Line Tools and CMake ≥ 3.20.
- Windows 10 or 11 (x64): every app builds as a tray app with a smaller feature set, see
  [Windows](#windows).

### Build from source

```sh
git clone https://github.com/danielthu167/tmt-utilities.git
cd tmt-utilities

# The Hub (TMT Utilities)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build

# One app, e.g. TMT Clip. Use a separate build folder per app.
cmake -S . -B build-clip -DCMAKE_BUILD_TYPE=Release -DTMT_PRODUCT=clip
cmake --build build-clip
open "build-clip/app/macos/TMT Clip.app"   # "TMT Clip Beta.app" when the build is a beta one, see below
```

`TMT_PRODUCT` is one of `hub` (the default), `pulse`, `clip`, `snap`, `sweep`, `term`,
`rec`, `mic`, `cam`, `wave`, `break` or `cal`.

**Beta vs. release builds.** A clean checkout of `main` builds the release app (`TMT Clip.app`,
bundle id `com.tmt.utilities.clip`). Any other branch, or local changes, builds a separate
**Beta** app (`TMT Clip Beta.app`, `….beta`) with its own settings and permissions, so a
development build never touches an installed release. You can force the channel with
`-DTMT_RELEASE_CHANNEL=prod|beta`.

**Signing.** Builds are signed ad-hoc by default, which is enough to run them on your own Mac.
macOS ties Accessibility and Screen Recording permissions to the signature, and an ad-hoc
signature changes on every rebuild. If a permission stops working after a rebuild, remove the
app from the list in System Settings and add it again. To avoid this, create a stable local
signing identity once with `tools/signing/setup-local-identity.sh` (it asks for your password),
then configure again.

**Installing** is optional and manual. `cmake --install build` copies the app to
`/Applications` and signs it again. `cmake --build build --target release` builds a DMG in
`release/`.

### Permissions

| App | Permission | Why |
|---|---|---|
| Clip | Accessibility | To paste the chosen item for you. |
| Clip | Full Disk Access | To read files and images copied from protected folders. Clip waits until both are granted. |
| Snap, Rec | Screen Recording | To capture the screen. |
| Rec | Microphone (optional) | To record your voice. |
| Wave | Screen & System Audio Recording | To read the system audio for the visualizer. |
| Sweep | Full Disk Access (optional) | To find leftovers in protected folders. |
| Sweep | Automation: Finder (optional) | To move an app Sweep cannot move itself (root-owned, App Store) to the Trash. |
| Term | Local Network | To reach SSH hosts on your network. |
| Cam | Notifications (optional) | For the "camera turned on" alert. |

Each app stores its data under `~/Library/Application Support/<bundle id>/`, its settings in
its own preferences and its secrets in the login Keychain.

### Windows

Every app builds for Windows 10/11 (x64) as a tray app from the same sources. The Windows apps
are younger than the macOS ones and do less. The author works mainly on a Mac and rarely uses
Windows, so expect more bugs here than on macOS:

| App | On Windows |
|---|---|
| Hub | Installed and running apps, Open/Quit, Start All, show or hide each app's tray icon, Mic muted / Cam in use dots on its own icon, Reset to Defaults (settings only; user data is kept). |
| Pulse | CPU, memory, network, temperature (when the PC reports it), top processes and network apps, data usage totals, public IP (can be turned off). No graphs. |
| Clip | A strip of cards for text, links, file lists and images with search, kind filters, pin and notes (Ctrl+Alt+V, or another shortcut from the tray menu). Skips password-manager items, no encrypted Password items, one card at a time. History is stored unencrypted in `%LOCALAPPDATA%`. |
| Snap | Area (on a frozen screen, with a magnifier and size readout), window and full screen to a PNG on the Desktop or in Pictures and the clipboard; a choice of shortcuts (default Ctrl+Alt+S / Ctrl+Alt+F) and output size; `"TMT Snap.exe" receipt` and the `tmt-snap://receipt` link. No live (Dynamic) selection and no picking of a panel inside a window. |
| Sweep | A window with the installed programs (search, drop an app or shortcut). Starts a program's own uninstaller when you confirm (only a plain `.exe` on this PC or the Windows Installer; anything else is left to Windows Settings), then lists what it left: folders in AppData and ProgramData, Start Menu shortcuts, its per-user registry keys and autostart entries. Only rows named exactly like an uninstalled program, and like no other installed one, are ticked; nothing is ticked for an app picked as a file. Every row is named before removal. Files go to the Recycle Bin; registry entries are saved to a `.reg` file in Documents and then deleted. No Store apps, no machine-wide (HKLM) registry cleaning. |
| Term | Local cmd/PowerShell, serial ports (text/hex/mixed view, timestamps, send box, macros, live plot), SSH sessions to saved hosts and an SFTP file browser, both through the Windows OpenSSH client. One window per session: no tabs or sidebar. No Windows Hello gate for saved passwords. |
| Rec | A screen, a window or an area to H.264/HEVC `.mp4` with system audio and an optional microphone in one AAC track; start panel, countdown, 30/60 fps (Ctrl+Alt+5 or Ctrl+Alt+R, Ctrl+Alt+E stops). A window is recorded as the screen area it occupies. R in Wave's fullscreen view starts and stops a recording of that screen. No `.mov`, no resizable area frame. |
| Mic | Mutes all real microphones (Ctrl+Alt+M, or Ctrl+Shift+M / Win+Alt+M from the tray menu). |
| Cam | Camera-in-use indicator, optional notification, and a switch that blocks the camera. |
| Wave | The floating bass/mid/treble meter (Ctrl+Alt+8) and the fullscreen visualizer (Ctrl+Alt+0) with peak, RMS, dBFS and BPM. With Rec installed, R in the fullscreen view records that screen through Rec. |
| Break | Timer, banner, overlay and break screen. Waits while a camera or microphone is in use, an app is fullscreen, Presentation Settings are on or the session is remotely controlled; Windows cannot tell that another app captures the screen. |
| Cal | Month calendar, holidays, day details and converter; the lunar (or solar) day number is drawn in the tray icon and the full date shows in the tooltip. |

To build you need Visual Studio 2022 (or the Build Tools) with the C++ workload and its CMake,
and Python 3 with Pillow for the icons, which are generated and not tracked. From an
"x64 Native Tools Command Prompt":

```bat
pip install pillow
python tools/brand/make_app_icon.py --windows
python tools/brand/make_app_icon.py --windows --module clip

cmake -S . -B build-clip -G Ninja -DCMAKE_BUILD_TYPE=Release -DTMT_PRODUCT=clip
cmake --build build-clip
ctest --test-dir build-clip
```

The first icon command makes the Hub's icon, which every build needs; run the second once per
app you build. `python tools/windows/install_apps.py --allow-unreleased` builds, tests and
installs every app into `%LOCALAPPDATA%\Programs\TMT Utilities`. The exe needs no installer and
no runtime package.

### Known limitations

- Some features use private macOS APIs: CPU temperature, per-app network usage, a Snap
  cursor detail and Break's screen-sharing check. They are loaded at runtime and fail safe, which means the apps cannot be
  distributed on the Mac App Store.
- The apps are built for Apple Silicon (arm64) only for now. CPU temperature has no Intel
  support yet. Release builds are not notarized yet. The first time
  you open a downloaded build, use right-click → Open.
- The Windows apps are at an early stage and have not been widely tested; the author rarely uses
  Windows day to day.

### Contributing

Anyone is welcome to contribute: bug fixes, new features, translations or docs.

1. **Fork** the repo and create a branch from `main`.
2. Make your change, then build and test it.
3. Open a **pull request** against `main`. The maintainer reviews every PR and merges it when
   it is ready. Contributors are credited in the changelog.

Good places to start:

- Try the Windows apps on your PC and report or fix what does not work: they are the least
  tested part of the project.
- Bring a macOS feature that is still missing to its Windows app (see the [Windows](#windows) table).
- CPU temperature on Intel Macs.
- Clearer English or Vietnamese texts, and better docs.

Please read [CONTRIBUTING.md](CONTRIBUTING.md) first; for a bigger change, open an issue so we
can agree on the approach. For security issues, see [SECURITY.md](SECURITY.md).

### License

[Apache License 2.0](LICENSE). Copyright 2026 Thu Tran (TMT Electronic).
The TMT names and logos are not covered by the license; see [NOTICE](NOTICE).
