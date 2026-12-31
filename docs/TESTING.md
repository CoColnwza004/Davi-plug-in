# การทดสอบ DaviFilm (v1.3)

ทุก tool ถูกทดสอบโดยการ **render ภาพจริงผ่าน OFX host** (ตัวโหลด plug-in แบบเดียวกับที่โปรแกรมตัดต่อใช้)
แล้ววัดค่าพิกเซลที่ออกมา ไม่ใช่แค่เช็กว่าโหลดผ่าน

> ยังไม่ได้ทดสอบภายใน DaVinci Resolve ตัวจริง (เครื่องทดสอบเป็น Linux ไม่มีจอ/GPU)
> ผลด้านล่างคือผลจาก host ทดสอบ ซึ่งเรียก plug-in ผ่าน OFX API เดียวกัน

## วิธีรันเอง

```bash
cmake -S ofx -B build -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build
tests/ofxhost/build_host.sh build/_deps/openfx-src build/testhost   # ต้องมี libexpat
export OFX_TEST_HOST=$PWD/build/testhost/ofxtesthost OFX_PLUGIN_PATH=$PWD/build/bundle
python3 tests/test_filmsim.py       # สีฟิล์ม v1.3: โค้ด C (OFX + DCTL) == โมเดลอ้างอิง tools/filmsim, ตารางข้อมูลเป็นปัจจุบัน
python3 tests/run_tests.py          # DCTL == OFX ทุก node
python3 tests/test_tools.py         # ทุก tool ทุก parameter + ความเร็ว (--quick = ข้าม E/F)
```

CI (GitHub Actions) รันชุดนี้ทุกครั้งที่ push ทั้งบน Linux และ macOS (Apple Silicon)

## สิ่งที่ทดสอบ (`tests/test_tools.py`)

| ส่วน | ทดสอบอะไร |
|---|---|
| **A  All-in-One = ต่อ node แยก** | ภาพจาก All-in-One ต้องตรงกับการต่อ DCTL 01→08 ทีละ node (ไม่มี halation: max err 0.0027, เปิดทุกส่วน: 0.0045, มี halation: mean err 0.0011 เพราะ blur ต่างวิธีเล็กน้อย) |
| **B  ทุกส่วนทำงานจริง** | ปรับแต่ละส่วนแล้ววัดว่าภาพเปลี่ยนไปในทิศที่ถูก เช่น Temp อุ่นขึ้น → R/B เพิ่ม, Contrast ↑ → ห่างจาก mid gray มากขึ้น, Saturation 0 → ขาวดำ, Halation → มีแสงแดงรอบจุดสว่าง, threshold สูงขึ้น → glow น้อยลง, Grain → มี noise ขนาด/ความแรงตามที่ตั้ง, ปิด Enable → ส่วนนั้นไม่มีผล |
| **C  ทุก View** | ทั้ง 19 View render ได้และให้ผลที่ถูกต้อง เช่น False Color Stops บอก stop ถูก (±0.25), Zebra ขึ้นเฉพาะที่เกินค่า, Grey = ภาพขาวดำ, Split แบ่งที่ตำแหน่งที่ตั้ง |
| **D  Node แยก / RapidGrade** | ครบ 14 plug-in, RapidGrade / Halation / Grain ตรงกับ DCTL ของตัวเอง ทุก View ของ RapidGrade render ได้ |
| **E  ความทนทาน** | ทุก parameter ที่ค่า min และ max, ทุกตัวเลือกในเมนู (All-in-One 257 แบบ, RapidGrade 74, FilmLook 59 ฯลฯ) ต้องไม่มี NaN/Inf; ภาพขนาดแปลก 1×1, 7×3, 333×77, 2×600 ทุก View |
| **B12 คลังฟิล์ม (v1.2)** | ฟิล์มทั้ง 74 ตัว render ได้ ค่าถูกช่วง, ขาวดำ 23 ตัวเป็นกลาง, ฟิล์มสีทุกตัวไม่ซ้ำกัน, Velvia อิ่มกว่า Portra, 500T เงาเย็นกว่า 50D, LomoChrome Purple เปลี่ยนเขียวเป็นม่วง · การล้าง: push เพิ่มคอนทราสต์ตามลำดับ, pull ลด, bleach bypass จืด+แข็ง, push เพิ่มเกรน · เกรนตามฟิล์ม 50D < 500T < Delta 3200 · Print 12 แบบ: ทุกตัวเปลี่ยนภาพ, 2393 แข็งกว่า 2383 แข็งกว่า 3513, printer lights R/G/B ไปทางสีที่ถูก, exposure / contrast / black / rolloff / sat / flash / toning / strength ทำงานถูกทิศ · Film Format: เกรนแรง Super 8 > 16 > S16 > 35 > FF > 65 > IMAX และหยาบกว่าบน 16mm, halation กว้างกว่าบน 16mm, CineStill glow มากกว่า Vision3 · Look Preset ทั้ง 83 ตั้งค่าตรงตาราง (รวมเกรดสี) ไม่ซ้ำกัน · Node Role 1 → 2 ได้ผลเท่ากับทำในโหนดเดียว · ขาวดำเป็นกลางทุกกรณี |
| **A2 Physical Film (v1.3)** | DCTL `01 → 10_DaviFilm_FilmPrint` ต้องตรงกับ All-in-One (Physical Film) หลายฟิล์ม / การล้าง / print (max err < 0.012, mean < 0.002) · `tests/test_filmsim.py`: ฟิล์ม 74 × การล้าง 10 × print 12 ตรงกับโมเดลอ้างอิง (≤ 0.00006 stop), เทากลางเป็นกลาง, เส้นโค้งไม่ย้อนกลับ, ไม่มี NaN |
| **F  ความเร็ว** | วัดเวลา render HD และ 4K |

