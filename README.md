# DaviFilm — ชุดปลั๊กอิน Film Look สำหรับ DaVinci Resolve

ชุดเครื่องมือเกรดสีแนว film emulation (คล้ายแนวทางของ Dehancer / Filmbox / Genesis / Spektrafilm / Rapid Grade
แต่เป็นสูตรสีที่เขียนขึ้นใหม่ทั้งหมด ไม่ได้คัดลอกของใคร) มาให้ **3 รูปแบบที่ใช้สูตรสีเดียวกัน**:

| รูปแบบ | ใช้กับ | จุดเด่น |
|---|---|---|
| **OFX Plug-in** (`DaviFilm.ofx.bundle`) | Resolve **Free และ Studio** · Windows / macOS / Linux | ลากจาก Effects ได้เลย, grain เปลี่ยนทุกเฟรมอัตโนมัติ, halation blur แบบ gaussian จริง |
| **DCTL** (`dctl/DaviFilm/`) | Resolve **Studio** | ทำงานบน GPU เร็วมาก, แก้โค้ดเองได้ |
| **LUT .cube** (`luts/`) | ทุกเวอร์ชัน / ทุกโปรแกรม | เบาที่สุด (แต่ LUT ใส่ halation/grain ไม่ได้) |

### ⭐ เวอร์ชัน 1.5 — Mac: เบาลงอีกครึ่งหนึ่งบน GPU + แยกเป็นสองปลั๊กอินได้
* **ลุคปกติ (ฟิล์ม + print + halation + grain) ที่ 4K: 19.4 → 10.1 ms/เฟรม**, เปิดทุกเอฟเฟกต์ 26.8 → 12.1 ms, HD ~3 ms
  (วัดบน GPU ของเครื่อง Mac ใน CI ยังไม่ได้วัดบน M4; แค่ก๊อปภาพ 4K เฉย ๆ บนเครื่องนั้นก็ 5.8 ms แล้ว) และไม่ใช้หน่วยความจำก้อน ~100 MB ต่อเฟรม 4K อีกต่อไป
* **ใหม่ DaviFilm Color** (สี + ฟิล์ม + print ไม่มีเอฟเฟกต์เชิงพื้นที่ เบาที่สุด) และ **DaviFilm Texture** (halation + bloom + grain ใส่ต่อจากเกรดไหนก็ได้
  ปิดระหว่างตัดต่อได้) — All-in-One ยังอยู่ครบเหมือนเดิม
* **ใหม่ View → Performance Info**: บอกบนภาพว่าใช้ GPU หรือ CPU, DaviFilm ใช้กี่ ms และเล่นได้จริงกี่ fps → รู้ทันทีว่าใครเป็นตัวถ่วง
* **โหนดแยก 01–06 และ 10** รันบน GPU แล้วด้วย (เดิมบังคับให้ Resolve copy ภาพไปกลับ CPU)
* LUT cache จำได้ 60 ชุด (เดิม 40) เล่นข้ามคลิปหลายลุคไม่ต้องสร้างใหม่ · ขอบภาพของ halation/bloom เท่ากันทั้ง CPU และ GPU

### ⭐ เวอร์ชัน 1.4.2 — Mac: ประมวลผลบน GPU (Metal) เล่นลื่นแม้ใส่ปลั๊กอินอื่นด้วย
* **บน Mac (Apple Silicon M1–M4 / Intel)** DaVinci Resolve ส่งภาพให้ DaviFilm บน GPU โดยตรง: ไม่ต้อง copy ภาพจาก GPU → CPU → GPU
  ทุกเฟรม และไม่แย่ง CPU กับปลั๊กอินตัวอื่นอีกต่อไป — งานต่อพิกเซล (เกรด, halation, bloom, ฟิล์ม, เกรน, print, จอ) รันบน GPU ทั้งหมด
* ใช้กับ **All-in-One, RapidGrade, Film Look, Halation, Grain, Output** · CPU ยังสร้าง LUT เฉพาะตอนเปลี่ยนค่า (เหมือนเดิม)
* สวิตช์ใหม่ **GPU Acceleration (Metal)** ในหมวด View (เปิดไว้เป็นค่าเริ่มต้น) — ปิดเมื่ออยากได้สีที่คำนวณสูตรเต็มทุกพิกเซลบน CPU
  (ต่างกันเฉพาะสีอิ่มจัดสุดขอบ gamut ไม่กี่พิกเซล); View อื่นที่ไม่ใช่ Final (false colour, split ...) ใช้ CPU อัตโนมัติ
