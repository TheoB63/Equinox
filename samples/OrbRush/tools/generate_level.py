#!/usr/bin/env python3
"""Génère les assets d'OrbRush : meshes 1x1x1 (.obj), matériaux, ciel HDR, trois scènes.

Usage : python tools/generate_level.py   (Python 3 + numpy)

Attention : relancer ce script écrase Niveau1, Niveau2 et Niveau3 (ainsi que les variantes de matériaux), donc les retouches faites dans l'éditeur.
"""

import json
import math
import sys
import uuid
from pathlib import Path

import numpy as np

ROOT = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent
ASSETS = ROOT / "assets"
NS = uuid.UUID("6f1b2c9e-52a4-4c1e-9d0b-0a7e3b1f4c55")
PBR_SHADER = "dce001da-6901-4c29-bfd5-0ba5df122c23"


def uid(key):
    return str(uuid.uuid5(NS, key))


def write_json(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=4) + "\n", encoding="utf-8")


def write_meta(path, key, type_settings):
    write_json(Path(str(path) + ".meta"),
               {"dependencies": [], "type_settings": type_settings, "uuid": uid(key), "version": 1})


# ─────────────────────────────────────── Meshes (tous tiennent dans un cube 1x1x1) ──

def write_obj(name, vertices, normals, faces):
    """faces : liste de triangles [(iv, in), (iv, in), (iv, in)] (indices base 0)."""
    lines = [f"# {name} - taille 1x1x1, centre sur l'origine", f"o {name}"]
    lines += [f"v {v[0]:.6f} {v[1]:.6f} {v[2]:.6f}" for v in vertices]
    lines += [f"vn {n[0]:.6f} {n[1]:.6f} {n[2]:.6f}" for n in normals]
    for tri in faces:
        lines.append("f " + " ".join(f"{iv + 1}//{inn + 1}" for iv, inn in tri))

    # Contrôle : enroulement anti-horaire vu de l'extérieur (face avant du moteur).
    for tri in faces:
        a, b, c = (np.array(vertices[iv]) for iv, _ in tri)
        face_normal = np.cross(b - a, c - a)
        mean_normal = sum(np.array(normals[inn]) for _, inn in tri)
        if np.linalg.norm(face_normal) > 1e-9:
            assert np.dot(face_normal, mean_normal) > 0, f"{name}: triangle inversé"

    path = ASSETS / "models" / f"{name}.obj"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    write_meta(path, f"model:{name}", {
        "bake_axis_conversion": True, "import_normals": True, "import_tangents": False,
        "optimize_mesh": True, "scale_factor": 1.0, "skin_mesh_transform": 0, "up_axis": -1})


def cube():
    v, n, f = [], [], []
    for axis in range(3):
        for sign in (1, -1):
            normal = [0, 0, 0]
            normal[axis] = sign
            u, w = (axis + 1) % 3, (axis + 2) % 3
            corners = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
            if sign < 0:
                corners.reverse()
            base = len(v)
            for cu, cw in corners:
                p = [0.0, 0.0, 0.0]
                p[axis], p[u], p[w] = 0.5 * sign, 0.5 * cu, 0.5 * cw
                v.append(p)
            ni = len(n)
            n.append(normal)
            f.append([(base, ni), (base + 1, ni), (base + 2, ni)])
            f.append([(base, ni), (base + 2, ni), (base + 3, ni)])
    write_obj("Cube", v, n, f)


def sphere(segments=32, rings=18):
    v, n, f = [], [], []
    for r in range(rings + 1):
        theta = math.pi * r / rings  # 0 = pôle nord
        for s in range(segments):
            phi = 2 * math.pi * s / segments
            d = (math.sin(theta) * math.cos(phi), math.cos(theta), -math.sin(theta) * math.sin(phi))
            v.append([0.5 * c for c in d])
            n.append(d)
    idx = lambda r, s: r * segments + s % segments
    for r in range(rings):
        for s in range(segments):
            a, b, c, d = idx(r, s), idx(r + 1, s), idx(r + 1, s + 1), idx(r, s + 1)
            if r != rings - 1:
                f.append([(a, a), (b, b), (c, c)])
            if r != 0:
                f.append([(a, a), (c, c), (d, d)])
    write_obj("Sphere", v, n, f)


def rock():
    """Icosphère à faces plates."""
    t = (1 + 5 ** 0.5) / 2
    base = [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t),
            (0, -1, -t), (0, 1, -t), (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1)]
    pts = [np.array(p) / np.linalg.norm(p) * 0.5 for p in base]
    tris = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4),
            (11, 10, 2), (10, 7, 6), (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8),
            (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7), (9, 8, 1)]
    v, n, f = [], [], []
    for tri in tris:
        a, b, c = (pts[i] for i in tri)
        normal = np.cross(b - a, c - a)
        normal /= np.linalg.norm(normal)
        base_i = len(v)
        v += [list(a), list(b), list(c)]
        n.append(list(normal))
        f.append([(base_i + k, len(n) - 1) for k in range(3)])
    write_obj("Rock", v, n, f)


def cylinder_like(name, top_radius, segments=32):
    """top_radius = 0.5 : cylindre ; 0 : cône."""
    v, n, f = [], [], []
    slope = (0.5 - top_radius)  # sur une hauteur de 1
    for s in range(segments + 1):
        a0 = 2 * math.pi * s / segments
        c, sn = math.cos(a0), -math.sin(a0)
        normal = np.array([c, slope, sn])
        normal /= np.linalg.norm(normal)
        v.append([0.5 * c, -0.5, 0.5 * sn])
        v.append([top_radius * c, 0.5, top_radius * sn])
        n.append(list(normal))
    for s in range(segments):
        b0, t0, b1, t1 = 2 * s, 2 * s + 1, 2 * s + 2, 2 * s + 3
        f.append([(b0, s), (b1, s + 1), (t1, s + 1)])
        if top_radius > 0:
            f.append([(b0, s), (t1, s + 1), (t0, s)])

    for y, radius, ny in ((-0.5, 0.5, -1), (0.5, top_radius, 1)):
        if radius <= 0:
            continue
        ni = len(n)
        n.append([0, ny, 0])
        center = len(v)
        v.append([0, y, 0])
        ring = len(v)
        for s in range(segments):
            a0 = 2 * math.pi * s / segments
            v.append([radius * math.cos(a0), y, -radius * math.sin(a0)])
        for s in range(segments):
            p, q = ring + s, ring + (s + 1) % segments
            tri = [(center, ni), (p, ni), (q, ni)] if ny > 0 else [(center, ni), (q, ni), (p, ni)]
            f.append(tri)
    write_obj(name, v, n, f)


