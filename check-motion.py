"""Compare two QEMU captures with the same cursor and no other UI changes."""
import argparse
from PIL import Image, ImageChops


def check(before, after):
    # a16-motion uses AppKit points from the lower left, with a non-Retina
    # QHD screen. Include the window shadow and title but omit Dock and clock.
    roi = (40, 550, 2480, 1160)
    images = []
    for path in (before, after):
        with Image.open(path) as image:
            if image.size != (2560, 1440):
                raise ValueError("Expected native QHD captures")
            images.append(image.crop(roi).convert("RGB"))
    delta = ImageChops.difference(*images)
    red, green, blue = delta.split()
    mask = ImageChops.lighter(ImageChops.lighter(red, green), blue)
    return sum(mask.histogram()[9:]), mask.point(lambda n: 255 if n > 8 else 0).getbbox()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before")
    parser.add_argument("after")
    args = parser.parse_args()
    changed, box = check(args.before, args.after)
    print(f"{changed} changed pixels at >8 levels. Bounding box relative to ROI: {box}")
    print("Inspect differences visually. This does not detect transient tearing.")
