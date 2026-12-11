"""Buduje Paczka 26.3 1.0.2.mrpack z 1.0.1:
- usuwa Nvidium i C2ME (pliki + ich configi z overrides),
- dodaje ScalableLux, More Culling, BadOptimizations (+ wymagane zależności),
- podbija mody do nowszych wersji, które już leżą w folderze mods (gra na nich działa),
- odświeża overrides/config aktualnymi configami gracza (żeby import ich nie cofnął).
Użycie: python -I build_pack.py <stara.mrpack> <nowa.mrpack> <katalog .minecraft>
"""
import hashlib, json, os, sys, urllib.parse, urllib.request, zipfile

OLD, NEW, GAME = sys.argv[1], sys.argv[2], sys.argv[3]
MC = "26.3"
UA = {"User-Agent": "MiniLauncher-pack-tool/1.0", "Content-Type": "application/json"}
REMOVE = {"nvidium", "c2me-fabric"}
# Wersje ustawione ręcznie (łańcuch zależności sprawdzony testowym startem):
# More Culling wymaga Sodium > 0.9.3 -> Sodium 0.9.4 + Iris 1.12.3;
# Reese's 2.2.5 trzymał Sodium na 0.9.2 -> 2.2.9, który wymaga Controlify 4+;
# Zoomify 2.17.2 też wymaga Controlify 4+.
KEEP = set()
FORCE = {"sodium": "mc26.3-0.9.4-fabric", "iris": "1.12.3+26.3-fabric",
         "reeses-sodium-options": "mc26.3-2.2.9+fabric",
         "controlify": "4.0.0+mc26.3", "zoomify": "2.17.2+mc26.3",
         # Sodium Extra 0.9.4 wywala grę przy wejściu na świat z Sodium 0.9.4
         # (mixin OcclusionCuller); 0.9.7 i LambDynLights 4.13.1 są pod 0.9.4.
         "sodium-extra": "mc26.3-0.9.7+fabric",
         "lambdynamiclights": "4.13.1+26.3"}
ADD = ["scalablelux", "moreculling", "badoptimizations"]


def api(path, body=None):
    req = urllib.request.Request("https://api.modrinth.com/v2" + path,
                                 data=json.dumps(body).encode() if body is not None else None,
                                 headers=UA, method="POST" if body is not None else "GET")
    with urllib.request.urlopen(req, timeout=30) as r:
        return json.load(r)


def sha1(path):
    h = hashlib.sha1()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def entry_from_version(version, path_prefix="mods/", disabled=False):
    f = next((x for x in version["files"] if x.get("primary")), version["files"][0])
    name = f["filename"] + (".disabled" if disabled else "")
    return {"path": path_prefix + name, "hashes": {"sha1": f["hashes"]["sha1"], "sha512": f["hashes"]["sha512"]},
            "env": {"client": "required", "server": "unsupported"},
            "downloads": [f["url"]], "fileSize": f["size"]}


src = zipfile.ZipFile(OLD)
index = json.loads(src.read("modrinth.index.json"))
files = index["files"]

# 1. Projekty modów z paczki
pack_hashes = {f["hashes"]["sha1"]: f for f in files}
pack_versions = api("/version_files", {"hashes": list(pack_hashes), "algorithm": "sha1"})
project_of = {h: v["project_id"] for h, v in pack_versions.items()}

# 2. Nowsze wersje z folderu mods (tylko włączone .jar)
mods_dir = os.path.join(GAME, "mods")
local = {}
for name in os.listdir(mods_dir):
    if name.endswith(".jar"):
        local[sha1(os.path.join(mods_dir, name))] = name
local_versions = api("/version_files", {"hashes": list(local), "algorithm": "sha1"})
newest_local = {}
for h, v in local_versions.items():
    pid = v["project_id"]
    if MC not in v["game_versions"] or "fabric" not in v["loaders"]:
        continue
    if pid not in newest_local or v["date_published"] > newest_local[pid]["date_published"]:
        newest_local[pid] = v