| **NaN / Inf** | ภาพที่มีค่า NaN, Inf, ±1e30 (เจอได้ใน RAW / full resolution / ค่าจาก node อื่น) ผ่านทุก plug-in ทุก View ต้องไม่ crash และผลต้องไม่มี NaN |
| **Thread pool** (`tests/pool_stress.cpp`) | 8 thread เรียก render พร้อมกัน (แบบที่ Resolve render หลายเฟรมพร้อมกัน) งานเล็ก ๆ 160,000 รอบ + ทดสอบด้วย AddressSanitizer |

ผลล่าสุด: **214 ผ่าน, 0 ไม่ผ่าน**, `run_tests.py`: **ALL PASSED**, pool stress: ผ่าน
นอกจากนี้ได้รันชุดทดสอบด้วย ThreadSanitizer, AddressSanitizer และ UndefinedBehaviorSanitizer ด้วย

## Bug ที่เจอจากการทดสอบและแก้แล้ว

- **Greyscale / ขาวดำไม่เป็นกลาง (v1.2)**: ฟิล์มขาวดำ หรือเปิด Monochrome แล้วยังมีเกรนสี halation สีแดง และ curve ต่อช่องสีทำให้ภาพติดสี
  → ถ้าภาพเป็นขาวดำ ทุกขั้นหลังจากนั้นเป็นกลาง (มีเทสต์ยืนยัน 4 กรณี)
- **Print Highlight Rolloff แทบไม่มีผล** (เจอจากเทสต์ v1.2) → เปลี่ยนเป็น shoulder ที่บีบเฉพาะส่วนเหนือเทากลาง
- **Crash ใน Resolve (Mac) ตอนเปิด full resolution** มี 2 สาเหตุ แก้ทั้งคู่แล้ว (v1.1.1)
  1. Thread pool: worker เช็กว่ามีงาน แล้วไปหยิบงานซ้ำอีกครั้ง ช่วงเสี้ยววินาทีนั้นงานอาจหมดไปแล้ว ทำให้ได้ null และ crash
     เกิดบ่อยขึ้นเมื่อ CPU มีหลาย core และภาพใหญ่ เทสต์ pool stress ทำให้ตัวเก่า crash ได้ทุกครั้ง ส่วนตัวใหม่ผ่าน
  2. ภาพที่มี NaN / Inf ทำให้ index ของตาราง grain / encoder ผิด จึง crash ตอนนี้ค่าเสียจะถูกกรองตั้งแต่ตอนอ่านภาพ
     และผลลัพธ์รับประกันว่าไม่มี NaN
  - error ภายใน worker thread จะถูกส่งกลับไปให้ Resolve แทนการปิดโปรแกรมทั้งตัว

