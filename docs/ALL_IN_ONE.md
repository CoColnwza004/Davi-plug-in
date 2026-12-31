# DaviFilm All-in-One — ทุกเครื่องมือในโหนดเดียว

**DaviFilm All-in-One** คือปลั๊กอิน OFX ตัวเดียวที่รวมทุกเครื่องมือของ DaviFilm ไว้ (ยกเว้น RapidGrade ซึ่งยังเป็นปลั๊กอินแยก)
ทำงานเหมือนต่อ PowerGrade ครบ 9 โหนด แต่ประมวลผลในรอบเดียว จึงเร็วกว่ามาก

```
Input (กล้อง Log) → White Balance → Contrast → RGB Mixer → Color Separation → Tone
      → ฟิล์มเนกาทีฟ + การล้าง → Halation → Bloom → Grain → Print (ฟิล์มพิมพ์ / สแกน) → จอ → View / Inspector
```

> **ใหม่ใน v1.2:** ฟิล์มจริงแยกตามยี่ห้อ 42 ตัว (Kodak, Fujifilm, CineStill, Lomography, Ilford, Harman) + 10 ตัวเดิมของ DaviFilm,
> การล้างฟิล์ม (push / pull / bleach bypass / cross ...), ฟิล์มพิมพ์ 11 แบบ พร้อม printer lights, เกรนตามขนาดฟิล์ม
> (Super 8 / 16mm / Super 16 / 35mm / 65mm / IMAX), **Look Preset** 32 แบบ และ **Node Role** สำหรับ PowerGrade
> รายชื่อฟิล์มและพรีเซ็ตทั้งหมดดูที่ [FILM_STOCKS.md](FILM_STOCKS.md)

## วิธีใช้
1. **Project Settings → Color Management** ตั้ง Color science เป็น **DaVinci YRGB** และ Timeline color space เป็น **Rec.709 Gamma 2.4**
   (คลิปต้องไม่ถูกแปลงสีมาก่อน คือ Input Color Space = ค่าตามกล้อง / ไม่มี CST)
2. หน้า **Color** → **Effects** → หมวด **DaviFilm** → ลาก **DaviFilm All-in-One** ใส่โหนด
3. ในกลุ่ม **1. Input** เลือก **Camera Log** ให้ตรงกับกล้อง (ถ้าฟุตเทจเป็นวิดีโอปกติ ให้เลือก *Rec.709 - Video*)
4. เลือก **Look Preset** (เช่น *Cinema Night - Vision3 500T + 2383*) แล้วค่อยปรับละเอียดในกลุ่ม 7 Film, 8 Print, 11 Grain
5. ปรับแต่ละกลุ่มจากบนลงล่าง กลุ่มที่ไม่ได้ใช้ปล่อยไว้ที่ค่าเริ่มต้นได้เลย (กลุ่ม 2–6 ค่าเริ่มต้นไม่เปลี่ยนภาพ)
6. ใช้ **View** เพื่อดูผลของ halation / grain หรือดู false color แล้ว**เปลี่ยนกลับเป็น Final ก่อน render**

ทุกกลุ่มมีช่อง **Enable** ให้ปิดเปิด เอาไว้เทียบก่อน/หลังเป็นส่วน ๆ ได้

## กลุ่มต่าง ๆ

