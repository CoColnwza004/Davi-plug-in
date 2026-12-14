#!/usr/bin/env python3
"""Writes docs/NODES.md (parameter reference) from the DCTL sources + Thai descriptions."""
import os, re, sys
sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tests"))
from dctl_harness import parse_params

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
D = os.path.join(ROOT, "dctl", "DaviFilm")

NODE_TH = {
 "01_DaviFilm_Input": "ถอดรหัส Log ของกล้อง → พื้นที่ทำงาน DWG / DaVinci Intermediate (node แรกของ PowerGrade)",
 "02_DaviFilm_WhiteBalance": "White balance แบบ chromatic adaptation (CAT02) ในแสงเชิงเส้น + exposure + gain แยกช่อง",
 "03_DaviFilm_Contrast": "คอนทราสต์ในโดเมน log รอบ pivot พร้อมปรับช่วงมืด/สว่างเป็นหน่วย stop",
 "04_DaviFilm_RGB_Mixer": "Channel mixer + offset/contrast แยก R G B (แยกสี RGB)",
 "05_DaviFilm_Color_Separation": "ปรับ Hue/Sat/Lum แยก 6 ช่วงสี",
 "06_DaviFilm_Tone": "ทำโทน: split toning, fade, saturation, vibrance, density",
 "07_DaviFilm_FilmLook": "จำลองฟิล์ม + halation + bloom + grain + โหมดดูผล",
 "08_DaviFilm_Output": "คืนจาก log เป็นสีปกติ: tone mapping + gamut mapping + encode ตามจอ",
 "09_DaviFilm_Inspector": "เครื่องมือดูภาพ: false color, greyscale, zebra, clipping (ปิดก่อน render)",
 "10_DaviFilm_FilmPrint": "สีฟิล์ม v1.3 ทั้งระบบในโหนดเดียว (DWG/DI → จอ): เนกาทีฟ 52 ตัว + การล้าง → printer lights → print 12 แบบ — ตรงกับ All-in-One (Physical Film) ดู FILM_SCIENCE.md",
 "DaviFilm_Grain": "Film grain แยกเดี่ยว (เข้า-ออก DWG/DI)",
 "DaviFilm_Halation": "Halation + bloom แยกเดี่ยว (เข้า-ออก DWG/DI)",
 "DaviFilm_RapidGrade": "ทุกอย่างใน node เดียว: กล้อง Log → film look → จอ",
}
P_TH = {
 "uiCamera": "โปรไฟล์ Log + gamut ของกล้อง", "uiCam": "โปรไฟล์ Log + gamut ของกล้อง",
 "uiExposure": "ปรับแสง หน่วย stop (+1 = สว่างขึ้น 2 เท่า)",
 "uiTemp": "อุณหภูมิสี: + อุ่นขึ้น (ส้ม), − เย็นลง (ฟ้า)", "uiTint": "Tint: + ม่วงแดง, − เขียว",
 "uiGainR": "ตัวคูณช่องแดง", "uiGainG": "ตัวคูณช่องเขียว", "uiGainB": "ตัวคูณช่องน้ำเงิน",
 "uiContrast": "คอนทราสต์ (1 = ไม่เปลี่ยน)", "uiPivot": "จุดหมุนคอนทราสต์ (0.336 = เทา 18%)",
 "uiShadows": "ยก/กดช่วงมืด หน่วย stop", "uiHighlights": "ยก/กดช่วงสว่าง หน่วย stop",
 "uiBlackpt": "ระดับดำ: + ยกดำ, − กดดำ", "uiSoftclip": "ม้วน highlight ให้นุ่มก่อนชนขาว",
 "uiMode": "Per Channel = แบบฟิล์ม (คอนทราสต์เพิ่มสีด้วย) / Luminance = ไม่เปลี่ยนความอิ่มสี",
 "uiPreserve": "รักษาความสว่างเดิมเมื่อผสมช่อง (normalize แต่ละแถวให้รวม = 1)",
 "uiMono": "ทำขาวดำจากสัดส่วนที่ผสม", "uiView": "โหมดแสดงผล (ดูรายละเอียดใน TOOLS.md)",
 "uiGsat": "ความอิ่มสีรวม", "uiShHue": "สีของเงา (องศา)", "uiShAmt": "ความแรงสีในเงา",
 "uiMidHue": "สีของ mid-tone", "uiMidAmt": "ความแรงสี mid-tone", "uiHiHue": "สีของ highlight", "uiHiAmt": "ความแรงสี highlight",
 "uiBalance": "เลื่อนจุดแบ่งเงา/สว่าง", "uiFade": "ยกดำแบบ matte (ฟิล์มเก่า)", "uiSat": "ความอิ่มสี",
 "uiVib": "Vibrance: เพิ่มสีเฉพาะส่วนที่สียังจืด", "uiDensity": "Color density: สีอิ่มจะเข้มลงแบบฟิล์ม",
 "uiStock": "ชนิดฟิล์ม", "uiStrength": "ความแรงของ look (0 = ไม่ใส่)", "uiWarmth": "แสงพิมพ์: + อุ่น, − เย็น",
 "uiHalAmt": "ความแรง halation (แสงเรืองสีแดง-ส้มรอบจุดสว่าง)", "uiHalRad": "รัศมี halation (% ความกว้างภาพ)",
 "uiHalThr": "ความสว่างขั้นต่ำที่เกิด halation (stop เหนือเทา 18%)", "uiHalHue": "สีของ halation (0 = แดง, 30 = ส้ม)",
 "uiHalSat": "ความอิ่มสีของ halation", "uiBloomAmt": "ความแรง bloom (แสงฟุ้งสีขาว)", "uiBloomRad": "รัศมี bloom (% ความกว้าง)",
 "uiBloomThr": "ความสว่างขั้นต่ำของ bloom (stop)", "uiGrainAmt": "ปริมาณเกรน", "uiAmt": "ปริมาณเกรน",
 "uiGrainSize": "ขนาดเม็ดเกรน (pixel)", "uiSize": "ขนาดเม็ดเกรน (pixel)", "uiGrainChroma": "เกรนสี (0 = ขาวดำ, 1 = สีล้วน)",
 "uiChroma": "เกรนสี (0 = ขาวดำ, 1 = สีล้วน)", "uiGrainShadow": "เน้นเกรนในเงา (+) หรือ mid (−)", "uiShadow": "เน้นเกรนในเงา (+) หรือ mid (−)",
 "uiSeed": "รูปแบบสุ่มของเกรน (DCTL: keyframe เพื่อให้เกรนเคลื่อนไหว)", "uiSplit": "ตำแหน่งเส้นแบ่ง before/after",
 "uiBoost": "ขยายความแรงในโหมดดูผล", "uiDisplay": "จอ/มาตรฐานปลายทาง", "uiCurve": "เส้นโค้งโทน (print curve)",
 "uiMidpct": "ระดับเทา 18% บนจอ (%)", "uiToe": "ความนุ่มของดำ", "uiWhite": "กี่ stop เหนือเทา 18% ถึงจะเป็นขาวสุด",
 "uiHuep": "รักษา hue ของสีสว่างจัด (0 = แบบฟิล์ม, 1 = รักษาสีเดิม)", "uiGamut": "บีบสีที่เกินขอบเขตจอ",
 "uiSource": "สัญญาณที่เข้ามา: Display (หลัง node 08) หรือ DaVinci Intermediate (ก่อน node 08)",
 "uiLegend": "แสดงแถบคำอธิบายสีด้านล่าง", "uiZhi": "zebra แดง: เกิน IRE นี้", "uiZlo": "zebra ฟ้า: ต่ำกว่า IRE นี้",
 "uiPrint": "", "uiRapid": "",
}
for c, n in (("R", "แดง"), ("G", "เขียว"), ("B", "น้ำเงิน")):
    P_TH[f"uiOff{c}"] = f"เลื่อนระดับช่อง{n} (offset ใน log)"
    P_TH[f"uiCon{c}"] = f"คอนทราสต์ช่อง{n}"