* ภาพเหมือนเดิม: kernel ของ GPU ถูกทดสอบเทียบกับ engine CPU ทุกครั้งที่ build (บน GPU ของ Mac จริงใน CI) · Windows / Linux เหมือน v1.4.1

### ⭐ เวอร์ชัน 1.4.1 — เบาลง เล่นลื่นขึ้น (ฟังก์ชันและสีเหมือนเดิมทุกอย่าง)
* **ต่อเฟรม**: All-in-One ค่าเริ่มต้น HD ~79 → **~55 ms** (เร็วขึ้น ~30%), 4K ~330 → ~260 ms, RapidGrade HD ~82 → ~62 ms
* **ตอนเลื่อน slider / เปลี่ยนฟิล์ม** (ต้องสร้าง LUT ใหม่): Print ~159 → **~110 ms**, Film ~121 → **~73 ms**,
  เปลี่ยนฟิล์ม ~189 → ~125 ms, เปิดคลิปเฟรมแรก ~241 → ~162 ms, โหนด 10 FilmPrint เฟรมแรก ~196 → ~102 ms
* สิ่งที่เปลี่ยน: คำนวณ spectral ของ print แบบ SIMD, LUT ตรวจความแม่นเฉพาะจุดที่จำเป็น, render ทีละขั้นต่อแถวให้ CPU
  ทำหลายพิกเซลพร้อมกัน, ตาราง encode จอแบบใหม่, เกรนอ่านหน่วยความจำน้อยลง ([รายละเอียด](docs/TESTING.md))
* ภาพเหมือนเดิม: ต่างจาก v1.4 ไม่เกิน 0.00005 (ไม่ถึง 1 ขั้นของ 10-bit), เกรนสถิติเหมือนเดิมทุกค่า, ผ่านเทสต์ครบ 224 + เทียบ DCTL

### ⭐ เวอร์ชัน 1.4 — ฟิล์มใหม่ 22 ตัว, เกรน/halation มีคาแรคเตอร์, พรีเซ็ตเกรดสี 83 แบบ
* **ฟิล์มเพิ่ม 22 ตัว (รวม 74)**: Kodak Kodachrome 64, Pro Image 100, Aerochrome III (อินฟราเรดสี) · Fujifilm Velvia 100, Natura 1600, Superia 200 ·
  **Agfa** Vista 200, Precisa CT 100, APX 100 · Lomography Redscale XR, LomoChrome Color '92, X-Pro Slide 200, Earl Grey, Potsdam Kino, Fantome Kino ·
  **Rollei** Retro 80S, Infrared 400 · **Fomapan** 100 / 400 · **Kentmere** Pan 400 · Ilford Ortho Plus 80 · CineStill BwXX ([รายละเอียด](docs/FILM_STOCKS.md))
* **เกรนแบบฟิล์มจริงแยกตามฟิล์ม**: เกรนแต่ละชั้นสีขนาดต่างกัน (ชั้นน้ำเงินหยาบสุด), T-grain เนียน vs cubic grain / Lomo จับก้อน, เกรนสีมาก-น้อยตามฟิล์ม
  + ปุ่มใหม่ **Grain Texture**, **Gate Weave** (ภาพขยับทีละเฟรมแบบฟิล์มวิ่งในกล้อง), **Exposure Flicker**
* **Halation มีคาแรคเตอร์ตามฟิล์ม**: แกนร้อนสีส้มใกล้ไฟ + หางสีแดง · CineStill / BwXX แดงและกว้างที่สุด, Portra / Gold ออกส้ม, สไลด์แคบ, ขาวดำเป็นสีเทา
* **Look Preset 83 แบบ** (เดิม 32): เพิ่ม **สไตล์หนังดัง** 19 แบบ (Teal & Orange, Desert Epic, Neon Noir, Matrix green, Fincher, Wes pastel, Wong Kar-wai neon, Barbie pink, Euphoria ...)
  และ **เทรนด์โซเชียล** 19 แบบ (Kodak Summer, Classic Chrome, Moody Teal, Clean Girl, Korean Cafe, Japanese Airy, Y2K Digicam, 90s Disposable ...) — ตั้งเกรดสีให้ด้วย

