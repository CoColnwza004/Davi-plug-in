# DaviFilm v1.3 — Color Science แบบฟิล์มจริง (Physical Film)

ตั้งแต่ v1.3 ค่าเริ่มต้นของ All-in-One (และ DCTL `10_DaviFilm_FilmPrint`) ไม่ได้ "แต่งสีให้เหมือนฟิล์ม"
แต่ **จำลองฟิล์มทีละขั้นแบบที่เกิดในแล็บจริง** — แนวคิดเดียวกับที่ FilmBox, Genesis, Spektrafilm และ Dehancer อธิบายไว้ต่อสาธารณะ
(negative → printer → print) แต่ตัวโมเดล ตัวเลข และโค้ดทั้งหมดเขียนขึ้นเองจากหลักวิทยาศาสตร์ฟิล์มในตำรา
**ไม่ได้ใช้โค้ดหรือข้อมูลของโปรแกรมใด** (เช่น Spektrafilm / agx-emulsion เป็น GPLv3 + CC BY-SA เราไม่ได้คัดลอกมา)

```
แสงในฉาก (DaVinci Wide Gamut linear)
   │  1. ชั้นไวแสง 3 ชั้นของเนกาทีฟ (spectral sensitivity → exposure matrix ต่อฟิล์ม)
   ▼
 log exposure ─► 2. เส้นโค้ง D-log E ต่อชั้น (toe / gamma / shoulder ของฟิล์มแต่ละตัว)
   │            3. inter-image effect (DIR couplers) = สีแยกชัด + ความอิ่มของฟิล์ม
   │            4. โทนเงา/ไฮไลต์เฉพาะตัวของฟิล์ม (เช่น 500T เงาฟ้า-เขียว ไฮไลต์อุ่น)
   │            5. การล้าง: push / pull / bleach bypass / ENR / cross / flash
   ▼
 ความหนาแน่นของเนกาทีฟ (สีย้อม C / M / Y + orange mask + เงินที่ค้าง)
   │  6. เครื่องพิมพ์: แสง printer ผ่านเนกาทีฟ คำนวณแบบ spectral 36 ช่วงคลื่น (380–730 nm)
   │     Printer Lights R/G/B (point ละ 0.025 log E, 12 point = 1 stop), Print Exposure, Flash
   ▼
 ฟิล์มพิมพ์ / กระดาษ / สแกน
   │  7. เส้นโค้งของ print stock (2383, 2393, 3513DI, 3521XD, 2302, Endura, Crystal Archive, Multigrade)
   │     หรือการสแกนแบบแล็บ (Frontier / Noritsu) หรือฉายสไลด์ตรง ๆ (Velvia, Provia, E100)
   │  8. สีย้อมของ print + แสงไฟฉาย → สีบนจอ  (Print Process: bleach bypass / ENR ของ print)
   ▼
 จอ (Rec.709 / sRGB / P3 / Rec.2020)
```

## ทำไมฟิล์มแต่ละตัวถึงต่างกันชัดขึ้น
* **ชั้นไวแสง** — ฟิล์ม tungsten (500T, 200T, CineStill 800T) ชั้นน้ำเงินไวกว่า: ใต้แสงกลางวันจะฟ้า เหมือนจริง
  LomoChrome Purple / Turquoise สลับชั้นสีจริง (ใบไม้ม่วง, ฟ้าเทอร์ควอยซ์)
* **gamma ต่อชั้น + DIR** — Ektar / Velvia สีจัดเพราะ inter-image แรง, Portra นุ่มกว่า, Eterna สีต่ำแบบหนัง
* **สีย้อมคนละยี่ห้อ** — Kodak ECN-2, Kodak C-41, Fuji C-41, E-6 ของ Kodak / Fuji ใช้สเปกตรัมสีย้อมต่างกัน
  พอพิมพ์ผ่าน 2383 จะได้สีที่ต่างกันเองตามฟิสิกส์ (ไม่ใช่ใส่ LUT ต่างกัน)
