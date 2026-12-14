# DaviFilm PowerGrade

มี 3 แบบ:
* **แบบ A — All-in-One PowerGrade (แนะนำ)** ใช้ DaviFilm All-in-One 2 โหนด คั่นด้วยเครื่องมือของ Resolve
* **แบบ C — DCTL สีฟิล์ม v1.3 (Resolve Studio)** `01_DaviFilm_Input` → โหนดของ Resolve → `10_DaviFilm_FilmPrint`
* **แบบ B — node แยก 9 โหนด** (แบบเดิม v1.0) อยู่ด้านล่าง

> **ลากลงคลิปแล้วขึ้นเป็น node ทั้งชุด** = PowerGrade ใน Gallery ของ Resolve: สร้างครั้งเดียวตามขั้นด้านล่าง → Grab Still →
> เก็บในอัลบั้ม PowerGrade → จากนั้นลาก still ไปวางบนคลิปไหนก็ได้ (หรือคลิกเมาส์กลาง) ได้ node พร้อมค่าทั้งหมดทันที ทุกโปรเจกต์
> ไฟล์ `.drx` เป็นรูปแบบภายในของ Resolve ที่ไม่มีเอกสารเปิดเผย จึงต้อง Export จาก Resolve เอง (คลิกขวา still → Export)

---

## แบบ A — All-in-One PowerGrade (v1.2)

![All-in-One PowerGrade](DaviFilm_AllInOne_PowerGrade.png)

โครงสร้างนี้แบ่งงานเป็น 3 ส่วน:
1. **01 DF INPUT** ถอดรหัสกล้อง + สมดุลแสง แล้วส่งต่อเป็น log (DaVinci Wide Gamut / Intermediate)
2. **02–05** ใช้เครื่องมือของ Resolve เอง (wheels, qualifier, window, curves) ซึ่งทำงานบน log จึงเป็น "แสงจริง"
3. **06 DF FILM** ทำลุคฟิล์มทั้งหมด: ฟิล์มเนกาทีฟ → การล้าง → halation → เกรน → print → จอ

> ทำไมแยกแบบนี้: การแก้เฉพาะจุด (ผิว, หน้าต่าง, vignette) ต้องทำ **ก่อน** ฟิล์ม เหมือนแสงที่เข้ากล้องจริง
> แล้วค่อยให้ฟิล์ม + print ทำลุคทีเดียวตอนท้าย ผลจะกลมกลืนเหมือนถ่ายด้วยฟิล์มจริง

### ขั้นที่ 0 — ตั้งค่าโปรเจกต์ (ครั้งเดียว)
**File → Project Settings → Color Management**
* Color science: **DaVinci YRGB**
* Timeline color space: **Rec.709 Gamma 2.4**
* คลิปไม่ต้องใส่ CST / LUT (โหนด 01 ถอดรหัสให้)

### ขั้นที่ 1 — สร้างโหนด 7 ตัว
หน้า **Color** → คลิกโหนดแรก → กด **Option+S** (Windows: Alt+S) 6 ครั้ง ได้ 7 โหนดต่อกัน
คลิกขวาแต่ละโหนด → **Node Label** ตั้งชื่อ `01 DF INPUT`, `02 BALANCE`, `03 SKIN`, `04 WINDOW`, `05 CREATIVE`, `06 DF FILM`, `07 TRIM`

### ขั้นที่ 2 — ใส่ DaviFilm 2 โหนด
| โหนด | ทำอะไร |
|---|---|
| **01 DF INPUT** | ลาก **DaviFilm All-in-One** (Effects → DaviFilm) ใส่ → **Node Role = "Node 1 - Input + Balance (log out)"** → เลือก **Camera Log** ให้ตรงกล้อง |
| **06 DF FILM** | ลาก **DaviFilm All-in-One** ใส่อีกตัว → **Node Role = "Node 2 - Film + Print + Output (log in)"** → เลือก **Look Preset** |