| กลุ่ม | พารามิเตอร์ | ทำอะไร |
|---|---|---|
| **View / Inspector** | View, Split Position, View Boost, Show Legend, Zebra High / Low | เลือกสิ่งที่เห็นบนจอ (ดูตารางด้านล่าง) |
| **Look Preset / Node Role** | Look Preset (83 แบบ: ฟิล์ม, สไตล์หนังดัง, เทรนด์โซเชียล), Node Role | พรีเซ็ตเลือกฟิล์ม + การล้าง + print + ขนาดฟิล์ม + เกรน + halation + เกรดสี (Tone / Color Separation / Printer Lights) ให้ทีเดียว · Node Role ตั้งโหนดสำหรับ PowerGrade (ดู [powergrade/README.md](../powergrade/README.md)) |
| **1. Input** | Camera Log, Exposure Stops | ถอดรหัส Log ของกล้องเข้าพื้นที่ทำงาน DaVinci Wide Gamut / Intermediate |
| **2. White Balance** | Temperature, Tint, Red / Green / Blue Gain | สมดุลแสงขาวแบบ CAT02 (+ อุ่น, − เย็น / + ม่วง, − เขียว) |
| **3. Contrast** | Contrast, Pivot, Shadows, Highlights, Black Point, Highlight Rolloff, Contrast Mode | คอนทราสต์ใน log รอบเทา 18% |
| **4. RGB Mixer** | Red/Green/Blue from R/G/B (9 ค่า), Preserve Brightness, Offset R/G/B, Contrast R/G/B, Monochrome | แยก / ผสมช่องสี RGB |
| **5. Color Separation** | Hue / Sat / Lum ของ แดง, เหลือง-ผิว, เขียว, ฟ้า, น้ำเงิน, ม่วง + Global Saturation | ปรับสีทีละช่วงสี |
| **6. Tone** | Shadow / Midtone / Highlight Hue + Amount, Balance, Fade, Saturation, Vibrance, Color Density | ทำโทน (split toning), ดำแบบ matte |
| **7. Film Negative + Development** | **Color Science** (Physical Film v1.3 / Classic v1.2), Negative Film Stock (74 แบบ), Development (10 แบบ), Development Strength, Look Strength, Film Exposure, Film Contrast (gamma), Film Color Density, Camera Filter Warm-Cool | ฟิล์มที่ใส่กล้อง + วิธีล้าง — สี, คอนทราสต์, เกรน และ halation ของฟิล์มแต่ละตัวมาด้วยอัตโนมัติ |
| **8. Print** | Print Stock (11 แบบ + None), Print Exposure, Printer Light R/G/B, Print Contrast, Print Black Density, Print Highlight Rolloff, Print Saturation, Print Flash, **Print Process** (Normal / Bleach Bypass / ENR-CCE), **Print Silver Retention**, Toning + Amount, Print Strength | ฟิล์มพิมพ์ / การสแกน ที่เปลี่ยนเนกาทีฟเป็นภาพบนจอ (ต้องเปิด Output) |
| **9. Halation** | Amount, Radius (% ของความกว้างภาพ), Threshold (stop เหนือเทา 18%), Hue, Saturation | แสงเรืองสีแดง-ส้มรอบจุดสว่าง — ความแรงคูณตามฟิล์ม (CineStill ≈ 3 เท่า) ระยะคูณตามขนาดฟิล์ม |
| **10. Bloom** | Amount, Radius, Threshold | แสงฟุ้งสีขาวรอบจุดสว่าง (ค่าเริ่มต้นปิดไว้ = 0) |
| **11. Grain** | Amount, **Film Format**, Color, Shadow Bias, Seed, Animate Grain, **Grain Texture**, **Gate Weave**, **Exposure Flicker** | เกรนฟิล์ม: ขนาดและความแรงมาจากฟิล์ม + ขนาดฟิล์ม (Super 8 … IMAX) + ความละเอียดภาพ เปลี่ยนลายทุกเฟรมอัตโนมัติ |
| **12. Output** | Enable Output, Display, Display Curve, Output Contrast, Mid Grey Level, Black Toe, White Point, Output Saturation, Hue Preserve, Gamut Compress | คืนจาก Log เป็นสีปกติสำหรับจอ (Display Curve ใช้เมื่อ Print Stock = None) ถ้าปิด *Enable Output* โหนดจะส่งออกเป็น DaVinci Intermediate (log) |

## Color Science: Physical Film (v1.3)
ค่าเริ่มต้นของ v1.3 จำลองฟิล์มทีละขั้นแบบแล็บจริง (รายละเอียด: [FILM_SCIENCE.md](FILM_SCIENCE.md)):
เนกาทีฟ (ความไวแสง 3 ชั้น, เส้นโค้ง D-log E, inter-layer effect, สีย้อม + orange mask, การล้าง) → เครื่องพิมพ์ (แสง printer แบบ spectral, printer points) → ฟิล์มพิมพ์ / สแกน / กระดาษ / ฉายสไลด์ → จอ
โปรเจกต์เก่าที่อยากได้สีแบบ v1.2 ให้เลือก **Color Science = Classic DaviFilm (v1.2 look)**

## ปรับ Print อย่างไร
| ตัวปรับ | ผล |
|---|---|
| **Print Exposure** | ความสว่างของ print ทั้งภาพ (เหมือนปรับไฟเครื่องพิมพ์) |
| **Printer Light R / G / B** | หน่วย printer point แบบแล็บฟิล์ม: 12 point = 1 stop · R+ = แดงขึ้น (− = ฟ้า), G+ = เขียวขึ้น (− = ม่วงแดง), B+ = น้ำเงินขึ้น (− = เหลือง) |
| **Print Contrast** | ความชันของ print curve |
| **Print Black Density** | + ดำลึกขึ้น · − ดำยกแบบซีด (faded) |
| **Print Highlight Rolloff** | + ไฮไลต์นุ่มและเก็บรายละเอียดได้ยาวขึ้น · − ไฮไลต์แข็ง สว่างจัด (กลางภาพและเงาไม่เปลี่ยน) |
| **Print Saturation** | ความอิ่มสีของ print |
| **Print Flash** | pre-flash ของฟิล์มพิมพ์: ไฮไลต์นุ่มและเทาลง, สีในไฮไลต์จางลง |
| **Print Process** | Bleach Bypass / ENR-CCE ของ *ฟิล์มพิมพ์* (เก็บเงินไว้ใน print) = ดำลึกขึ้น สีน้อยลง คอนทราสต์มากขึ้น — คนละอย่างกับ Development ของเนกาทีฟ |
| **Print Silver Retention** | เก็บเงินไว้มากแค่ไหน (ENR / CCE ของแล็บจริงเก็บบางส่วน) |
| **Toning** | Sepia / Selenium / Gold / Cyanotype (เห็นชัดที่สุดกับขาวดำ) |
| **Print Strength** | 0 = เส้นโค้งจอธรรมดา · 1 = print เต็ม |

