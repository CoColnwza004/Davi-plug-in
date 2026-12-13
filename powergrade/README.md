# DaviFilm PowerGrade — คืนจากสี Log เป็นสีปกติ + node เกรดครบชุด

![node tree](DaviFilm_PowerGrade_NodeTree.png)

> **ทางลัด:** ถ้าไม่จำเป็นต้องแยกโหนด ใช้ **DaviFilm All-in-One** (หมวด *DaviFilm* ใน Effects) ใส่โหนดเดียวได้เลย
> ทำงานเหมือน PowerGrade ทั้งชุดและเร็วกว่ามาก — ดู [docs/ALL_IN_ONE.md](../docs/ALL_IN_ONE.md)
> ส่วนโหนดแยกด้านล่างย้ายไปอยู่หมวด **DaviFilm Nodes**

PowerGrade นี้ประกอบด้วย 9 node ต่อกันแบบ serial
ระหว่าง node 01 ถึง 08 ภาพจะอยู่ในพื้นที่ทำงาน **DaVinci Wide Gamut / DaVinci Intermediate** (log แบบ scene-referred)
ซึ่งทำให้ทุก node ทำงานแบบ "แสงจริง" ไม่ว่าจะมาจากกล้องไหน และ node 08 จะ **คืนภาพเป็นสีปกติ (Rec.709)** ตอนท้าย

> ทำไมไม่แปลงเป็น Rec.709 ตั้งแต่ node แรก? เพราะถ้าแปลงก่อน highlight จะถูกตัดไปแล้ว การปรับ WB / exposure / ฟิล์ม / halation
> หลังจากนั้นจะได้ผลไม่เป็นธรรมชาติ ระบบนี้จึงเก็บข้อมูลแสงไว้ครบจนถึง node สุดท้าย (เหมือน Dehancer / Filmbox ที่ทำงานบน log)

---

## ขั้นที่ 0 — ตั้งค่าโปรเจกต์ (ครั้งเดียว)
**File → Project Settings → Color Management**
* Color science: **DaVinci YRGB** (ไม่ใช่ Color Managed)
* Timeline color space: **Rec.709 Gamma 2.4** (ถ้าส่งงานเว็บ/มือถือ ใช้ Rec.709 Gamma 2.4 ได้เหมือนเดิม แล้วเลือก Display ใน node 08)
* ไม่ต้องใส่ Input LUT / CST ให้คลิป — node 01 จัดการถอดรหัส Log ให้เอง

---

## ขั้นที่ 1 — สร้าง node 9 ตัว
หน้า **Color** → คลิกที่ node แรก → กด **Alt+S** (Mac: **Option+S**) 8 ครั้ง จะได้ 9 node ต่อกัน
คลิกขวาที่แต่ละ node → **Node Label** ตั้งชื่อ 01 INPUT, 02 WB, … ตามรูป

## ขั้นที่ 2 — ใส่เอฟเฟกต์ลงแต่ละ node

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

## ขั้นที่ 3 — บันทึกเป็น PowerGrade
1. คลิกขวาที่ viewer → **Grab Still**
2. เปิด **Gallery** (มุมซ้ายบน) → แถบ Albums → ถ้ายังไม่มี ให้คลิกขวา **Add PowerGrade Album**
3. ลาก still ที่เพิ่ง grab ไปใส่อัลบั้ม **PowerGrade** — ใช้ได้กับทุกโปรเจกต์
4. จะแชร์ให้คนอื่น: คลิกขวาที่ still → **Export** → ได้ไฟล์ `.drx` (+ภาพตัวอย่าง)

**นำไปใช้:** เลือกคลิป → คลิกขวาที่ still ใน PowerGrade → **Apply Grade** (หรือคลิกเมาส์ปุ่มกลาง)
แล้วเปลี่ยน *Camera Log* ใน node 01 ให้ตรงกล้องของคลิปนั้น

---

## ลำดับการเกรดที่แนะนำ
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

## ค่าแนะนำตามสไตล์
| สไตล์ | 07 Film Stock | 06 Tone | 08 Curve | Halation / Grain |
|---|---|---|---|---|
| Cinematic ทั่วไป | DV-500T Tungsten Cine | Shadow 190° 0.3 / High 35° 0.2 | Print Warm Cine | 0.4 / 0.35 |
| Portrait / งานแต่ง | DV-400 Portrait | Fade 0.15 | Print Soft | 0.25 / 0.25 |
| Vintage อุ่น | DV-200 Golden | Mid 40° 0.2, Fade 0.2 | Filmic Neutral | 0.3 / 0.6 |
| สารคดี / ข่าว | Clean Neutral | — | Filmic Neutral | 0 / 0.15 |
| Music video จัด | DV-100 Slide หรือ Cross Process | Vibrance 0.2 | Print Contrast | 0.6 / 0.5 |
| ขาวดำ | DV-400 Mono BW | Fade 0.1 | Print Contrast | 0.2 / 0.6 |
| กลางคืน / ไฟเมือง | DV-800 Night | Shadow 180° 0.3 | Print Cool Cine | 0.8 / 0.5 |
