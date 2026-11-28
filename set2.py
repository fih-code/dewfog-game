from PIL import Image, ImageDraw

W, H = 20, 24

PAL = {
    '.': None,
    'K': (27, 23, 38),     # outline
    'e': (27, 23, 38),     # eye
    's': (241, 198, 160),  # skin
    'z': (211, 154, 120),  # skin shade
    'p': (239, 143, 143),  # cheeks
    'h': (74, 44, 29),     # dark hair
    'H': (227, 181, 74),   # blond hair
    'w': (244, 240, 230),  # white
    'q': (190, 186, 178),  # white shade
    'r': (200, 65, 59),    # red
    'd': (140, 42, 42),    # dark red
    'n': (201, 162, 107),  # tan
    'm': (143, 110, 69),   # dark tan
    'b': (61, 111, 196),   # blue
    'B': (38, 71, 133),    # dark blue
    'a': (154, 163, 176),  # steel
    'A': (92, 101, 115),   # dark steel
    'l': (216, 221, 230),  # silver highlight
    'u': (123, 79, 160),   # purple
    'U': (85, 53, 122),    # dark purple
    'y': (241, 207, 75),   # yellow
    'Y': (201, 162, 58),   # straw shade
    'g': (95, 154, 62),    # green
    'G': (62, 106, 42),    # dark green
    'c': (127, 227, 255),  # glow
    'C': (58, 166, 208),   # glow dark
    'o': (224, 122, 46),   # orange
    'x': (122, 74, 42),    # brown
    'X': (84, 50, 30),     # dark brown
    'P': (74, 51, 40),     # boots
}

CHARS = {}

# 1. Kael - young hero, red scarf, sword on back
CHARS["kael"] = [
    "..............l",
    "......KKKKK..Kl",
    "....KKhhhhhKKlK",
    "...KhhhhhhhhKK",
    "...KhhhhhhhhhK",
    "...KhssshsshhK",
    "...KssesssesK",
    "...KssesssesK",
    "....KsssssszK",
    ".....KKKKKKKx",
    "...KrrrrrrrrK",
    "..KrdrrrrrrdrK",
    "..KdKnnnnnnnKrK",
    ".KrKnKnnnnnKnKdK",
    ".KdKsKxxyxxKsKrK",
    ".KrdKnnnnnnnKdrK",
    "..KdKnnmmnnnKdK",
    "...KKKPPKKPPKK",
    "....KPPK.KPPK",
    "...KPPPK.KPPPK",
    "...KKKKK.KKKKK",
]

# 2. Sola - scout with blue headband holding a glowing orb
CHARS["sola"] = [
    ".....KKKKKK",
    "....KHHHHHHK",
    "...KHHHHHHHHK",
    "...KbbbbbbbbKK",
    "...KHssssssHKbK",
    "...KHsessesHK",
    "...KHsessesHK",
    "...KHpsssspHK",
    "..KHHKssssKHHK",
    "..KHK.KKKK.KHK",
    "...KKbbwwbbKK",
    "...KbbbwwbbbK",
    "..KbKbbwwbbKbK",
    "..KbKBbcCbBKbK",
    "..KsKKcwcCKKsK",
    "...KsKcccCKsK",
    "...KbbKCCKbbK",
    "...KBbbbbbbBK",
    "....KKsKKsKK",
    "....KbbK.KbbK",
    "...KBBBK.KBBBK",
    "...KKKKK.KKKKK",
]

# 3. Ironleaf - small knight with leaf plume and round shield
CHARS["ironleaf"] = [
    ".......KK",
    "......KgGK",
    ".....KgGK",
    "....KKKgKKK",
    "...KallaaaaK",
    "..KallaaaaaaK",
    "..KlaaaaaaaaK",
    "..KAKKKKKKKAK",
    "..KAeeAAeeAAK",
    "..KaAAAAAAAaK",
    "...KKaaaaaKK",
    "..KuKaalaaKuK",
    ".KuuKaaaaaKuuK",
    "KKKKuKAaaAKKuKK",
    "KuyuKKaaaaKsKuK",
    "KyyyuKAAAAKKuuK",
    "KuyuKKuuuuuKuUK",
    "KKKKuKuUUuuKUK",
    "...KKKAKKAKKK",
    "....KAAK.KAAK",
    "...KAAAK.KAAAK",
    "...KKKKK.KKKKK",
]

