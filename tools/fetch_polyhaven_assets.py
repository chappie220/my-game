#!/usr/bin/env python3
"""Offline Planet material cooker. --verify uses only the standard library.

Baking: Pillow 11.3.0, NumPy 2.3.2, Python 3.13. No dependencies in the game.
Only the explicitly pinned assets are requested. Run from any directory.
"""
import argparse
import hashlib
import json
import math
import re
from pathlib import Path
import struct
import tempfile
import urllib.request
from urllib.parse import urlsplit

BASE = Path(__file__).resolve().parents[1]
OUTPUT = BASE / "assets/textures/polyhaven"
API = "https://api.polyhaven.com/files/"
PNG = ("albedo.png", "normal.png", "orm.png")
USER_AGENT = "OhMyGame/1.0 (offline Planet texture cooker)"
TERRAIN = {"meadow", "forest", "shore", "scree", "loam", "cliff", "snow", "wetSand"}
SOLIDS = {"coniferBark", "deciduousBark", "decay", "rings", "granite", "mossy", "coastal"}
CARDS = {"pine", "broadleaf", "sprig", "frond", "grass"}
CITY = {"asphalt", "paver", "curb", "redBrick", "greyBrick", "cement", "limestone", "stucco",
        "timber", "steel", "roofGravel", "roofTile"}
INTERIOR = {"interior_parquet", "interior_oak", "interior_walnut", "interior_plaster",
            "interior_linen", "interior_rug", "interior_leather", "interior_stone", "interior_tile"}
VEHICLE = {"vehicle_rubber"}
# Coordinates of 896-square unjointed patches in the pinned 4K scans.
SLABS = {"interior_stone": (336, 2944), "vehicle_rubber": (1088, 1600)}


def fetch(path, url, offline):
    if path.exists():
        return path.read_bytes()
    if offline:
        raise FileNotFoundError(path)
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(request, timeout=90) as response:
        data = response.read(32 << 20)
    if len(data) == 32 << 20:
        raise ValueError(f"source exceeds 32 MiB budget: {url}")
    path.write_bytes(data)
    return data


def load(record, cache, offline):
    from PIL import Image

    name = record["id"]
    size = record["input"]
    entries = json.loads(fetch(cache / (name + ".json"), API + name, offline))
    images = {}
    for channel, sha in record["files"].items():
        height = channel == "Displacement"
        f = entries[channel][f"{size // 1024}k"]["png" if height else "jpg"]
        url = urlsplit(f["url"])
        if url.scheme != "https" or url.hostname != "dl.polyhaven.org":
            raise ValueError(f"unexpected Poly Haven source: {url}")
        file = cache / Path(url.path).name
        data = fetch(file, f["url"], offline)
        if len(data) != f["size"] or hashlib.sha256(data).hexdigest() != sha:
            raise ValueError(f"source differs from lock, inspect and refresh {file}")
        with Image.open(file, formats=("PNG" if height else "JPEG",)) as image:
            if image.size != (size, record.get("input_height", size)):
                raise ValueError(f"incorrect dimensions: {file}")
            key = channel.lower()
            if height:
                # Coast and snow supply replicated grey RGB or grey+alpha.
                if image.mode not in ("I;16", "RGB", "RGBA"):
                    raise ValueError(f"unexpected displacement format: {file}")
                images["height"] = image.copy() if image.mode == "I;16" else image.getchannel("R")
            elif key.endswith("alpha"):
                images["alpha"] = image.convert("L")
            else:
                if image.mode != "RGB":
                    raise ValueError(f"expected RGB: {file}")
                key = "nor_gl" if key.endswith("nor_gl") else "arm" if key.endswith("arm") else "diff"
                images[key] = image.copy()
    return images


def byte(values):
    import numpy as np

    return np.clip(np.rint(values), 0, 255).astype(np.uint8)