* **สไลด์ (reversal)** — คอนทราสต์สูง ดำลึก ไม่ผ่าน print (เลือก Print = *Slide Projection*)
* **ขาวดำ** — เป็นกลาง R = G = B จริง ใช้ความไวแสงแบบ panchromatic ของแต่ละตัว

## การล้าง (Development)
| | ผลในโมเดล |
|---|---|
| Push +1/+2/+3 | gamma เพิ่ม ~14 % ต่อ stop, ฐานหนาขึ้น (เงาซีดเล็กน้อย), เกรนมากขึ้น |
| Pull −1/−2 | gamma ลด, นุ่ม |
| Bleach Bypass | เงินค้างในเนกาทีฟ = ความหนาแน่นสีเทาเพิ่มตามความเข้ม → สีจางลง คอนทราสต์แข็ง |
| ENR / CCE | เก็บเงินบางส่วน (ประมาณครึ่งหนึ่งของ bleach bypass) |
| Cross Process | สไลด์ล้างแบบ C-41 = เนกาทีฟไม่มี orange mask; เนกาทีฟ = ชั้นสีเพี้ยนแบบ cross |
| Flashed | pre-flash เนกาทีฟ = เงายกขึ้น สีในเงาจางลง |

## Print
* **Printer Lights** แบบแล็บฟิล์ม: เพิ่ม R = ภาพแดงขึ้น (ใช้แสงแดงน้อยลง) · 12 point ≈ 1 stop
* **auto timing**: เทากลางของเนกาทีฟพิมพ์ออกมาเป็นเทากลางเสมอ (เหมือนแล็บตั้ง printer lights ให้) แล้วค่อยปรับจากตรงนั้น
* **Print Black Density / Highlight Rolloff / Flash** ปรับ D-max, ไหล่ของ print, pre-flash
* **Print Process** bleach bypass / ENR ของ print: เงินค้างในส่วนที่ทึบของ print = ดำลึก สีน้อยลง
* **Lab Scan (Frontier / Noritsu)**: สแกนเนกาทีฟด้วยสเปกตรัมของสแกนเนอร์ กลับสีต่อช่อง แล้วแต่งแบบเครื่องแล็บ
  (Frontier = อิ่ม อุ่น เขียวนิด ๆ, Noritsu = กลาง นุ่ม)

## ความแม่นยำ / ความเร็ว
* โมเดลอ้างอิง `tools/filmsim/filmsim.py` (numpy) สร้างตารางข้อมูล `dctl/DaviFilm/DaviFilm_FilmData.h`
  แล้ว `DaviFilm_Film.h` (ใช้ทั้ง OFX และ DCTL) ต้องได้ผลตรงกับโมเดลอ้างอิง — เทสต์ `tests/test_filmsim.py`
  (ต่างกันไม่เกิน 0.00006 stop ทุกฟิล์ม 74 ตัว ทุกการล้าง ทุก print)
* ปลั๊กอิน OFX ทำเป็น 3D LUT 65³ ต่อการตั้งค่า (สร้างใหม่เฉพาะตอนเปลี่ยนค่า ~0.2 วินาที) ช่องที่โค้งแรงเกินไปคำนวณจริงทีละพิกเซล
  HD ค่าเริ่มต้น ~80 ms/เฟรม (เครื่องทดสอบ 4 threads) — เท่ากับ v1.2.1 แม้สูตรจะละเอียดกว่ามาก
* DCTL คำนวณเต็มทุกพิกเซลบน GPU (ไม่มี LUT) จึงตรงกับโมเดลที่สุด

## ใช้แบบ v1.2
All-in-One → กลุ่ม 7 → **Color Science = Classic DaviFilm (v1.2 look)** โปรเจกต์เก่าที่บันทึกด้วย v1.2 จะเปิดมาเป็น Physical Film
ถ้าอยากได้สีเดิมเป๊ะ ให้เปลี่ยนเป็น Classic
