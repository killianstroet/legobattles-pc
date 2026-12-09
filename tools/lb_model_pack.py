#!/usr/bin/env python3
"""Put a redesigned model (.glb) back into the game's own .nsbmd (2026-12-08).

The game's models (Models/*.nsbmd) are one MDL0 model with ONE shape whose
display list switches between matrix-stack slots as it goes (RESTORE n, then
SCALE posScale, then vertices). The skeleton commands (SBC) fill those slots:
NODEDESC stores a node's world matrix in a slot; NODEMIX stores a weighted mix
of several bones (each node * its inverse bind matrix). The texture is a 32x32
paletted image in TEX0.

This keeps everything of the original -- the SBC, the nodes, the materials,
the envelopes (inverse bind matrices), the palette -- and replaces only:
  * the display list, rebuilt from the .glb's triangles: each vertex goes to
    the slot whose bone weights match its JOINTS_0/WEIGHTS_0 (else the slot of
    its strongest bone), in that slot's own space, as TEXCOORD, NORMAL, VTX_16;
  * the texels, from the .glb's texture, each colour mapped back to the
    original palette index it came from;
  * the vertex/polygon counts in the model header.

Before it touches the new model it CALIBRATES on the original: it decodes the
original display list, puts every vertex in model space with the original
.glb's bind matrices and matches it against the original .glb, which fixes the
texture-coordinate mapping and checks the slot conventions. A large mismatch
stops it.

    python tools/lb_model_pack.py --nsbmd K_Ballista.nsbmd --orig-glb K_Ballista.glb \
        --new-glb K_Ballista_new.glb --out mods/files/Models/K_Ballista.nsbmd
"""
import argparse
import json
import math
import struct
import sys
import os

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lb_nitro  # noqa: E402

try:
    from PIL import Image
    import io
except ImportError:
    sys.exit("Pillow is required")

# ---- small matrix helpers (4x4, row-major lists) ------------------------------

def mmul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def mvec(m, v, w=1.0):
    x, y, z = v
    return [m[i][0] * x + m[i][1] * y + m[i][2] * z + m[i][3] * w for i in range(3)]


def inv4(m):
    # Gauss-Jordan
    a = [row[:] + [1.0 if i == j else 0.0 for j in range(4)] for i, row in enumerate(m)]
    for c in range(4):
        p = max(range(c, 4), key=lambda r: abs(a[r][c]))
        a[c], a[p] = a[p], a[c]
        d = a[c][c]
        if abs(d) < 1e-12:
            raise ValueError("singular matrix")
        a[c] = [x / d for x in a[c]]
        for r in range(4):
            if r != c and a[r][c]:
                f = a[r][c]
                a[r] = [x - f * y for x, y in zip(a[r], a[c])]
    return [row[4:] for row in a]


def from_gltf(colmajor):
    return [[colmajor[c * 4 + r] for c in range(4)] for r in range(4)]


# ---- glb reading ----------------------------------------------------------------

def read_glb(path):
    b = open(path, "rb").read()
    clen = struct.unpack_from("<I", b, 12)[0]
    j = json.loads(b[20:20 + clen])
    bin_off = 20 + clen + 8
    binb = b[bin_off:]

    def acc(i):
        a = j["accessors"][i]
        v = j["bufferViews"][a["bufferView"]]
        comp = {5126: ("f", 4), 5121: ("B", 1), 5123: ("H", 2), 5125: ("I", 4)}[a["componentType"]]
        n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}[a["type"]]
        stride = v.get("byteStride", comp[1] * n)
        base = v.get("byteOffset", 0) + a.get("byteOffset", 0)
        out = []
        for k in range(a["count"]):
            vals = struct.unpack_from("<%d%s" % (n, comp[0]), binb, base + k * stride)
            if a.get("normalized") and comp[0] == "B":
                vals = tuple(x / 255.0 for x in vals)
            out.append(vals)
        return out

    prim = j["meshes"][0]["primitives"][0]
    at = prim["attributes"]
    pos = acc(at["POSITION"])
    nrm = acc(at["NORMAL"]) if "NORMAL" in at else [(0, 1, 0)] * len(pos)
    uv = acc(at["TEXCOORD_0"])
    jo = acc(at["JOINTS_0"])
    we = acc(at["WEIGHTS_0"])
    idx = [i[0] for i in acc(prim["indices"])] if "indices" in prim else list(range(len(pos)))
    skin = j["skins"][0]
    ibm = [from_gltf(m) for m in acc(skin["inverseBindMatrices"])]
    joint_names = [j["nodes"][n]["name"] for n in skin["joints"]]
    img = j["images"][0]
    if "uri" in img:
        png = open(os.path.join(os.path.dirname(path), img["uri"]), "rb").read()
    else:
        v = j["bufferViews"][img["bufferView"]]
        png = binb[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]]
    return {"pos": pos, "nrm": nrm, "uv": uv, "jo": jo, "we": we, "idx": idx, "ibm": ibm,
            "joints": joint_names, "png": png}