**Node Role** จะเปิด/ปิดกลุ่มให้อัตโนมัติ:
* Node 1: เปิด Input, White Balance, Contrast, RGB Mixer, Color Separation, Tone · ปิด Film, Halation, Bloom, Grain, Output (ส่งออกเป็น log)
* Node 2: Camera Log = DaVinci Intermediate · ปิดกลุ่มเกรด · เปิด Film, Halation, Bloom, Grain, Print + Output

### ขั้นที่ 3 — โหนดของ Resolve (02–05, 07)
| โหนด | ใช้อะไร | ตัวอย่าง |
|---|---|---|
| 02 BALANCE | Primaries → **Offset** / **Log wheels** | จับคู่ช็อต, แก้ exposure ละเอียด |
| 03 SKIN | **Qualifier (HSL)** เลือกผิว แล้วปรับ Hue/Sat เบา ๆ | ผิวให้สม่ำเสมอ |
| 04 WINDOW | **Power Window** + Offset | เพิ่มแสงหน้า, vignette |
| 05 CREATIVE | **Color Warper** / **Hue vs Hue, Hue vs Sat** | ปรับสีเฉพาะ (ไม่ใช้ก็ปิดไว้) |
| 07 TRIM | Primaries เบามาก ๆ | แต่งปลายทางหลัง print (ส่วนใหญ่ไม่ต้องใช้) |

### ขั้นที่ 4 — บันทึกเป็น PowerGrade
1. คลิกขวาที่ viewer → **Grab Still**
2. **Gallery** → Albums → คลิกขวา **Add PowerGrade Album** (ถ้ายังไม่มี)
3. ลาก still ไปใส่อัลบั้ม PowerGrade → ใช้ได้ทุกโปรเจกต์
4. จะแชร์: คลิกขวาที่ still → **Export** → ได้ไฟล์ `.drx`

> ไฟล์ `.drx` ต้องสร้างจากใน Resolve (รูปแบบไฟล์เป็นของ Resolve เอง) จึงให้เป็นขั้นตอน + Node Role ที่ตั้งค่าให้ในคลิกเดียวแทน

### เวิร์กโฟลว์แนะนำ
1. **01** เลือกกล้อง → เปิด View ของ **06** เป็น *False Color Stops* → ปรับ Exposure ใน 01 ให้เทากลางเป็นสีเขียว ผิว ≈ +1 stop
2. **01** White Balance จนสีขาว/เทาเป็นกลาง (View → *Greyscale* + *Saturation Map* ช่วยดู)
3. **06** เลือก **Look Preset** → ปรับ Print (printer lights, contrast, black) → Grain / Film Format
4. **02–05** จับคู่ช็อตและแก้เฉพาะจุด
5. **ลุคเดียวทั้งเรื่อง:** ย้ายโหนด 06 ไปไว้ที่ **Timeline node graph** (หน้า Color → มุมขวาบนของ node editor เปลี่ยน *Clip* เป็น *Timeline*) แล้วเก็บ 01–05 ไว้ต่อคลิป
6. ก่อน render: View = **Final**

### ให้ลื่น
* Playback → **Render Cache → Smart** และคลิกขวาโหนด 06 → **Node Cache → On**
* ระหว่างเกรดปิด *Enable Grain* ใน 06 แล้วค่อยเปิดตอนท้าย
* ไทม์ไลน์ 4K: Playback → Timeline Proxy Resolution → Half (เกรนและ halation ปรับตามความละเอียดให้เอง ดูเหมือนเดิม)

---

## แบบ C — DCTL สีฟิล์ม v1.3 (Resolve Studio, GPU)

| โหนด | ใส่อะไร |
|---|---|
| **01 DF INPUT** | Effects → ResolveFX Color → **DCTL** → DCTL List = `DaviFilm/01_DaviFilm_Input` → เลือก Camera |
| **02–05** | เครื่องมือของ Resolve (balance, skin, window, creative) เหมือนแบบ A |
| **06 DF FILM PRINT** | Effects → **DCTL** → `DaviFilm/10_DaviFilm_FilmPrint` → เลือก Film Stock, Development, Print Stock, Printer Lights |

