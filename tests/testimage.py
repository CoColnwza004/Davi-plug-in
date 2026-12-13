#!/usr/bin/env python3
"""Synthetic scene-linear test chart, encoded to camera log, plus PFM/PNG helpers."""
import sys, numpy as np

DWG_FROM_709 = np.array([[0.56276746, 0.32351659, 0.11371596],
                         [0.07775464, 0.74957735, 0.17266802],
                         [0.06466920, 0.19199869, 0.74333211]])
AWG3_TO_DWG = np.array([[0.88505849, 0.10359376, 0.01134774],
                        [0.06922662, 0.91943152, 0.01134186],
                        [0.07536848, 0.05279596, 0.87183556]])
# ColorChecker Classic, sRGB 8-bit reference values
CC = [(115,82,68),(194,150,130),(98,122,157),(87,108,67),(133,128,177),(103,189,170),
      (214,126,44),(80,91,166),(193,90,99),(94,60,108),(157,188,64),(224,163,46),
      (56,61,150),(70,148,73),(175,54,60),(231,199,31),(187,86,149),(8,133,161),
      (243,243,242),(200,200,200),(160,160,160),(122,122,121),(85,85,85),(52,52,52)]

def srgb_to_lin(v):
    v = np.asarray(v, float) / 255.0
    return np.where(v <= 0.04045, v / 12.92, ((v + 0.055) / 1.055) ** 2.4)

def scene(w=960, h=540):
    yy, xx = np.mgrid[0:h, 0:w].astype(float)
    img = np.zeros((h, w, 3))
    # background: sky-ish vertical gradient (Rec.709 linear)
    t = yy / h
    img[..., 0] = 0.05 + 0.10 * t
    img[..., 1] = 0.07 + 0.08 * t
    img[..., 2] = 0.14 - 0.06 * t
    # colour checker 6x4 (18% grey patch exposed to ~0.18)
    pw, ph, x0, y0 = 70, 62, 30, 30
    for i, c in enumerate(CC):
        r, k = divmod(i, 6)
        img[y0 + r * (ph + 6): y0 + r * (ph + 6) + ph, x0 + k * (pw + 6): x0 + k * (pw + 6) + pw] = srgb_to_lin(c) * 0.9
    # skin tones
    skins = [(255,219,172),(241,194,125),(224,172,105),(198,134,66),(141,85,36),(92,58,30)]
    for i, c in enumerate(skins):
        img[330:400, 30 + i * 76: 30 + i * 76 + 70] = srgb_to_lin(c) * 0.8
    # grey ramp -8 .. +8 stops around 18%
    ramp = 0.18 * 2.0 ** ((xx / w) * 16.0 - 8.0)
    img[430:480] = ramp[430:480, :, None]
    # stepped grey -6..+6 stops
    st = np.floor(xx / w * 13) - 6
    img[490:530] = (0.18 * 2.0 ** st)[490:530, :, None]
    # highlights: warm lamps, a blue neon tube, a white window
    for cx, cy, r, col in [(560, 120, 9, (40, 30, 18)), (640, 200, 5, (60, 55, 45)), (720, 110, 14, (25, 20, 12))]:
        m = (xx - cx) ** 2 + (yy - cy) ** 2 < r * r
        img[m] = col
    img[260:268, 520:900] = (2, 6, 30)
    img[300:400, 800:900] = (12, 12, 12)
    # dark interior detail
    img[300:400, 520:780] = 0.01 + 0.02 * ((xx[300:400, 520:780] // 20 + yy[300:400, 520:780] // 20) % 2)[..., None]
    return img  # linear Rec.709

def to_dwg(lin709): return lin709 @ DWG_FROM_709.T

def logc3_encode(x):
    a, b, c, d, e, f, cut = 5.555556, 0.052272, 0.247190, 0.385537, 5.367655, 0.092809, 0.010591
    return np.where(x > cut, c * np.log10(np.maximum(a * x + b, 1e-9)) + d, e * x + f)

def di_encode(x):
    return np.where(x <= 0.00262409, x * 10.44426855, (np.log2(np.maximum(x + 0.0075, 1e-9)) + 7.0) * 0.07329248)

def write_pfm(fn, img):
    h, w, _ = img.shape
    with open(fn, "wb") as f:
        f.write(f"PF\n{w} {h}\n-1.0\n".encode())
        f.write(np.ascontiguousarray(img[::-1].astype("<f4")).tobytes())

def read_pfm(fn):
    with open(fn, "rb") as f:
        assert f.readline().strip() == b"PF"
        w, h = map(int, f.readline().split()); s = float(f.readline())
        d = np.frombuffer(f.read(), "<f4" if s < 0 else ">f4").reshape(h, w, 3)
    return d[::-1].copy()

def pfm_to_png(src, dst):
    from PIL import Image
    d = np.clip(read_pfm(src), 0, 1)
    Image.fromarray((d * 255 + 0.5).astype(np.uint8)).save(dst)

if __name__ == "__main__":
    if sys.argv[1] == "make":
        lin = to_dwg(scene())
        write_pfm(sys.argv[2], di_encode(lin))                              # DI / DWG
        awg3 = lin @ np.linalg.inv(AWG3_TO_DWG).T
        write_pfm(sys.argv[3], logc3_encode(awg3))                          # LogC3 / AWG3
    elif sys.argv[1] == "png":
        pfm_to_png(sys.argv[2], sys.argv[3])
