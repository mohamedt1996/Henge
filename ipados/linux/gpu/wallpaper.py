#!/usr/bin/env python3
"""wallpaper.py SYSTEM_ROOT OUTPUT_DIR: iPadOS's still wallpaper 7570 with PNG images, for addon.py --wallpaper OUTPUT_DIR.

The wallpaper's two layers are HEIC images, which ImageIO decodes only with a hardware HEVC decoder, and the VM has none: it
is black when chosen. (iPadOS 27 starts with another one, a scene drawn with Metal, which needs no images.) The kernel mounts these copies over the two layers (UniXNU's native_gpu_addon_prepare; the sealed system
stays as it is). UniXNU's make-wallpaper-overlay.py does the same on a Mac, with sips.

SYSTEM_ROOT holds the OS image's Library/Wallpaper/Collections/iPadOS_17~ipad.wallpaperCollection (7z x os.img 'Library/Wallpaper/*').
OUTPUT_DIR gets wallpaper/ and wallpaper-floating/. They are Apple's pictures: never publish them. Needs pillow and pillow-heif."""
import re
import sys
from pathlib import Path
from urllib.parse import unquote

from PIL import Image
import pillow_heif

BASE = ('Library/Wallpaper/Collections/iPadOS_17~ipad.wallpaperCollection/Wallpapers/7570.iPadOS_17-1032w-1376h@2x~ipad.wallpaper/'
        '7570.iPadOS_17_{}-1032w-1376h@2x~ipad.ca')
# The floating shapes are blurred: those wider than 1000 pixels at a third of their size, as the layers stretch them anyway.
LAYERS = {'wallpaper': ('Background', None), 'wallpaper-floating': ('Floating', 1000)}


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    pillow_heif.register_heif_opener()
    for name, (layer, widest) in LAYERS.items():
        source, out = Path(sys.argv[1]) / BASE.format(layer), Path(sys.argv[2]) / name
        out.mkdir(parents=True)
        for plain in ('index.xml', 'assetManifest.caml'):
            (out / plain).write_bytes((source / plain).read_bytes())
        caml = (source / 'main.caml').read_text()
        for image in sorted(set(re.findall(r'"/?assets/([^"]+)\.HEIC"', caml))):
            png = unquote(image).replace(' ', '-') + '.png'
            caml = caml.replace(f'"/assets/{image}.HEIC"', f'"/{png}"').replace(f'"assets/{image}.HEIC"', f'"{png}"')
            picture = Image.open(source / 'assets' / (unquote(image) + '.HEIC'))
            profile = picture.info.get('icc_profile')
            if widest and picture.width > widest:
                picture = picture.resize((picture.width // 3, picture.height // 3), Image.LANCZOS)
            picture.save(out / png, optimize=True, **({'icc_profile': profile} if profile else {}))
        assert '.HEIC"' not in caml, f'{layer}: main.caml still names a HEIC image'
        (out / 'main.caml').write_text(caml)
        print(name, sum(p.stat().st_size for p in out.iterdir()), 'bytes', len(list(out.iterdir())), 'files')


if __name__ == '__main__':
    main()