slugs = {p["id"]: p["slug"] for p in api("/projects?ids=" + urllib.parse.quote(json.dumps(
    sorted(set(project_of.values()) | set(newest_local)))))}

removed, bumped, new_files = [], [], []
removed_slugs = set()
for f in files:
    h = f["hashes"]["sha1"]
    pid = project_of.get(h)
    slug = slugs.get(pid, "")
    if slug in REMOVE:
        removed.append(f["path"]); removed_slugs.add(slug)
        continue
    if slug in FORCE:
        q = urllib.parse.urlencode({"game_versions": json.dumps([MC]), "loaders": json.dumps(["fabric"])})
        v = next(x for x in api(f"/project/{slug}/version?{q}") if x["version_number"] == FORCE[slug])
        e = entry_from_version(v); e["env"] = f.get("env", e["env"])
        bumped.append(f"{f['path']} -> {e['path']}"); new_files.append(e)
        continue
    if pid and slug not in KEEP and pid in newest_local and newest_local[pid]["id"] != pack_versions[h]["id"] \
            and newest_local[pid]["date_published"] > pack_versions[h]["date_published"]:
        disabled = f["path"].endswith(".disabled")
        e = entry_from_version(newest_local[pid], disabled=disabled)
        e["env"] = f.get("env", e["env"])
        bumped.append(f"{f['path']} -> {e['path']}")
        new_files.append(e)
        continue
    new_files.append(f)

# 3. Nowe mody + wymagane zależności
present = {project_of.get(f["hashes"]["sha1"]) or "" for f in files}
present |= {v["project_id"] for v in newest_local.values()}
added = []
queue = list(ADD)
while queue:
    slug = queue.pop(0)
    q = urllib.parse.urlencode({"game_versions": json.dumps([MC]), "loaders": json.dumps(["fabric"])})
    versions = api(f"/project/{slug}/version?{q}")
    if not versions:
        print("BRAK wersji na", MC, ":", slug); continue
    v = next((x for x in versions if x["version_type"] == "release"), versions[0])
    if v["project_id"] in present and slug not in ADD:
        continue
    e = entry_from_version(v)
    new_files.append(e); added.append(f"{slug} {v['version_number']} -> {e['path']}")
    present.add(v["project_id"])
    for d in v.get("dependencies", []):
        if d["dependency_type"] == "required" and d.get("project_id") and d["project_id"] not in present:
            queue.append(d["project_id"])

index["files"] = new_files
index["versionId"] = "1.0.2"
# Sodium Extra 0.9.7 wymaga Fabric Loadera 0.20.1+ (na nim gra i tak chodziła bez paczki).
index["dependencies"]["fabric-loader"] = "0.20.1"
index["name"] = "Paczka 26.3 1.0.2"

# 4. Zapis z odświeżonymi configami
cfg_refreshed = cfg_dropped = 0
with zipfile.ZipFile(NEW, "w", zipfile.ZIP_DEFLATED) as out:
    out.writestr("modrinth.index.json", json.dumps(index, indent=2, ensure_ascii=False))
    for info in src.infolist():
        n = info.filename
        if n == "modrinth.index.json":
            continue
        low = n.lower()
        if n.startswith("overrides/config/") and any(s.split("-")[0] in low for s in removed_slugs):
            cfg_dropped += 1; continue
        if n.startswith("overrides/config/") and not n.endswith("/"):
            live = os.path.join(GAME, n[len("overrides/"):])
            if os.path.isfile(live):
                with open(live, "rb") as fh:
                    data = fh.read()
                if data != src.read(n):
                    cfg_refreshed += 1
                out.writestr(info, data); continue
        out.writestr(info, src.read(n))

print("Usunięte:", *removed, sep="\n  ")
print("Podbite:", *bumped, sep="\n  ")
print("Dodane:", *added, sep="\n  ")
print(f"Configi: odświeżone {cfg_refreshed}, usunięte {cfg_dropped}")
print("Plików w paczce:", len(new_files))