- **False Color Stops** อ่านค่าเพี้ยน ~1 stop ในส่วนมืดมาก (เพราะ DaVinci Intermediate ไม่ใช่ log ล้วนในส่วนมืด) → คำนวณ stop จากค่า linear จริง
- **Halation threshold**: ตั้ง threshold สูงขึ้นแต่ไฟที่สว่างมาก ๆ กลับ glow มากขึ้น → แก้เพดานพลังงานให้คงที่
- **Grain test card**: แถบ stop ในการ์ดไม่ตรงกับ stop จริง → แก้แล้ว
- **Render พร้อมกันหลายเฟรม** (Resolve ทำแบบนี้): เดิมใช้ buffer ร่วมกัน อาจทำให้ภาพเพี้ยน → แต่ละ render มี buffer ของตัวเอง
- **False Color / Zebra กระพริบเป็นจุดเมื่อมี grain** → View วัดแสงอ่านภาพก่อนใส่ grain (Greyscale / ช่องสี ยังเห็น grain)

## ความเร็ว (ก่อน → หลัง optimize)

เครื่องทดสอบ: CPU 4 threads, เวลารวมการ copy ภาพของ host แล้ว (ใน Resolve จริงจะเร็ว/ช้ากว่านี้ตามเครื่อง)

| Node | เดิม HD | ใหม่ HD | เดิม 4K | ใหม่ 4K |
|---|---|---|---|---|
| 01 Input | 36 ms | 17 ms | 250 ms | 100 ms |
| 07 FilmLook | 259 ms | 57 ms | 1147 ms | 252 ms |
| 08 Output | 153 ms | 34 ms | 688 ms | 165 ms |
| Grain | 145 ms | 22 ms | — | — |
| Halation | 80 ms | 40 ms | — | — |
| RapidGrade | 434 ms | 94 ms | 1921 ms | 377 ms |
| **ต่อ node 01–08 แบบเดิม** | **~665 ms** | — | **~3.7 s** | — |
| **All-in-One (ทุกอย่างใน node เดียว)** | — | **95 ms** | — | **389 ms** |

→ ทั้ง chain เร็วขึ้นประมาณ **7 เท่า**

v1.2.1 (All-in-One ค่าเริ่มต้น: ฟิล์ม + print + halation + grain, เครื่องเดิม):

| | v1.2 | v1.2.1 |
|---|---|---|
| HD (รวม copy ภาพของ host) | ~95 ms | ~75 ms |
| 4K (รวม copy ภาพของ host) | ~400 ms | ~335 ms |
| engine อย่างเดียว HD (`engine_bench`, ภาพทดสอบ 4K ย่อ) | ~75 ms | ~62 ms |
| engine อย่างเดียว 4K | ~310 ms | ~240 ms |

สิ่งที่เปลี่ยน: เกรดแต่ละพิกเซลครั้งเดียว (pass halation เก็บผลไว้ใช้ต่อ), แปลง DI ↔ linear ด้วยตาราง (ไม่เรียก exp2/log2)
ในส่วนที่ halation ไปถึง, ข้ามพิกเซลมืดตอนคำนวณพลังงาน halation, อ่าน halation ทีละแถว, grain 4 ชั้นในรอบเดียว,
LUT รับค่าต่ำกว่าดำได้ถึง DI −0.125 (เดิมพิกเซลพวกนี้ต้องคำนวณสูตรเต็ม), fmin/fmax ไม่เรียก C runtime,
บัฟเฟอร์ทั้งเฟรมใช้ซ้ำข้ามเฟรม, cache LUT 40 ตัว (เดิม 24) และ grain plate 3 ขนาด (เดิม 2)