def torus(tube=0.06, segments=48, sides=12):
    major = 0.5 - tube
    v, n, f = [], [], []
    for s in range(segments):
        a = 2 * math.pi * s / segments
        for k in range(sides):
            b = 2 * math.pi * k / sides
            normal = (math.cos(b) * math.cos(a), math.sin(b), -math.cos(b) * math.sin(a))
            center = (major * math.cos(a), 0.0, -major * math.sin(a))
            v.append([center[i] + tube * normal[i] for i in range(3)])
            n.append(normal)
    idx = lambda s, k: (s % segments) * sides + k % sides
    for s in range(segments):
        for k in range(sides):
            a, b, c, d = idx(s, k), idx(s + 1, k), idx(s + 1, k + 1), idx(s, k + 1)
            f.append([(a, a), (b, b), (c, c)])
            f.append([(a, a), (c, c), (d, d)])
    write_obj("Torus", v, n, f)


# ─────────────────────────────────────── Matériaux (couleurs linéaires) ──

MATERIALS = {
    "Herbe": (0.11, 0.36, 0.07), "Terre": (0.17, 0.10, 0.06), "Pierre": (0.30, 0.29, 0.28),
    "PierreSombre": (0.07, 0.07, 0.09), "Bois": (0.22, 0.10, 0.035), "Feuillage": (0.03, 0.20, 0.06),
    "Sable": (0.55, 0.38, 0.17), "Lave": (1.0, 0.13, 0.005), "Or": (1.0, 0.62, 0.02),
    "Joueur": (0.03, 0.22, 0.95), "Blanc": (0.85, 0.85, 0.85), "Noir": (0.008, 0.008, 0.01),
    "Ennemi": (0.50, 0.015, 0.03), "Corne": (0.75, 0.62, 0.40), "Trampoline": (1.0, 0.28, 0.0),
    "Plateforme": (0.06, 0.42, 0.55), "Pique": (0.45, 0.46, 0.50), "Drapeau": (0.02, 0.65, 0.18),
    "Portail": (0.30, 0.03, 0.85), "CoeurPortail": (0.10, 0.85, 1.0),
}

# Materials transparents pour essayer le blend alpha du renderer Vulkan.
TRANSPARENT_MATERIALS = {
    "VerreBleu": ((0.12, 0.72, 0.96, 0.68), 2),
    "EauClair": ((0.035, 0.40, 0.88, 0.52), 2),
    "Cristal": ((0.58, 0.92, 1.0, 0.56), 2),
    "VitreAmethyste": ((0.58, 0.20, 0.92, 0.60), 2),
    "AmbreTransparent": ((1.0, 0.47, 0.08, 0.72), 2),
}


def materials():
    for name, color in MATERIALS.items():
        path = ASSETS / "materials" / f"{name}.mat"
        write_json(path, {"shader": PBR_SHADER, "color": [*color, 1.0], "textures": [], "uniforms": {},
                          "render_mode": 0, "cull_mode": 0})
        write_meta(path, f"material:{name}", {"shader": "Lit", "blend_mode": "Opaque"})
    for name, (rgba, mode) in TRANSPARENT_MATERIALS.items():
        path = ASSETS / "materials" / f"{name}.mat"
        write_json(path, {"shader": PBR_SHADER, "color": list(rgba), "textures": [], "uniforms": {},
                          "render_mode": mode, "blend_src": 2, "blend_dst": 3,
                          "alpha_from_diffuse": 0, "cull_mode": 2})
        write_meta(path, f"material:{name}", {"shader": "Lit", "blend_mode": "Transparent"})


# ─────────────────────────────────────── Ciel (environment.hdr) ──

def sky(width=512, height=256):
    """Ciel bleu au-dessus, mer de nuages en dessous (c'est ce que la caméra voit)."""
    rng = np.random.default_rng(7)
    table = rng.random((256, 256))

    def noise(x, y):
        xi, yi = np.floor(x).astype(int), np.floor(y).astype(int)
        fx, fy = x - xi, y - yi
        fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
        a, b = table[xi % 256, yi % 256], table[(xi + 1) % 256, yi % 256]
        c, d = table[xi % 256, (yi + 1) % 256], table[(xi + 1) % 256, (yi + 1) % 256]
        return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy

    u = (np.arange(width) + 0.5) / width
    v = (np.arange(height) + 0.5) / height
    phi = (u - 0.5) * 2 * np.pi
    el = (0.5 - v) * np.pi  # ligne 0 = zénith
    phi, el = np.meshgrid(phi, el)
    d = np.stack([np.cos(el) * np.cos(phi), np.sin(el), np.cos(el) * np.sin(phi)], axis=-1)
    y = d[..., 1]

    def mix(a, b, t):
        return np.array(a) * (1 - t[..., None]) + np.array(b) * t[..., None]

    horizon = (0.60, 0.70, 0.86)
    above = mix(horizon, (0.09, 0.22, 0.60), np.clip(y, 0, 1) ** 0.55)
    sun = np.array([0.369, 0.766, 0.527])
    above += np.array([1.0, 0.78, 0.5]) * (np.clip(d @ sun, 0, 1) ** 24 * 0.6)[..., None]

    below = mix(horizon, (0.09, 0.20, 0.45), np.clip(-y, 0, 1) ** 0.6)
    px = d[..., 0] / (np.clip(-y, 0, 1) + 0.18) * 1.7
    pz = d[..., 2] / (np.clip(-y, 0, 1) + 0.18) * 1.7
    fbm = sum(noise(px * 2 ** o + 17 * o, pz * 2 ** o + 31 * o) * 0.5 ** (o + 1) for o in range(5))
    cover = np.clip((fbm - 0.44) / 0.22, 0, 1)
    cover = cover * cover * (3 - 2 * cover) * np.clip(-y / 0.3, 0, 1)
    below = below * (1 - cover[..., None]) + np.array((0.82, 0.85, 0.92)) * cover[..., None]

    rgb = np.where((y >= 0)[..., None], above, below)

    peak = rgb.max(axis=-1)
    mantissa, exponent = np.frexp(peak)
    scale = mantissa * 256.0 / np.maximum(peak, 1e-32)
    rgbe = np.zeros((height, width, 4), dtype=np.uint8)
    rgbe[..., :3] = np.clip(rgb * scale[..., None], 0, 255).astype(np.uint8)
    rgbe[..., 3] = (exponent + 128).astype(np.uint8)

    path = ASSETS / "textures" / "environment.hdr"
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "wb") as out:
        out.write(f"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y {height} +X {width}\n".encode())
        out.write(rgbe.tobytes())


