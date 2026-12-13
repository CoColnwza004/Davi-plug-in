# DaviFilm All-in-One — ทุกเครื่องมือในโหนดเดียว

**DaviFilm All-in-One** คือปลั๊กอิน OFX ตัวเดียวที่รวมทุกเครื่องมือของ DaviFilm ไว้ (ยกเว้น RapidGrade ซึ่งยังเป็นปลั๊กอินแยก)
ทำงานเหมือนต่อ PowerGrade ครบ 9 โหนด แต่ประมวลผลในรอบเดียว จึงเร็วกว่ามาก

```
Input (กล้อง Log) → White Balance → Contrast → RGB Mixer → Color Separation → Tone
      → Film Stock → Halation → Bloom → Grain → Output (สีปกติ) → View / Inspector
```

## วิธีใช้
1. **Project Settings → Color Management** ตั้ง Color science เป็น **DaVinci YRGB** และ Timeline color space เป็น **Rec.709 Gamma 2.4**
   (คลิปต้องไม่ถูกแปลงสีมาก่อน คือ Input Color Space = ค่าตามกล้อง / ไม่มี CST)
2. หน้า **Color** → **Effects** → หมวด **DaviFilm** → ลาก **DaviFilm All-in-One** ใส่โหนด
3. ในกลุ่ม **1. Input** เลือก **Camera Log** ให้ตรงกับกล้อง (ถ้าฟุตเทจเป็นวิดีโอปกติ ให้เลือก *Rec.709 - Video*)
4. ปรับแต่ละกลุ่มจากบนลงล่าง กลุ่มที่ไม่ได้ใช้ปล่อยไว้ที่ค่าเริ่มต้นได้เลย (ค่าเริ่มต้นไม่เปลี่ยนภาพ)
5. ใช้ **View** เพื่อดูผลของ halation / grain หรือดู false color แล้ว**เปลี่ยนกลับเป็น Final ก่อน render**

ทุกกลุ่มมีช่อง **Enable** ให้ปิดเปิด เอาไว้เทียบก่อน/หลังเป็นส่วน ๆ ได้

## กลุ่มต่าง ๆ

| กลุ่ม | พารามิเตอร์ | ทำอะไร |
|---|---|---|
| **View / Inspector** | View, Split Position, View Boost, Show Legend, Zebra High / Low | เลือกสิ่งที่เห็นบนจอ (ดูตารางด้านล่าง) |
| **1. Input** | Camera Log, Exposure Stops | ถอดรหัส Log ของกล้องเข้าพื้นที่ทำงาน DaVinci Wide Gamut / Intermediate |
| **2. White Balance** | Temperature, Tint, Red / Green / Blue Gain | สมดุลแสงขาวแบบ CAT02 (+ อุ่น, − เย็น / + ม่วง, − เขียว) |
| **3. Contrast** | Contrast, Pivot, Shadows, Highlights, Black Point, Highlight Rolloff, Contrast Mode | คอนทราสต์ใน log รอบเทา 18% |
| **4. RGB Mixer** | Red/Green/Blue from R/G/B (9 ค่า), Preserve Brightness, Offset R/G/B, Contrast R/G/B, Monochrome | แยก / ผสมช่องสี RGB |
| **5. Color Separation** | Hue / Sat / Lum ของ แดง, เหลือง-ผิว, เขียว, ฟ้า, น้ำเงิน, ม่วง + Global Saturation | ปรับสีทีละช่วงสี |
| **6. Tone** | Shadow / Midtone / Highlight Hue + Amount, Balance, Fade, Saturation, Vibrance, Color Density | ทำโทน (split toning), ดำแบบ matte |
| **7. Film Stock** | Film Stock (10 แบบ), Look Strength, Film Exposure, Film Contrast, Film Saturation, Printer Warmth | สีฟิล์ม |
| **8. Halation** | Amount, Radius (% ของความกว้างภาพ), Threshold (stop เหนือเทา 18%), Hue, Saturation | แสงเรืองสีแดง-ส้มรอบจุดสว่าง |
| **9. Bloom** | Amount, Radius, Threshold | แสงฟุ้งสีขาวรอบจุดสว่าง (ค่าเริ่มต้นปิดไว้ = 0) |
| **10. Grain** | Amount, Size (พิกเซล), Color, Shadow Bias, Seed, Animate Grain | เกรนฟิล์ม เปลี่ยนลายทุกเฟรมอัตโนมัติ |
| **11. Output** | Enable Output, Display, Tone Curve, Output Contrast, Mid Grey Level, Black Toe, White Point, Output Saturation, Hue Preserve, Gamut Compress | คืนจาก Log เป็นสีปกติสำหรับจอ ถ้าปิด *Enable Output* โหนดจะส่งออกเป็น DaVinci Intermediate (log) เพื่อไปต่อ CST / LUT เองได้ |