### ⭐ เวอร์ชัน 1.3 — สีฟิล์มแบบฟิล์มจริง (Physical Film)
* **Color Science ใหม่**: จำลองฟิล์มทีละขั้นแบบแล็บ — ชั้นไวแสงของเนกาทีฟ → เส้นโค้ง D-log E → inter-layer effect →
  สีย้อม + orange mask → **เครื่องพิมพ์แบบ spectral** (printer lights) → print stock → จอ ([อธิบายละเอียด](docs/FILM_SCIENCE.md))
  ฟิล์มทั้ง 52 ตัวมีเอกลักษณ์ชัดขึ้น (500T เงาฟ้าไฮไลต์อุ่น, Ektar / Velvia สีจัด, Portra นุ่ม, LomoChrome สลับสีจริง ฯลฯ)
* **Print ทำงานแบบฟิล์มจริง**: printer points (12 = 1 stop), auto timing, D-max / flash / rolloff ของ print,
  **Print Process** ใหม่: Bleach Bypass / ENR-CCE ของฟิล์มพิมพ์ + Print Silver Retention, สแกน Frontier / Noritsu แบบ spectral
* **DCTL ใหม่ `10_DaviFilm_FilmPrint`**: สีฟิล์ม v1.3 ทั้งระบบในโหนดเดียว (ฟิล์ม 52 + การล้าง + print 12 + จอ) ตรงกับ OFX
* **เร็ว**: ค่าเริ่มต้น HD ~80 ms/เฟรมเท่า v1.2.1, Print Bleach Bypass จาก ~390 → ~80 ms/เฟรม
* **ไฟล์ zip ลากใส่โฟลเดอร์ OFX เองได้** (`DaviFilm-OFX-DragIn`) + คู่มือภาษาไทย `HOW_TO_INSTALL_TH.txt`
* อยากได้สีแบบเดิม: Color Science = **Classic DaviFilm (v1.2 look)**

### ⭐ เวอร์ชัน 1.2.1 — เล่นลื่นขึ้น
* engine เร็วขึ้น: All-in-One ค่าเริ่มต้นที่ HD จาก ~95 → ~75 ms/เฟรม, 4K จาก ~400 → ~335 ms/เฟรม (เครื่องทดสอบ 4 threads รวมเวลา copy ภาพ)
  — halation, grain และพิกเซลที่ดำกว่าดำ (ค่าติดลบในฟุตเทจ log) ไม่ต้องคำนวณแบบเต็มอีกต่อไป, cache LUT ใหญ่ขึ้นสำหรับไทม์ไลน์หลายคลิป