# ─────────────────────────────────────── Scène ──

entities = []
used_names = {}


def entity(tag, pos=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0), parent=None, mesh=None, mat=None,
           scripts=None, light=None, extra=None):
    used_names[tag] = used_names.get(tag, 0) + 1
    e = {
        "uuid": uid(f"entity:{tag}:{used_names[tag]}"),
        "tag": tag,
        "active": True,
        "parent": parent or "",
        "transform": {"position": [round(float(c), 4) for c in pos],
                      "rotation": [round(float(c), 4) for c in rot],
                      "scale": [round(float(c), 4) for c in scale]},
    }
    if mesh:
        assert mat in MATERIALS or mat in TRANSPARENT_MATERIALS, mat
        e["meshRenderer"] = {"modelUUID": uid(f"model:{mesh}"), "meshIndex": 0,
                             "materialUUID": uid(f"material:{mat}"), "isSkinned": False}
    if light:
        color, intensity, rng = light
        e["pointLight"] = {"color": list(color), "intensity": intensity, "range": rng}
    if scripts:
        e["scripts"] = [{"type": t, "properties": p} for t, p in scripts]
    if extra:
        e.update(extra)
    entities.append(e)
    return e["uuid"]


def box_collider(size=(1, 1, 1), offset=(0, 0, 0)):
    return ("BoxCollider", {"Size": list(size), "Offset": list(offset)})


def sphere_collider(radius=0.5):
    return ("SphereCollider", {"Radius": radius})


def script(kind, **props):
    return (kind, {k: (list(v) if isinstance(v, tuple) else v) for k, v in props.items()})


def block(tag, x, top, z, sx, sy, sz, mat, parent, solid=True):
    """Bloc posé par sa face du dessus."""
    return entity(tag, (x, top - sy / 2, z), (sx, sy, sz), parent=parent, mesh="Cube", mat=mat,
                  scripts=[box_collider()] if solid else None)


def island(tag, x, top, z, sx, sz, parent):
    block(f"{tag} - herbe", x, top, z, sx, 0.35, sz, "Herbe", parent)
    block(f"{tag} - terre", x, top - 0.35, z, sx - 0.3, 1.25, sz - 0.3, "Terre", parent)
    block(f"{tag} - roche", x, top - 1.6, z, sx * 0.62, 1.1, sz * 0.62, "PierreSombre", parent, solid=False)
    block(f"{tag} - pointe", x, top - 2.7, z, sx * 0.3, 0.9, sz * 0.3, "PierreSombre", parent, solid=False)


def tree(x, top, z, parent, size=1.0):
    entity("Arbre - tronc", (x, top + 0.6 * size, z), (0.45 * size, 1.2 * size, 0.45 * size), parent=parent,
           mesh="Cylinder", mat="Bois", scripts=[box_collider()])
    entity("Arbre - feuillage", (x, top + 1.7 * size, z), (1.9 * size, 1.5 * size, 1.9 * size), parent=parent,
           mesh="Cone", mat="Feuillage")
    entity("Arbre - cime", (x, top + 2.45 * size, z), (1.35 * size, 1.2 * size, 1.35 * size), parent=parent,
           mesh="Cone", mat="Feuillage")


def rock_decor(x, top, z, parent, sx, sy, sz, yaw=20):
    entity("Rocher", (x, top + sy * 0.25, z), (sx, sy, sz), rot=(0, yaw, 0), parent=parent, mesh="Rock", mat="Pierre")


def orb(number, x, y, z):
    o = entity(f"Orbe {number}", (x, y, z), (0.45, 0.45, 0.45), mesh="Sphere", mat="Or",
               scripts=[script("Collectible"), sphere_collider(0.7)])
    entity("Halo", (0, 0, 0), (1.7, 1.7, 1.7), rot=(65, 0, 0), parent=o, mesh="Torus", mat="Or")
    entity("Lueur", (0, 1.4, 0), parent=o, light=((1.0, 0.65, 0.2), 0.9, 3.5))


def enemy(number, pos, travel, period, parent=None, phase=0.0):
    e = entity(f"Ennemi {number}", pos, (0.9, 0.9, 0.9), mesh="Sphere", mat="Ennemi",
               scripts=[script("Patrol", Travel=travel, Period=period, Phase=phase), sphere_collider(0.5)])
    for side in (-1, 1):
        entity("Oeil", (0.17 * side, 0.1, 0.42), (0.24, 0.24, 0.18), parent=e, mesh="Sphere", mat="Blanc")
        entity("Pupille", (0.16 * side, 0.09, 0.5), (0.11, 0.13, 0.08), parent=e, mesh="Sphere", mat="Noir")
        entity("Sourcil", (0.17 * side, 0.255, 0.45), (0.27, 0.065, 0.08), rot=(0, 0, 22 * side), parent=e,
               mesh="Cube", mat="Noir")
        entity("Corne", (0.27 * side, 0.51, 0), (0.18, 0.34, 0.18), rot=(0, 0, -28 * side), parent=e,
               mesh="Cone", mat="Corne")


def checkpoint(number, x, top, z):
    c = entity(f"Checkpoint {number}", (x, top, z),
               scripts=[script("Checkpoint"), box_collider((4.0, 2.2, 1.4), (0, 1.1, 0))])
    entity("Socle", (2.3, 0.08, 0), (0.7, 0.16, 0.7), parent=c, mesh="Cylinder", mat="Pierre")
    entity("Mat", (2.3, 1.1, 0), (0.09, 2.1, 0.09), parent=c, mesh="Cylinder", mat="Blanc")
    entity("Drapeau", (2.67, 0.75, 0), (0.68, 0.45, 0.06), parent=c, mesh="Cube", mat="Drapeau")
    entity("Lumiere", (2.3, 2.5, 0.2), parent=c, light=((0.2, 1.0, 0.4), 0.4, 4.0))


