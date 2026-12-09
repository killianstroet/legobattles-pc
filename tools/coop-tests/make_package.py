# Build a friend package from the previous one: same files, a new exe and a
# renamed folder; the CO-OP README's version lines are rewritten.
# Usage: python make_package.py <old.zip> <old_ver> <new_ver> <exe> <readme_new_lines.txt>
# Never adds logs, saves, settings.json, imgui.ini or identity files (they are
# not in the old zip either; checked below).
import sys, zipfile, hashlib, os

old_zip, old_ver, new_ver, exe, notes = sys.argv[1:6]
out = os.path.join(os.path.dirname(old_zip), "LegoBattles-Coop-%s.zip" % new_ver)
old_root = "LegoBattles-Coop-%s/" % old_ver
new_root = "LegoBattles-Coop-%s/" % new_ver
banned = ("logs/", "saves/", "settings.json", "imgui.ini", "identity")
new_notes = open(notes, encoding="utf-8").read()

with zipfile.ZipFile(old_zip) as zi, zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as zo:
    for info in zi.infolist():
        name = info.filename.replace("\\", "/")
        assert name.startswith(old_root), name
        rel = name[len(old_root):]
        assert not any(b in rel for b in banned), "private file in old zip: " + rel
        data = zi.read(info)
        if rel == "LegoBattles.exe":
            data = open(exe, "rb").read()
        elif rel == "CO-OP README.txt":
            t = data.decode("utf-8")
            t = t.replace("private test build, %s)" % old_ver, "private test build, %s)" % new_ver)
            start = t.index("New in %s:" % old_ver)
            end = t.index("\n\n", t.index("(If you see a lobby"))
            t = t[:start] + new_notes.strip() + t[end:]
            data = t.encode("utf-8")
        zo.writestr(new_root + rel, data, compress_type=zipfile.ZIP_DEFLATED)
print("wrote", out)
print("exe sha256", hashlib.sha256(open(exe, "rb").read()).hexdigest())