* ภาพที่ได้เหมือนเดิม (ผ่านเทสต์ทั้ง 214 ข้อ + เทียบกับ DCTL)
* CI วัดความเร็ว engine บน Windows (MSVC) / macOS / Linux ทุกครั้งที่ build
* ถ้ายังกระตุก ดู [เคล็ดลับให้เล่นลื่น](docs/ALL_IN_ONE.md#เคล็ดลับให้เล่นลื่น) (Render Cache / Proxy)

### ⭐ ใหม่ในเวอร์ชัน 1.2 (สำหรับ macOS)
* **คลังฟิล์มแยกตามยี่ห้อ** ใน All-in-One: ฟิล์มกล้อง 42 ตัว (Kodak Vision3 / Portra / Ektar / Gold / Tri-X, Fujifilm Eterna / Pro 400H /
  Velvia, CineStill, Lomography + LomoChrome, Ilford, Harman Phoenix) + 10 ตัวเดิม — [รายชื่อทั้งหมด](docs/FILM_STOCKS.md)
* **การล้างฟิล์ม**: Push +1/+2/+3, Pull, Bleach Bypass, Silver Retention, Cross Process, Flashed
* **Print** แยกกลุ่ม: Kodak 2383 / 2393, Fuji 3513 / 3521, B&W print, สแกน Frontier / Noritsu, กระดาษอัดรูป, ฉายสไลด์
  ปรับได้ละเอียดขึ้น: Printer Lights R/G/B (หน่วย printer point), Print Exposure, Contrast, Black Density, Highlight Rolloff,
  Saturation, Flash, Toning (Sepia / Selenium / Gold / Cyanotype), Print Strength
* **เกรนตามขนาดฟิล์ม** (เลือกแทน slider): Super 8 · 16mm · Super 16 · 35mm · 35mm Stills · 65mm · IMAX — ขนาด/ความแรงตามฟิล์มจริง
* **Look Preset 32 แบบ** ลุคหนังและฟิล์มยอดนิยม เลือกทีเดียวได้ทั้งชุด
* **PowerGrade ใหม่** สำหรับ All-in-One + ตัวเลือก **Node Role** ตั้งโหนดให้ในคลิกเดียว ([คู่มือ](powergrade/README.md))
* **แก้บั๊ก greyscale**: ฟิล์มขาวดำ / Monochrome / print ขาวดำ เป็นกลาง R = G = B จริงแล้ว (เดิมมีเกรนสีและสีปน)
* **แก้ crash** ตอนเปิด timeline ที่ full resolution บน Mac (v1.1.1)

### ⭐ เวอร์ชัน 1.1
* **DaviFilm All-in-One** — ทุกเครื่องมือรวมอยู่ใน **ปลั๊กอินตัวเดียว** (ยกเว้น RapidGrade ที่ยังแยกไว้):
  Input · White Balance · Contrast · RGB Mixer · Color Separation · Tone · Film Stock · Halation · Bloom · Grain · Output
  · False color / Greyscale / Zebra / ดูผล Halation-Grain — แต่ละกลุ่มเปิดปิดได้ ([คู่มือ All-in-One](docs/ALL_IN_ONE.md))
* **เร็วขึ้นมาก** — All-in-One เร็วกว่าการต่อโหนดแยกแบบเดิมประมาณ **7 เท่า** และ RapidGrade เร็วขึ้นประมาณ **4 เท่า**
  (ตัวเลขทดสอบดูที่ [docs/TESTING.md](docs/TESTING.md))
* **ทดสอบทุกเครื่องมือ** ด้วย OFX host จริงทั้งบน Linux และ Mac (Apple Silicon): ตรวจว่าแต่ละปุ่มทำงานถูกต้อง
  ไม่ใช่แค่รันผ่าน ([รายการทดสอบ](docs/TESTING.md))
* แก้บั๊ก: False Color Stops ในส่วนมืดมากเพี้ยนไปราว 1 stop, Halation Threshold ที่ตั้งสูงกลับให้ halation มากขึ้นเมื่อเจอแสงจ้ามาก

ใน Effects ของ Resolve จะเห็น 2 หมวด
* **DaviFilm** → `DaviFilm All-in-One`, `DaviFilm Color`, `DaviFilm Texture` และ `DaviFilm RapidGrade`
* **DaviFilm Nodes** → โหนดแยก 01–09, Grain, Halation (สำหรับคนที่อยากต่อ PowerGrade ทีละโหนด)

และมี **PowerGrade** (ชุด node สำเร็จ) ที่แปลงภาพ **Log → สีปกติ** พร้อม node แยกหน้าที่:

![node tree](docs/images/node_tree.png)

```
01 INPUT ─ 02 WHITE BALANCE ─ 03 CONTRAST ─ 04 RGB MIXER ─ 05 COLOR SEPARATION ─ 06 TONE ─ 07 FILM LOOK ─ 08 OUTPUT ─ 09 INSPECTOR
 กล้อง Log    อุณหภูมิ/Tint      คอนทราสต์       แยก RGB        แยกสี 6 แกน (HSL)     ทำโทน     ฟิล์ม+halation+grain  คืนเป็นสีปกติ   false color
```

---

## สิ่งที่มีในชุดนี้

### 1. Node สำหรับ PowerGrade (ทั้ง OFX และ DCTL)
| Node | หน้าที่ |
|---|---|
| **01 Input** | ถอดรหัสสี Log ของกล้อง → พื้นที่ทำงาน DaVinci Wide Gamut / Intermediate รองรับ ARRI LogC3/LogC4, Sony S-Log3 (SGamut3 / SGamut3.Cine), Panasonic V-Log, Canon Log3, Fujifilm F-Log / F-Log2, Apple Log, Nikon N-Log, Blackmagic Film Gen5, RED Log3G10, DaVinci Intermediate และ **Rec.709 (ฟุตเทจธรรมดา)** |
| **02 White Balance** | Temperature / Tint แบบ chromatic adaptation จริง (CAT02 ตามเส้น Planckian) + Exposure + RGB gain |
| **03 Contrast** | คอนทราสต์ในโดเมน log รอบ pivot (ค่าเริ่ม = เทา 18%), Shadows/Highlights (หน่วย stop), Black point, Highlight roll-off, โหมด Per-channel (แบบฟิล์ม) หรือ Luminance only |
| **04 RGB Mixer** | Channel mixer 3×3 ในแสงเชิงเส้น, Offset / Contrast แยก R G B, Monochrome mix, **ดูทีละช่อง R/G/B** |
| **05 Color Separation** | ปรับ Hue / Sat / Lum แยก 6 สี (แดง, เหลือง-ผิว, เขียว, ฟ้า, น้ำเงิน, ม่วง) |
| **06 Tone** | Split toning (Shadow / Mid / Highlight hue + amount), Balance, Fade (ดำแบบ matte), Saturation, Vibrance, Color density |
| **07 Film Look** | จำลองฟิล์มเนกาทีฟ 10 แบบ + **Halation + Bloom + Grain** + เมนู **View** สำหรับดูผลของแต่ละเอฟเฟกต์ |
| **08 Output** | **คืนจาก Log เป็นสีปกติ**: filmic tone mapping + gamut mapping → Rec.709 2.4 / sRGB / Rec.709 2.2 / P3-D65 / Display P3 / Rec.2020, มี print curve 5 แบบ |
| **09 Inspector** | เครื่องมือดูภาพ: False color (IRE / Stops), Greyscale, Zones, Zebra, Clipping, ดูทีละช่องสี, Saturation map + แถบ legend |

### 2. เครื่องมือเสริม
* **DaviFilm Rapid Grade** — ทุกอย่างใน node เดียว: กล้อง Log → WB → contrast → film stock → halation → grain → Rec.709 พร้อมโหมดดู false color / greyscale / zebra / halation only / grain only / split
* **DaviFilm Halation** — halation + bloom แยกเดี่ยว พร้อม View: Split, Halation Only, Threshold Mask, Difference
* **DaviFilm Grain** — film grain แยกเดี่ยว พร้อม View: Split, Grain Only, **Grain Test Card**

### 3. ดูว่า Halation / Grain ส่งผลกับภาพยังไง
ใน node **07 Film Look** (และ Halation / Grain / Rapid Grade) เลือกเมนู **View**:

| View | เห็นอะไร |
|---|---|
| Split Before-After | ครึ่งซ้ายต้นฉบับ ครึ่งขวาผลลัพธ์ (เลื่อนเส้นด้วย *Split Position*) |
| Halation Only | เฉพาะแสงเรืองสีแดง-ส้มที่ halation เติมเข้าไป บนพื้นดำ |
| Bloom Only | เฉพาะแสงฟุ้งที่ bloom เติม |
| Grain Only | เฉพาะลายเกรนบนพื้นเทากลาง (ขยายได้ด้วย *View Boost*) |
| Grain Test Card | แผ่นทดสอบ: เทา -3 / 0 / +3 stop และ ramp -6..+6 stop เห็นว่าเกรนหนักแค่ไหนในแต่ละช่วงแสง |
| Difference | ภาพความต่างระหว่าง "ใส่เอฟเฟกต์" กับ "ไม่ใส่" (ขยายด้วย View Boost) |
| Halation Mask | บริเวณที่สว่างเกิน threshold ซึ่งจะเกิด halation |
| Look Without Effects | สีฟิล์มอย่างเดียว ไม่มี halation/bloom/grain |

| | |
|---|---|
| ![split](docs/images/07_view_split_before_after.jpg) | ![halation only](docs/images/07_view_halation_only.jpg) |
| ![grain card](docs/images/07_view_grain_test_card.jpg) | ![difference](docs/images/07_view_difference.jpg) |

### 4. False color / Greyscale
| | |
|---|---|
| ![false color IRE](docs/images/09_inspector_false_color_ire.jpg) | ![false color stops](docs/images/09_inspector_false_color_stops.jpg) |
| ![greyscale](docs/images/09_inspector_greyscale_luma.jpg) | ![zebra](docs/images/09_inspector_zebra.jpg) |

ความหมายของสีดูได้ที่ [docs/TOOLS.md](docs/TOOLS.md)

### 5. Film stock (สูตรของ DaviFilm เอง)
Clean Neutral · DV-250D Daylight · DV-500T Tungsten Cine · DV-400 Portrait · DV-200 Golden · DV-100 Slide · DV-800 Night · Bleach Bypass · Cross Process · DV-400 Mono BW

| | | |
|---|---|---|
| ![](docs/images/07_film_dv_250d_daylight.jpg) | ![](docs/images/07_film_dv_500t_tungsten.jpg) | ![](docs/images/07_film_dv_400_portrait.jpg) |
| ![](docs/images/07_film_dv_200_golden.jpg) | ![](docs/images/07_film_dv_100_slide.jpg) | ![](docs/images/07_film_bleach_bypass.jpg) |

---

## การติดตั้ง

### ดาวน์โหลด
ไปที่แท็บ **Actions** ของ repo นี้ → เลือก run ล่าสุดของ *Build DaviFilm* → ดาวน์โหลด artifact **DaviFilm-package**
(หรือหน้า **Releases** ถ้ามีการ tag เวอร์ชัน) ข้างในจะมีตัวติดตั้ง `DaviFilm-Mac.dmg`, `Install_DaviFilm_Windows.bat`,
`install_linux.sh` และโฟลเดอร์ `OFX/`, `DCTL_DaviFilm/`, `LUTs/`, `PowerGrade/`, `docs/`

### ⭐ แบบง่ายที่สุด — ตัวติดตั้งดับเบิลคลิก (ลง OFX + DCTL + LUT ให้ครบ)
ปิด DaVinci Resolve ก่อน แล้ว:

| ระบบ | ทำอะไร |
|---|---|
| **macOS** | เปิด **`DaviFilm-Mac.dmg`** → ดับเบิลคลิก **Install DaviFilm** → ใส่รหัสผ่านเครื่อง → เสร็จ — ถ้าขึ้นว่าเปิดไม่ได้ / "ไม่ทราบผู้พัฒนา" ไปที่ System Settings → Privacy & Security → **Open Anyway** แล้วดับเบิลคลิกอีกครั้ง |
| **Windows** | แตก zip ก่อน (คลิกขวา → Extract All) → ดับเบิลคลิก **`Install_DaviFilm_Windows.bat`** → กด Yes ตอนถามสิทธิ์ Admin (ถ้าขึ้น "Windows protected your PC" กด More info → Run anyway) |
| **Linux** | `bash install_linux.sh` |

เสร็จแล้วเปิด Resolve → หน้า Color → Effects → หมวด **DaviFilm**

### A. OFX Plug-in แบบคัดลอกเอง (ใช้ได้ทั้ง Resolve Free และ Studio)
ดาวน์โหลด **`DaviFilm-OFX-DragIn`** (มีโฟลเดอร์ Mac / Windows / Linux + คู่มือ `HOW_TO_INSTALL_TH.txt` ทีละขั้น)
ปิด Resolve แล้วคัดลอกโฟลเดอร์ `DaviFilm.ofx.bundle` ของระบบตัวเองทั้งโฟลเดอร์ไปที่:

| OS | ตำแหน่ง |
|---|---|
| Windows | `C:\Program Files\Common Files\OFX\Plugins\` |
| macOS | `/Library/OFX/Plugins/` |
| Linux | `/usr/OFX/Plugins/` |

เปิด Resolve → หน้า **Color** → แผง **Effects** → หมวด **DaviFilm** → ลาก effect ลงบน node

> macOS: ถ้าขึ้นว่าไฟล์ไม่ได้รับอนุญาต ให้รัน `sudo xattr -dr com.apple.quarantine /Library/OFX/Plugins/DaviFilm.ofx.bundle`

### B. DCTL (Resolve Studio)
1. Resolve → **Project Settings → Color Management → Lookup Tables → Open LUT Folder**
2. คัดลอกโฟลเดอร์ `DaviFilm` (ทั้งโฟลเดอร์ ต้องมี `DaviFilm_Core.h` อยู่ด้วย) ไปไว้ในโฟลเดอร์นั้น
3. กด **Update Lists** (หรือเปิด Resolve ใหม่)
4. หน้า Color → Effects → **ResolveFX Color → DCTL** → ลากลง node → ช่อง *DCTL List* เลือก `DaviFilm/…`
   (ต้องใช้ผ่าน effect "DCTL" เท่านั้นถึงจะมี slider ให้ปรับ — ถ้าใส่แบบ LUT จะได้ค่า default)
5. สีฟิล์ม v1.3 ในโหนดเดียว: `01_DaviFilm_Input` (โหนดแรก เลือกกล้อง) → โหนดแก้สีของ Resolve → **`10_DaviFilm_FilmPrint`** (โหนดสุดท้าย)
   — เลือก Film Stock, Development, Print Stock, Printer Lights ได้เหมือน OFX (ลาก DCTL จากแผง LUTs ใส่ node ได้เลยถ้าใช้ค่าเริ่มต้น)

### C. LUT (.cube)
คัดลอกโฟลเดอร์ใน `LUTs/` ไปไว้ใน LUT folder เหมือนข้อ B แล้วคลิกขวาที่ node → LUT
* `1_Camera_to_Rec709` — LUT แปลง Log → Rec.709 สำเร็จ (ใส่ node เดียวจบ)
* `2_Film_Looks_DWG_DI` — สีฟิล์ม (เข้า-ออก DaVinci Intermediate)
* `3_Output_DWG_DI_to_Display` — Output transform
* `4_Complete_Looks_DWG_DI_to_Rec709` — ฟิล์ม + output ใน LUT เดียว

---

## เริ่มใช้งานเร็ว ๆ (All-in-One — แนะนำ)
1. Project Settings → Color Management → Color science **DaVinci YRGB**, Timeline color space **Rec.709 Gamma 2.4**
2. หน้า Color → Effects → หมวด **DaviFilm** → ลาก **DaviFilm All-in-One** ลงโหนดเดียว
3. กลุ่ม **1. Input** เลือก *Camera Log* ให้ตรงกล้อง → ภาพเปลี่ยนจาก Log เป็นสีปกติทันที
4. ปรับ White Balance / Contrast / Tone → เลือก *Film Stock* → ปรับ Halation / Grain
5. ใช้ *View* ดู False Color, Halation Only, Grain Only ฯลฯ แล้วเปลี่ยนกลับเป็น *Final* ก่อน render

รายละเอียดทุกปุ่ม: **[docs/ALL_IN_ONE.md](docs/ALL_IN_ONE.md)**

## เริ่มใช้งานเร็ว ๆ (Rapid Grade)
1. Project Settings → Color Management → Color science **DaVinci YRGB**, Timeline color space **Rec.709 Gamma 2.4**
2. ใส่ **DaviFilm Rapid Grade** บน node แรก → เลือก *Camera Log* ให้ตรงกล้อง
3. ปรับ Exposure / Temperature / Contrast → เลือก *Film Stock* → ปรับ Halation / Grain
4. เปลี่ยน *View* เป็น False Color เพื่อเช็กแสง แล้วกลับเป็น *Final* ก่อน render

## สร้าง PowerGrade แบบครบ
ดูขั้นตอนเต็มที่ **[powergrade/README.md](powergrade/README.md)** (ทำครั้งเดียว ~3 นาที แล้วบันทึกเป็น PowerGrade ใช้ได้ทุกโปรเจกต์)

คู่มือพารามิเตอร์ทุก node: **[docs/NODES.md](docs/NODES.md)** · เครื่องมือดูภาพ: **[docs/TOOLS.md](docs/TOOLS.md)**

---

## ข้อจำกัดที่ควรรู้
* **DCTL ไม่มีตัวนับเฟรม** → grain ใน DCTL จะนิ่ง ถ้าต้องการ grain เคลื่อนไหวให้ keyframe ค่า *Grain Seed* หรือใช้เวอร์ชัน **OFX** (เคลื่อนไหวเองอัตโนมัติ, ปิดได้ที่ *Animate Grain*)
* DCTL ใช้การสุ่มตัวอย่างแบบ spiral สำหรับ halation (เร็วบน GPU) ส่วน OFX ใช้ gaussian blur จริง ผลใกล้เคียงกันมาก (ทดสอบแล้วต่างเฉลี่ย < 0.1%)
* OFX ใช้ **GPU (Metal) บน Mac** และ **CPU ทุกคอร์บน Windows / Linux** (เครื่องทดสอบ 4 คอร์: HD ~55 ms/เฟรม, 4K ~260 ms/เฟรม)
  ถ้าเล่นไม่ลื่นให้ดู [เคล็ดลับ](docs/ALL_IN_ONE.md#เคล็ดลับให้เล่นลื่น)
* OFX สร้าง grain จาก grain plate ที่เตรียมไว้ล่วงหน้า (เร็ว) ส่วน DCTL สุ่มใหม่ทุกพิกเซล ทั้งสองแบบมีความแรงและขนาดเกรนเท่ากัน แต่ลายสุ่มไม่ซ้ำกัน
* LUT ใส่ halation / bloom / grain ไม่ได้ (เป็นเอฟเฟกต์เชิงพื้นที่)
* Inspector (node 09) และ View ต่าง ๆ เป็นเครื่องมือดูภาพ — **ปิดหรือเปลี่ยนเป็น Final ก่อน render**
* ชื่อ film stock เป็นชื่อของ DaviFilm เอง ไม่ได้อ้างอิงหรือคัดลอกสูตรของผลิตภัณฑ์ใด

---

## English summary
DaviFilm is an original film-emulation toolkit for DaVinci Resolve, shipped as an **OFX plug-in** (Free + Studio, Win/macOS/Linux),
**DCTLs** (Studio, GPU) and **.cube LUTs**. All three come from one colour engine (`dctl/DaviFilm/DaviFilm_Core.h`): the OFX is generated
from the DCTL sources. It contains a 9-node PowerGrade (Input → White Balance → Contrast →
RGB Mixer → Colour Separation → Tone → Film Look → Output → Inspector), a one-node *Rapid Grade*, stand-alone Halation and Grain,
false colour / greyscale / zebra tools and analysis views that isolate halation and grain.

**v1.1:** *DaviFilm All-in-One* puts every tool (except RapidGrade) in one OFX node. The OFX now runs on a dedicated CPU engine
(`ofx/src/df_engine.h`): colour stages are baked into 65³ 3D LUTs on parameter change (cells where a LUT would be inaccurate are
evaluated exactly), halation/bloom are blurred on a reduced grid, grain is read from pre-rendered seamless grain plates, and all
work runs on one persistent thread pool. About 7x faster than the old node chain. `tests/test_tools.py` checks what every
tool does (≈150 checks + a min/max sweep of every parameter of every plug-in) through a real OFX host, on Linux and Apple Silicon.

## Build from source
```bash
cmake -S ofx -B build -DCMAKE_BUILD_TYPE=Release      # downloads the OpenFX SDK automatically
```
```bash
cmake --build build --config Release                   # -> build/bundle/DaviFilm.ofx.bundle
```
```bash
tools/make_luts.sh                                     # regenerate luts/*.cube
```
```bash
python3 tests/run_tests.py                             # lint + DCTL harness + colour checks (+ OFX host test)
```
```bash
python3 tests/test_tools.py                            # every tool / parameter / view through the OFX test host
```
Needs CMake ≥ 3.16, a C++14 compiler and Python 3 (numpy, pillow for the tests). macOS universal: add
`-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"`. CI (`.github/workflows/build.yml`) builds all three platforms, runs the tests,
and packages `DaviFilm.zip`.

### Repository layout
```
dctl/DaviFilm/       DCTL nodes + DaviFilm_Core.h (the colour engine)
ofx/                 OFX plug-in (CMake): DaviFilmAllInOne.cpp, df_engine.h (fast CPU engine), df_fast.h (LUT, blur, threads),
                     src/dctl_compat.h makes DCTL code compile as C++
tools/               gen_ofx_nodes.py (DCTL -> OFX), make_luts.cpp, draw_node_tree.py
installers/          double-click installers (Windows .bat, macOS .dmg builder, Linux .sh)
tests/               DCTL harness, OFX test host, run_tests.py, test_tools.py, preview renderer
powergrade/          PowerGrade build guide + node diagram
docs/                parameter reference, tool guide, preview images
```