v1.4.1 (เครื่องเดิม 4 threads, ดีที่สุดจาก 4 รอบ, รวม copy ภาพของ host):

| | v1.4 | v1.4.1 |
|---|---|---|
| All-in-One ค่าเริ่มต้น HD | 79 ms | 55 ms |
| All-in-One ค่าเริ่มต้น 4K | 330 ms | 260 ms |
| เลื่อน Print Exposure (สร้าง LUT print ใหม่ทุกเฟรม) | 159 ms | 110 ms |
| เลื่อน Film Saturation (สร้าง LUT ฟิล์มใหม่ทุกเฟรม) | 121 ms | 73 ms |
| เปลี่ยนฟิล์มทุกเฟรม | 189 ms | 125 ms |
| เฟรมแรก (สร้าง LUT ทั้งหมด) | 241 ms | 162 ms |
| RapidGrade HD | 82 ms | 62 ms |
| 10 FilmPrint HD / เฟรมแรก | 24 / 196 ms | 20 / 102 ms |
| Grain HD | 19 ms | 14 ms |

สิ่งที่เปลี่ยน (ภาพเหมือนเดิม — ต่างไม่เกิน 5e-5, เกรนสถิติเท่าเดิม):
* print แบบ physical: ผลรวม spectral 36 ช่วงคลื่นเขียนเป็น loop ตรง ๆ ที่ compiler ทำ SIMD ได้ + exp2 แบบ polynomial
  (แม่นระดับ float), เตรียมฟิล์ม (`df_fs_prepare`) ครั้งเดียวต่อเฟรม / cache ต่อ thread ในโหนด 10 — ไม่กระทบ DCTL บน GPU
* สร้าง LUT: จุดกลาง cell ที่ second difference ของ grid เองพิสูจน์ได้ว่าแม่นพอ ไม่ต้องคำนวณสูตรเต็มซ้ำ (ลดงานราวครึ่ง)
* View ปกติ render ทีละขั้นต่อแถว (เกรด → halation → ฟิล์ม → เกรน → output): CPU ทำหลายพิกเซลซ้อนกันได้
  แทนการรอตารางทีละพิกเซล, ฟังก์ชันต่อพิกเซล force-inline
* tetrahedral interpolation แบบไม่มี branch, ตาราง encode จอ index จาก bit ของ float (ไม่มี sqrt), เกรน 4 ชั้นสีอ่านแถวเดียวกันของ plate
* gcc/clang: `-fno-trapping-math` ให้ loop ที่มีการเปรียบเทียบเป็น SIMD ได้ (ผลลัพธ์ไม่เปลี่ยน)

`tests/engine_bench.cpp` วัดความเร็ว engine โดยไม่ต้องมี OFX host (CI รันทุก OS รวม Windows/MSVC):

```
cmake -S ofx -B build -DDF_BUILD_BENCH=ON && cmake --build build --config Release
build/bench/engine_bench 10 [ภาพ.pfm]
```

ระหว่างลาก slider (HD, All-in-One):

| สถานการณ์ | ms/เฟรม |
|---|---|
| เล่นภาพปกติ | ~94 |
| ลาก Contrast / Temp (ต้องสร้าง LUT ใหม่) | ~121 |
| ลาก Halation Amount | ~93 |
| เฟรมแรกหลังเปิด (cold) | ~270 |

### ทำไมเร็วขึ้น

- สีทั้งหมด (WB, contrast, mixer, tone, film, output) ถูกรวมเป็น **3D LUT 65³** สร้างใหม่เฉพาะตอนค่าเปลี่ยน
  จุดที่ LUT ไม่แม่นพอ (ขอบ gamut, สีอิ่มจัด) จะคำนวณตรงแทน จึงไม่เสียความแม่นยำ