## ขาวดำ (แก้บั๊ก greyscale ใน v1.2)
เดิมเมื่อใช้ฟิล์มขาวดำหรือเปิด *Monochrome* ภาพยังมีสีปนจากเกรนสี, halation สีแดง และ curve ที่ต่างกันในแต่ละช่องสี
ตอนนี้ถ้าภาพเป็นขาวดำ (ฟิล์มขาวดำ, Monochrome หรือ print ขาวดำ) ทุกขั้นหลังจากนั้นจะเป็นกลางทั้งหมด R = G = B
ถ้าอยากได้โทนสี ให้ใช้ **Toning** ในกลุ่ม Print

## เมนู View

| View | เห็นอะไร |
|---|---|
| Final | ภาพที่เกรดเสร็จ (ใช้ตอน render) |
| Split Before-After | ซ้าย = เกรดแต่ไม่มีฟิล์ม/print/halation/grain · ขวา = ภาพจริง (เลื่อนเส้นด้วย Split Position) |
| Halation Only / Bloom Only | เฉพาะแสงที่ halation / bloom เติมเข้ามา บนพื้นดำ |
| Grain Only | เฉพาะเกรนบนพื้นเทากลาง |
| Grain Test Card | แผ่นทดสอบเกรน: −3 / 0 / +3 stop และ ramp −6..+6 stop |
| Difference (film FX) | ความต่างที่ halation + bloom + grain ทำกับภาพ (เทา = ไม่เปลี่ยน) |
| Halation Mask | จุดสว่างที่เป็นต้นกำเนิด halation |
| Look Without Halation-Bloom-Grain | สีฟิล์ม + print อย่างเดียว |
| False Color IRE / False Color Stops | ดูระดับแสง (ดูความหมายสีที่ [TOOLS.md](TOOLS.md)) — วัดจากภาพก่อนใส่ grain เพื่อไม่ให้สีกระพริบเป็นจุด |
| Greyscale Luma / Greyscale Zones | ภาพขาวดำ / แบ่งโซน 10% |
| Zebra / Clipping Check | ลายม้าลายตรงที่สว่างเกิน/มืดเกิน, เช็กช่องสีที่ clip |
| Red / Green / Blue Channel | ดูทีละช่องสี |
| Saturation Map | ความอิ่มสี (น้ำเงิน = จืด, แดง = อิ่มจัด) |

## ทำไมถึงเร็วขึ้น
* **โหนดเดียว** (Windows / Linux) ภาพจาก GPU ถูกส่งไปประมวลผลบน CPU แล้วส่งกลับแค่รอบเดียว (การต่อ 9 โหนดแยกต้องส่งไปกลับ 9 รอบ)
* ส่วนที่เป็นสีล้วน ๆ (Input → Tone, ฟิล์มเนกาทีฟ + การล้าง, Print + Output) ถูก **"อบ" เป็น 3D LUT ความละเอียด 65³** ทุกครั้งที่ปรับค่า ระหว่างเล่นวิดีโอจึงเหลือแค่การอ่าน LUT
  ส่วนที่ LUT อาจไม่แม่นพอ (เช่นสีอิ่มจัดตรงขอบ gamut) จะคำนวณด้วยสูตรจริงแทนให้อัตโนมัติ
* **Halation / Bloom** เบลอบนกริดความละเอียดต่ำ ได้ผลเหมือนกัน แต่ใช้แรงประมวลผลน้อยลงมาก
* **Grain** อ่านจาก grain plate ที่สร้างไว้ล่วงหน้า แต่ละเฟรมและแต่ละช่องสีใช้ตำแหน่งสุ่มของตัวเอง ความแรง ขนาด และการตอบสนองต่อแสงเท่ากับ DCTL
* ใช้ทุกคอร์ของ CPU ผ่าน thread pool ตัวเดียว

## เคล็ดลับให้เล่นลื่น
**บน Mac (v1.5)** ภาพอยู่บน GPU ตลอด ไม่ถูก copy ไปกลับ CPU ปลั๊กอินจึงใช้เวลาแค่ไม่กี่ ms ต่อเฟรม
(ตัวเลขที่วัดได้: [TESTING.md](TESTING.md)) **บน Windows / Linux** ปลั๊กอินยังคำนวณบน CPU

