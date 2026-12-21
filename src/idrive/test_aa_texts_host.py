"""Host test of make_aa_entry_resources.py: every language's TextDB file, the XML-only rows given text ids at build time,
and Portuguese complete, accented and at most 45 characters a row.
Run: python3 -I src/idrive/test_aa_texts_host.py   (from the clone's root; no car, no install)"""
import subprocess
import sys
import tempfile
import zipfile
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
fail = 0


def check(what, ok):
    global fail
    if not ok:
        fail += 1
        print("FAIL", what)


def catalog(out, name):
    lines = zipfile.ZipFile(out / "NbtAndroidAuto_ALL_Texts.zip").read(name + ".txt").decode("utf-8").splitlines()
    return lines[0], {int(k): v for k, v in (line.split("=", 1) for line in lines[1:])}


with tempfile.TemporaryDirectory() as tmp:
    out = Path(tmp)
    subprocess.run([sys.executable, "-I", str(ROOT / "src/idrive/make_aa_entry_resources.py"), str(out)], check=True,
                   stdout=subprocess.DEVNULL)
    names = zipfile.ZipFile(out / "NbtAndroidAuto_ALL_Texts.zip").namelist()
    check("the languages", all(l + ".txt" in names for l in ("de", "en-UK", "en-US", "it", "pt", "ru")) and "pt-BR.txt" not in names)
    enh, en = catalog(out, "en-US")
    pth, pt = catalog(out, "pt")
    deh, de = catalog(out, "de")
    check("first lines", enh == "100000=en-US" and pth == "100000=pt" and deh == "100000=de")
    check("every language has every id", set(pt) == set(en) and set(de) == set(en))

    source = ET.parse(ROOT / "src/idrive/NbtAndroidAuto.xml").getroot()
    built = ET.parse(out / "NbtAndroidAuto.xml").getroot()
    kinds = {e.get("id"): e for e in built.iter() if e.tag.endswith("Model")}
    ids = [e.get("id") for e in built.iter() if e.get("id") and e.tag != "property"]
    check("ids unique", len(ids) == len(set(ids)))
    rows = {e.get("id"): e for e in built.iter() if e.tag in ("checkbox", "radiobutton")}
    for s in source.iter():
        if s.tag not in ("checkbox", "radiobutton") or not (s.get("text") or "").strip():
            continue
        b = rows[s.get("id")]
        check("%s keeps its text and model" % s.get("id"), b.get("text") == s.get("text") and b.get("model") == s.get("model"))
        if s.get("textModel"):
            check("%s keeps its textModel" % s.get("id"), b.get("textModel") == s.get("textModel"))
            continue
        m = kinds.get(b.get("textModel"))
        check("%s has a text id" % s.get("id"), m is not None and m.tag == "textIdModel" and en.get(int(m.get("textId"))) == s.get("text"))
    check("other rows untouched", all(e.get("textModel") == s.get("textModel") for s in source.iter() if s.tag not in ("checkbox", "radiobutton")
                                      for e in [next((x for x in built.iter() if x.get("id") == s.get("id") and x.tag == s.tag), s)]))

    # Portuguese: translated (an English text left over means a missing or outdated entry), accented, short
    same = {"CarPlay / Android Auto", "Apple CarPlay", "Android Auto", "Split screen", "Full width", "BMW",
            "https://github.com/valinet/nbt-android-auto", "F3 (Online Entertainment)"}
    left = sorted({v.strip() for k, v in pt.items() if v == en[k] and v.strip() not in same and not v.strip().startswith("Android Auto DPI")})
    check("pt translates every text, English left: %r" % left, not left)
    check("pt accents", pt[50] == "Definições" and pt[55] == "Não")
    long = [v for v in pt.values() if len(v.strip()) > 45]
    check("pt rows at most 45 characters: %r" % long, not long)
    check("pt status lines at most 25 characters", all(len(pt[k]) <= 25 for k in range(2, 10)))

print("%s: %d failed" % ("FAIL" if fail else "PASS", fail))
sys.exit(1 if fail else 0)