for a, an in (("R", "แดง"), ("G", "เขียว"), ("B", "น้ำเงิน")):
    for b, bn in (("r", "แดง"), ("g", "เขียว"), ("b", "น้ำเงิน")):
        P_TH[f"ui{a}{b}"] = f"สัดส่วนช่อง{bn}ที่ผสมเข้าช่อง{an}"
for k, n in (("R", "แดง"), ("Y", "เหลือง/ผิว"), ("G", "เขียว"), ("C", "ฟ้า"), ("B", "น้ำเงิน"), ("M", "ม่วง")):
    P_TH[f"ui{k}H"] = f"หมุน hue ของสี{n} (องศา)"; P_TH[f"ui{k}S"] = f"ความอิ่มสี{n}"; P_TH[f"ui{k}L"] = f"ความสว่างสี{n} (stop)"

# node-specific descriptions (same parameter name, different meaning)
P_NODE = {"10_DaviFilm_FilmPrint": {
 "uiStock": "ฟิล์มที่ใส่กล้อง (เนกาทีฟ / สไลด์ / ขาวดำ)",
 "uiProcess": "การล้างฟิล์ม: push / pull / bleach bypass / ENR / cross / flash",
 "uiProcAmt": "ความแรงของการล้าง (ใช้กับ bleach bypass / ENR / cross / flash)",
 "uiFilmExpo": "แสงที่เข้าฟิล์ม หน่วย stop", "uiFilmCon": "gamma ของเนกาทีฟ (ความแรงของการล้าง)",
 "uiFilmSat": "การแยกสีของเนกาทีฟ (inter-layer): 0 = ขาวดำ, 1 = ตามฟิล์ม",
 "uiWarmth": "เหมือนฟิลเตอร์ 85 / 80 หน้าเลนส์: + อุ่น, − เย็น",
 "uiPrint": "ฟิล์มพิมพ์ / การสแกน / กระดาษ / ฉายสไลด์ · None = ส่งเนกาทีฟออกเป็น DWG/DI (ต่อด้วย 08 Output)",
 "uiPrintExpo": "+ = print สว่างขึ้น (ไฟเครื่องพิมพ์)",
 "uiLightR": "printer point (12 = 1 stop): + แดงขึ้น, − ฟ้า", "uiLightG": "+ เขียวขึ้น, − ม่วงแดง", "uiLightB": "+ น้ำเงินขึ้น, − เหลือง",
 "uiPrintCon": "ความชันของ print", "uiPrintBlack": "+ ดำลึก, − ดำซีด", "uiPrintRoll": "+ ไฮไลต์นุ่มยาวขึ้น",
 "uiPrintSat": "ความอิ่มสีของ print", "uiPrintFlash": "pre-flash ของฟิล์มพิมพ์: ไฮไลต์นุ่มและเทาลง",
 "uiPrintProc": "bleach bypass / ENR ของฟิล์มพิมพ์: ดำลึก สีน้อยลง", "uiPrintSilver": "เก็บเงินไว้ใน print มากแค่ไหน",
 "uiToning": "toning ของ print (เห็นชัดกับขาวดำ)", "uiToneAmt": "ความแรงของ toning",
 "uiMono": "ทำทั้งระบบเป็นขาวดำ",
}}

