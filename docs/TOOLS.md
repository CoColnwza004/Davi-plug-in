# DaviFilm — เครื่องมือดูภาพ (False color, Greyscale, Halation / Grain analyzer)

## 09 Inspector
วางเป็น **node สุดท้าย** (หลัง 08 Output) แล้วตั้ง *Source Signal* = **Display Rec.709**
ถ้าวางก่อน node 08 (ภาพยังเป็น log) ให้ตั้ง *Source Signal* = **DaVinci Intermediate**

> Inspector เป็นเครื่องมือดูอย่างเดียว — **ปิด node (Ctrl/Cmd+D) ก่อน render ทุกครั้ง**
> *Split Original* เลื่อนเพื่อดูภาพจริงด้านซ้ายเทียบกับภาพวิเคราะห์ด้านขวา

### False Color IRE (วัดจากความสว่างบนจอ 0–100%)
![](images/09_inspector_false_color_ire.jpg)

| สี | IRE | ความหมาย |
|---|---|---|
| ม่วง | < 2.5 | ดำตัน ไม่มีรายละเอียด |
| น้ำเงินเข้ม | 2.5 – 10 | เงาลึก |
| ฟ้า | 10 – 20 | เงาที่ยังมีรายละเอียด |
| เทา | 20 – 38 | ช่วงปกติ |
| **เขียว** | 38 – 46 | **เทากลาง 18%** — ใช้วัด exposure |
| เทา | 46 – 52 | ช่วงปกติ |
| **ชมพู** | 52 – 62 | **ผิวคน** (ผิวเอเชีย/ผิวสว่างมักอยู่ตรงนี้) |
| เทา | 62 – 84 | ช่วงปกติ |
| เหลืองอ่อน | 84 – 93 | สว่างมาก |
| เหลือง | 93 – 99 | ใกล้ขาวสุด |
| แดง | ≥ 99 | **ขาวสุด / clip** |

### False Color Stops (วัดจากแสงจริงในฉาก เทียบกับเทา 18%)
![](images/09_inspector_false_color_stops.jpg)

| สี | Stop | | สี | Stop |
|---|---|---|---|---|
| ม่วงเข้ม | ≤ −6 | | **เขียว** | **0 (เทา 18%)** |
| ม่วง-น้ำเงิน | −5 | | ชมพู | +1 (ผิวคนโดยทั่วไป) |
| น้ำเงิน | −4 | | เหลืองอ่อน | +2 |
| ฟ้า | −3 | | เหลือง | +3 |
| เขียวฟ้า | −2 | | ส้ม | +4 |
| เขียวหม่น | −1 | | แดง | +5 |
| | | | ขาว | ≥ +6 |

ข้อดีของ Stops: วัดจากแสงจริง ไม่ขึ้นกับ look / print curve ที่เลือก จึงใช้เช็ก exposure ของกล้องได้แม่นกว่า

### โหมดอื่น
| โหมด | ใช้ทำอะไร |
|---|---|
| **Greyscale Luma** | ดูภาพขาวดำ (Rec.709 luma) เพื่อเช็กน้ำหนักแสงเงา/การแยก subject ออกจากฉาก |
| **Greyscale Zones** | แบ่งเป็น 11 โซน (Zone System 0–X) เห็นการกระจายแสงชัดเจน |
| **Zebra** | ลายแดง = เกิน *Zebra High IRE*, ลายฟ้า = ต่ำกว่า *Zebra Low IRE* |
| **Clipping Check** | ขาว = ทุกช่อง clip, แดง/เขียว/น้ำเงิน = ช่องนั้น clip, น้ำเงินสด = ดำตัน |
| **Red / Green / Blue Channel** | ดูทีละช่องสีเป็นขาวดำ |
| **Saturation Map** | heat map ความอิ่มสี (น้ำเงิน = จืด → แดง = อิ่มจัด) ใช้หาสีที่ "จัดเกิน" |

---

## ดูผลของ Halation / Bloom / Grain
ตั้งเมนู **View** ใน *07 Film Look* (หรือ *DaviFilm Halation*, *DaviFilm Grain*, *Rapid Grade*)
ใช้ **View Boost** ขยายเอฟเฟกต์ให้มองเห็นง่าย (มีผลเฉพาะโหมดดู ไม่มีผลกับ Final)

| View | ภาพตัวอย่าง | ใช้ตอบคำถาม |
|---|---|---|
| Split Before-After | ![](images/07_view_split_before_after.jpg) | ใส่แล้วต่างจากเดิมแค่ไหน |
| Halation Only | ![](images/07_view_halation_only.jpg) | halation เกิดตรงไหน สีอะไร กว้างเท่าไร |
| Halation Mask | ![](images/07_view_halation_mask.jpg) | ส่วนไหนสว่างพอจะเกิด halation (ปรับ *Threshold*) |
| Bloom Only | ![](images/07_view_bloom_only.jpg) | แสงฟุ้งกระจายไปไหน |
| Grain Only | ![](images/07_view_grain_only.jpg) | ลายเกรนหน้าตาแบบไหน หยาบ/ละเอียด มีสีหรือไม่ |
| Grain Test Card | ![](images/07_view_grain_test_card.jpg) | เกรนหนักแค่ไหนในเงา (−3), เทากลาง (0), สว่าง (+3) และตลอด ramp −6…+6 stop |
| Difference | ![](images/07_view_difference.jpg) | ผลรวมของ halation+bloom+grain ที่เปลี่ยนภาพ (เทากลาง = ไม่เปลี่ยน) |

### เคล็ดลับ
* **Halation สมจริง**: Threshold 1.5–2.5 stop, Radius 0.8–1.5%, Hue 5–20° (แดงอมส้ม) — ฟิล์มจริงเกิด halation รอบไฟ/ท้องฟ้าจ้า ไม่ใช่ทั้งภาพ
* **Grain**: ดู Grain Test Card ที่ zoom 100% ขนาด 1.2–1.8 เหมาะกับ 4K, ถ้าส่งออก 1080p ลด Size ลง
* DCTL: grain นิ่งเพราะ DCTL ไม่รู้หมายเลขเฟรม → keyframe *Grain Seed* หรือใช้ OFX (เกรนเคลื่อนไหวเอง)
* ดูผลที่ **100% zoom** เสมอ เพราะ viewer ย่อภาพจะกลบเกรน
