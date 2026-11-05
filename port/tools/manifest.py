#!/usr/bin/env python3
"""Build manifest for the PSP port from the decomp's own configuration (config/G4BE08: objects.py = the DOL's units,
modules.py + config.yml = the REL modules, modules/<mod>/rel.json = module ids). Writes build/manifest.json:

  {"main": [src-relative source, ...],
   "modules": {mod: {"id": n, "units": [{"unit": u, "src": s, "cflags": [...]}, ...]}, ...},
   "excluded": {...why...}}

Left out: SDK / CRI / C runtime units (src/lib: the SDK glue and the PSP C library replace them), the debug editors
(Tools, t_*), and the game's PowerPC printf family."""
import importlib.util
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DEC = os.path.join(ROOT, "decomp")
CFG = os.path.join(DEC, "config", "G4BE08")

EXCLUDE_MAIN = re.compile(r"^lib/|^game/.*\.c$")   # game/*.c = the bundled C library (newlib copy, SN malloc): the PSP newlib replaces it
EXCLUDE_MOD = re.compile(r"^(Tools|t_.*)$")


def load(path, name):
    spec = importlib.util.spec_from_file_location(name, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def main():
    objs = load(os.path.join(CFG, "objects.py"), "objects")
    mods = load(os.path.join(CFG, "modules.py"), "modules")
    yml = open(os.path.join(CFG, "config.yml")).read()
    names = re.findall(r"^\s+name:\s*(\S+)\s*$", yml, re.M)
    main_units, excluded = [], {"main": [], "modules": []}
    for u in objs.UNITS:
        (excluded["main"] if EXCLUDE_MAIN.search(u) else main_units).append(u)
    out_mods = {}
    for mod in names:
        if EXCLUDE_MOD.match(mod):
            excluded["modules"].append(mod)
            continue
        rel = json.load(open(os.path.join(CFG, "modules", mod, "rel.json")))
        units = []
        for unit, _first, *src in getattr(mods, "UNITS", {}).get(mod, [(f"{mod}/{mod}.cpp", None)]):
            s = src[0] if src and src[0] else unit
            units.append({"unit": unit, "src": s,
                          "cflags": ["-DREL_MODULE=%s" % mod] + list(getattr(mods, "CFLAGS", {}).get(mod, []))
                          + list(getattr(mods, "UNIT_CFLAGS", {}).get(unit, []))})
        out_mods[mod] = {"id": rel["module_id"], "units": units}
    for u in main_units:
        if not os.path.exists(os.path.join(DEC, "src", u)):
            sys.exit("manifest: main unit %s has no source" % u)
    for mod, m in out_mods.items():
        for x in m["units"]:
            if not os.path.exists(os.path.join(DEC, "src", x["src"])):
                sys.exit("manifest: %s unit %s: no source %s" % (mod, x["unit"], x["src"]))
    os.makedirs(os.path.join(ROOT, "build"), exist_ok=True)
    json.dump({"main": main_units, "modules": out_mods, "excluded": excluded},
              open(os.path.join(ROOT, "build", "manifest.json"), "w"), indent=1)
    print("manifest: %d main units, %d modules (%d units), excluded %d main units / %d modules"
          % (len(main_units), len(out_mods), sum(len(m["units"]) for m in out_mods.values()),
             len(excluded["main"]), len(excluded["modules"])))


if __name__ == "__main__":
    main()