def card(name, images, size):
    import numpy as np
    from PIL import Image, ImageChops, ImageDraw

    # Islands in the scanned model atlases. Clip the padding extruded by
    # the model baker: it is outside the original triangle UVs but opaque.
    boxes = {
        "pine": (0, 0, 480, 920),
        "broadleaf": (1000, 0, 1780, 1400),
        "sprig": (190, 400, 490, 845),
        "grass": (780, 3040, 2050, 3602),
        "frond": (80, 107, 238, 980),
    }
    masks = {
        "pine": [(20, 426), (67, 80), (259, 61), (468, 193), (423, 508), (336, 698),
                 (324, 887), (191, 890), (124, 721)],
        "broadleaf": [(413, 156), (469, 90), (560, 86), (542, 227), (524, 251), (495, 295),
                      (461, 320), (419, 346), (406, 388), (424, 541), (448, 550), (455, 508),
                      (647, 317), (737, 418), (681, 610), (434, 592), (424, 689), (440, 848),
                      (468, 841), (475, 798), (557, 703), (722, 740), (736, 757),
                      (739, 815), (654, 884), (529, 889), (470, 860), (442, 858), (449, 1080),
                      (653, 973), (711, 1013), (698, 1106), (550, 1140), (473, 1105), (440, 1101),
                      (465, 1320), (431, 1320), (420, 1185), (385, 1172), (300, 1249),
                      (181, 1190), (181, 1145), (251, 1091), (339, 1108), (371, 1121),
                      (407, 1169), (422, 1179), (416, 975), (401, 977), (371, 1008),
                      (313, 1036), (241, 1047), (171, 1001), (157, 941), (219, 906),
                      (247, 886), (331, 885), (371, 914), (399, 959), (422, 941),
                      (410, 720), (358, 744), (278, 752), (209, 723), (179, 686), (155, 635),
                      (177, 591), (278, 592), (310, 597), (358, 630), (399, 705), (412, 703),
                      (393, 462), (321, 487), (234, 478), (140, 416), (136, 352),
                      (151, 329), (225, 310), (270, 330), (359, 406), (394, 448), (398, 355),
                      (401, 345), (410, 335), (385, 252)],
        "sprig": [(15, 242), (146, 0), (296, 218), (294, 277), (176, 357),
                  (192, 425), (181, 425), (157, 359), (27, 289)],
        "grass": [(0, 82), (917, 0), (1270, 230), (1270, 562), (0, 562)],
    }
    tiles = {k: im.crop(boxes[name]) for k, im in images.items()}
    alpha = tiles["alpha"]
    if name in masks:
        inside = Image.new("L", alpha.size)
        ImageDraw.Draw(inside).polygon(masks[name], 255)
        alpha = ImageChops.multiply(alpha, inside)
    alpha = alpha.point(lambda a: min(255, max(0, (a - 65) * 2)))
    # Composite registered diffuse, normal, ARM and alpha with shared card transforms.
    # Positions are the base of each shoot in a 1024-unit chart, increasing V upward.
    layers = {
        "pine": [(512, 45, 416, 928, 0), (501, 166, 380, 555, 39),
                 (521, 222, 343, 490, -42), (496, 414, 276, 411, 31),
                 (503, 506, 262, 370, -34)],
        "broadleaf": [(510, 40, 815, 949, 0), (493, 212, 515, 480, 38),
                      (478, 332, 422, 450, -39)],
        "sprig": [(515, 0, 505, 994, 0), (514, 90, 352, 544, 46),
                  (492, 162, 336, 507, -49)],
        "frond": [(510, 0, 959, 998, 0)],
        "grass": [(531, -10, 975, 760, 0), (578, -27, 755, 1010, -8)],
    }
    base = {"pine": 281, "broadleaf": 452, "sprig": 185, "frond": 86, "grass": 649}[name]
    box = alpha.getbbox()
    ax = (base - box[0]) / (box[2] - box[0])
    tile = {k: v.crop(box).transpose(Image.Transpose.FLIP_TOP_BOTTOM) for k, v in tiles.items()}
    a = alpha.crop(box).transpose(Image.Transpose.FLIP_TOP_BOTTOM)
    canvas = np.zeros((size, size, 9))
    opacity = np.zeros((size, size))
    for u, v, w, h, degrees in layers[name]:
        c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
        dx, dy = a.width / w, a.height / h
        k = 1024 / size
        transform = (dx*c*k, dx*s*k, ax*a.width - dx*(c*u+s*v),
                     -dy*s*k, dy*c*k, dy*(s*u-c*v))

        def sample(img):
            return np.asarray(img.transform((size, size), Image.Transform.AFFINE,
                              transform, Image.Resampling.BILINEAR), dtype=float)

        t = sample(a) / 255
        layer = np.concatenate([sample(tile[ch]) for ch in ("diff", "nor_gl", "arm")], 2)
        x, y = layer[:, :, 3] - 127.5, layer[:, :, 4] - 127.5
        layer[:, :, 3], layer[:, :, 4] = 127.5 + c*x-s*y, 127.5 + s*x+c*y
        canvas += (layer - canvas) * t[:, :, None]
        opacity += t * (1 - opacity)
    if not .2 < (opacity > .5).mean() < .75:
        raise ValueError(f"{name}: card coverage outside cutout budget")
    # Retain a vegetation-coloured undercoat for filtering the cutout mips.
    canvas[opacity > 0] /= opacity[opacity > 0, None]
    canvas[opacity < .12] = np.mean(canvas[opacity > .85], axis=0)
    canvas[:, :, 6] *= .72 + .28 * np.linspace(0, 1, size)[:, None]
    canvas[:, :, 7] = np.maximum(canvas[:, :, 7], 126)
    return canvas, byte(255 * opacity)


