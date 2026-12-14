DaviFilm - วิธีติดตั้ง (แบบง่าย)
================================

ปิด DaVinci Resolve ก่อนติดตั้งทุกครั้ง

WINDOWS
  1. แตกไฟล์ zip ก่อน (คลิกขวาที่ไฟล์ zip -> Extract All)
  2. ดับเบิลคลิก  Install_DaviFilm_Windows.bat
  3. ถ้า Windows ถามสิทธิ์ Administrator กด Yes
     ถ้าขึ้นหน้าจอสีฟ้า "Windows protected your PC" กด More info -> Run anyway
  4. ขึ้นคำว่า DONE = เสร็จ

MAC
  1. ดับเบิลคลิก  DaviFilm-Mac.dmg
  2. ในหน้าต่างที่เปิดขึ้น ดับเบิลคลิก  Install DaviFilm  แล้วใส่รหัสผ่านเครื่อง
     ขึ้นว่า "ติดตั้งเสร็จแล้ว" = เสร็จ
  3. ถ้า Mac ขึ้นว่าเปิดไม่ได้เพราะไม่ทราบผู้พัฒนา:
     ไปที่ System Settings -> Privacy & Security -> เลื่อนลงล่าง -> กด "Open Anyway"
     แล้วดับเบิลคลิก Install DaviFilm อีกครั้ง

LINUX
  เปิด Terminal ในโฟลเดอร์นี้แล้วพิมพ์:  bash install_linux.sh

หลังติดตั้ง
  เปิด DaVinci Resolve -> หน้า Color -> กด Effects (มุมขวาบน) -> หมวด "DaviFilm"
  ลาก "DaviFilm All-in-One" ใส่ node เดียว แล้วเลือก Camera Log ให้ตรงกล้อง
  (ทุกเครื่องมืออยู่ในตัวเดียว: WB, Contrast, RGB, Tone, Film, Halation, Grain, Output, False color)
  หรือใช้ "DaviFilm RapidGrade" ถ้าอยากได้ปุ่มน้อย ๆ
  โหนดแยกทีละตัวสำหรับ PowerGrade อยู่ในหมวด "DaviFilm Nodes"

ตัวติดตั้งจะลงให้ครบ: ปลั๊กอิน OFX + DCTL + LUT
คู่มือเพิ่มเติม: โฟลเดอร์ docs และ PowerGrade
