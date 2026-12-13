# DaviFilm — คู่มือพารามิเตอร์ทุก node

_ไฟล์นี้สร้างอัตโนมัติจาก `tools/gen_param_docs.py` (อ่านค่าจาก DCTL โดยตรง) — ชื่อพารามิเตอร์ใน OFX ตรงกับใน DCTL_

## 01 DaviFilm Input

ถอดรหัส Log ของกล้อง → พื้นที่ทำงาน DWG / DaVinci Intermediate (node แรกของ PowerGrade)

| พารามิเตอร์ | ค่าเริ่มต้น | ช่วง | คำอธิบาย |
|---|---|---|---|
| Camera Log | ARRI LogC3 - AWG3 | DaVinci Intermediate - DWG · ARRI LogC3 - AWG3 · ARRI LogC4 - AWG4 · Sony S-Log3 - S-Gamut3.Cine · Sony S-Log3 - S-Gamut3 · Panasonic V-Log - V-Gamut · Canon Log3 - Cinema Gamut · Fujifilm F-Log - F-Gamut · Fujifilm F-Log2 - F-Gamut · Apple Log - Rec.2020 · Nikon N-Log - Rec.2020 · Blackmagic Film Gen5 · RED Log3G10 - RWG · Rec.709 - Video | โปรไฟล์ Log + gamut ของกล้อง |
| Exposure Stops | 0.0 | -4.0 … 4.0 | ปรับแสง หน่วย stop (+1 = สว่างขึ้น 2 เท่า) |

## 02 DaviFilm WhiteBalance

White balance แบบ chromatic adaptation (CAT02) ในแสงเชิงเส้น + exposure + gain แยกช่อง

| พารามิเตอร์ | ค่าเริ่มต้น | ช่วง | คำอธิบาย |
|---|---|---|---|
| Exposure Stops | 0.0 | -4.0 … 4.0 | ปรับแสง หน่วย stop (+1 = สว่างขึ้น 2 เท่า) |
| Temperature Warm | 0.0 | -100.0 … 100.0 | อุณหภูมิสี: + อุ่นขึ้น (ส้ม), − เย็นลง (ฟ้า) |
| Tint Magenta | 0.0 | -100.0 … 100.0 | Tint: + ม่วงแดง, − เขียว |
| Red Gain | 1.0 | 0.5 … 1.5 | ตัวคูณช่องแดง |
| Green Gain | 1.0 | 0.5 … 1.5 | ตัวคูณช่องเขียว |
| Blue Gain | 1.0 | 0.5 … 1.5 | ตัวคูณช่องน้ำเงิน |

## 03 DaviFilm Contrast

คอนทราสต์ในโดเมน log รอบ pivot พร้อมปรับช่วงมืด/สว่างเป็นหน่วย stop

| พารามิเตอร์ | ค่าเริ่มต้น | ช่วง | คำอธิบาย |
|---|---|---|---|
| Contrast | 1.0 | 0.3 … 2.5 | คอนทราสต์ (1 = ไม่เปลี่ยน) |
| Pivot | 0.336 | 0.1 … 0.7 | จุดหมุนคอนทราสต์ (0.336 = เทา 18%) |
| Shadows Stops | 0.0 | -2.0 … 2.0 | ยก/กดช่วงมืด หน่วย stop |
| Highlights Stops | 0.0 | -2.0 … 2.0 | ยก/กดช่วงสว่าง หน่วย stop |
| Black Point | 0.0 | -1.0 … 1.0 | ระดับดำ: + ยกดำ, − กดดำ |
| Highlight Rolloff | 0.0 | 0.0 … 1.0 | ม้วน highlight ให้นุ่มก่อนชนขาว |
| Contrast Mode | Per Channel - Film | Per Channel - Film · Luminance Only | Per Channel = แบบฟิล์ม (คอนทราสต์เพิ่มสีด้วย) / Luminance = ไม่เปลี่ยนความอิ่มสี |

