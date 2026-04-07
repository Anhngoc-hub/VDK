const WebSocket = require("ws");
const sqlite3 = require("sqlite3").verbose();

// Khởi tạo Database
const db = new sqlite3.Database("parking.db");
db.run(`CREATE TABLE IF NOT EXISTS logs (id INTEGER PRIMARY KEY, type TEXT, plate TEXT, count INTEGER, time DATETIME DEFAULT CURRENT_TIMESTAMP)`);

// Chạy Server WebSocket
const wss = new WebSocket.Server({ 
    port: 5001,
    maxPayload: 1024 * 1024 // Cho phép nhận dữ liệu ảnh Base64 lớn (1MB)
});

console.log("🚀 Server Smart Parking đang chạy tại ws://localhost:5001");
console.log("-------------------------------------------------------");

wss.on("connection", (ws, req) => {
    const ip = req.socket.remoteAddress;
    console.log(`🔌 Thiết bị mới kết nối từ: ${ip}`);

    ws.on("message", (message) => {
        try {
            // Chuyển buffer sang string để đọc nội dung
            const rawData = message.toString();
            const data = JSON.parse(rawData);

            // LOG ĐỂ DEBUG: Giúp bạn biết Web hay ESP32 đang gửi gì
            if (data.type === "IMAGE") {
                console.log("📸 Nhận dữ liệu ẢNH từ ESP32 (Đang chuyển tiếp tới Web...)");
            } else if (data.action === "CAPTURE") {
                console.log("🖱️  Web Dashboard yêu cầu CHỤP ẢNH (Đang gửi tới ESP32...)");
            } else {
                console.log(`📩 Nhận tin nhắn: ${data.type} | Nội dung:`, data);
            }

            // 1. Lưu log vào DB nếu là xe vào/ra
            if (data.type === "ENTRY" || data.type === "EXIT") {
                db.run("INSERT INTO logs (type, plate, count) VALUES (?, ?, ?)", 
                    [data.type, data.plate || "N/A", data.count], (err) => {
                    if (err) console.error("❌ Lỗi DB:", err.message);
                    else console.log(`📝 Đã lưu log vào DB: ${data.type}`);
                });
            }

            // 2. CHUYỂN TIẾP (Broadcast): Gửi cho tất cả thiết bị khác
            let count = 0;
            wss.clients.forEach(client => {
                if (client !== ws && client.readyState === WebSocket.OPEN) {
                    client.send(JSON.stringify(data));
                    count++;
                }
            });
            
            // Nếu là ảnh, báo xem đã gửi thành công cho dashboard chưa
            if (data.type === "IMAGE") console.log(`✅ Đã gửi ảnh tới ${count} thiết bị hiển thị.`);

        } catch (err) {
            console.error("⚠️ Lỗi xử lý dữ liệu:", err.message);
        }
    });

    ws.on("close", () => {
        console.log("❌ Một thiết bị đã ngắt kết nối");
    });

    ws.on("error", (error) => {
        console.error("🔥 Lỗi kết nối Socket:", error.message);
    });
});