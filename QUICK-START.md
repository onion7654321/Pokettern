# Pocket Pattern 0.9.12

## Thu MIDI và audio

- Đặt playhead trên thước trước khi bấm Record. Với MIDI, nốt màu đỏ nhạt hiện ngay khi đang thu. Nốt vừa đánh sẽ kéo dài theo lúc bạn giữ phím.
- Chọn **In → Audio input** trong Track Inspector, bật **R** rồi nhấn **F9** để thu mic hoặc line. Cũng có thể bấm nút tròn đỏ trong Sample Editor. Chọn thiết bị và kênh thu ở **Options → Settings → Audio**. Bản này thu một kênh mono vào một track mỗi lần.
- Audio thu xong hiện trong **Take Lane**. Bấm nhãn take để lấy cả take hoặc kéo trên waveform của một take để đưa riêng đoạn đó lên **Comp**. Chuột phải để nghe thử, đổi tên hoặc xóa take. Tối đa 16 take trên mỗi track trong mỗi pattern.
- Kéo nhãn **Comp** sang track khác để dùng đoạn đã ghép như một sample. Khi kéo sample có sẵn vào track trống, màn hình hiện Piano Roll và Sample Editor. Bấm **Alt+W** để đổi Sample Editor và Parameter. Chuột phải vào Gain, Pitch hoặc Fade để reset.
- Nút hoàn tất thu dùng dấu tích. Bản thu kết thúc ở cuối pattern và các take được giữ trong project. **Undo** đổi lại Comp trước đó. Take gốc vẫn còn trong lane.

## Sample Pool, VST và phím tắt

| Thao tác | Điều khiển |
| --- | --- |
| Track Inspector, Sample Pool, FX Browser | Alt+I, Alt+F, Alt+B |
| Đổi Pattern và Piano Roll | Tab |
| Dừng, nghe tiếp từ vị trí đang dừng | Space, Ctrl+Space |
| Phát từ vị trí đã đặt | Space khi transport đang dừng |
| Copy hoặc cắt loop | Bấm vùng loop trên thước, Ctrl/Cmd+C hoặc Ctrl/Cmd+X |
| Dán loop | Đặt playhead ở đích, Ctrl/Cmd+V |
| Danh sách phím tắt | Options → Keyboard shortcuts |

- Bấm hàng thư mục để mở hoặc thu gọn. Ô Search nằm dưới danh sách. Bấm **⋯** cạnh tiêu đề cột để chọn sắp xếp theo tên, ngày sửa, lần nghe gần nhất trong phiên, dung lượng, loại, độ khớp tìm kiếm hoặc thư mục chứa file.
- Bấm sample để nghe. Chuột phải trên waveform để tua. Kéo để chọn đoạn và bấm đúp waveform để bỏ chọn. Mức preview hiển thị dB.
- Kéo hoặc bấm đúp plug-in trong FX Browser để nạp và mở editor. Track phải được mở khóa và bỏ Freeze.
- Nút MPE và nút Sample Editor nằm gần giữa toolbar Piano Roll. Trong phần thu audio, Take Lane thay cho lưới nốt.
- Cửa sổ Export hiển thị tiến trình khi ghi MIDI, render audio hoặc mã hóa file.

## Lưu và khôi phục

Project 0.9.12 ghi định dạng 9 để lưu thêm các take audio. App đọc project cũ. Dùng Save As để giữ bản sao nếu còn cần mở project trong 0.9.11.

Project đã lưu có thư mục **Tên project Backups** bên cạnh file .pocket. Khi đóng và bỏ thay đổi sau một đợt thu, chọn **Delete**, **Leave in place** hoặc **Cancel**. Leave in place giữ một bản project kèm các take trong **Documents/Pocket Pattern Recordings**. Sau khi đóng bình thường, app dọn các mục chờ khôi phục của phiên đó. Recovery đọc các bản autosave còn lại từ phiên thoát bất thường.

## Build macOS

Bản source có script tạo app và DMG universal cho Apple Silicon và Intel. Xem **Source/BUILD.md**. Phiên bản này được kiểm tra mã C++ và xử lý dữ liệu take trên Linux. Bản macOS cần được build và thử với Xcode cùng các plug-in thực tế.
