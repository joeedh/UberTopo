"""Blender's unwrap on uvlab's exported cases (plan 2026-12-02-uv-generation
§8.1, P4, W7). Runs inside headless Blender:

    blender --background --factory-startup --python tools/uv/blender_compare.py -- \
        --in EXPORT_DIR --out RESULT_DIR [--cases KEY,KEY]

tools/uv/blender_compare.mjs runs the whole round trip; docs/uvlab.md says how.
The formats are in source/ubertopo/tests/uvlab/blender.h.

For each exported case:
  - the mesh is built from the export as given: positions (rounded to
    float32), polygon p from corners [loop_start[p], loop_start[p+1]) in
    order, so Blender's loop i is our corner i. Nothing is merged or
    triangulated, and Mesh.validate() is not called (it would delete faces);
    a copy is validated only to report whether Blender would change the mesh;
  - per layout: seams on the layout's edges, one UV map holding the input UVs
    (read back and compared bit for bit: "roundtrip"), and pins on the pinned
    corners (MeshUVLoopLayer.pin_ensure(), the per-corner ".pn.<map>" bool);
  - per method (Angle Based, Conformal, Minimum Stretch): the UVs are reset
    to the input (unset ones to 0), the selected faces (every face but
    Virtual and Aperture ones) are selected in edit mode, uv.unwrap runs with
    SETTINGS, and the per-corner UVs are read back. The topology is compared
    with the export afterwards; a change is an error, and the UVs are dropped.
    Pinned corners that kept their UV bit for bit are counted (pins_kept).
    Blender's warnings ("Unwrap failed to solve ...") are captured from
    stdout.
The results go to RESULT_DIR/manifest.json and RESULT_DIR/<key>.bin.
"""

import argparse
import ctypes
import json
import os
import sys
import tempfile

import bmesh
import bpy
import numpy as np

FORMAT = "ubertopo-uv-blender-1"
METHODS = [("abf", "ANGLE_BASED"), ("conformal", "CONFORMAL"), ("minstretch", "MINIMUM_STRETCH")]
# Fixed for every case. These are bpy.ops.uv.unwrap's defaults in Blender 5.3,
# except correct_aspect (no image is assigned, so it would change nothing).
SETTINGS = {
    "fill_holes": False,
    "correct_aspect": False,
    "use_subsurf_data": False,
    "use_original_bounds": False,
    "margin_method": "SCALED",
    "margin": 0.001,
    "no_flip": False,
    "iterations": 10,
    "use_weights": False,
}
UV_NAME = "uvlab"

_crt = None


def _flush_c_stdout():
    global _crt
    if _crt is None:
        try:
            _crt = ctypes.CDLL("ucrtbase") if os.name == "nt" else ctypes.CDLL(None)
        except OSError:
            _crt = False
    if _crt:
        _crt.fflush(None)