def build_scene():
    cam = (0.0, 6.45, 12.5)

    logic = entity("--- Jeu ---")
    entity("GameManager", parent=logic, scripts=[script("GameManager", NextScene="assets/scenes/Niveau2.equinox")])

    entity("Camera", cam, rot=(-30, 0, 0), scripts=[script("CameraRig")], extra={"camera": {
        "projection": 0, "verticalFOV": 50.0, "nearClip": 0.1, "farClip": 400.0,
        "orthographicSize": 10.0, "orthographicNear": -1.0, "orthographicFar": 1.0}})
    entity("Soleil", (0, 10, 0), rot=(-50, 35, 0), extra={"directionalLight": {
        "color": [1.0, 0.95, 0.86], "intensity": 2.8, "castShadows": True, "shadowDistance": 60.0}})

    # ── Joueur ──
    p = entity("Joueur", (0, 0.45, 3), (0.8, 0.9, 0.8), mesh="Cube", mat="Joueur",
               scripts=[script("PlayerController"), box_collider()])
    for side in (-1, 1):
        entity("Oeil", (0.2 * side, 0.14, 0.5), (0.24, 0.27, 0.06), parent=p, mesh="Cube", mat="Blanc")
        entity("Pupille", (0.19 * side, 0.11, 0.535), (0.11, 0.14, 0.04), parent=p, mesh="Cube", mat="Noir")
    entity("Antenne", (0, 0.62, 0), (0.07, 0.26, 0.07), parent=p, mesh="Cylinder", mat="PierreSombre")
    entity("Antenne - boule", (0, 0.79, 0), (0.2, 0.18, 0.2), parent=p, mesh="Sphere", mat="Or")

    decor = entity("--- Decor ---")
    level = entity("--- Niveau ---")

    # ── A : île de départ ──  (x -6..6, z -6..6)
    island("Ile A", 0, 0, 0, 12, 12, level)
    tree(-4.6, 0, -4.2, decor)
    tree(4.7, 0, -4.4, decor, 1.15)
    tree(-5.0, 0, 3.8, decor, 0.8)
    rock_decor(4.8, 0, 1.5, decor, 1.2, 0.8, 1.0)
    rock_decor(5.2, 0, 2.6, decor, 0.6, 0.5, 0.7, 55)
    block("Caisse", -3.5, 0.7, -0.5, 1.2, 0.7, 1.2, "Bois", level)
    orb(1, -3.5, 2.0, -0.5)

    # ── Fosse de lave ──  (z -15..-6)
    entity("Lave", (0, -2.0, -10.5), (13, 0.5, 9.4), parent=level, mesh="Cube", mat="Lave",
           scripts=[script("Hazard"), box_collider()])
    block("Fond de lave", 0, -2.25, -10.5, 13.6, 0.6, 9.6, "PierreSombre", decor, solid=False)
    for side in (-1, 1):
        block("Bord de lave", side * 6.75, -1.4, -10.5, 0.6, 1.45, 9.6, "PierreSombre", decor, solid=False)
    block("Pierre de gue 1", -1.2, 0.0, -8.5, 2.3, 2.1, 2.3, "Pierre", level)
    block("Pierre de gue 2", 1.3, 0.5, -11.9, 2.1, 2.6, 2.1, "Pierre", level)
    orb(2, 1.3, 2.45, -11.9)
    for i, (lx, lz) in enumerate([(-3.8, -8.0), (3.6, -9.5), (-2.8, -13.0)]):
        entity("Lueur de lave", (lx, -0.9, lz), parent=decor, light=((1.0, 0.28, 0.03), 3.0, 6.0))

    # ── B : île des ennemis ──  (x -7..7, z -28..-15)
    island("Ile B", 0, 0, -21.5, 14, 13, level)
    checkpoint(1, 0, 0, -16.3)
    enemy(1, (-3.6, 0.45, -19.4), (7.2, 0, 0), 4.6)
    enemy(2, (3.6, 0.45, -23.8), (-7.2, 0, 0), 3.8)
    block("Muret", -4.6, 1.15, -21.2, 3.0, 1.15, 0.5, "Sable", level)
    orb(3, -4.6, 0.8, -22.2)
    orb(4, 3.4, 0.8, -21.6)
    tree(-6.0, 0, -26.8, decor)
    tree(6.1, 0, -16.4, decor, 0.85)
    rock_decor(5.8, 0, -27.0, decor, 1.4, 1.1, 1.2, 40)
    rock_decor(-6.2, 0, -16.2, decor, 0.9, 0.7, 0.8)

    # Détour : plateforme latérale vers un îlot
    entity("Plateforme laterale", (8.5, -0.2, -25), (2.4, 0.4, 2.4), mesh="Cube", mat="Plateforme",
           scripts=[box_collider(), script("MovingPlatform", Travel=(3.0, 0, 0), Period=5.0)])
    island("Ilot", 14.2, 0, -25, 3.0, 3.6, level)
    orb(5, 14.5, 0.8, -25)

    # ── Traversée du vide ──
    entity("Plateforme mobile", (0, -0.2, -29.6), (2.6, 0.4, 2.6), mesh="Cube", mat="Plateforme",
           scripts=[box_collider(), script("MovingPlatform", Travel=(0, 0, -4.4), Period=5.5)])

    # ── C : corniche au trampoline ──  (z -41..-35.6)
    island("Ile C", 0, 0, -38.3, 6, 5.4, level)
    pad = entity("Trampoline", (0, 0.15, -39.0), (1.7, 0.3, 1.7), parent=level, mesh="Cylinder",
                 mat="Trampoline", scripts=[script("JumpPad", Height=4.5), box_collider()])
    entity("Cible", (0, 0.52, 0), (0.55, 0.12, 0.55), parent=pad, mesh="Cylinder", mat="Blanc")

    # ── D : île haute ──  (x -6..6, z -55..-42, sol à y = 3)
    island("Ile D", 0, 3, -48.5, 12, 13, level)
    checkpoint(2, 0, 3, -43.4)
    enemy(3, (-3.8, 3.45, -47.6), (7.6, 0, 0), 4.0)
    tree(5.0, 3, -44.0, decor, 0.9)
    tree(-4.8, 3, -54.0, decor)
    rock_decor(5.0, 3, -54.0, decor, 1.3, 1.0, 1.1, 70)

    # Ascenseur et pilier (orbe 6)
    entity("Ascenseur", (-7.1, 2.8, -48.8), (1.8, 0.4, 1.8), mesh="Cube", mat="Plateforme",
           scripts=[box_collider(), script("MovingPlatform", Travel=(0, 3.0, 0), Period=6.0)])
    block("Pilier", -9.4, 6.0, -48.8, 2.0, 8.0, 2.0, "Pierre", level)
    orb(6, -9.4, 6.8, -48.8)

    # Piques à sauter (orbe 7 au-dessus)
    entity("Zone de piques", (0, 3.17, -50.4), (11.8, 0.34, 0.8), parent=level,
           scripts=[script("Hazard"), box_collider()])
    for i in range(20):
        entity("Pique", (-5.7 + i * 0.6, 3.22, -50.4), (0.42, 0.45, 0.42), parent=decor, mesh="Cone", mat="Pique")
    orb(7, 0, 4.9, -50.4)

    # ── E : île du portail ──  (z -62.5..-57)
    island("Ile E", 0, 3, -59.75, 6, 5.5, level)
    goal = entity("Portail", (0, 3, -60.3), scripts=[script("Goal"), box_collider((1.5, 2.4, 0.8), (0, 1.2, 0))])
    entity("Base", (0, 0.06, 0), (3.0, 0.12, 1.6), parent=goal, mesh="Cylinder", mat="PierreSombre")
    entity("Anneau", (0, 1.4, 0), (2.7, 2.7, 2.7), rot=(90, 0, 0), parent=goal, mesh="Torus", mat="Portail")
    entity("Coeur", (0, 1.4, 0), (1.7, 1.7, 0.2), parent=goal, mesh="Sphere", mat="CoeurPortail")
    entity("Lumiere", (0, 1.6, 1.1), parent=goal, light=((0.45, 0.5, 1.0), 3.0, 7.0))
    for side in (-1, 1):
        block("Colonne", side * 2.1, 4.6, -60.3, 0.55, 1.6, 0.55, "Pierre", level)

    write_json(ASSETS / "scenes" / "Niveau1.equinox", {"version": 1, "entities": entities})
    write_meta(ASSETS / "scenes" / "Niveau1.equinox", "scene:Niveau1", None)