out = ["# DaviFilm — คู่มือพารามิเตอร์ทุก node", "",
       "_ไฟล์นี้สร้างอัตโนมัติจาก `tools/gen_param_docs.py` (อ่านค่าจาก DCTL โดยตรง) — ชื่อพารามิเตอร์ใน OFX ตรงกับใน DCTL_", ""]
for fn in sorted(f for f in os.listdir(D) if f.endswith(".dctl")):
    base = fn[:-5]
    params = parse_params(open(os.path.join(D, fn)).read())
    out += [f"## {base.replace('_', ' ')}", "", NODE_TH.get(base, ""), "",
            "| พารามิเตอร์ | ค่าเริ่มต้น | ช่วง | คำอธิบาย |", "|---|---|---|---|"]
    for p in params:
        k = p["kind"]
        if k == "DCTLUI_COMBO_BOX":
            dflt = p["labels"][int(p["default"])]; rng = " · ".join(p["labels"])
        elif k == "DCTLUI_CHECK_BOX":
            dflt = "เปิด" if int(p["default"]) else "ปิด"; rng = "เปิด/ปิด"
        else:
            dflt = p["default"]; rng = f"{p['min']} … {p['max']}"
        out.append(f"| {p['label']} | {dflt} | {rng} | {P_NODE.get(base, {}).get(p['name'], P_TH.get(p['name'], ''))} |")
    out.append("")
open(os.path.join(ROOT, "docs", "NODES.md"), "w").write("\n".join(out))
print("docs/NODES.md written")