## 04 DaviFilm RGB Mixer

Channel mixer + offset/contrast แยก R G B (แยกสี RGB)

| พารามิเตอร์ | ค่าเริ่มต้น | ช่วง | คำอธิบาย |
|---|---|---|---|
| Red from Red | 1.0 | -1.0 … 2.0 | สัดส่วนช่องแดงที่ผสมเข้าช่องแดง |
| Red from Green | 0.0 | -1.0 … 2.0 | สัดส่วนช่องเขียวที่ผสมเข้าช่องแดง |
| Red from Blue | 0.0 | -1.0 … 2.0 | สัดส่วนช่องน้ำเงินที่ผสมเข้าช่องแดง |
| Green from Red | 0.0 | -1.0 … 2.0 | สัดส่วนช่องแดงที่ผสมเข้าช่องเขียว |
| Green from Green | 1.0 | -1.0 … 2.0 | สัดส่วนช่องเขียวที่ผสมเข้าช่องเขียว |
| Green from Blue | 0.0 | -1.0 … 2.0 | สัดส่วนช่องน้ำเงินที่ผสมเข้าช่องเขียว |
| Blue from Red | 0.0 | -1.0 … 2.0 | สัดส่วนช่องแดงที่ผสมเข้าช่องน้ำเงิน |
| Blue from Green | 0.0 | -1.0 … 2.0 | สัดส่วนช่องเขียวที่ผสมเข้าช่องน้ำเงิน |
| Blue from Blue | 1.0 | -1.0 … 2.0 | สัดส่วนช่องน้ำเงินที่ผสมเข้าช่องน้ำเงิน |
| Preserve Brightness | เปิด | เปิด/ปิด | รักษาความสว่างเดิมเมื่อผสมช่อง (normalize แต่ละแถวให้รวม = 1) |
| Red Offset | 0.0 | -0.1 … 0.1 | เลื่อนระดับช่องแดง (offset ใน log) |
| Green Offset | 0.0 | -0.1 … 0.1 | เลื่อนระดับช่องเขียว (offset ใน log) |
| Blue Offset | 0.0 | -0.1 … 0.1 | เลื่อนระดับช่องน้ำเงิน (offset ใน log) |
| Red Contrast | 1.0 | 0.5 … 1.5 | คอนทราสต์ช่องแดง |
| Green Contrast | 1.0 | 0.5 … 1.5 | คอนทราสต์ช่องเขียว |
| Blue Contrast | 1.0 | 0.5 … 1.5 | คอนทราสต์ช่องน้ำเงิน |
| Monochrome | ปิด | เปิด/ปิด | ทำขาวดำจากสัดส่วนที่ผสม |
| View Channel | All Channels | All Channels · Red Only · Green Only · Blue Only | โหมดแสดงผล (ดูรายละเอียดใน TOOLS.md) |

## 05 DaviFilm Color Separation

ปรับ Hue/Sat/Lum แยก 6 ช่วงสี