def slab(image, x, y):
    import numpy as np
    from PIL import Image

    # Crossfade at the wrap of each axis, with the same registration for all channels.
    pixels = np.asarray(image.crop((x, y, x + 896, y + 896)), dtype=float)
    t = np.linspace(0, 1, 128)[:, None, None]
    t = t * t * (3 - 2 * t)
    for _ in range(2):
        pixels[:128] = pixels[-128:] * (1 - t) + pixels[:128] * t
        pixels = pixels[:-128].swapaxes(0, 1)
    return Image.fromarray(byte(pixels))


def bake(name, record, source, dest):
    import numpy as np
    from PIL import Image, PngImagePlugin

    side = record["side"]
    if name in CARDS:
        rgb, alpha = card(name, source, side)
    else:
        if name == "rings":
            source = {k: im.crop((2233, 83, 2397, 247)) for k, im in source.items()}
        elif name in SLABS:
            source = {k: slab(im, *SLABS[name]) for k, im in source.items()}
        # In the source increasing GL +Y points up the image. OMG's V increases
        # with row number, so reverse the rows of all channels, retaining green.
        rgb = np.concatenate([np.asarray(source[k].resize((side, side), Image.Resampling.LANCZOS),
                                         dtype=float)[::-1] for k in ("diff", "nor_gl", "arm")], 2)
        alpha = np.full((side, side), 255, np.uint8)

    if name == "greyBrick":
        # Neutralize the warm cast of the block scan in linear light.
        color = rgb[:, :, :3] / 255.
        linear = np.where(color <= .04045, color / 12.92, ((color + .055) / 1.055) ** 2.4)
        linear *= (.94, 1.51, 2.68)
        rgb[:, :, :3] = 255. * np.where(linear <= .0031308, 12.92 * linear,
                                         1.055 * linear ** (1. / 2.4) - .055)
    n = rgb[:, :, 3:6] - 127.5
    n[:, :, 2] = np.maximum(n[:, :, 2], 0)  # fold JPEG/filter excursions onto tangent plane
    length = np.linalg.norm(n, axis=2, keepdims=True)
    if length.min() == 0:
        raise ValueError(f"{name}: degenerate tangent normal")
    rgb[:, :, 3:6] = 127.5 * (1 + n / length)
    if name == "steel":
        if rgb[:, :, 8].max() < 128:
            raise ValueError("steel: input does not contain metallic surfaces")
    else:
        rgb[:, :, 8] = 0  # remove JPEG chroma leakage from dielectric metalness
    # The same change of image basis applies to height. Normalize each scan's
    # relative relief independently so outliers cannot dominate blend weights.
    relief = 255
    if name in TERRAIN:
        height = np.asarray(source["height"], dtype=float)[::-1]
        low, high = np.percentile(height, [1, 99])
        if high <= low:
            raise ValueError(f"{name}: displacement has no usable range")
        relief = Image.fromarray(byte((height - low) * (255. / (high - low))))
    dest.mkdir()
    fourth_channel = (Image.fromarray(alpha), 255, relief)
    for i, filename in enumerate(PNG):
        im = Image.fromarray(byte(rgb[:, :, 3*i:3*i+3]))
        im.putalpha(fourth_channel[i])
        chunks = PngImagePlugin.PngInfo()
        if i == 0:
            chunks.add(b"sRGB", b"\0")
        else:
            chunks.add(b"gAMA", struct.pack(">I", 100000))
        im.save(dest / filename, pnginfo=chunks)
    print(f"{name} {side}x{side}, coverage {(alpha > 127).mean():.1%}", flush=True)


