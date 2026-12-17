#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Write a demo Dormer library (format v1) for screenshots and manual testing.
Usage: sample-library.py DIR   (DIR is wiped first if it only contains a previous demo library)"""
import json, os, random, shutil, string, sys, time

ALPH = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"
def ulid():
    t = int(time.time() * 1000); s = ""
    for _ in range(10): s = ALPH[t & 31] + s; t >>= 5
    return s + "".join(random.choice(ALPH) for _ in range(16))
def now(): return time.strftime("%Y-%m-%dT%H:%M:%S.000Z", time.gmtime())
def dump(path, obj):
    with open(path, "w") as f: json.dump(obj, f, indent=4, sort_keys=True); f.write("\n")

COLORS = ["#7E57C2", "#2E86DE", "#27AE60", "#E1A23B", "#E8663D", "#C2477F", "#16A2B8"]
DEMO = {
  "Personal": {
    "Home": [("Groceries", ["- [ ] oat milk\n- [ ] coffee beans\n- [x] bread"], []),
             ("Renovation ideas", ["**Kitchen**\n\nOpen shelving, warm white LEDs under the cabinets."], [("Paint colours", ["Hallway: off-white, Bedroom: sage"])])],
    "Travel": [("Iceland 2027", ["Ring road, 10 days.\n\n⭐ Book the ferry to Vestmannaeyjar early.\n\n❓ Is the F-road to Landmannalaugar open in June?"], [("Packing list", ["Layers, rain shell, crampons"]), ("Budget", ["Car €900, fuel €350"])])],
    "Recipes": [("Sourdough", ["75% hydration, 2% salt, overnight cold proof."], [])],
  },
  "Work": {
    "Meetings": [("Standup 10 Dec", ["**Done:** M1 shell\n\n**Next:** sidebar layouts", "Blockers: none\n\n📞 call the printer vendor back"], []),
                 ("Planning Q1", ["Milestones M2–M4\n\n- [ ] ⭐ send the roadmap to Sam\n- [x] book the room", "💡 Android bring-up early\n\n❗ pen latency must stay under 20 ms"], [("Risks", ["Pen latency on Android"])])],
    "Projects": [("Dormer", ["A free-form notebook for Plasma, Windows and Android."], [("Format notes", ["One file per page, JSONL ink"])]),
                 ("Garden planner", ["Seed list and planting calendar"], [])],
    "Reference": [("Shortcuts", ["Ctrl+N new page\n\nCtrl+T new section"], [])],
  },
}

def page(dirpath, title, texts, parent=None):
    pid = ulid(); objs = []
    for i, t in enumerate(texts):
        objs.append({"id": ulid(), "type": "text", "x": 48 + 380 * (i % 2), "y": 130 + 150 * (i // 2), "w": 340, "z": i + 1, "md": t})
    safe = title.replace("/", " ")
    dump(os.path.join(dirpath, f"{safe}~{pid[-8:].lower()}.page.json"),
         {"format": "dormer-page/1", "id": pid, "title": title, "created": now(), "modified": now(), "parent": parent, "objects": objs})
    return pid

def history_demo(nbdir):
    """Backdated versions of 'Iceland 2027' so the history viewer has something to show."""
    import glob, datetime
    path = glob.glob(os.path.join(nbdir, "Travel", "Iceland 2027~*.page.json"))[0]
    cur = json.load(open(path))
    hdir = os.path.join(nbdir, ".history", cur["id"]); os.makedirs(hdir)
    utc = datetime.datetime.now(datetime.timezone.utc)
    drafts = [
        (utc - datetime.timedelta(days=9), "Iceland trip", ["Ideas: ring road? Westfjords?"]),
        (utc - datetime.timedelta(days=2, hours=3), "Iceland 2027", ["Ring road, 8 days."]),
        (utc - datetime.timedelta(hours=26), "Iceland 2027", ["Ring road, 10 days.", "Ferry to Vestmannaeyjar?"]),
        (utc - datetime.timedelta(hours=2), "Iceland 2027", ["Ring road, 10 days.\n\nBook the ferry early."]),
    ]
    for when, title, texts in drafts:
        objs = [{"id": cur["objects"][0]["id"] if i == 0 else ulid(), "type": "text", "x": 48 + 380 * i, "y": 130, "w": 340, "z": i + 1, "md": t}
                for i, t in enumerate(texts)]
        page = dict(cur, title=title, objects=objs, modified=when.strftime("%Y-%m-%dT%H:%M:%S.000Z"))
        dump(os.path.join(hdir, when.strftime("%Y%m%dT%H%M%SZ") + ".json"), {"format": "dormer-version/1", "page": page})

def png(w, h, rgb):
    """A plain-colour PNG, no imaging library needed."""
    import struct, zlib
    raw = b"".join(b"\x00" + bytes(rgb) * w for _ in range(h))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))

def assets_demo(nbdir):
    """A picture on 'Iceland 2027', plus pictures and a file no page uses any more (for Tidy Notebook)."""
    import glob, hashlib
    adir = os.path.join(nbdir, "_assets"); os.makedirs(adir, exist_ok=True)
    def store(data, ext):
        name = hashlib.sha256(data).hexdigest()[:20] + "." + ext
        with open(os.path.join(adir, name), "wb") as f: f.write(data)
        return "_assets/" + name
    used = store(png(160, 90, (70, 130, 180)), "png")
    path = glob.glob(os.path.join(nbdir, "Travel", "Iceland 2027~*.page.json"))[0]
    with open(path) as f: p = json.load(f)
    p["objects"].append({"id": ulid(), "type": "image", "x": 48, "y": 300, "w": 320, "h": 180, "z": 9, "src": used, "natural": [160, 90]})
    dump(path, p)
    store(png(120, 120, (200, 90, 60)), "png")      # unused
    store(png(90, 160, (90, 170, 90)), "png")       # unused
    store(b"old attachment nobody links to\n", "txt")  # unused

def table_demo(nbdir):
    """A budget table on 'Iceland 2027' (header row, a right-aligned number column) for the table tools."""
    import glob
    path = glob.glob(os.path.join(nbdir, "Travel", "Iceland 2027~*.page.json"))[0]
    with open(path) as f: p = json.load(f)
    rows = [["Item", "Cost (ISK)", "Booked"], ["Car rental", "182000", "yes"], ["Guesthouse Vík", "54000", "yes"],
            ["Blue Lagoon", "19990", "no"], ["Ferry to Heimaey", "5200", "no"], ["Glacier hike", "34900", "yes"]]
    p["objects"].append({"id": ulid(), "type": "table", "x": 48, "y": 520, "w": 400, "z": 10,
                         "cols": [170, 120, 110], "rows": rows, "align": ["", "right", ""]})
    dump(path, p)

def ink_demo(nbdir):
    """A pen sketch and a highlighter mark on 'Garden planner', so lasso select/move has something to work on."""
    import glob, math
    path = glob.glob(os.path.join(nbdir, "Projects", "Garden planner~*.page.json"))[0]
    strokes = []
    def add(points, tool="pen", color="#2e6fd8", width=2.5, effect=""):
        pts = []
        for i, (x, y) in enumerate(points):
            pts += [round(x, 1), round(y, 1), 0.6, i * 8]
        s = {"id": ulid(), "tool": tool, "color": color, "width": width, "pts": pts}
        if effect:
            s["effect"] = effect
        strokes.append(s)
    # sun: a circle plus rays
    add([(160 + 34 * math.cos(a / 20 * 2 * math.pi), 300 + 34 * math.sin(a / 20 * 2 * math.pi)) for a in range(21)], color="#e1a23b")
    for k in range(8):
        a = k / 8 * 2 * math.pi
        add([(160 + 44 * math.cos(a), 300 + 44 * math.sin(a)), (160 + 62 * math.cos(a), 300 + 62 * math.sin(a))], color="#e1a23b")
    # a raised bed and three seedlings
    add([(260, 420), (520, 420), (520, 470), (260, 470), (260, 420)], color="#6d4c41", width=4)
    for x in (300, 390, 480):
        add([(x, 420), (x, 395)], color="#2e9e5b")
        add([(x, 400), (x - 10, 390), (x, 396)], color="#2e9e5b")
        add([(x, 402), (x + 11, 391), (x, 398)], color="#2e9e5b")
    # a wavy underline in red, and a highlighter swipe
    add([(560 + i * 6, 330 + 5 * math.sin(i / 2)) for i in range(40)], color="#d93b3b", width=1.5)
    add([(560, 300), (790, 300)], tool="highlighter", color="#ffe14d", width=18)
    # pen gallery inks: a galaxy star, a rainbow swoosh, a lava zigzag and a pencil scribble
    star = [(700 + (46 if k % 2 == 0 else 18) * math.cos(-math.pi / 2 + k * math.pi / 5),
             430 + (46 if k % 2 == 0 else 18) * math.sin(-math.pi / 2 + k * math.pi / 5)) for k in range(11)]
    add(star, color="#5a2ab0", width=5, effect="galaxy")
    add([(260 + i * 8, 540 - 30 * math.sin(i / 40 * math.pi)) for i in range(41)], color="#d93b8c", width=6, effect="rainbow")
    add([(600 + i * 14, 520 + (12 if i % 2 else -12)) for i in range(13)], color="#e0450a", width=5, effect="lava")
    add([(260 + i * 5, 600 + 6 * math.sin(i * 1.3) + i * 0.3) for i in range(50)], tool="pencil", color="#4a4a4a", width=2.5)
    with open(path.replace(".page.json", ".ink.jsonl"), "w") as f:
        for s in strokes:
            f.write(json.dumps(s, separators=(",", ":")) + "\n")

def group_demo(nbdir):
    """A section group 'Clients' with two sections, so groups and drag and drop have something to show."""
    gdir = os.path.join(nbdir, "Clients"); os.makedirs(gdir); ids = []
    for i, (sec, title, text) in enumerate([("Acme", "Kickoff notes", "Wants the beta by **March**."),
                                            ("Globex", "Contract", "- [ ] send draft\n- [ ] book call")]):
        sdir = os.path.join(gdir, sec); os.makedirs(sdir)
        pid = page(sdir, title, [text]); sid = ulid(); ids.append(sid)
        dump(os.path.join(sdir, "section.json"), {"format": "dormer-section/1", "id": sid, "name": sec, "color": COLORS[(i + 3) % 7], "created": now(), "pages": [pid]})
    gid = ulid()
    dump(os.path.join(gdir, "group.json"), {"format": "dormer-group/1", "id": gid, "name": "Clients", "color": "", "created": now(), "sections": ids})
    return gid

def main(root):
    if os.path.isdir(root):
        for e in os.listdir(root):
            if e != "library.json" and not os.path.exists(os.path.join(root, e, "notebook.json")):
                sys.exit(f"refusing to wipe {root}: {e} is not a notebook")
        shutil.rmtree(root)
    os.makedirs(root)
    for nb, sections in DEMO.items():
        nbdir = os.path.join(root, nb); os.makedirs(nbdir); sec_ids = []
        for si, (sec, pages) in enumerate(sections.items()):
            sdir = os.path.join(nbdir, sec); os.makedirs(sdir); order = []
            for title, texts, subs in pages:
                pid = page(sdir, title, texts); order.append(pid)
                for st, stexts in subs:
                    order.append(page(sdir, st, stexts, parent=pid))
            sid = ulid(); sec_ids.append(sid)
            dump(os.path.join(sdir, "section.json"), {"format": "dormer-section/1", "id": sid, "name": sec, "color": COLORS[si % 7], "created": now(), "pages": order})
        if nb == "Personal":
            history_demo(nbdir)
            assets_demo(nbdir)
            table_demo(nbdir)
        if nb == "Work":
            sec_ids.append(group_demo(nbdir))
            ink_demo(nbdir)
        dump(os.path.join(nbdir, "notebook.json"), {"format": "dormer-notebook/1", "id": ulid(), "name": nb, "color": "", "created": now(), "sections": sec_ids})
    print("demo library written to", root)

if __name__ == "__main__":
    main(sys.argv[1])
