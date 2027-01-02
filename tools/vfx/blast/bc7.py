"""RGBA 그림을 BC7(모드 6)으로 줄여 밉맵까지 든 DDS로 쓴다. 부드러운 그림에 맞는 모드 하나만 쓴다."""
import struct
import numpy as np
WEIGHTS = np.array([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64], np.int32)
def blocks(img):
    h, w = img.shape[:2]; return img.reshape(h // 4, 4, w // 4, 4, 4).swapaxes(1, 2).reshape(-1, 16, 4)
def ends(px, lo, hi):
    """끝점을 7비트와 짝수 비트로 줄인다. 짝수 비트 둘 중 오차가 작은 쪽을 고른다."""
    out = []
    for e in (lo, hi):
        best = None
        for p in (0, 1):
            q = np.clip(np.rint((e - p) / 2), 0, 127).astype(np.int32); err = ((q * 2 + p - e) ** 2).sum(-1)
            if best is None: best = (q, np.full(len(e), p), err)
            else: m = err < best[2]; best = (np.where(m[:, None], q, best[0]), np.where(m, p, best[1]), np.minimum(err, best[2]))
        out.append(best[:2])
    return out
def pick(px, a, b):
    pal = ((64 - WEIGHTS)[None, :, None] * a[:, None] + WEIGHTS[None, :, None] * b[:, None] + 32) >> 6
    err = ((px[:, :, None, :] - pal[:, None]) ** 2).sum(-1); idx = err.argmin(-1); return idx, np.take_along_axis(err, idx[..., None], -1)[..., 0].sum(-1)
def encode(img):
    px = blocks(img.astype(np.float32)); out = np.zeros((len(px), 16), np.uint8)
    for at in range(0, len(px), 16384):
        p = px[at:at + 16384]; mid = p.mean(1, keepdims=True); q = p - mid; cov = np.einsum("nij,nik->njk", q, q)
        v = np.ones((len(p), 4), np.float32) * (p.max(1) - p.min(1) + 1e-3)
        for _ in range(8): v = np.einsum("njk,nk->nj", cov, v); v /= np.linalg.norm(v, axis=-1, keepdims=True) + 1e-9
        t = np.einsum("nij,nj->ni", q, v); lo, hi = mid[:, 0] + v * t.min(1)[:, None], mid[:, 0] + v * t.max(1)[:, None]; pi = p.astype(np.int32); best = None
        for step in range(3):
            (qa, pa), (qb, pb) = ends(p, np.clip(lo, 0, 255), np.clip(hi, 0, 255)); idx, err = pick(pi, qa * 2 + pa[:, None], qb * 2 + pb[:, None])
            if best is None: best = [qa, pa, qb, pb, idx, err]
            else:
                m = err < best[5]
                for i, new in enumerate((qa, pa, qb, pb, idx, err)): best[i] = np.where(m.reshape(-1, *[1] * (new.ndim - 1)), new, best[i])
            w = WEIGHTS[idx] / 64.0; aa, bb, ab = ((1 - w) ** 2).sum(1), (w ** 2).sum(1), (w * (1 - w)).sum(1); det = aa * bb - ab * ab; ok = np.abs(det) > 1e-6; det = np.where(ok, det, 1)
            ra, rb = np.einsum("ni,nij->nj", 1 - w, p), np.einsum("ni,nij->nj", w, p)
            lo = np.where(ok[:, None], (ra * bb[:, None] - rb * ab[:, None]) / det[:, None], lo); hi = np.where(ok[:, None], (rb * aa[:, None] - ra * ab[:, None]) / det[:, None], hi)
        qa, pa, qb, pb, idx, _ = best; flip = idx[:, 0] >= 8   # 첫 번호의 맨 위 비트는 0이어야 한다.
        qa, qb = np.where(flip[:, None], qb, qa), np.where(flip[:, None], qa, qb); pa, pb = np.where(flip, pb, pa), np.where(flip, pa, pb); idx = np.where(flip[:, None], 15 - idx, idx)
        bits = np.zeros((len(p), 128), np.uint8); bits[:, 6] = 1; pos = 7
        def put(val, n):
            nonlocal pos
            for k in range(n): bits[:, pos + k] = (val >> k) & 1
            pos += n
        for ch in range(4): put(qa[:, ch], 7); put(qb[:, ch], 7)
        put(pa, 1); put(pb, 1); put(idx[:, 0], 3)
        for i in range(1, 16): put(idx[:, i], 4)
        out[at:at + len(p)] = np.packbits(bits, axis=1, bitorder="little")
    return out.tobytes()
def write_dds(path, mips):
    """mips: 큰 것부터 uint8 RGBA. 크기는 4의 배수."""
    h, w = mips[0].shape[:2]; data = [encode(m) for m in mips]
    head = struct.pack("<4s7I44x", b"DDS ", 124, 0x1 | 0x2 | 0x4 | 0x1000 | 0x20000 | 0x80000, h, w, len(data[0]), 0, len(mips)) + struct.pack("<2I4s5I", 32, 0x4, b"DX10", 0, 0, 0, 0, 0) + struct.pack("<5I", 0x1000 | 0x8 | 0x400000, 0, 0, 0, 0)
    open(path, "wb").write(head + struct.pack("<5I", 98, 3, 0, 1, 0) + b"".join(data))
