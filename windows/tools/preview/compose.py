# Puts the rendered panel over a simulated Windows 11 acrylic backdrop (blurred desktop behind the window).
import numpy as np, cv2, sys
raw, W, H, out, bgsrc = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4], sys.argv[5]
ui = np.fromfile(raw, np.float32).reshape(H, W, 4)
# desktop behind: a game frame, stretched to a larger desktop, the window sits on its right side
desk = cv2.imread(bgsrc)[..., ::-1].astype(np.float32) / 255
DW, DH = int(W * 2.6), int(H * 1.25)
desk = cv2.resize(desk, (DW, DH), interpolation=cv2.INTER_CUBIC)
x0, y0 = DW - W - int(40 * W / 420), int(DH * 0.1)
behind = desk[y0:y0 + H, x0:x0 + W]
blur = cv2.GaussianBlur(behind, (0, 0), sigmaX=W / 420 * 30)
lum = blur.mean(2, keepdims=True)
acrylic = (blur * 0.75 + lum * 0.25) * 0.55 + np.array([0.12, 0.12, 0.13]) * 0.45
acrylic += np.random.default_rng(0).normal(0, 0.006, acrylic.shape)
comp = ui[..., :3] + acrylic * (1 - ui[..., 3:4])
img = desk.copy()
img[y0:y0 + H, x0:x0 + W] = comp
# window shadow + 8px rounded corners mask like Windows 11
mask = np.zeros((H, W), np.uint8)
r = int(8 * W / 420)
cv2.rectangle(mask, (r, 0), (W - r, H), 255, -1); cv2.rectangle(mask, (0, r), (W, H - r), 255, -1)
for cx, cy in [(r, r), (W - r - 1, r), (r, H - r - 1), (W - r - 1, H - r - 1)]: cv2.circle(mask, (cx, cy), r, 255, -1, cv2.LINE_AA)
m = mask[..., None] / 255.0
img[y0:y0 + H, x0:x0 + W] = comp * m + desk[y0:y0 + H, x0:x0 + W] * (1 - m)
crop = img[max(0, y0 - 30):y0 + H + 30, x0 - 60:min(DW, x0 + W + 40)]
cv2.imwrite(out, (crop.clip(0, 1) * 255).astype(np.uint8)[..., ::-1], [cv2.IMWRITE_JPEG_QUALITY, 92])