### เช็กก่อนว่าอะไรทำให้กระตุก (ใช้เวลา 10 วินาที)
All-in-One → *View* → **Performance Info (GPU - CPU, speed)** (ตัวเลือกล่างสุด) แล้วกดเล่น มุมซ้ายบนของภาพจะบอก

| ที่เห็น | แปลว่า / วิธีแก้ |
|---|---|
| `ENGINE: GPU (METAL)` และ `DAVIFILM` ไม่กี่ ms แต่ `PLAYBACK` ต่ำกว่า 24 | DaviFilm ไม่ใช่ตัวถ่วง — เป็นการถอดรหัสไฟล์วิดีโอหรือปลั๊กอินตัวอื่น: ทำ **Proxy / Optimized Media**, ปิดปลั๊กอินตัวอื่นทีละตัวเพื่อหาตัวที่หนัก (Noise Reduction, Beauty, ปลั๊กอิน AI มักหนักสุด) |
| `ENGINE: CPU (COPIED FROM GPU)` | ปิดสวิตช์ *GPU Acceleration* ไว้ → เปิดกลับ |
| `ENGINE: CPU` บน Mac | Resolve ไม่ได้ส่งภาพแบบ GPU: Preferences → System → Memory and GPU → GPU processing mode = **Metal** |
| `DAVIFILM` เกิน ~20 ms บน GPU | GPU ถูกใช้เต็มแล้ว: ลด Timeline Proxy Resolution เป็น Half หรือใช้ Color + Texture ด้านล่าง |

เสร็จแล้วเปลี่ยน *View* กลับเป็น **Final** ก่อน render (ตัวหนังสือจะติดไปในไฟล์) ส่วน *View* แบบอื่น (Split, False Color ...) ใช้ CPU จึงช้ากว่า Final

### แยกเป็นสองตัว: DaviFilm Color + DaviFilm Texture
* **DaviFilm Color (light)** — ทุกอย่างของ All-in-One ยกเว้น halation / bloom / grain ภาพเหมือน All-in-One ที่ปิดสามอย่างนั้นทุกพิกเซล เป็นตัวที่เบาที่สุด
* **DaviFilm Texture (halation + grain)** — halation, bloom, grain, gate weave สำหรับภาพที่เกรดเสร็จแล้ว ใส่ต่อจาก Color หรือปลั๊กอินเกรดสีตัวไหนก็ได้
  เลือก *Picture Format* ให้ตรงกับ Display ของไทม์ไลน์ พิกเซลที่ไม่มีเอฟเฟกต์จะไม่เปลี่ยนค่าเลย
* ปิดโหนด Texture (Ctrl/⌘ + D) ระหว่างตัดต่อหรือเกรด แล้วเปิดตอน render หรือใส่ครั้งเดียวบน **Adjustment Clip** ให้คลุมทั้งไทม์ไลน์
* เลือก *Look Preset* ชื่อเดียวกันทั้งสองตัว จะได้ชุดค่าเดียวกับ All-in-One
* ถ้าใช้ครบทุกเอฟเฟกต์ตลอดเวลา **All-in-One โหนดเดียวเบากว่า** สองโหนดรวมกันเล็กน้อย และ halation ของ All-in-One แม่นกว่า
  เพราะเห็นแสงจริงจากกล้อง (Texture ทำงานหลังเกรด แสงแฟลร์จึงต่างเล็กน้อย)

### ทั่วไป
* ใช้ **All-in-One โหนดเดียว** แทนการต่อหลายโหนด DaviFilm
* ถ้าไทม์ไลน์เป็น 4K ให้เปิด **Playback → Timeline Proxy Resolution → Half** (หรือ Quarter) ระหว่างเกรด ปลั๊กอินจะคำนวณแค่ 1/4 (หรือ 1/16) ของพิกเซล
  ตอน Deliver จะ render เต็มความละเอียดเองอัตโนมัติ
* เปิด **Playback → Render Cache → Smart** (หรือ User) แล้วคลิกขวาที่โหนดที่ใส่ปลั๊กอิน → **Node Cache → On**
  แถบสีแดงเหนือคลิปจะกลายเป็นสีน้ำเงินเมื่อ cache เสร็จ ตอนนั้นจะเล่นได้ real-time (ปรับค่าเมื่อไหร่ Resolve จะ cache ใหม่ให้เอง)
* ระหว่างปรับสี ถ้ายังไม่ต้องดู halation / grain ให้ปิด *Enable Halation* / *Enable Grain* ไว้ก่อน แล้วค่อยเปิดตอนท้าย
* ถ้าใช้ **Resolve Studio** ไฟล์ DCTL ทำงานบน GPU จึงเหมาะกับไทม์ไลน์ 4K ที่ต้องการ real-time
