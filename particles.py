"""Placeholder pictures of the particles for Dewfog.

The particles you see in the game are drawn with shapes in src/spark.c, which also
paints over these pictures (used in the lab panel) when the game starts.

Same pixel style as set2.py: dark outline, simple shading, cute faces.
Each particle has its own single colour (light / main / shade) and shape.

Run directly to write preview PNGs, lineup_particles.png and sprites_particles.h.
"""
from PIL import Image, ImageDraw

W, H = 16, 16
SCALE = 4   # the game stores them this much bigger, so the painted ones are sharp

# Shared colours. '1' '2' '3' are filled per particle (light, main, shade).
BASE = {
    '.': None,
    'K': (27, 23, 38),     # outline
    'e': (27, 23, 38),     # eye
    'w': (255, 255, 255),  # eye glint / white
}

PARTICLES = {}

# Proton - round red ball with a plus sign, cheerful
PARTICLES["proton"] = dict(
    colors=[(255, 140, 130), (224, 64, 64), (150, 36, 46)], cheek=(255, 170, 170),
    rows=[
        "................",
        ".....KKKKKK.....",
        "...KK111222KK...",
        "..K1122ww2222K..",
        ".K1122wwww2222K.",
        ".K11222ww22222K.",
        ".K122222222222K.",
        ".K12we2222we22K.",
        ".K12ee2222ee22K.",
        ".K2pp2K22K2pp2K.",
        ".K22222KK22223K.",
        ".K222222222233K.",
        "..K2222222333K..",
        "...KK223333KK...",
        ".....KKKKKK.....",
    ])

# Neutron - sturdy green block, sleepy (neutral until provoked), stubby feet
PARTICLES["neutron"] = dict(
    colors=[(160, 230, 140), (86, 176, 82), (48, 110, 56)], cheek=(190, 230, 150),
    rows=[
        "................",
        "....KKKKKKKK....",
        "...K11111122K...",
        "..K1122222222K..",
        "..K1222222223K..",
        "..K12KK22KK23K..",
        "..K1p222222p3K..",
        "..K1222KK2223K..",
        "..K1222222223K..",
        "..K1222222223K..",
        "..K3333333333K..",
        "...KKKKKKKKKK...",
        "...K3K....K3K...",
        "...KKK....KKK...",
    ])

# Electron - tiny quick blue spark with a zig-zag tail
PARTICLES["electron"] = dict(
    colors=[(150, 210, 255), (60, 130, 230), (34, 70, 160)], cheek=(170, 200, 255),
    rows=[
        "................",
        ".........KKKKK..",
        "........K11222K.",
        ".1....1K1122222K",
        "1.1..1.K1we2we2K",
        "...11..K2ee2ee2K",
        ".......K2p2K2p3K",
        "........K22333K.",
        ".........KKKKK..",
    ])

# Gluon - sticky pink jelly drop with a springy curl on top
PARTICLES["gluon"] = dict(
    colors=[(255, 170, 220), (230, 90, 170), (150, 50, 120)], cheek=(255, 200, 230),
    rows=[
        ".......KKK......",
        "......K122K.....",
        "......K2KK......",
        "....KKK2KKKK....",
        "...K11122222K...",
        "..K1122222222K..",
        "..K12we22we22K..",
        "..K12ee22ee22K..",
        "..K2p22KK22p2K..",
        ".K122222222223K.",
        ".K222222222233K.",
        "..K2232222332K..",
        "...KK2KKKK3KK...",
        ".....K....K.....",
    ])

# Quark - orange triangle with one big curious eye
PARTICLES["quark"] = dict(
    colors=[(255, 200, 120), (240, 140, 40), (170, 84, 30)], cheek=(255, 190, 140),
    rows=[
        ".......KK.......",
        "......K11K......",
        "......K12K......",
        ".....K1122K.....",
        ".....K1222K.....",
        "....K12ww22K....",
        "...K12weew22K...",
        "...K12weew22K...",
        "..K1222ww2222K..",
        "..K12p2222p22K..",
        ".K12222KK22223K.",
        ".K222222222233K.",
        "K33333333333333K",
        "KKKKKKKKKKKKKKKK",
    ])