| พารามิเตอร์ | ค่าเริ่มต้น | ช่วง | คำอธิบาย |
|---|---|---|---|
| Red Hue | 0.0 | -30.0 … 30.0 | หมุน hue ของสีแดง (องศา) |
| Red Sat | 0.0 | -1.0 … 1.0 | ความอิ่มสีแดง |
| Red Lum | 0.0 | -1.0 … 1.0 | ความสว่างสีแดง (stop) |
| Yellow Skin Hue | 0.0 | -30.0 … 30.0 | หมุน hue ของสีเหลือง/ผิว (องศา) |
| Yellow Skin Sat | 0.0 | -1.0 … 1.0 | ความอิ่มสีเหลือง/ผิว |
| Yellow Skin Lum | 0.0 | -1.0 … 1.0 | ความสว่างสีเหลือง/ผิว (stop) |
| Green Hue | 0.0 | -30.0 … 30.0 | หมุน hue ของสีเขียว (องศา) |
| Green Sat | 0.0 | -1.0 … 1.0 | ความอิ่มสีเขียว |
| Green Lum | 0.0 | -1.0 … 1.0 | ความสว่างสีเขียว (stop) |
| Cyan Hue | 0.0 | -30.0 … 30.0 | หมุน hue ของสีฟ้า (องศา) |
| Cyan Sat | 0.0 | -1.0 … 1.0 | ความอิ่มสีฟ้า |
| Cyan Lum | 0.0 | -1.0 … 1.0 | ความสว่างสีฟ้า (stop) |
| Blue Hue | 0.0 | -30.0 … 30.0 | หมุน hue ของสีน้ำเงิน (องศา) |
| Blue Sat | 0.0 | -1.0 … 1.0 | ความอิ่มสีน้ำเงิน |
| Blue Lum | 0.0 | -1.0 … 1.0 | ความสว่างสีน้ำเงิน (stop) |
| Magenta Hue | 0.0 | -30.0 … 30.0 | หมุน hue ของสีม่วง (องศา) |
| Magenta Sat | 0.0 | -1.0 … 1.0 | ความอิ่มสีม่วง |
| Magenta Lum | 0.0 | -1.0 … 1.0 | ความสว่างสีม่วง (stop) |
| Global Saturation | 1.0 | 0.0 … 2.0 | ความอิ่มสีรวม |

## 06 DaviFilm Tone

ทำโทน: split toning, fade, saturation, vibrance, density

| พารามิเตอร์ | ค่าเริ่มต้น | ช่วง | คำอธิบาย |
|---|---|---|---|
| Shadow Hue | 190.0 | 0.0 … 360.0 | สีของเงา (องศา) |
| Shadow Amount | 0.0 | 0.0 … 1.0 | ความแรงสีในเงา |
| Midtone Hue | 30.0 | 0.0 … 360.0 | สีของ mid-tone |
| Midtone Amount | 0.0 | 0.0 … 1.0 | ความแรงสี mid-tone |
| Highlight Hue | 35.0 | 0.0 … 360.0 | สีของ highlight |
| Highlight Amount | 0.0 | 0.0 … 1.0 | ความแรงสี highlight |
| Balance | 0.0 | -1.0 … 1.0 | เลื่อนจุดแบ่งเงา/สว่าง |
| Fade Matte Blacks | 0.0 | 0.0 … 1.0 | ยกดำแบบ matte (ฟิล์มเก่า) |
| Saturation | 1.0 | 0.0 … 2.0 | ความอิ่มสี |
| Vibrance | 0.0 | -1.0 … 1.0 | Vibrance: เพิ่มสีเฉพาะส่วนที่สียังจืด |
| Color Density | 0.0 | 0.0 … 1.0 | Color density: สีอิ่มจะเข้มลงแบบฟิล์ม |

## 07 DaviFilm FilmLook

จำลองฟิล์ม + halation + bloom + grain + โหมดดูผล