def scene_object(key, tag, pos, scale, mesh=None, material=None, scripts=None, rotation=(0, 0, 0),
                 light=None, parent=""):
    """Objet supplémentaire sérialisé hors du constructeur du niveau 1."""
    obj = {
        "uuid": uid(f"extra:{key}"), "tag": tag, "active": True, "parent": parent,
        "transform": {"position": list(pos), "rotation": list(rotation), "scale": list(scale or (1, 1, 1))},
    }
    if mesh and material:
        obj["meshRenderer"] = {"modelUUID": uid(f"model:{mesh}"), "meshIndex": 0,
                               "materialUUID": uid(f"material:{material}"), "isSkinned": False}
    if scripts:
        obj["scripts"] = [{"type": kind, "properties": props} for kind, props in scripts]
    if light:
        color, intensity, rng = light
        obj["pointLight"] = {"color": list(color), "intensity": intensity, "range": rng}
    return obj


def variant_core(level, next_scene, palette):
    """Reprend seulement le joueur, la caméra, le soleil et le GameManager de Niveau1."""
    source = json.loads((ASSETS / "scenes" / "Niveau1.equinox").read_text(encoding="utf-8"))
    by_id = {e["uuid"]: e for e in source["entities"]}
    keep = set()
    for e in source["entities"]:
        if e["tag"] in ("--- Jeu ---", "GameManager", "Camera", "Soleil", "Joueur"):
            keep.add(e["uuid"])
            parent = e.get("parent", "")
            while parent:
                keep.add(parent)
                parent = by_id[parent].get("parent", "")
    # Add descendants of the player and of the GameManager group only.
    changed = True
    while changed:
        changed = False
        for e in source["entities"]:
            if e.get("parent") in keep and e["uuid"] not in keep:
                keep.add(e["uuid"]); changed = True
    core = [json.loads(json.dumps(e)) for e in source["entities"] if e["uuid"] in keep]
    remap = {e["uuid"]: uid(f"{level}:core:{e['uuid']}") for e in core}

    material_remap = {}
    for name, color in palette.items():
        original = json.loads((ASSETS / "materials" / f"{name}.mat").read_text(encoding="utf-8"))
        original["color"] = [*color, 1.0]
        material_name = f"{level}_{name}"
        path = ASSETS / "materials" / f"{material_name}.mat"
        write_json(path, original)
        write_meta(path, f"material:{material_name}", {"shader": "Lit", "blend_mode": "Opaque"})
        material_remap[uid(f"material:{name}")] = uid(f"material:{material_name}")

    for e in core:
        old = e["uuid"]
        e["uuid"] = remap[old]
        if e.get("parent"):
            e["parent"] = remap[e["parent"]]
        if "meshRenderer" in e:
            mr = e["meshRenderer"]
            mr["materialUUID"] = material_remap.get(mr["materialUUID"], mr["materialUUID"])
        for sc in e.get("scripts", []):
            if sc["type"] == "GameManager":
                sc["properties"]["NextScene"] = f"assets/scenes/{next_scene}.equinox"
    return {"version": 1, "entities": core}, core


def platform(key, tag, pos, scale, material, fragile=None):
    scripts = [box_collider()]
    if fragile:
        scripts.append(script("FragilePlatform", WarningTime=fragile[0], ResetTime=fragile[1], FallDistance=fragile[2]))
    return scene_object(key, tag, pos, scale, "Cube", material, scripts,
                        light=((0.10, 0.82, 1.0), 1.2, 3.2) if fragile else None)


def scene_orb(key, tag, pos, material):
    e = scene_object(key, tag, pos, (0.52, 0.52, 0.52), "Sphere", material,
                     [script("Collectible"), script("SphereCollider", Radius=0.68)])
    light = scene_object(f"{key}-light", "Lueur", (0, 0.8, 0), None, None,
                         light=((0.25, 0.82, 1.0), 1.8, 4.0), parent=e["uuid"])
    return [e, light]


def scene_checkpoint(key, pos, label_material):
    root = scene_object(key, key.replace("-", " "), pos, (1, 1, 1), None, None,
                        [script("Checkpoint"), box_collider((3.0, 2.2, 2.0), (0, 1.1, 0))])
    return [root,
            scene_object(f"{key}-flag", "Drapeau", (1.0, 1.0, 0.0), (0.7, 0.48, 0.08),
                         "Cube", label_material, parent=root["uuid"]),
            scene_object(f"{key}-light", "Lueur", (0.0, 2.3, 0.2), None, None,
                         light=((0.22, 0.85, 0.72), 0.55, 3.8), parent=root["uuid"])]