# Photon - bright yellow star of light
PARTICLES["photon"] = dict(
    colors=[(255, 250, 190), (250, 214, 60), (200, 150, 30)], cheek=(255, 200, 120),
    rows=[
        ".......KK.......",
        "......K11K......",
        "......K12K......",
        ".....K1122K.....",
        "KKKKK112222KKKKK",
        "K11112222222233K",
        ".KK12we22we23KK.",
        "...K2ee22ee2K...",
        "...K2p2KK2p3K...",
        "..K1222222333K..",
        "..K223KKKK333K..",
        ".K233K....K333K.",
        ".K33K......K33K.",
        "KKKK........KKKK",
    ])

# Neutrino - shy cyan ghost-wisp that drifts through anything
PARTICLES["neutrino"] = dict(
    colors=[(200, 255, 250), (90, 220, 220), (40, 150, 170)], cheek=(170, 240, 240),
    rows=[
        "................",
        ".....KKKKKK.....",
        "...KK111222KK...",
        "..K1112222222K..",
        "..K1122222222K..",
        "..K12we22we22K..",
        "..K12ee22ee22K..",
        "..K2p22KK22p2K..",
        "..K2222222223K..",
        "..K2222222233K..",
        "..K2222222333K..",
        "..K2222222333K..",
        "..K2KKK2KKK3K...",
        "...K...K...K....",
    ])


def palette(p):
    pal = dict(BASE)
    pal['1'], pal['2'], pal['3'] = p["colors"]
    pal['p'] = p["cheek"]
    return pal


def norm(rows):
    for r in rows:
        assert len(r) == W, (len(r), r)
    assert len(rows) <= H, len(rows)
    return ['.' * W] * (H - len(rows)) + rows   # bottom-align: feet on the ground


def render(p, scale=1):
    pal = palette(p)
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    for y, row in enumerate(norm(p["rows"])):
        for x, ch in enumerate(row):
            col = pal[ch]
            if col:
                img.putpixel((x, y), col + (255,))
    return img.resize((W * scale, H * scale), Image.NEAREST) if scale != 1 else img


def c_array(name, p):
    img = render(p, SCALE)
    w, h = img.size
    out = [f"/* {name}: {w}x{h} RGBA, 0xAARRGGBB */",
           f"static const unsigned int {name}[{w * h}] = {{"]
    vals = []
    for y in range(h):
        for x in range(w):
            r, g, b, a = img.getpixel((x, y))
            vals.append(f"0x{a:02X}{r:02X}{g:02X}{b:02X}")
    for i in range(0, len(vals), 8):
        out.append("    " + ", ".join(vals[i:i + 8]) + ",")
    out.append("};")
    return "\n".join(out)


if __name__ == "__main__":
    s, pad = 8, 16
    names = list(PARTICLES)
    sheet = Image.new("RGBA", (len(names) * (W * s + pad) + pad, H * s + 2 * pad + 20),
                      (126, 186, 110, 255))
    d = ImageDraw.Draw(sheet)
    for i, n in enumerate(names):
        x = pad + i * (W * s + pad)
        sheet.alpha_composite(render(PARTICLES[n], s), (x, pad))
        d.text((x + 4, H * s + pad + 4), n.capitalize(), fill=(27, 23, 38))
        render(PARTICLES[n]).save(f"{n}_16x16.png")
    sheet.save("lineup_particles.png")

    with open("sprites_particles.h", "w") as f:
        f.write("#ifndef SPRITES_PARTICLES_H\n#define SPRITES_PARTICLES_H\n\n")
        f.write(f"#define PARTICLE_W {W * SCALE}\n#define PARTICLE_H {H * SCALE}\n\n")
        for n in names:
            f.write(c_array(f"sprite_{n}", PARTICLES[n]) + "\n\n")
        f.write("#endif\n")