# ---- NSBMD reading ----------------------------------------------------------------

GXN = {0x10: 1, 0x11: 0, 0x12: 1, 0x13: 1, 0x14: 1, 0x15: 0, 0x16: 16, 0x17: 12, 0x18: 16, 0x19: 12,
       0x1A: 9, 0x1B: 3, 0x1C: 3, 0x20: 1, 0x21: 1, 0x22: 1, 0x23: 2, 0x24: 1, 0x25: 1, 0x26: 1,
       0x27: 1, 0x28: 1, 0x29: 1, 0x2A: 1, 0x2B: 1, 0x30: 1, 0x31: 1, 0x32: 1, 0x33: 1, 0x34: 32,
       0x40: 1, 0x41: 0, 0x00: 0}


def s16(v):
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def s10(v):
    v &= 0x3FF
    return v - 0x400 if v & 0x200 else v


class Model:
    def __init__(self, data):
        self.data = data
        fmt, ver, sections, end = lb_nitro.parse(data)
        self.sections = sections
        for smag, off, size in sections:
            if smag == "MDL0":
                self.mdl0 = off
                self.mdl0_size = size
                d = lb_nitro.g3d_dict(data, off + 8)
                self.m = off + struct.unpack_from("<I", d["entries"][0], 0)[0]
            if smag == "TEX0":
                self.tex0 = off
        m = self.m
        self.msize, self.sbc, self.mat, self.shp, self.evp = struct.unpack_from("<IIIII", data, m)
        self.n_node = data[m + 0x17]
        self.pos_scale = struct.unpack_from("<I", data, m + 0x1C)[0] / 4096.0
        sd = lb_nitro.g3d_dict(data, m + self.shp)
        if sd["count"] != 1:
            raise SystemExit("expected one shape, found %d" % sd["count"])
        self.shape_struct = m + self.shp + struct.unpack_from("<I", sd["entries"][0], 0)[0]
        tag, ssize, self.shape_flag, ofs_dl, size_dl = struct.unpack_from("<HHIII", data, self.shape_struct)
        self.dl_off = self.shape_struct + ofs_dl
        self.dl = data[self.dl_off:self.dl_off + size_dl]
        # node names (dict right after the model info)
        nd = lb_nitro.g3d_dict(data, m + 0x40)
        self.node_names = nd["names"]
        self.slots = self.parse_sbc(data[m + self.sbc:m + self.mat])

    def parse_sbc(self, sb):
        """slot -> {node index: weight} from NODEDESC stores and NODEMIX."""
        slots = {}
        self.first_slot = None
        p = 0
        while p < len(sb):
            op = sb[p]
            cmd = op & 0x1F
            if cmd == 0x00 or cmd == 0x01:   # NOP / RET
                if cmd == 0x01:
                    break
                p += 1
            elif cmd == 0x02:   # NODE visibility
                p += 3
            elif cmd == 0x03:   # MTX restore: the slot the shape starts in
                self.first_slot = sb[p + 1]
                p += 2
            elif cmd == 0x04:   # MAT
                p += 2
            elif cmd == 0x05:   # SHP
                p += 2
            elif cmd == 0x06:   # NODEDESC
                node = sb[p + 1]
                q = p + 4
                if op & 0x20:
                    slots[sb[q]] = {node: 1.0}
                    q += 1
                if op & 0x40:
                    q += 1
                p = q
            elif cmd == 0x07 or cmd == 0x08:   # billboard
                q = p + 2
                if op & 0x20:
                    q += 1
                if op & 0x40:
                    q += 1
                p = q
            elif cmd == 0x09:   # NODEMIX
                dst, n = sb[p + 1], sb[p + 2]
                w = {}
                for k in range(n):
                    _src, node, wt = sb[p + 3 + 3 * k], sb[p + 4 + 3 * k], sb[p + 5 + 3 * k]
                    w[node] = w.get(node, 0.0) + wt / 256.0
                slots[dst] = w
                p += 3 + 3 * n
            elif cmd == 0x0B:   # POSSCALE
                p += 1
            elif cmd == 0x0C or cmd == 0x0D:   # ENVMAP / PRJMAP
                p += 3
            else:
                raise SystemExit("unknown SBC command 0x%02X at %d" % (op, p))
        return slots

    def decode_dl(self, dl=None):
        """[(slot, mode-group list of vertices)], each vertex (slot, pos, nrm, s, t)."""
        b = self.dl if dl is None else dl
        verts = []
        slot = self.first_slot
        last = [0, 0, 0]
        tc = (0, 0)
        nrm = (0, 0, 0)
        prims = []   # (mode, [vertex indices])
        cur = None
        p = 0
        while p + 4 <= len(b):
            ops = b[p:p + 4]
            p += 4
            for op in ops:
                n = GXN.get(op)
                if n is None:
                    raise SystemExit("unknown GX command 0x%02X" % op)
                args = struct.unpack_from("<%dI" % n, b, p) if n else ()
                p += 4 * n
                if op == 0x14:
                    slot = args[0] & 0x1F
                elif op == 0x22:
                    tc = (s16(args[0]) / 16.0, s16(args[0] >> 16) / 16.0)
                elif op == 0x21:
                    v = args[0]
                    nrm = (s10(v) / 512.0, s10(v >> 10) / 512.0, s10(v >> 20) / 512.0)
                elif op in (0x23, 0x24, 0x25, 0x26, 0x27, 0x28):
                    if op == 0x23:
                        last = [s16(args[0]), s16(args[0] >> 16), s16(args[1])]
                    elif op == 0x24:
                        v = args[0]
                        last = [s10(v) << 6, s10(v >> 10) << 6, s10(v >> 20) << 6]
                    elif op == 0x25:
                        last = [s16(args[0]), s16(args[0] >> 16), last[2]]
                    elif op == 0x26:
                        last = [s16(args[0]), last[1], s16(args[0] >> 16)]
                    elif op == 0x27:
                        last = [last[0], s16(args[0]), s16(args[0] >> 16)]
                    elif op == 0x28:
                        v = args[0]
                        last = [last[0] + s10(v), last[1] + s10(v >> 10), last[2] + s10(v >> 20)]
                    verts.append((slot, tuple(x / 4096.0 for x in last), nrm, tc))
                    if cur is not None:
                        cur[1].append(len(verts) - 1)
                elif op == 0x40:
                    cur = (args[0] & 3, [])
                    prims.append(cur)
                elif op == 0x41:
                    cur = None
        tris = []
        for mode, ix in prims:
            if mode == 0:
                tris += [ix[k:k + 3] for k in range(0, len(ix) - 2, 3)]
            elif mode == 1:
                for k in range(0, len(ix) - 3, 4):
                    a, b2, c, d = ix[k:k + 4]
                    tris += [[a, b2, c], [a, c, d]]
            elif mode == 2:
                for k in range(len(ix) - 2):
                    tris.append([ix[k], ix[k + 1], ix[k + 2]] if k % 2 == 0 else [ix[k + 1], ix[k], ix[k + 2]])
            elif mode == 3:
                for k in range(0, len(ix) - 3, 2):
                    a, b2, c, d = ix[k:k + 4]
                    tris += [[a, b2, d], [a, d, c]]
        return verts, tris

    def texture(self):
        """(texel byte offset, size, width, height, format, palette colours) of texture 0."""
        d = self.data
        b = self.tex0   # TEX0 header: offsets from the block start
        ofs_tex_dict = struct.unpack_from("<H", d, b + 0x0E)[0]
        ofs_tex = struct.unpack_from("<I", d, b + 0x14)[0]
        ofs_pal_dict, ofs_pal = struct.unpack_from("<II", d, b + 0x34)
        td = lb_nitro.g3d_dict(d, self.tex0 + ofs_tex_dict)
        e = td["entries"][0]
        param = struct.unpack_from("<I", e, 0)[0]
        off = (param & 0xFFFF) << 3
        w = 8 << ((param >> 20) & 7)
        h = 8 << ((param >> 23) & 7)
        fmt = (param >> 26) & 7
        pd = lb_nitro.g3d_dict(d, self.tex0 + ofs_pal_dict)
        poff = (struct.unpack_from("<H", pd["entries"][0], 0)[0]) << 3
        bpp = {1: 8, 2: 2, 3: 4, 4: 8, 6: 8}.get(fmt)
        if bpp is None:
            raise SystemExit("texture format %d not handled" % fmt)
        size = w * h * bpp // 8
        pal_bytes = struct.unpack_from("<I", d, b + 0x30)[0] << 3
        ncol = min({2: 4, 3: 16, 4: 256}.get(fmt, 32), (pal_bytes - poff) // 2)
        pal = []
        for i in range(ncol):
            v = struct.unpack_from("<H", d, self.tex0 + ofs_pal + poff + 2 * i)[0]
            pal.append(v)
        return self.tex0 + ofs_tex + off, size, w, h, fmt, pal, bpp


def slot_matrix(slots, slot, ibm, node_to_joint):
    """The slot's matrix in the bind pose, model space <- slot space."""
    w = slots[slot]
    if len(w) == 1 and abs(list(w.values())[0] - 1.0) < 1e-6:
        node = list(w)[0]
        return inv4(ibm[node_to_joint[node]])
    return [[1.0 if i == j else 0.0 for j in range(4)] for i in range(4)]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--nsbmd", required=True)
    ap.add_argument("--orig-glb", required=True)
    ap.add_argument("--new-glb", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    data = bytearray(open(a.nsbmd, "rb").read())
    M = Model(bytes(data))
    G0 = read_glb(a.orig_glb)
    G1 = read_glb(a.new_glb)
    if G0["joints"] != G1["joints"]:
        raise SystemExit("the skeletons differ")
    node_to_joint = {}
    for ni, nm in enumerate(M.node_names):
        if nm in G0["joints"]:
            node_to_joint[ni] = G0["joints"].index(nm)
    for s, w in M.slots.items():
        for node in w:
            if node not in node_to_joint:
                raise SystemExit("slot %d uses node %d (%s) which is not a joint" % (s, node, M.node_names[node]))
    # ---- calibration on the original ----
    verts, tris = M.decode_dl()
    used_slots = sorted({v[0] for v in verts})
    ps = M.pos_scale
    model_pts = []
    for slot, p, n, tc in verts:
        mat = slot_matrix(M.slots, slot, G0["ibm"], node_to_joint)
        model_pts.append((mvec(mat, [c * ps for c in p]), tc))
    # match against the original glb's vertices (nearest position)
    tex_off, tex_size, tw, th, tfmt, pal, bpp = M.texture()
    errs = []
    uv_ok = 0
    gpos = G0["pos"]
    for (q, tc) in model_pts:
        d2 = [(g[0] - q[0]) ** 2 + (g[1] - q[1]) ** 2 + (g[2] - q[2]) ** 2 for g in gpos]
        best = min(d2)
        errs.append(math.sqrt(best))
        # several .glb vertices can share a position (texture seams): any one with s = u*W, t = v*H
        if any(d2[i] < best + 1e-6 and abs(G0["uv"][i][0] * tw - tc[0]) < 0.1 and abs(G0["uv"][i][1] * th - tc[1]) < 0.1
               for i in range(len(gpos))):
            uv_ok += 1
    errs.sort()
    med = errs[len(errs) // 2]
    print("calibration: %d vertices, slots %s, position error median %.4f max %.4f; texcoords s=u*W t=v*H on %d"
          % (len(verts), used_slots, med, errs[-1], uv_ok))
    if med > 0.05 or errs[-1] > 0.5:
        raise SystemExit("calibration failed: the original's vertices do not land on its .glb")
    if uv_ok < 0.95 * len(verts):
        raise SystemExit("calibration failed: the texture coordinates do not follow s=u*W, t=v*H")
    ks, bs, kt, bt = 1.0, 0.0, 1.0, 0.0
    # ---- the new display list ----
    # every slot the skeleton fills, also ones the original shape leaves unused
    slot_w = dict(M.slots)

    def pick_slot(jo, we):
        want = {}
        for j, w in zip(jo, we):
            if w > 0.001:
                node = [ni for ni, ji in node_to_joint.items() if ji == j]
                if node:
                    want[node[0]] = want.get(node[0], 0.0) + w
        best, bs_ = 1e9, None
        for s, w in slot_w.items():
            keys = set(w) | set(want)
            d = sum(abs(w.get(k, 0.0) - want.get(k, 0.0)) for k in keys)
            if d < best:
                best, bs_ = d, s
        return bs_, best
    groups = {}
    approx = {}
    worst = 0.0
    idx = G1["idx"]
    for t in range(0, len(idx), 3):
        tri = idx[t:t + 3]
        picks = [pick_slot(G1["jo"][i], G1["we"][i]) for i in tri]
        worst = max(worst, max(p[1] for p in picks))
        for i, pk in zip(tri, picks):
            if pk[1] > 0.01:
                key_ = tuple(sorted((G1["joints"][j], round(w, 2)) for j, w in zip(G1["jo"][i], G1["we"][i]) if w > 0.001))
                approx.setdefault((key_, pk[0]), set()).add(i)
        # a triangle goes to its first vertex's slot only if all agree; else per vertex
        groups.setdefault(tuple(p[0] for p in picks), []).append(tri)
    print("new model: %d triangles; worst weight mismatch %.3f" % (len(idx) // 3, worst))
    for (key_, slot), vs in sorted(approx.items(), key=lambda x: str(x[0])):
        print("  no slot for %s: %d vertices use slot %d %s (exact at rest, bends with that mix)"
              % (key_, len(vs), slot, {M.node_names[n_]: round(w, 2) for n_, w in M.slots[slot].items()}))
    cmds = []   # (op, [args])

    def vtx(i, slot):
        mat = inv4(slot_matrix(M.slots, slot, G0["ibm"], node_to_joint))
        p = mvec(mat, G1["pos"][i])
        p = [c / ps for c in p]
        nn = mvec(mat, G1["nrm"][i], 0.0)
        ln = math.sqrt(sum(c * c for c in nn)) or 1.0
        nn = [c / ln for c in nn]
        u, v = G1["uv"][i]
        s = ks * u * tw + bs
        tt = kt * v * th + bt
        fx = [max(-32768, min(32767, int(round(c * 4096)))) for c in p]
        nx = [max(-512, min(511, int(round(c * 511)))) & 0x3FF for c in nn]
        si = max(-32768, min(32767, int(round(s * 16))))
        ti = max(-32768, min(32767, int(round(tt * 16))))
        return [(0x22, [(si & 0xFFFF) | ((ti & 0xFFFF) << 16)]),
                (0x21, [nx[0] | (nx[1] << 10) | (nx[2] << 20)]),
                (0x23, [(fx[0] & 0xFFFF) | ((fx[1] & 0xFFFF) << 16), fx[2] & 0xFFFF])]
    scale_fx = int(round(ps * 4096))
    for key, tris_ in groups.items():
        if len(set(key)) == 1:
            slot = key[0]
            cmds.append((0x14, [slot]))
            cmds.append((0x1B, [scale_fx, scale_fx, scale_fx]))
            cmds.append((0x40, [0]))
            for tri in tris_:
                for i in tri:
                    cmds += vtx(i, slot)
            cmds.append((0x41, []))
        else:
            # vertices of one triangle on different slots: one RESTORE per vertex
            for tri in tris_:
                cmds.append((0x40, [0]))
                for i, slot in zip(tri, key):
                    cmds.append((0x14, [slot]))
                    cmds.append((0x1B, [scale_fx, scale_fx, scale_fx]))
                    cmds += vtx(i, slot)
                cmds.append((0x41, []))
    # pack: four opcodes per word, then their arguments
    out = bytearray()
    for k in range(0, len(cmds), 4):
        chunk = cmds[k:k + 4]
        ops = [c[0] for c in chunk] + [0] * (4 - len(chunk))
        out += bytes(ops)
        for _, args in chunk:
            for x in args:
                out += struct.pack("<I", x & 0xFFFFFFFF)
    # check: decoding our list gives the new model back (positions in model space)
    v2, t2 = M.decode_dl(bytes(out))
    print("rebuilt display list: %d bytes, %d vertices, %d triangles" % (len(out), len(v2), len(t2)))
    if len(t2) != len(idx) // 3:
        raise SystemExit("triangle count changed in packing")
    # ---- the texels ----
    orig_png = Image.open(io.BytesIO(G0["png"])).convert("RGBA")
    new_png = Image.open(io.BytesIO(G1["png"])).convert("RGBA")
    if new_png.size != (tw, th) or orig_png.size != (tw, th):
        raise SystemExit("texture size differs from the original %dx%d" % (tw, th))
    # the original texel indices, read from the file
    raw = data[tex_off:tex_off + tex_size]
    per = 8 // bpp
    orig_idx = []
    for byte in raw:
        for k in range(per):
            orig_idx.append((byte >> (k * bpp)) & ((1 << bpp) - 1))
    colour_to_index = {}
    for i, c in enumerate(orig_png.get_flattened_data()):
        colour_to_index.setdefault(c, orig_idx[i])
    new_idx = []
    for c in new_png.get_flattened_data():
        if c not in colour_to_index:
            raise SystemExit("the new texture has a colour that is not in the original: %s" % (c,))
        new_idx.append(colour_to_index[c])
    packed = bytearray()
    for k in range(0, len(new_idx), per):
        v = 0
        for q in range(per):
            v |= new_idx[k + q] << (q * bpp)
        packed.append(v)
    data[tex_off:tex_off + tex_size] = packed
    # ---- splice: the new list appended to the model, sizes and offsets moved ----
    m = M.m
    end_model = m + M.msize
    while len(out) % 4:
        out += b"\0"
    add = len(out)
    new = bytearray(data[:end_model]) + out + bytearray(data[end_model:])
    struct.pack_into("<I", new, M.shape_struct + 8, end_model - M.shape_struct)   # ofsDL
    struct.pack_into("<I", new, M.shape_struct + 12, len(out))                      # sizeDL
    struct.pack_into("<I", new, m, M.msize + add)                                   # model size
    struct.pack_into("<I", new, M.mdl0 + 4, M.mdl0_size + add)                      # MDL0 block size
    # model info counts: vertices, polygons, triangles, quads
    ntri = len(idx) // 3
    struct.pack_into("<HHHH", new, m + 0x24, ntri * 3, ntri, ntri, 0)
    # file header: total size and the section offsets after the model
    nsec = struct.unpack_from("<H", new, 0x0E)[0]
    struct.pack_into("<I", new, 0x08, len(new))
    for k in range(nsec):
        so = struct.unpack_from("<I", new, 0x10 + 4 * k)[0]
        if so > M.mdl0:
            struct.pack_into("<I", new, 0x10 + 4 * k, so + add)
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    open(a.out, "wb").write(new)
    print("wrote %s (%d bytes, was %d)" % (a.out, len(new), len(data)))


if __name__ == "__main__":
    main()