def portal(key, pos, stone, ring_material, core_material):
    root = scene_object(key, "Portail", pos, (1, 1, 1), None, None,
                        [script("Goal"), box_collider((2.2, 3.0, 1.0), (0, 1.5, 0))])
    return [root,
            scene_object(f"{key}-base", "Base", (0, 0.08, 0), (2.7, 0.16, 1.5), "Cylinder", stone, parent=root["uuid"]),
            scene_object(f"{key}-ring", "Anneau", (0, 1.35, 0), (2.6, 2.6, 2.6), "Torus", ring_material,
                         rotation=(90, 0, 0), parent=root["uuid"]),
            scene_object(f"{key}-core", "Coeur", (0, 1.35, 0), (1.5, 1.5, 0.18), "Sphere", core_material,
                         parent=root["uuid"]),
            scene_object(f"{key}-light", "Lumiere", (0, 1.5, 0.8), None, None,
                         light=((0.35, 0.62, 1.0), 2.5, 6.0), parent=root["uuid"])]


def section(level, next_scene, title, palette):
    scene, core = variant_core(level, next_scene, palette)
    core.append(scene_object(f"{level}-section", title, (0, 0, 0), None, None))
    return scene["entities"]


def build_second_scene():
    """Niveau 2 : les Marées suspendues, parcours en zigzag et pont de verre fragile."""
    c = {
        "Herbe": (0.055, 0.30, 0.34), "Terre": (0.035, 0.12, 0.20),
        "Pierre": (0.13, 0.25, 0.34), "PierreSombre": (0.02, 0.04, 0.10),
        "Bois": (0.20, 0.08, 0.12), "Feuillage": (0.02, 0.16, 0.22),
        "Sable": (0.20, 0.42, 0.50), "Lave": (0.04, 0.24, 0.48),
        "Or": (1.0, 0.65, 0.035), "Joueur": (0.95, 0.20, 0.08),
        "Blanc": (0.82, 0.93, 1.0), "Noir": (0.008, 0.01, 0.025),
        "Ennemi": (0.78, 0.04, 0.20), "Corne": (0.75, 0.62, 0.40),
        "Trampoline": (0.03, 0.78, 0.92), "Plateforme": (0.04, 0.35, 0.60),
        "Pique": (0.55, 0.82, 0.95), "Drapeau": (0.08, 0.80, 0.62),
        "Portail": (0.02, 0.78, 1.0), "CoeurPortail": (0.18, 0.95, 1.0),
    }
    es = section("Niveau2", "Niveau3", "--- NIVEAU 2 : LES MAREES SUSPENDUES ---", c)
    cold = "Niveau2_"
    es.append(platform("n2-dock", "Quai des brumes", (0, -0.18, 0), (12, 0.36, 12), cold+"Herbe"))
    es.append(scene_object("n2-sea", "Fond sûr sous les marées", (0, -1.8, -10.5), (16, 0.7, 10),
                           "Cube", cold+"PierreSombre", [box_collider()]))
    es.append(scene_object("n2-water", "Eau translucide", (0, -0.80, -10.5), (15.6, 0.10, 9.6), "Cube", "EauClair"))
    # Une volée latérale permet de remonter du fond sûr si l'on rate un saut.
    for i, (y,z) in enumerate(((-1.05,-13.2),(-0.45,-14.5),(0.15,-15.8))):
        es.append(platform(f"n2-recovery-stair-{i}", f"Marche de secours {i+1}", (6.2,y,z),
                           (2.2,0.6,1.55), cold+"Sable"))
    # Dalles translucides alternées en profondeur et en hauteur : course/dash conseillé.
    for i, (x, z, y) in enumerate(((-1.7, -7.7, 0.28), (1.5, -10.4, 0.42), (-1.4, -13.1, 0.30))):
        es.append(platform(f"n2-glass-{i}", f"Dalle d'écume stable {i+1}", (x, y, z), (2.8, 0.20, 2.35),
                           "VerreBleu"))
        # Bordures opaques très lisibles : le dessus est transparent, jamais un mur invisible.
        for side in (-1, 1):
            es.append(scene_object(f"n2-glass-rim-{i}-{side}", "Bordure laiton", (x+side*1.34, y+0.16, z),
                                   (0.12, 0.12, 2.4), "Cube", cold+"Or"))
    # L'île centrale est un croissant, avec un refuge et deux patrouilles.
    es.append(platform("n2-crescent", "Croissant des courants", (0, -0.18, -21), (13, 0.36, 12), cold+"Herbe"))
    es.extend(scene_checkpoint("Checkpoint des courants", (0, 0, -19), cold+"Drapeau"))
    # Phare monumental : le balcon latéral se repère en orbitant autour du joueur.
    es.append(scene_object("n2-lighthouse", "Phare des courants", (0, 3.45, -21),
                           (2.6, 6.8, 2.6), "Cylinder", cold+"PierreSombre"))
    es.append(scene_object("n2-lighthouse-ring", "Anneau du phare", (0, 5.2, -21),
                           (3.6, 3.6, 3.6), "Torus", "Cristal", rotation=(90,0,0)))
    es.append(platform("n2-balcony-link", "Passerelle vers le balcon", (7.0,0.02,-21),
                       (2.0,0.24,3.0), "VerreBleu"))
    es.append(platform("n2-balcony", "Balcon du phare", (8.7,-0.18,-21),
                       (3.0,0.36,4.2), cold+"Pierre"))
    es.extend(scene_orb("n2-orb1", "Orbe 1", (0, 1.35, 1.2), cold+"Or"))
    es.extend(scene_orb("n2-orb2", "Orbe 2", (1.5, 1.55, -10.4), "Cristal"))
    es.extend(scene_orb("n2-orb3", "Orbe 3", (-4, 1.4, -19), cold+"Or"))
    es.extend(scene_orb("n2-orb4", "Orbe 4", (8.7, 1.45, -21), cold+"Or"))
    for i, (x, z, travel) in enumerate(((-3.7, -19.5, (2.8, 0, 0)), (3.5, -23.0, (-2.4, 0, 0)))):
        enemy = scene_object(f"n2-enemy-{i}", f"Sentinelle des marées {i+1}", (x, 0.52, z),
                             (0.95, 0.95, 0.95), "Sphere", cold+"Ennemi",
                             [script("Patrol", Travel=list(travel), Period=3.6+i*0.5),
                              script("SphereCollider", Radius=0.52)])
        es.append(enemy)
    # Un ferry mobile fait le lien avec le jardin flottant.
    es.append(scene_object("n2-ferry", "Ferry de verre", (0, 0.05, -29.2), (3.2, 0.36, 3.0),
                           "Cube", cold+"Plateforme",
                           [box_collider(), script("MovingPlatform", Travel=[0, 0, -4.8], Period=5.2)]))
    es.append(platform("n2-garden", "Jardin flottant", (0, -0.18, -39.5), (9, 0.36, 9), cold+"Herbe"))
    es.append(scene_object("n2-pad", "Tremplin de marée", (0, 0.14, -40.2), (1.8, 0.28, 1.8),
                           "Cylinder", cold+"Trampoline", [box_collider(), script("JumpPad", Height=5.0)]))
    es.extend(scene_checkpoint("Checkpoint du jardin", (0, 0, -38.0), cold+"Drapeau"))
    es.extend(scene_orb("n2-orb5", "Orbe 5", (0, 1.35, -40), cold+"Or"))
    # Terrasse haute avec une bande de piques, un ascenseur et des cristaux décoratifs.
    es.append(platform("n2-terrace", "Terrasse des vents", (0, 3.82, -50), (13, 0.36, 12), cold+"Pierre"))
    es.append(scene_object("n2-lift", "Ascenseur prismatique", (-4.6, 4.2, -50), (2.0, 0.36, 2.0),
                           "Cube", "Cristal", [box_collider(), script("MovingPlatform", Travel=[0, 3.6, 0], Period=5.6)]))
    es.extend(scene_orb("n2-orb6", "Orbe 6", (-4.6, 8.45, -50), cold+"Or"))
    es.extend(scene_checkpoint("Checkpoint de la terrasse", (0, 4, -47.5), cold+"Drapeau"))
    es.append(scene_object("n2-spikes-zone", "Ligne de piques", (0, 4.08, -50), (8.0, 0.16, 0.48),
                           "Cube", cold+"Lave", [script("Hazard"), box_collider()]))
    for i in range(15):
        es.append(scene_object(f"n2-spike-{i}", "Pique de givre", (-3.5+i*0.5, 4.28, -50),
                               (0.38, 0.38, 0.38), "Cone", cold+"Pique"))
    for i, (x, z) in enumerate(((-5.3, -47), (5.3, -53), (4.8, -45))):
        es.append(scene_object(f"n2-crystal-{i}", "Aiguille de cristal", (x, 5.3, z),
                               (0.75, 2.2, 0.75), "Cone", "Cristal"))
    es.append(platform("n2-final-isle", "Balcon du phare", (0, 3.82, -61.5), (9, 0.36, 9), cold+"Herbe"))
    es.extend(scene_orb("n2-orb7", "Orbe 7", (0, 5.2, -62), cold+"Or"))
    es.extend(portal("n2-portal", (0, 4.0, -62), cold+"PierreSombre", "VitreAmethyste", cold+"CoeurPortail"))
    path = ASSETS / "scenes" / "Niveau2.equinox"
    write_json(path, {"version": 1, "entities": es})
    write_meta(path, "scene:Niveau2", None)