| พารามิเตอร์ | ค่าเริ่มต้น | ช่วง | คำอธิบาย |
|---|---|---|---|
| Film Stock | DV-250D Daylight | Clean Neutral · DV-250D Daylight · DV-500T Tungsten Cine · DV-400 Portrait · DV-200 Golden · DV-100 Slide · DV-800 Night · Bleach Bypass · Cross Process · DV-400 Mono BW | ชนิดฟิล์ม |
| Look Strength | 1.0 | 0.0 … 1.0 | ความแรงของ look (0 = ไม่ใส่) |
| Film Exposure | 0.0 | -3.0 … 3.0 | ปรับแสง หน่วย stop (+1 = สว่างขึ้น 2 เท่า) |
| Film Contrast | 1.0 | 0.5 … 1.5 | คอนทราสต์ (1 = ไม่เปลี่ยน) |
| Film Saturation | 1.0 | 0.0 … 2.0 | ความอิ่มสี |
| Printer Warmth | 0.0 | -1.0 … 1.0 | แสงพิมพ์: + อุ่น, − เย็น |
| Halation Amount | 0.35 | 0.0 … 2.0 | ความแรง halation (แสงเรืองสีแดง-ส้มรอบจุดสว่าง) |
| Halation Radius | 1.2 | 0.1 … 5.0 | รัศมี halation (% ความกว้างภาพ) |
| Halation Threshold Stops | 2.0 | -1.0 … 6.0 | ความสว่างขั้นต่ำที่เกิด halation (stop เหนือเทา 18%) |
| Halation Hue | 12.0 | -30.0 … 60.0 | สีของ halation (0 = แดง, 30 = ส้ม) |
| Bloom Amount | 0.0 | 0.0 … 2.0 | ความแรง bloom (แสงฟุ้งสีขาว) |
| Bloom Radius | 3.0 | 0.2 … 10.0 | รัศมี bloom (% ความกว้าง) |
| Bloom Threshold Stops | 2.5 | -1.0 … 6.0 | ความสว่างขั้นต่ำของ bloom (stop) |
| Grain Amount | 0.35 | 0.0 … 2.0 | ปริมาณเกรน |
| Grain Size | 1.4 | 0.5 … 6.0 | ขนาดเม็ดเกรน (pixel) |
| Grain Color | 0.3 | 0.0 … 1.0 | เกรนสี (0 = ขาวดำ, 1 = สีล้วน) |
| Grain Shadow Bias | 0.0 | -1.0 … 1.0 | เน้นเกรนในเงา (+) หรือ mid (−) |
| Grain Seed | 0 | 0 … 10000 | รูปแบบสุ่มของเกรน (DCTL: keyframe เพื่อให้เกรนเคลื่อนไหว) |
| View | Final | Final · Split Before-After · Halation Only · Bloom Only · Grain Only · Grain Test Card · Difference · Halation Mask · Look Without Effects | โหมดแสดงผล (ดูรายละเอียดใน TOOLS.md) |
| Split Position | 0.5 | 0.0 … 1.0 | ตำแหน่งเส้นแบ่ง before/after |
| View Boost | 2.0 | 1.0 … 10.0 | ขยายความแรงในโหมดดูผล |

## 08 DaviFilm Output

คืนจาก log เป็นสีปกติ: tone mapping + gamut mapping + encode ตามจอ

| พารามิเตอร์ | ค่าเริ่มต้น | ช่วง | คำอธิบาย |
|---|---|---|---|
| Display | Rec.709 Gamma 2.4 | Rec.709 Gamma 2.4 · sRGB · Rec.709 Gamma 2.2 · P3-D65 Gamma 2.6 · Display P3 · Rec.2020 Gamma 2.4 | จอ/มาตรฐานปลายทาง |
| Tone Curve | Filmic Neutral | Filmic Neutral · Print Soft · Print Contrast · Print Warm Cine · Print Cool Cine · Linear Clip | เส้นโค้งโทน (print curve) |
| Contrast | 1.0 | 0.6 … 1.6 | คอนทราสต์ (1 = ไม่เปลี่ยน) |
| Mid Grey Level | 42.0 | 25.0 … 60.0 | ระดับเทา 18% บนจอ (%) |
| Black Toe | 0.008 | 0.0 … 0.05 | ความนุ่มของดำ |
| White Point Stops | 6.5 | 3.0 … 10.0 | กี่ stop เหนือเทา 18% ถึงจะเป็นขาวสุด |
| Saturation | 1.0 | 0.0 … 2.0 | ความอิ่มสี |
| Hue Preserve | 0.25 | 0.0 … 1.0 | รักษา hue ของสีสว่างจัด (0 = แบบฟิล์ม, 1 = รักษาสีเดิม) |
| Gamut Compress | 1.0 | 0.0 … 1.0 | บีบสีที่เกินขอบเขตจอ |

## 09 DaviFilm Inspector

เครื่องมือดูภาพ: false color, greyscale, zebra, clipping (ปิดก่อน render)