* halation / grain: ใส่ `DaviFilm_Halation` และ `DaviFilm_Grain` (DCTL) **ก่อน** โหนด 06 (ยังเป็น log อยู่)
* Print Stock = *None* → โหนด 06 ส่งออกเป็น log → ต่อ `08_DaviFilm_Output` ถ้าอยากใช้ tone curve ธรรมดา
* ผลสีตรงกับ All-in-One (Color Science = Physical Film) — ทดสอบใน `tests/test_tools.py`
* บันทึกเป็น PowerGrade แบบเดียวกับขั้นที่ 4 ของแบบ A

---

## แบบ B — node แยก 9 โหนด (v1.0)

![node tree](DaviFilm_PowerGrade_NodeTree.png)

### ขั้นที่ 0 — ตั้งค่าโปรเจกต์ (ครั้งเดียว)
**File → Project Settings → Color Management**
* Color science: **DaVinci YRGB** (ไม่ใช่ Color Managed)
* Timeline color space: **Rec.709 Gamma 2.4** (ถ้าส่งงานเว็บ/มือถือ ใช้ Rec.709 Gamma 2.4 ได้เหมือนเดิม แล้วเลือก Display ใน node 08)
* ไม่ต้องใส่ Input LUT / CST ให้คลิป — node 01 จัดการถอดรหัส Log ให้เอง

---

### ขั้นที่ 1 — สร้าง node 9 ตัว
หน้า **Color** → คลิกที่ node แรก → กด **Alt+S** (Mac: **Option+S**) 8 ครั้ง จะได้ 9 node ต่อกัน
คลิกขวาที่แต่ละ node → **Node Label** ตั้งชื่อ 01 INPUT, 02 WB, … ตามรูป

### ขั้นที่ 2 — ใส่เอฟเฟกต์ลงแต่ละ node

### แบบ OFX (ใช้ได้ทั้ง Free และ Studio)
เปิดแผง **Effects** → หมวด **DaviFilm Nodes** → ลากลง node ตามลำดับ:

| Node | Effect | ตั้งค่าเริ่มต้นที่ควรเช็ก |
|---|---|---|
| 01 | 01 DaviFilm Input | *Camera Log* = กล้องของคุณ |
| 02 | 02 DaviFilm WhiteBalance | — |
| 03 | 03 DaviFilm Contrast | — |
| 04 | 04 DaviFilm RGB Mixer | — |
| 05 | 05 DaviFilm Color Separation | — |
| 06 | 06 DaviFilm Tone | — |
| 07 | 07 DaviFilm FilmLook | *Film Stock* |
| 08 | 08 DaviFilm Output | *Display* = Rec.709 Gamma 2.4 |
| 09 | 09 DaviFilm Inspector | **ปิด node นี้ไว้** (Ctrl/Cmd+D) เปิดเฉพาะตอนเช็กแสง |

### แบบ DCTL (Studio)
ลาก **ResolveFX Color → DCTL** ลงทุก node แล้วเลือกในช่อง *DCTL List*:
`DaviFilm/01_DaviFilm_Input` … `DaviFilm/09_DaviFilm_Inspector` ตามลำดับเดียวกัน

> ทุก node (ยกเว้น 01, 07, 08) ค่า default = **ไม่เปลี่ยนภาพเลย** (ทดสอบแล้วว่าเป็น identity) จึงวางทิ้งไว้ได้โดยไม่กระทบภาพ

### แบบ LUT ล้วน (Resolve Free ที่ไม่อยากใช้ OFX)
* node 01: **Color Space Transform** (ResolveFX) → Input = กล้อง, Output Gamma = *DaVinci Intermediate*, Output Color Space = *DaVinci WG*
* node 02–06: ใช้ wheels / curves / HSL ปกติของ Resolve (ทำงานบน log)
* node 07: LUT `2_Film_Looks_DWG_DI/DaviFilm_Film_….cube`
* node 08: LUT `3_Output_DWG_DI_to_Display/DaviFilm_Output_DI_to_Rec709_….cube`
* (halation / grain ไม่มีใน LUT — ใช้ OFX *DaviFilm Halation* / *DaviFilm Grain* หรือ Film Grain ของ Resolve Studio)