def captured(fn):
    """Runs fn() with fd 1 redirected to a file; returns (result, text).
    Blender prints operator reports to the C stdout in background mode."""
    sys.stdout.flush()
    _flush_c_stdout()
    fd, path = tempfile.mkstemp()
    saved = os.dup(1)
    os.dup2(fd, 1)
    try:
        result = fn()
    finally:
        sys.stdout.flush()
        _flush_c_stdout()
        os.dup2(saved, 1)
        os.close(saved)
        os.close(fd)
    with open(path, "r", errors="replace") as f:
        text = f.read()
    os.remove(path)
    return result, text


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    p = argparse.ArgumentParser(prog="blender_compare.py")
    p.add_argument("--in", dest="inp", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--cases", default="")
    return p.parse_args(argv)


def clear_scene():
    if bpy.context.object and bpy.context.object.mode != "OBJECT":
        bpy.ops.object.mode_set(mode="OBJECT")
    for ob in list(bpy.data.objects):
        bpy.data.objects.remove(ob)
    for me in list(bpy.data.meshes):
        bpy.data.meshes.remove(me)


def read_case(inp, c):
    data = open(os.path.join(inp, c["file"]), "rb").read()
    o = c["offsets"]
    P, F, C = c["positions"], c["polygons"], c["corners"]
    m = {
        "pos": np.frombuffer(data, "<f8", 3 * P, o["positions"]).reshape(P, 3),
        "loop_start": np.frombuffer(data, "<u4", F + 1, o["loop_start"]),
        "corner_vert": np.frombuffer(data, "<u4", C, o["corner_vert"]),
        "select": np.frombuffer(data, "u1", F, o["select"]),
        "layouts": [],
    }
    for l in c["layouts"]:
        m["layouts"].append(
            {
                "name": l["name"],
                "uv": np.frombuffer(data, "<f4", 2 * C, l["uv"]).copy(),
                "pin": np.frombuffer(data, "u1", C, l["pin"]).astype(bool),
                "seams": np.frombuffer(data, "<u4", 2 * l["seams"], l["seam"]).reshape(-1, 2),
            }
        )
    return m


def topology(me):
    C, F = len(me.loops), len(me.polygons)
    cv = np.zeros(C, np.int32)
    me.loops.foreach_get("vertex_index", cv)
    ls = np.zeros(F, np.int32)
    me.polygons.foreach_get("loop_start", ls)
    return len(me.vertices), cv, ls


def topology_error(me, m):
    nv, cv, ls = topology(me)
    if nv != len(m["pos"]):
        return "Blender changed the topology: %d vertices, expected %d" % (nv, len(m["pos"]))
    if len(cv) != len(m["corner_vert"]) or len(ls) != len(m["loop_start"]) - 1:
        return "Blender changed the topology: %d loops and %d faces, expected %d and %d" % (
            len(cv), len(ls), len(m["corner_vert"]), len(m["loop_start"]) - 1)
    if not np.array_equal(cv, m["corner_vert"].astype(np.int32)) or not np.array_equal(
        ls, m["loop_start"][:-1].astype(np.int32)
    ):
        return "Blender changed the topology: the corners or the faces' loop starts differ"
    return None


def build_mesh(key, m):
    me = bpy.data.meshes.new(key)
    P, F, C = len(m["pos"]), len(m["loop_start"]) - 1, len(m["corner_vert"])
    me.vertices.add(P)
    me.vertices.foreach_set("co", m["pos"].astype(np.float32).ravel())
    me.loops.add(C)
    me.loops.foreach_set("vertex_index", m["corner_vert"].astype(np.int32))
    me.polygons.add(F)
    me.polygons.foreach_set("loop_start", m["loop_start"][:-1].astype(np.int32))
    me.update(calc_edges=True)
    ob = bpy.data.objects.new(key, me)
    bpy.context.scene.collection.objects.link(ob)
    for o in bpy.context.scene.objects:
        o.select_set(False)
    bpy.context.view_layer.objects.active = ob
    ob.select_set(True)
    return ob, me


def would_validate_change(me):
    cp = me.copy()
    try:
        return bool(cp.validate(verbose=False, clean_customdata=False))
    finally:
        bpy.data.meshes.remove(cp)


def set_seams(me, seams):
    E = len(me.edges)
    ev = np.zeros(2 * E, np.int32)
    me.edges.foreach_get("vertices", ev)
    ev = ev.reshape(E, 2)
    index = {(min(a, b), max(a, b)): i for i, (a, b) in enumerate(ev.tolist())}
    flags = np.zeros(E, bool)
    for a, b in seams.tolist():
        i = index.get((min(a, b), max(a, b)))
        if i is None:
            raise RuntimeError("seam %d-%d is no edge of Blender's mesh" % (a, b))
        flags[i] = True
    me.edges.foreach_set("use_seam", flags)


def set_uv_layer(me, uv, pin):
    """The single UV map, holding @uv, with @pin; returns it."""
    layer = me.uv_layers.get(UV_NAME) or me.uv_layers.new(name=UV_NAME)
    me.uv_layers.active = layer
    layer.uv.foreach_set("vector", uv)
    p = layer.pin_ensure()
    p.data.foreach_set("value", pin)
    return layer


def read_uv(me):
    out = np.zeros(2 * len(me.loops), np.float32)
    me.uv_layers[UV_NAME].uv.foreach_get("vector", out)
    return out


def unwrap(ob, me, select, method):
    bpy.ops.object.mode_set(mode="EDIT")
    try:
        bm = bmesh.from_edit_mesh(me)
        bm.faces.ensure_lookup_table()
        for f in bm.faces:
            f.select_set(False)
        for f, s in zip(bm.faces, select.tolist()):
            if s:
                f.select_set(True)
        bm.select_flush_mode()
        bmesh.update_edit_mesh(me)
        result, text = captured(lambda: bpy.ops.uv.unwrap(method=method, **SETTINGS))
    finally:
        bpy.ops.object.mode_set(mode="OBJECT")
    return result, text


def run_case(c, m, blob):
    """Unwraps one case; returns its result entry, appending UVs to blob."""
    entry = {
        "key": c["key"],
        "label": c["label"],
        "status": "ok",
        "reason": "",
        "file": c["key"] + ".bin",
        "hash": c["hash"],
        "polygons": c["polygons"],
        "corners": c["corners"],
        "validate_would_change": False,
        "layouts": [],
    }
    clear_scene()
    ob, me = build_mesh(c["key"], m)
    err = topology_error(me, m)
    if err:
        entry["status"], entry["reason"] = "error", err
        return entry
    entry["validate_would_change"] = would_validate_change(me)
    for l in m["layouts"]:
        le = {"name": l["name"], "roundtrip": "", "methods": {}}
        entry["layouts"].append(le)
        set_seams(me, l["seams"])
        uv_in = l["uv"]
        set_uv_layer(me, uv_in, l["pin"])
        back = read_uv(me)
        same = back.view(np.uint32) == uv_in.view(np.uint32)
        le["roundtrip"] = "exact" if same.all() else "differs at %d of %d values" % (int((~same).sum()), len(same))
        uv0 = np.where(np.isfinite(uv_in), uv_in, np.float32(0.0)).astype(np.float32)
        pinned = np.repeat(l["pin"], 2)
        for key, method in METHODS:
            r = {"status": "ok", "error": "", "offset": 0, "pins": int(l["pin"].sum()), "pins_kept": 0, "warnings": ""}
            le["methods"][key] = r
            try:
                set_uv_layer(me, uv0, l["pin"])
                result, text = unwrap(ob, me, m["select"], method)
                r["warnings"] = "; ".join(s.strip() for s in text.splitlines() if s.strip())
                if "FINISHED" not in result:
                    raise RuntimeError("uv.unwrap returned %s" % sorted(result))
                err = topology_error(me, m)
                if err:
                    raise RuntimeError(err)
                out = read_uv(me)
                kept = (out.view(np.uint32) == uv0.view(np.uint32)) & pinned
                r["pins_kept"] = int(kept.reshape(-1, 2).all(axis=1).sum())
                r["offset"] = len(blob)
                blob.extend(out.astype("<f4").tobytes())
            except Exception as e:  # noqa: BLE001 - every failure is recorded per method
                r["status"], r["error"] = "error", str(e)
    if all(r["status"] != "ok" for le in entry["layouts"] for r in le["methods"].values()):
        entry["status"] = "error"
        entry["reason"] = "every method failed"
    return entry


def main():
    a = parse_args()
    exp = json.load(open(os.path.join(a.inp, "export.json")))
    if exp.get("format") != "ubertopo-uv-blender-export-1":
        raise SystemExit("unknown export format in %s" % a.inp)
    only = set(k for k in a.cases.split(",") if k)
    os.makedirs(a.out, exist_ok=True)
    manifest = {
        "format": FORMAT,
        "note": "Made by tools/uv/blender_compare.py; regenerate with tools/uv/blender_compare.mjs (docs/uvlab.md).",
        "blender": {"version": bpy.app.version_string, "hash": bpy.app.build_hash.decode()},
        "settings": SETTINGS,
        "methods": {k: v for k, v in METHODS},
        "sweep": exp.get("sweep", ""),
        "cases": [],
    }
    counts = {"ok": 0, "n/a": 0, "skipped": 0, "error": 0}
    for c in exp["cases"]:
        if only and c["key"] not in only:
            continue
        if c["status"] != "export":
            manifest["cases"].append(
                {
                    "key": c["key"],
                    "label": c["label"],
                    "status": c["status"],
                    "reason": c["reason"],
                    "hash": c["hash"],
                    "polygons": c["polygons"],
                    "corners": c["corners"],
                }
            )
            counts[c["status"]] = counts.get(c["status"], 0) + 1
            continue
        blob = bytearray()
        try:
            entry = run_case(c, read_case(a.inp, c), blob)
        except Exception as e:  # noqa: BLE001
            entry = {"key": c["key"], "label": c["label"], "status": "error", "reason": str(e), "hash": c["hash"],
                     "polygons": c["polygons"], "corners": c["corners"], "layouts": []}
        if blob:
            with open(os.path.join(a.out, entry["file"]), "wb") as f:
                f.write(blob)
        else:
            entry.pop("file", None)
        manifest["cases"].append(entry)
        counts[entry["status"]] += 1
        bad = [k + ":" + le["name"] for le in entry.get("layouts", []) for k, r in le["methods"].items()
               if r["status"] != "ok"]
        print("blender_compare: %-24s %s%s" % (c["key"], entry["status"], (" (failed: %s)" % ", ".join(bad)) if bad else ""))
        sys.stdout.flush()
    clear_scene()
    with open(os.path.join(a.out, "manifest.json"), "w", newline="\n") as f:
        json.dump(manifest, f, indent=1)
        f.write("\n")
    print("blender_compare: %s into %s" % (", ".join("%d %s" % (v, k) for k, v in counts.items()), a.out))


main()