## เมนู View

| View | เห็นอะไร |
|---|---|
| Final | ภาพที่เกรดเสร็จ (ใช้ตอน render) |
| Split Before-After | ซ้าย = เกรดแต่ไม่มีฟิล์ม/halation/grain · ขวา = ภาพจริง (เลื่อนเส้นด้วย Split Position) |
| Halation Only / Bloom Only | เฉพาะแสงที่ halation / bloom เติมเข้ามา บนพื้นดำ |
| Grain Only | เฉพาะเกรนบนพื้นเทากลาง |
| Grain Test Card | แผ่นทดสอบเกรน: −3 / 0 / +3 stop และ ramp −6..+6 stop |
| Difference (film FX) | ความต่างที่ halation + bloom + grain ทำกับภาพ (เทา = ไม่เปลี่ยน) |
| Halation Mask | จุดสว่างที่เป็นต้นกำเนิด halation |
| Look Without Halation-Bloom-Grain | สีฟิล์มอย่างเดียว |
| False Color IRE / False Color Stops | ดูระดับแสง (ดูความหมายสีที่ [TOOLS.md](TOOLS.md)) — วัดจากภาพก่อนใส่ grain เพื่อไม่ให้สีกระพริบเป็นจุด |
| Greyscale Luma / Greyscale Zones | ภาพขาวดำ / แบ่งโซน 10% |
| Zebra / Clipping Check | ลายม้าลายตรงที่สว่างเกิน/มืดเกิน, เช็กช่องสีที่ clip |
| Red / Green / Blue Channel | ดูทีละช่องสี |
| Saturation Map | ความอิ่มสี (น้ำเงิน = จืด, แดง = อิ่มจัด) |

## ทำไมถึงเร็วขึ้น
* **โหนดเดียว** ภาพจาก GPU ถูกส่งไปประมวลผลบน CPU แล้วส่งกลับแค่รอบเดียว (การต่อ 9 โหนดแยกต้องส่งไปกลับ 9 รอบ)
* ส่วนที่เป็นสีล้วน ๆ (Input → Tone, Film Stock, Output) ถูก **"อบ" เป็น 3D LUT ความละเอียด 65³** ทุกครั้งที่ปรับค่า ระหว่างเล่นวิดีโอจึงเหลือแค่การอ่าน LUT
  ส่วนที่ LUT อาจไม่แม่นพอ (เช่นสีอิ่มจัดตรงขอบ gamut) จะคำนวณด้วยสูตรจริงแทนให้อัตโนมัติ
* **Halation / Bloom** เบลอบนกริดความละเอียดต่ำ ได้ผลเหมือนกัน แต่ใช้แรงประมวลผลน้อยลงมาก
* **Grain** อ่านจาก grain plate ที่สร้างไว้ล่วงหน้า แต่ละเฟรมและแต่ละช่องสีใช้ตำแหน่งสุ่มของตัวเอง ความแรง ขนาด และการตอบสนองต่อแสงเท่ากับ DCTL
* ใช้ทุกคอร์ของ CPU ผ่าน thread pool ตัวเดียว

## เคล็ดลับให้เล่นลื่น
* ใช้ **All-in-One โหนดเดียว** แทนการต่อหลายโหนด DaviFilm
* ถ้าไทม์ไลน์เป็น 4K ให้เปิด **Playback → Timeline Proxy Resolution → Half** หรือใช้ Proxy / Optimized Media ตอนเกรด
* เปิด **Playback → Render Cache → Smart** แล้วคลิกขวาที่โหนด → **Node Cache → On** พอ Resolve cache เสร็จก็จะเล่น real-time
* ระหว่างปรับสี ถ้ายังไม่ต้องดู halation / grain ให้ปิด *Enable Halation* / *Enable Grain* ไว้ก่อน แล้วค่อยเปิดตอนท้าย
* ถ้าใช้ **Resolve Studio** ไฟล์ DCTL ทำงานบน GPU จึงเหมาะกับไทม์ไลน์ 4K ที่ต้องการ real-time