def provenance(lock):
    lines = [
        "# Planet 自然、城市、室内与载具材质来源",
        "",
        "全部源图来自 [Poly Haven](https://polyhaven.com/)，适用 [CC0](https://polyhaven.com/license)。",
        "离线工具 fetch_polyhaven_assets.py v5 用[官方文件 API](https://polyhaven.com/our-api) 获取 JPEG 和位移 PNG。sources.json 固定输入通道和原文件 SHA-256。",
        "输入列为本次实际下载的图像尺寸，最大列为来源资产公布的最大尺寸。正方形图仅列边长，单位均为像素。",
        "",
        "|目录|Poly Haven ID|作者|最大|输入|输出|许可|",
        "|---|---|---|---:|---:|---:|---|",
    ]
    for key, record in lock.items():
        aid = record["id"]
        peak, raw = record["max"], record["input"]
        if "input_height" in record:
            peak = f"{peak}×{record['max_height']}"
            raw = f"{raw}×{record['input_height']}"
        lines.append(f"|{key}|[{aid}](https://polyhaven.com/a/{aid})|{', '.join(record['authors'])}|"
                     f"{peak}|{raw}|{record['side']}|CC0|")
    lines.extend([
        "",
        "产物采用 RGBA8。albedo 为 sRGB，normal 和 orm 为线性。三图同时翻行以让 GL 法线 +Y 对应增加的 V。",
        "法线经单位化。ARM 保留 AO 和粗糙度。steel 原样保留金属度，其他非金属蓝通道去除有损压缩串色。",
        "城市十二组按 1024² 输出。greyBrick 在线性空间按 RGB 乘数 (0.94, 1.51, 2.68) 校正暖色砌块为冷灰。"
        "limestone 槽采用花岗岩板材 granite_tile_03，供裙楼和树池共用。",
        "室内九组 interior_* 各输出 512²。人字拼地板、白橡、胡桃、白灰泥、粗麻、四叶提花、棕皮、大理石与瓷砖"
        "三通道组合计约 36 MiB。运行时每格四周各加 8 px 环绕边，三张 1584² 图集合计约 38.28 MiB（RGBA8，含完整 mip 链，未计驱动对齐）。"
        "亚麻与地毯保留整幅织纹后重采样。台面从 4K marble_01 裁取无砖缝区域"
        " [336, 1232) × [2944, 3840)，分别对两轴重叠的 128 像素平滑拼接后缩放，三图同位。"
        "室内材质只在离线烘焙阶段下载，运行时读取本地 PNG。",
        "载具轮胎与仪表软包复用同一组 vehicle_rubber。原素材为深色橡胶地砖 rubber_tiles，"
        "从 4K 砖面裁取 [1088, 1984) × [1600, 2496)，避开砖缝，与石材共用 128 像素环绕拼接。"
        "每块约 0.375 m，三张 512² RGBA8 含完整 mip 链共 4,194,300 B（约 4 MiB，未计驱动对齐）。"
        "座椅、内衬与金属件使用原有 interior_leather、interior_linen、interior_rug 与 steel。",
        "地表八组 " + "、".join(sorted(TERRAIN)) + " 的 orm.a 存储同向的相对高度。"
        "将 Displacement 的第 1 至 99 百分位线性映射到 0–255，高处更亮，仅用于材质混合。"
        "其余 orm.a 恒为 255。",
        "五张植物卡从模型图集裁取枝、叶或草簇，按根部定位重新拼接，旋转时同步变换切线空间法线，"
        "根部加深遮蔽，限制湿亮反光。rings 取枯木断口局部，裁出 164×164 后放大。",
        "",
        "离线复验运行 python tools/fetch_polyhaven_assets.py --verify。"
        "首次重烘移除 --verify，已有原图缓存可指定 --offline。",
        "仅重烘载具贴图可用 --vehicle-only。该选项先校验其他贴图的既有 SHA-256，再更新整包清单。",
    ])
    return "\n".join(lines) + "\n"