| พารามิเตอร์ | ค่าเริ่มต้น | ช่วง | คำอธิบาย |
|---|---|---|---|
| View | False Color IRE | Off · False Color IRE · False Color Stops · Greyscale Luma · Greyscale Zones · Zebra · Clipping Check · Red Channel · Green Channel · Blue Channel · Saturation Map | Per Channel = แบบฟิล์ม (คอนทราสต์เพิ่มสีด้วย) / Luminance = ไม่เปลี่ยนความอิ่มสี |
| Source Signal | Display Rec.709 | Display Rec.709 · DaVinci Intermediate | สัญญาณที่เข้ามา: Display (หลัง node 08) หรือ DaVinci Intermediate (ก่อน node 08) |
| Show Legend | เปิด | เปิด/ปิด | แสดงแถบคำอธิบายสีด้านล่าง |
| Zebra High IRE | 95.0 | 50.0 … 100.0 | zebra แดง: เกิน IRE นี้ |
| Zebra Low IRE | 3.0 | 0.0 … 20.0 | zebra ฟ้า: ต่ำกว่า IRE นี้ |
| Split Original | 0.0 | 0.0 … 1.0 | ตำแหน่งเส้นแบ่ง before/after |

## DaviFilm Grain

Film grain แยกเดี่ยว (เข้า-ออก DWG/DI)

| พารามิเตอร์ | ค่าเริ่มต้น | ช่วง | คำอธิบาย |
|---|---|---|---|
| Grain Amount | 0.5 | 0.0 … 3.0 | ปริมาณเกรน |
| Grain Size | 1.4 | 0.5 … 6.0 | ขนาดเม็ดเกรน (pixel) |
| Grain Color | 0.3 | 0.0 … 1.0 | เกรนสี (0 = ขาวดำ, 1 = สีล้วน) |
| Shadow Bias | 0.0 | -1.0 … 1.0 | เน้นเกรนในเงา (+) หรือ mid (−) |
| Seed | 0 | 0 … 10000 | รูปแบบสุ่มของเกรน (DCTL: keyframe เพื่อให้เกรนเคลื่อนไหว) |
| View | Final | Final · Split Before-After · Grain Only · Grain Test Card | โหมดแสดงผล (ดูรายละเอียดใน TOOLS.md) |
| Split Position | 0.5 | 0.0 … 1.0 | ตำแหน่งเส้นแบ่ง before/after |
| View Boost | 2.0 | 1.0 … 10.0 | ขยายความแรงในโหมดดูผล |

## DaviFilm Halation

Halation + bloom แยกเดี่ยว (เข้า-ออก DWG/DI)

| พารามิเตอร์ | ค่าเริ่มต้น | ช่วง | คำอธิบาย |
|---|---|---|---|
| Halation Amount | 0.5 | 0.0 … 3.0 | ความแรง halation (แสงเรืองสีแดง-ส้มรอบจุดสว่าง) |
| Halation Radius | 1.2 | 0.1 … 5.0 | รัศมี halation (% ความกว้างภาพ) |
| Threshold Stops | 2.0 | -1.0 … 6.0 | ความสว่างขั้นต่ำที่เกิด halation (stop เหนือเทา 18%) |
| Halation Hue | 12.0 | -30.0 … 60.0 | สีของ halation (0 = แดง, 30 = ส้ม) |
| Halation Saturation | 1.0 | 0.0 … 1.5 | ความอิ่มสีของ halation |
| Bloom Amount | 0.0 | 0.0 … 2.0 | ความแรง bloom (แสงฟุ้งสีขาว) |
| Bloom Radius | 3.0 | 0.2 … 10.0 | รัศมี bloom (% ความกว้าง) |
| View | Final | Final · Split Before-After · Halation Only · Threshold Mask · Difference | โหมดแสดงผล (ดูรายละเอียดใน TOOLS.md) |
| Split Position | 0.5 | 0.0 … 1.0 | ตำแหน่งเส้นแบ่ง before/after |
| View Boost | 2.0 | 1.0 … 10.0 | ขยายความแรงในโหมดดูผล |

