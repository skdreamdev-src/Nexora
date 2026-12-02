"""Draws Scripts/portable/Nexora.ico (the portable launcher's icon). Needs Pillow."""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

S = 512
img = Image.new("RGBA", (S, S), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
d.rounded_rectangle([16, 16, S - 16, S - 16], radius=96, fill=(14, 17, 23, 255))
d.ellipse([70, 70, S - 70, S - 70], outline=(255, 90, 54, 255), width=34)   # the glowing glove ring
d.ellipse([132, 132, S - 132, S - 132], outline=(46, 196, 214, 255), width=14)  # target ring
font = ImageFont.truetype("C:/Windows/Fonts/segoeuib.ttf", 230)
box = d.textbbox((0, 0), "N", font=font)
w, h = box[2] - box[0], box[3] - box[1]
d.text(((S - w) / 2 - box[0], (S - h) / 2 - box[1]), "N", font=font, fill=(245, 247, 250, 255))
out = Path(__file__).with_name("Nexora.ico")
img.save(out, sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
img.resize((256, 256), Image.LANCZOS).save(Path(__file__).with_name("Nexora_icon_preview.png"))
print(out, out.stat().st_size)