def checksums(lock, dest, retained=()):
    if retained:
        rows = (OUTPUT / "SHA256SUMS").read_text("ascii").splitlines()
        hashes = {path: sha for sha, path in (row.split("  ", 1) for row in rows)}
    files = ["PROVENANCE.md", "sources.json"] + [f"{name}/{f}" for name in lock for f in PNG]
    entries = []
    for path in sorted(files):
        keep = path.partition("/")[0] in retained
        base = OUTPUT if keep else dest
        sha = hashlib.sha256((base / path).read_bytes()).hexdigest()
        if keep and hashes[path] != sha:
            raise ValueError(f"unmodified asset differs from lock: {path}")
        entries.append(f"{sha}  {path}\n")
    return "".join(entries)


def publish(lock, stage, backup):
    # Same volume only. If a reader holds a file open on Windows or another
    # rename fails, restore the previous set. The manifest is installed last.
    files = [f"{name}/{f}" for name in lock for f in PNG] + ["PROVENANCE.md", "SHA256SUMS"]
    replaced = []
    try:
        for relative in files:
            target = OUTPUT / relative
            target.parent.mkdir(exist_ok=True)
            previous = backup / relative
            if target.exists():
                if target.read_bytes() == (stage / relative).read_bytes():
                    continue
                previous.parent.mkdir(parents=True, exist_ok=True)
                target.replace(previous)
            replaced.append(relative)
            (stage / relative).replace(target)
    except OSError:
        for relative in reversed(replaced):
            target = OUTPUT / relative
            previous = backup / relative
            if previous.exists():
                previous.replace(target)
            else:
                target.unlink(missing_ok=True)
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cache", type=Path, default=BASE / "build/polyhaven")
    parser.add_argument("--offline", action="store_true")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--verify", action="store_true")
    mode.add_argument("--vehicle-only", action="store_true", help="bake only the vehicle scans")
    args = parser.parse_args()
    sources = OUTPUT / "sources.json"
    lock = json.loads(sources.read_bytes())
    if lock.keys() != TERRAIN | SOLIDS | CARDS | CITY | INTERIOR | VEHICLE:
        raise ValueError("incomplete Poly Haven lock")
    for name, record in lock.items():
        if not re.fullmatch("[a-z0-9_]+", record["id"]):
            raise ValueError("invalid Poly Haven source ID")
        if name in TERRAIN | CITY | INTERIOR | VEHICLE:
            channels = {"Diffuse", "nor_gl", "arm"}
            if name in TERRAIN:
                channels.add("Displacement")
            width = 4096 if name in SLABS else 1024
            side = 512 if name in INTERIOR | VEHICLE else 1024
            if record["input"] != width or record["side"] != side or record["files"].keys() != channels:
                raise ValueError(f"{name}: invalid Planet surface inputs")
        elif record["side"] not in (512, 1024) or record["input"] not in (1024, 2048, 4096):
            raise ValueError("resolution outside Planet budget")
    if args.verify:
        if checksums(lock, OUTPUT) != (OUTPUT / "SHA256SUMS").read_text("ascii"):
            raise ValueError("Poly Haven manifest mismatch")
        if (OUTPUT / "PROVENANCE.md").read_text("utf-8") != provenance(lock):
            raise ValueError("Poly Haven credits mismatch")
        print(f"Poly Haven: verified {len(lock)} materials, {len(lock)*len(PNG)} PNGs, provenance and input lock")
        return

    args.cache.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUTPUT.parent) as tmp:
        staged = Path(tmp)
        selected = sorted(VEHICLE) if args.vehicle_only else lock
        for name in selected:
            record = lock[name]
            bake(name, record, load(record, args.cache, args.offline), staged / name)
        (staged / "sources.json").write_bytes(sources.read_bytes())
        (staged / "PROVENANCE.md").write_text(provenance(lock), encoding="utf-8", newline="\n")
        manifest = checksums(lock, staged, lock.keys() - selected)
        (staged / "SHA256SUMS").write_text(manifest, encoding="ascii", newline="\n")
        publish(selected, staged, staged / "previous")


if __name__ == "__main__":
    main()