### ขั้นที่ 3 — บันทึกเป็น PowerGrade
1. คลิกขวาที่ viewer → **Grab Still**
2. เปิด **Gallery** (มุมซ้ายบน) → แถบ Albums → ถ้ายังไม่มี ให้คลิกขวา **Add PowerGrade Album**
3. ลาก still ที่เพิ่ง grab ไปใส่อัลบั้ม **PowerGrade** — ใช้ได้กับทุกโปรเจกต์
4. จะแชร์ให้คนอื่น: คลิกขวาที่ still → **Export** → ได้ไฟล์ `.drx` (+ภาพตัวอย่าง)

**นำไปใช้:** เลือกคลิป → คลิกขวาที่ still ใน PowerGrade → **Apply Grade** (หรือคลิกเมาส์ปุ่มกลาง)
แล้วเปลี่ยน *Camera Log* ใน node 01 ให้ตรงกล้องของคลิปนั้น

---

### ลำดับการเกรดที่แนะนำ
1. **01 INPUT** — เลือกกล้อง/โปรไฟล์ Log ให้ถูก (ผิดตรงนี้สีเพี้ยนทั้งหมด)
2. เปิด **09 INSPECTOR** → *False Color Stops* → ปรับ **Exposure** ใน 02 ให้หน้าคน ≈ ชมพู (+1 stop) และเทากลาง ≈ เขียว
3. **02 WB** — Temperature/Tint จนสีขาว/เทาเป็นกลาง (ใช้ *Greyscale* + *Saturation Map* ช่วยดู)
4. **03 CONTRAST** — Contrast 1.05–1.25, ปรับ Shadows/Highlights เป็นหน่วย stop
5. **04 RGB** — แยกสี/แก้สีปนช่อง (เช่น ใบไม้: Green from Red +0.05) ใช้ *View Channel* ดูทีละช่อง
6. **05 SEPARATION** — ปรับผิว (Yellow Skin), ฟ้า (Blue/Cyan), ใบไม้ (Green)
7. **06 TONE** — split tone เช่น Shadow 190° (teal) 0.3, Highlight 35° (amber) 0.25, Fade 0.1
8. **07 FILM LOOK** — เลือก stock, ปรับ Look Strength, Halation, Grain — ใช้ *View* เช็กผลของ halation/grain
9. **08 OUTPUT** — เลือกจอ/ปลายทาง และ print curve
10. **ปิด 09 INSPECTOR และตั้ง View ของ 07 = Final ก่อน render**

### ค่าแนะนำตามสไตล์
| สไตล์ | 07 Film Stock | 06 Tone | 08 Curve | Halation / Grain |
|---|---|---|---|---|
| Cinematic ทั่วไป | DV-500T Tungsten Cine | Shadow 190° 0.3 / High 35° 0.2 | Print Warm Cine | 0.4 / 0.35 |
| Portrait / งานแต่ง | DV-400 Portrait | Fade 0.15 | Print Soft | 0.25 / 0.25 |
| Vintage อุ่น | DV-200 Golden | Mid 40° 0.2, Fade 0.2 | Filmic Neutral | 0.3 / 0.6 |
| สารคดี / ข่าว | Clean Neutral | — | Filmic Neutral | 0 / 0.15 |
| Music video จัด | DV-100 Slide หรือ Cross Process | Vibrance 0.2 | Print Contrast | 0.6 / 0.5 |
| ขาวดำ | DV-400 Mono BW | Fade 0.1 | Print Contrast | 0.2 / 0.6 |
| กลางคืน / ไฟเมือง | DV-800 Night | Shadow 180° 0.3 | Print Cool Cine | 0.8 / 0.5 |