# 4. Pip - round traveller, wide straw hat, walking stick and bundle
CHARS["pip"] = [
    "..................K",
    ".....KKKKKK......KrK",
    "....KyyyyyyK.....KdK",
    "...KyyyyyyyyK.....x",
    ".KKKbbbbbbbbKKK...x",
    "KyyyyyyyyyyyyyyK..x",
    ".KKKKKKKKKKKKKK...x",
    "...KxssssssxK.....x",
    "...KsesssessK.....x",
    "...KpssssspsK.....x",
    "...KssszzsssK....Kx",
    "....KKssssKK....Ksx",
    "...KggKKKKggK..KsKx",
    "..KgggggggggggKsK.x",
    ".KgKgggGGggggKK...x",
    ".KgKggggggggggK...x",
    ".KsKmmmmmmmmmmK...x",
    "..KKggggggggggK...x",
    "...KgggggggggK....x",
    "....KKmKKKmKK.....x",
    "....KxxK.KxxK.....x",
    "...KxxxK.KxxxK....x",
    "...KKKKK.KKKKK....x",
]

# 5. Marigold - plump little cook with bandana, apron and a pie
CHARS["marigold"] = [
    "......KKKKK",
    "....KKrrrrrKK",
    "...KrrwrrrwrrK",
    "...KrrrrrrrrrKK",
    "...KhKKKKKKKhKrK",
    "...KhsssssssKKdK",
    "...KseessseesK",
    "...KsssssssssK",
    "...KpssszssspK",
    "....KsssssssK",
    ".....KKKKKKK",
    "...KKoKwwwKoKK",
    "..KoooKwwwKoooK",
    ".KooKKKKKKKKKooK",
    ".KsKKxxxxxxxKKsK",
    ".KsKoxyyyyyxoKsK",
    "..KKKKKKKKKKKKK",
    "..KoKwwwwwwwKoK",
    "..KoKwwwqwwwKoK",
    "..KoKwqwwwqwKoK",
    "..KKKKKKKKKKKKK",
    "....KxxK.KxxK",
    "...KxxxK.KxxxK",
    "...KKKKK.KKKKK",
]

# 6. Old Tumble - elder with hood, white beard, spectacles and a book
CHARS["tumble"] = [
    "......KKKKK",
    ".....KxxxxxK",
    "....KxxxxxxxK",
    "...KxxXXXXXxxK",
    "...KxXsssssXxK",
    "...KxswwswwsxK",
    "...KxsesssesxK",
    "...KxXsszsssxK",
    "...KxwssssswxK",
    "...KxwwwzwwwxK",
    "...KxwwwwwwwxK",
    "..KxxKwwwwwKxxK",
    "..KxxxKwwwKxxxK",
    ".KxxxxxKwKxxxxxK",
    ".KxXxKKKKKKKXxxK",
    ".KxXKsKbbbbbKsKxK",
    ".KxXKKKbyybbKKKxK",
    ".KxXxxKbbbbbKxxK",
    ".KxXxxKKKKKKKxxK",
    ".KXXxxxxxxxxxxXK",
    "..KXXxxxxxxxXXK",
    "...KKPPKKKPPKK",
    "...KPPPK.KPPPK",
    "...KKKKK.KKKKK",
]


def norm(rows):
    rows = [r.ljust(W, '.') for r in rows]
    for r in rows:
        assert len(r) == W, r
    assert len(rows) <= H, len(rows)
    return ['.' * W] * (H - len(rows)) + rows


def render(rows, scale=1):
    rows = norm(rows)
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    for y, row in enumerate(rows):
        for x, ch in enumerate(row):
            col = PAL[ch]
            if col:
                img.putpixel((x, y), col + (255,))
    return img.resize((W * scale, H * scale), Image.NEAREST) if scale != 1 else img


def c_array(name, rows):
    img = render(rows)
    out = [f"/* {name}: {W}x{H} RGBA, 0xAARRGGBB */",
           f"static const unsigned int {name}[{W * H}] = {{"]
    vals = []
    for y in range(H):
        for x in range(W):
            r, g, b, a = img.getpixel((x, y))
            vals.append(f"0x{a:02X}{r:02X}{g:02X}{b:02X}")
    for i in range(0, len(vals), 8):
        out.append("    " + ", ".join(vals[i:i + 8]) + ",")
    out.append("};")
    return "\n".join(out)


if __name__ == "__main__":
    s, pad = 8, 16
    names = list(CHARS)
    sheet = Image.new("RGBA", (len(names) * (W * s + pad) + pad, H * s + 2 * pad + 20),
                      (126, 186, 110, 255))
    d = ImageDraw.Draw(sheet)
    for i, n in enumerate(names):
        x = pad + i * (W * s + pad)
        sheet.alpha_composite(render(CHARS[n], s), (x, pad))
        d.text((x + 4, H * s + pad + 4), n.capitalize(), fill=(27, 23, 38))
        render(CHARS[n]).save(f"{n}_20x24.png")
    sheet.save("lineup2.png")

    with open("sprites2.h", "w") as f:
        f.write("#ifndef SPRITES2_H\n#define SPRITES2_H\n\n")
        f.write(f"#define SPRITE_W {W}\n#define SPRITE_H {H}\n\n")
        for n in names:
            f.write(c_array(f"sprite_{n}", CHARS[n]) + "\n\n")
        f.write("#endif\n")