- Halation / Bloom blur บนภาพย่อแล้วขยายกลับ (ผลเหมือนเดิม ใช้เวลาน้อยลงมาก)
- Grain ใช้ plate noise ที่สร้างครั้งเดียว แล้วเลื่อนตำแหน่งต่อเฟรม
- ส่วนที่ปิดหรือค่าเป็นกลางจะถูกข้าม
- Thread pool ถาวร ไม่ต้องสร้าง thread ใหม่ทุกเฟรม และ LUT ใช้ร่วมกันทุก instance

### ถ้ายังกระตุก

- Playback → Render Cache → **Smart** แล้วคลิกขวา node → **Node Cache → On** (แถบแดงเหนือคลิปกลายเป็นน้ำเงินเมื่อ cache เสร็จ)
- ใช้ **Proxy / Optimized Media** หรือลด Timeline Proxy Resolution เป็น Half/Quarter
- ปิด Grain / Halation ระหว่างเกรด แล้วเปิดตอน render
- DaVinci Resolve **Studio**: ใช้ DCTL (รันบน GPU) แทน OFX จะลื่นที่สุด

v1.4.2 — GPU (Metal) บน macOS:
* `ofx/src/df_gpu_kernels.h` คือ kernel ต่อพิกเซลของ engine (เกรด → พลังงาน halation/bloom ลง grid → box blur 3 รอบ
  → ฟิล์ม → เกรน → output → ตาราง encode จอ) เขียนครั้งเดียว compile ได้ทั้ง Metal (ตอน runtime ใน Resolve) และ C++
* `tests/gpu_test.cpp` (CI ทุก OS): รัน kernel แบบ emulate บน CPU เทียบกับ `dfRender` 10 กรณี (halation core, bloom,
  gate weave + flicker, เกรน mono / สีเต็ม, RapidGrade energy LUT, ไม่มี output ฯลฯ) — ต่างไม่เกิน ~0.002;
  บน macOS รันบน GPU จริงเทียบผล emulate อีกชั้น + วัดความเร็ว UHD CPU vs GPU
* บน GPU ทุก stage สีใช้ LUT 65³ เสมอ (CPU คำนวณสูตรเต็มใน cell ที่ LUT ไม่แม่น): ภาพจริงต่าง > 1/255 แค่ 0–0.04% ของพิกเซล
  (สีอิ่มจัดมาก) — ปิด **GPU Acceleration (Metal)** ถ้าต้องการสูตรเต็ม

v1.5 — GPU (Metal) เขียนใหม่:
* วัดแบบ **เล่นต่อเนื่อง** (ส่งหลายเฟรมต่อกัน) บน GPU ของ Mac ใน CI ("Apple Paravirtual device") ทั้งรุ่นเก่าและใหม่บนเครื่องเดียวกัน:

  | UHD 3840x2160, ms/เฟรม | v1.4.2 | v1.5 |
  |---|---|---|
  | copy ภาพเฉย ๆ (ขีดต่ำสุดของเครื่อง) | 5.8 | 5.8 |
  | สีล้วน | 6.2 | 5.6 |
  | ลุคปกติ (grain + halation) | 19.4 | 10.1 |
  | + bloom + halation core | 26.8 | 12.1 |

  (ตัวเลข 57 ms ของ v1.4.2 ในเอกสารเดิมวัดทีละเฟรมขณะ GPU อยู่ในโหมดประหยัดพลังงาน จึงสูงเกินจริง)
* `tests/test_metal_host.py` (macOS): โฮสต์ทดสอบส่งภาพเป็น GPU buffer + Metal command queue แบบเดียวกับ Resolve แล้วเทียบกับการ render บน CPU
  ทุกปลั๊กอิน พร้อมเช็กว่าใช้ GPU จริง — ยังไม่ใช่การทดสอบใน Resolve จริง
* half float และ fast math ถูกลองแล้ว: ไม่เร็วขึ้น และ half float ทำให้ 0.26% ของพิกเซลเพี้ยนเกิน 1/255 จึงไม่ใช้