def build_third_scene():
    """Niveau 3 : Ruines astrales, puzzle à deux interrupteurs et ascension en ruines."""
    c = {
        "Herbe": (0.16, 0.21, 0.30), "Terre": (0.07, 0.045, 0.13),
        "Pierre": (0.23, 0.16, 0.35), "PierreSombre": (0.04, 0.02, 0.10),
        "Bois": (0.30, 0.12, 0.045), "Feuillage": (0.12, 0.08, 0.21),
        "Sable": (0.53, 0.33, 0.20), "Lave": (0.30, 0.045, 0.40),
        "Or": (1.0, 0.68, 0.16), "Joueur": (0.14, 0.80, 0.64),
        "Blanc": (0.92, 0.82, 1.0), "Noir": (0.012, 0.008, 0.025),
        "Ennemi": (0.55, 0.045, 0.48), "Corne": (0.95, 0.58, 0.24),
        "Trampoline": (1.0, 0.35, 0.08), "Plateforme": (0.28, 0.13, 0.60),
        "Pique": (0.75, 0.52, 0.96), "Drapeau": (0.98, 0.52, 0.10),
        "Portail": (0.72, 0.18, 0.95), "CoeurPortail": (1.0, 0.55, 0.20),
    }
    es = section("Niveau3", "Niveau1", "--- NIVEAU 3 : LES RUINES ASTRALES ---", c)
    warm = "Niveau3_"
    es.append(platform("n3-start", "Parvis des étoiles", (0, -0.18, 0), (12, 0.36, 12), warm+"Herbe"))
    es.append(scene_object("n3-nebula", "Nébuleuse translucide", (0, -0.8, -10.0), (15, 0.12, 9), "Cube", "EauClair"))
    es.append(scene_object("n3-haze", "Sol de secours sous la faille", (0, -1.9, -10), (16, 0.7, 10),
                           "Cube", warm+"PierreSombre", [box_collider()]))
    for i,(y,z) in enumerate(((-1.05,-13.2),(-0.45,-14.5),(0.15,-15.8))):
        es.append(platform(f"n3-recovery-stair-{i}", f"Marche de retour {i+1}", (6.2,y,z),
                           (2.2,0.6,1.55), warm+"Sable"))
    for i, (x,z) in enumerate(((-2.0,-7.5),(1.5,-10.0),(-1.0,-12.6))):
        es.append(platform(f"n3-step-{i}", f"Marche de cristal stable {i+1}", (x, 0.22+i*0.12, z),
                           (2.8, 0.22, 2.35), "Cristal"))
    es.append(platform("n3-main-court", "Cour des deux sceaux", (0, -0.18, -21.5), (14, 0.36, 14), warm+"Pierre"))
    # Obélisque monumental et anneau cassé : les deux sceaux sont sur ses côtés opposés.
    es.append(scene_object("n3-obelisk-base", "Socle de l'obélisque", (0, 0.28, -21.5),
                           (4.0, 0.55, 4.0), "Cube", warm+"PierreSombre"))
    es.append(scene_object("n3-obelisk", "Obélisque des constellations", (0, 3.2, -21.5),
                           (1.8, 6.0, 1.8), "Cone", warm+"Portail"))
    es.append(scene_object("n3-broken-ring", "Anneau brisé", (0, 4.4, -21.5),
                           (4.4, 4.4, 4.4), "Torus", "VitreAmethyste", rotation=(90,0,0)))
    for i, x in enumerate((-6.2, 6.2)):
        es.append(scene_object(f"n3-arch-pillar-{i}", "Colonne runique", (x, 2.2, -21.5),
                               (0.55, 4.4, 0.55), "Cylinder", warm+"Or",
                               light=((0.95,0.38,0.12),0.7,3.5)))
    es.extend(scene_orb("n3-orb1", "Orbe 1", (0, 1.35, 1.2), warm+"Or"))
    es.extend(scene_orb("n3-orb2", "Orbe 2", (1.5, 1.65, -10), warm+"Or"))
    es.extend(scene_orb("n3-orb3", "Orbe 3", (-5, 1.5, -18), warm+"Or"))
    es.extend(scene_orb("n3-orb4", "Orbe 4", (5, 1.5, -25), warm+"Or"))
    es.extend(scene_checkpoint("Checkpoint des sceaux", (0, 0, -19.5), warm+"Drapeau"))
    for i, (x,z,travel) in enumerate(((-4.8,-19.5,(2.8,0,0)),(4.7,-24.0,(-2.6,0,0)))):
        es.append(scene_object(f"n3-guardian-{i}", f"Gardien astral {i+1}", (x,0.52,z),
                               (0.95,0.95,0.95), "Sphere", warm+"Ennemi",
                               [script("Patrol", Travel=list(travel), Period=3.2+i*0.4),
                                script("SphereCollider", Radius=0.52)]))
    # Boutons de part et d'autre de la cour : trouver et activer les deux avec E.
    for i,(x,z) in enumerate(((-5.2,-17.0),(5.2,-24.5))):
        es.append(scene_object(f"n3-sigil-{i}", f"Sceau {i+1} - appuyer sur E", (x,0.14,z),
                               (0.95,0.22,0.95), "Cylinder", "AmbreTransparent",
                               [box_collider(), script("ToggleSwitch")],
                               light=((1.0,0.42,0.08),2.4,6.0)))
        es.append(scene_object(f"n3-sigil-spire-{i}", f"Flamme du sceau {i+1}", (x,1.35,z),
                               (0.42,1.9,0.42), "Cone", "AmbreTransparent"))
    es.append(scene_object("n3-gate", "Porte des constellations (fermée)", (0,1.95,-28.1),
                           (15.8,3.9,0.65), "Cube", warm+"PierreSombre",
                           [box_collider(), script("LockedDoor", OpenHeight=5.0)],
                           light=((0.78,0.12,0.95),1.3,8.0)))
    # Cadre opaque doré + deux gros indicateurs : la barrière est clairement visible.
    for side in (-1,1):
        es.append(scene_object(f"n3-gate-post-{side}", "Montant doré du portail", (side*7.8,2.1,-28.45),
                               (0.55,4.2,1.0), "Cube", warm+"Or"))
    es.append(scene_object("n3-gate-lintel", "Linteau doré", (0,4.1,-28.45),
                           (16.2,0.45,1.0), "Cube", warm+"Or"))
    es.append(scene_object("n3-post-gate", "Passerelle mobile", (0,0.0,-31.0), (3.0,0.38,3.0),
                           "Cube", warm+"Plateforme",
                           [box_collider(), script("MovingPlatform", Travel=[0,0,-4.8], Period=4.8)]))
    for i,(x,z) in enumerate(((-1.5,-32.5),(1.2,-35.2),(-1.0,-38.0))):
        es.append(platform(f"n3-stable-{i}", f"Marche astrale stable {i+1}",(x,0.20,z),
                           (2.8,0.28,2.2),"VerreBleu"))
        for side in (-1,1):
            es.append(scene_object(f"n3-stable-rim-{i}-{side}", "Bordure laiton", (x+side*1.34,0.38,z),
                                   (0.12,0.12,2.25), "Cube", warm+"Or"))
    es.extend(scene_orb("n3-orb5", "Orbe 5", (1.2,1.45,-35.2), warm+"Or"))
    es.append(platform("n3-mid-isle", "Terrasse des ruines", (0,1.32,-42.0), (9,0.36,9), warm+"Herbe"))
    es.extend(scene_checkpoint("Checkpoint des ruines", (0,1.5,-39.5), warm+"Drapeau"))
    es.extend(scene_orb("n3-orb6", "Orbe 6", (0,2.8,-42), warm+"Or"))
    es.append(scene_object("n3-pad", "Lanceur stellaire", (0,1.65,-42.5), (1.8,0.28,1.8),
                           "Cylinder", warm+"Trampoline", [box_collider(), script("JumpPad", Height=5.2)]))
    es.append(scene_object("n3-lift", "Ascenseur runique", (-3.4,1.72,-42), (1.8,0.35,1.8),
                           "Cube", "Cristal", [box_collider(), script("MovingPlatform", Travel=[0,3.8,0], Period=5.4)]))
    es.extend(scene_orb("n3-orb7", "Orbe 7", (-3.4,6.25,-42), warm+"Or"))
    es.append(platform("n3-upper", "Observatoire effondré", (2.0,4.82,-53.0), (12,0.36,11), warm+"Pierre"))
    es.extend(scene_checkpoint("Checkpoint de l'observatoire", (2.0,5.0,-50.0), warm+"Drapeau"))
    # Vitraux inclinés autour du sanctuaire pour mettre en évidence le blend alpha.
    for i,(x,z,h) in enumerate(((-3.0,-62.0,3.0),(7.0,-62.0,4.2),(2.0,-57.2,2.6))):
        es.append(scene_object(f"n3-window-{i}", f"Vitrail améthyste {i+1}", (x,7.2,z),
                               (0.16,h,2.4), "Cube", "VitreAmethyste"))
    es.append(platform("n3-sanctum", "Sanctuaire des constellations", (2.0,4.82,-63.0), (10,0.36,10), warm+"Herbe"))
    es.extend(portal("n3-portal", (2.0,5.0,-63.0), warm+"PierreSombre", "VitreAmethyste", warm+"CoeurPortail"))
    path = ASSETS / "scenes" / "Niveau3.equinox"
    write_json(path, {"version": 1, "entities": es})
    write_meta(path, "scene:Niveau3", None)

def main():

    write_json(ROOT / "OrbRush.eqnproj", {"name": "OrbRush", "version": "1.0.0"})
    cube()
    sphere()
    rock()
    cylinder_like("Cylinder", 0.5)
    cylinder_like("Cone", 0.0)
    torus()
    materials()
    sky()
    build_scene()
    build_second_scene()
    build_third_scene()
    ids = [e["uuid"] for e in entities]
    assert len(ids) == len(set(ids))
    lights = sum(1 for e in entities if "pointLight" in e)
    assert lights <= 64
    print(f"{len(entities)} entites dans Niveau1, {lights} lumieres ponctuelles, "
          f"{len(MATERIALS) + len(TRANSPARENT_MATERIALS)} materiaux de base")


if __name__ == "__main__":
    main()