## DaviFilm RapidGrade

ทุกอย่างใน node เดียว: กล้อง Log → film look → จอ

| พารามิเตอร์ | ค่าเริ่มต้น | ช่วง | คำอธิบาย |
|---|---|---|---|
| Camera Log | ARRI LogC3 - AWG3 | DaVinci Intermediate - DWG · ARRI LogC3 - AWG3 · ARRI LogC4 - AWG4 · Sony S-Log3 - S-Gamut3.Cine · Sony S-Log3 - S-Gamut3 · Panasonic V-Log - V-Gamut · Canon Log3 - Cinema Gamut · Fujifilm F-Log - F-Gamut · Fujifilm F-Log2 - F-Gamut · Apple Log - Rec.2020 · Nikon N-Log - Rec.2020 · Blackmagic Film Gen5 · RED Log3G10 - RWG · Rec.709 - Video | โปรไฟล์ Log + gamut ของกล้อง |
| Exposure Stops | 0.0 | -4.0 … 4.0 | ปรับแสง หน่วย stop (+1 = สว่างขึ้น 2 เท่า) |
| Temperature Warm | 0.0 | -100.0 … 100.0 | อุณหภูมิสี: + อุ่นขึ้น (ส้ม), − เย็นลง (ฟ้า) |
| Tint Magenta | 0.0 | -100.0 … 100.0 | Tint: + ม่วงแดง, − เขียว |
| Contrast | 1.0 | 0.5 … 2.0 | คอนทราสต์ (1 = ไม่เปลี่ยน) |
| Shadows Stops | 0.0 | -2.0 … 2.0 | ยก/กดช่วงมืด หน่วย stop |
| Highlights Stops | 0.0 | -2.0 … 2.0 | ยก/กดช่วงสว่าง หน่วย stop |
| Saturation | 1.0 | 0.0 … 2.0 | ความอิ่มสี |
| Film Stock | DV-250D Daylight | Clean Neutral · DV-250D Daylight · DV-500T Tungsten Cine · DV-400 Portrait · DV-200 Golden · DV-100 Slide · DV-800 Night · Bleach Bypass · Cross Process · DV-400 Mono BW | ชนิดฟิล์ม |
| Look Strength | 1.0 | 0.0 … 1.0 | ความแรงของ look (0 = ไม่ใส่) |
| Halation Amount | 0.35 | 0.0 … 2.0 | ความแรง halation (แสงเรืองสีแดง-ส้มรอบจุดสว่าง) |
| Halation Radius | 1.2 | 0.1 … 5.0 | รัศมี halation (% ความกว้างภาพ) |
| Grain Amount | 0.35 | 0.0 … 2.0 | ปริมาณเกรน |
| Grain Size | 1.4 | 0.5 … 6.0 | ขนาดเม็ดเกรน (pixel) |
| Grain Seed | 0 | 0 … 10000 | รูปแบบสุ่มของเกรน (DCTL: keyframe เพื่อให้เกรนเคลื่อนไหว) |
| Display | Rec.709 Gamma 2.4 | Rec.709 Gamma 2.4 · sRGB · Rec.709 Gamma 2.2 · P3-D65 Gamma 2.6 · Display P3 · Rec.2020 Gamma 2.4 | จอ/มาตรฐานปลายทาง |
| Print Curve | Filmic Neutral | Filmic Neutral · Print Soft · Print Contrast · Print Warm Cine · Print Cool Cine · Linear Clip | เส้นโค้งโทน (print curve) |
| View | Final | Final · Split Before-After · Halation Only · Grain Only · False Color IRE · False Color Stops · Greyscale · Zebra | โหมดแสดงผล (ดูรายละเอียดใน TOOLS.md) |
| Split Position | 0.5 | 0.0 … 1.0 | ตำแหน่งเส้นแบ่ง before/after |
