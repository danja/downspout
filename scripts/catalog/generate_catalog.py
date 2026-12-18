#!/usr/bin/env python3
"""Merge generated plugin metadata with the hand-written profiles into docs/catalog.json and docs/catalog.ttl.

Usage: generate_catalog.py <lv2 dir> <vst3 probe dir> <repo root>

Facts that the code decides (parameters, ranges, units, value labels, flags, ports, state keys and defaults, host
parameter positions, VST3 class id) come from DPF's LV2 metadata export and a Carla VST3 probe of the built plugins.
Facts only a person can write (role, what it accepts and produces, what goes before and after it, genres, CC maps,
cautions, parameter notes) come from plugins/*/profile.ttl. See docs/catalog.md.
"""
import json
import re
import sys
from pathlib import Path

from rdflib import BNode, Graph, Literal, Namespace, URIRef
from rdflib.namespace import RDF, RDFS, XSD

LV2 = Namespace("http://lv2plug.in/ns/lv2core#")
ATOM = Namespace("http://lv2plug.in/ns/ext/atom#")
MIDI = Namespace("http://lv2plug.in/ns/ext/midi#")
TIME = Namespace("http://lv2plug.in/ns/ext/time#")
UNITS = Namespace("http://lv2plug.in/ns/extensions/units#")
PPROPS = Namespace("http://lv2plug.in/ns/ext/port-props#")
KX = Namespace("http://kxstudio.sf.net/ns/lv2ext/props#")
DOAP = Namespace("http://usefulinc.com/ns/doap#")
FOAF = Namespace("http://xmlns.com/foaf/0.1/")
TRN = Namespace("http://purl.org/stuff/transmissions/")
DSP = Namespace("http://purl.org/stuff/transmissions/plugins/downspout/")
PU = Namespace("http://purl.org/stuff/plugin-universe/")

# LV2 unit URIs as the short text an agent would show.
UNIT_TEXT = {
    "db": "dB", "hz": "Hz", "khz": "kHz", "ms": "ms", "s": "s", "pc": "%", "bpm": "bpm", "semitone12TET": "semitones",
    "cent": "cents", "frame": "frames", "beat": "beats", "bar": "bars", "midiNote": "MIDI note", "oct": "octaves",
    "degree": "degrees", "min": "min", "coef": "", "unit": "",
}


def local(uri):
    return re.split(r"[#/]", str(uri))[-1]


def num(value):
    v = float(value)
    return int(v) if v.is_integer() else round(v, 6)


def read_info_header(plugin_dir):
    """DistrhoPluginInfo.h: the ids that make the VST3 class id, and the format switches."""
    info = {}
    for header in plugin_dir.rglob("DistrhoPluginInfo.h"):
        for name, value in re.findall(r"#define[ \t]+((?:DISTRHO|DOWNSPOUT)_PLUGIN_\w+)[ \t]+(.+)", header.read_text()):
            info[name] = value.split("//")[0].strip()
        break
    return info


def vst3_class_id(plugin_dir, info):
    """DPF's VST3 class id: 'DPF ', 'clas', the plugin's getUniqueId() and its brand id (zero when the
    plugin sets none), each stored little-endian. Written as REAPER and valis write it: 32 hex digits."""
    unique = None
    if plugin_dir is not None:
        for source in sorted(plugin_dir.rglob("*.cpp")):
            m = re.search(r"getUniqueId\(\)[^}]*?d_cconst\(\s*'(.)'\s*,\s*'(.)'\s*,\s*'(.)'\s*,\s*'(.)'\s*\)",
                          source.read_text(errors="replace"))
            if m:
                unique = "".join(m.groups())
                break
    if unique is None:
        unique = info.get("DISTRHO_PLUGIN_UNIQUE_ID", "")  # DPF's default getUniqueId()
    if len(unique) != 4:
        return None
    word = lambda w: w[::-1].encode("latin1").hex().upper()
    brand = info.get("DISTRHO_PLUGIN_BRAND_ID", "")
    return word("DPF ") + word("clas") + word(unique) + (word(brand) if len(brand) == 4 else "00000000")


def plugin_version(plugin_dir, info):
    """From DistrhoPluginInfo.h, else from d_version(...) in the plugin source (the LV2 export loses the major)."""
    parts = [info.get(f"DOWNSPOUT_PLUGIN_VERSION_{k}") for k in ("MAJOR", "MINOR", "PATCH")]
    if all(p is not None and p.isdigit() for p in parts):
        return ".".join(parts)
    if plugin_dir is not None:
        for source in plugin_dir.rglob("*.cpp"):
            m = re.search(r"d_version\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\)", source.read_text(errors="replace"))
            if m:
                return ".".join(m.groups())
    return None


def lv2_plugin(bundle):
    g = Graph()
    for ttl in sorted(bundle.glob("*.ttl")):
        if not ttl.name.endswith("_ui.ttl"):
            g.parse(ttl, format="turtle")
    subject = next(g.subjects(RDF.type, LV2.Plugin))
    ports = []
    for port in g.objects(subject, LV2.port):
        if g.value(port, LV2["index"]) is None:
            continue
        ports.append({
            "index": int(g.value(port, LV2["index"])),
            "symbol": str(g.value(port, LV2.symbol)),
            "name": str(g.value(port, LV2.name)),
            "types": {local(t) for t in g.objects(port, RDF.type)},
            "node": port,
        })
    ports.sort(key=lambda p: p["index"])
    return g, subject, ports


def control_parameter(g, port, plugin_index):
    node = port["node"]
    props = {local(p) for p in g.objects(node, LV2.portProperty)}
    unit = g.value(node, UNITS.unit)
    p = {
        "index": plugin_index,
        "symbol": port["symbol"],
        "name": port["name"],
        "output": "OutputPort" in port["types"],
    }
    for key, pred in (("default", LV2.default), ("minimum", LV2.minimum), ("maximum", LV2.maximum)):
        value = g.value(node, pred)
        if value is not None:
            p[key] = num(value)
    if isinstance(unit, BNode):  # a unit DPF writes out itself: use its symbol
        text = str(g.value(unit, UNITS.symbol) or g.value(unit, RDFS.label) or "")
        if text:
            p["unit"] = text
    elif unit is not None:
        text = UNIT_TEXT.get(local(unit), local(unit))
        if text:
            p["unit"] = text
    p["integer"] = "integer" in props or "toggled" in props or "enumeration" in props
    p["toggle"] = "toggled" in props
    p["logarithmic"] = "logarithmic" in props
    p["trigger"] = "trigger" in props
    p["automatable"] = not p["output"] and "NonAutomatable" not in props
    points = []
    for sp in g.objects(node, LV2.scalePoint):
        points.append({"value": num(g.value(sp, RDF.value)), "label": str(g.value(sp, RDFS.label))})
    if points:
        p["values"] = sorted(points, key=lambda x: x["value"])
    return p


def profile_graphs(root):
    """Each profile, keyed by its bundle name."""
    out = {}
    for path in sorted(root.glob("plugins/*/profile.ttl")):
        g = Graph()
        g.parse(path, format="turtle")
        for subject in g.subjects(RDF.type, TRN.PluginProfile):
            bundle = g.value(subject, TRN.bundleName)
            if bundle is not None:
                out[str(bundle)] = (path, g, subject)
    return out


def plugin_dirs(root):
    """dpf_add_plugin target name -> plugin directory."""
    out = {}
    for cmake in root.glob("plugins/*/CMakeLists.txt"):
        for name in re.findall(r"dpf_add_plugin\(\s*(\w+)", cmake.read_text()):
            out[name] = cmake.parent
    return out


def expand_symbols(text, order):
    """A profile's symbol text: one symbol, a comma list, or a range "a .. b" (two or three dots) meaning every
    parameter from a to b in index order. Returns the symbols, or None if any part names no parameter."""
    out = []
    for part in (p.strip() for p in str(text).split(",")):
        ends = [e.strip() for e in re.split(r"\s*\.{2,3}\s*", part)]
        if len(ends) == 2 and all(e in order for e in ends) and order.index(ends[0]) <= order.index(ends[1]):
            out.extend(order[order.index(ends[0]):order.index(ends[1]) + 1])
        elif len(ends) == 1 and part in order:
            out.append(part)
        else:
            return None
    return out


def curated(g, subject, order, plugin_ids):
    """What only the profile says, as JSON."""
    def ids(pred):
        return sorted(local(o) for o in g.objects(subject, pred))

    def texts(pred):
        return [str(o) for o in g.objects(subject, pred)]

    c = {
        "id": local(subject),
        "label": str(g.value(subject, RDFS.label) or ""),
        "description": " ".join(str(g.value(subject, RDFS.comment) or "").split()),
        "homepage": str(g.value(subject, FOAF.homepage) or ""),
        "roles": ids(TRN.role),
        "accepts": ids(TRN.accepts),
        "produces": ids(TRN.produces),
        "requires": ids(TRN.requires),
        "genres": sorted(texts(TRN.genre)),
        "recommended_before": ids(TRN.recommendedBefore),
        "recommended_after": ids(TRN.recommendedAfter),
        "companions": ids(TRN.companion),
        "feeds": ids(TRN.feeds),
        "feeds_controls": ids(TRN.feedsControls),
        "bus_roles": ids(TRN.busRole),
        "fills": ids(TRN.fillsPart),
        "cautions": [" ".join(t.split()) for t in texts(TRN.caution)],
    }
    conductor = {k: str(g.value(subject, p)) for k, p in (("channel_parameter", TRN.conductorChannelParam),
                                                          ("scene_parameter", TRN.conductorSceneParam))
                 if g.value(subject, p) is not None}
    if conductor:
        c["conductor"] = conductor
    cc = []
    for m in g.objects(subject, TRN.ccMapping):
        entry = {"cc": int(g.value(m, TRN.ccNumber))} if g.value(m, TRN.ccNumber) is not None else {}
        if g.value(m, TRN.targetPlugin) is not None:
            entry["plugin"] = local(g.value(m, TRN.targetPlugin))
        for key, pred in (("role", TRN.ccRole), ("parameter", TRN.targetParameter), ("note", RDFS.comment)):
            if g.value(m, pred) is not None:
                entry[key] = " ".join(str(g.value(m, pred)).split())
        if g.value(m, TRN.ccGate) is not None:
            entry["gate"] = bool(g.value(m, TRN.ccGate).toPython())
        if g.value(m, TRN.ccTriggerValue) is not None:
            entry["trigger_value"] = g.value(m, TRN.ccTriggerValue).toPython()
        cc.append(entry)
    if cc:
        c["cc_map"] = sorted(cc, key=lambda e: (e.get("cc", 999), e.get("role", "")))
    state_notes = {}
    for s in g.objects(subject, TRN.state):
        key = g.value(s, TRN.stateKey)
        if key is not None:
            state_notes[str(key)] = " ".join(str(g.value(s, RDFS.comment) or g.value(s, RDFS.label) or "").split())
    # Parameter notes by symbol; notes on symbols the plugin does not have are kept at plugin level.
    # Musical aspects by symbol: {"raises": [...], "lowers": [...]}.
    notes, loose, aspects = {}, [], {}
    for p in g.objects(subject, TRN.parameter):
        symbol = str(g.value(p, TRN.symbol) or "")
        targets = expand_symbols(symbol, order) or []
        for key, pred in (("raises", TRN.raises), ("lowers", TRN.lowers)):
            for o in g.objects(p, pred):
                for t in targets:
                    names = aspects.setdefault(t, {}).setdefault(key, [])
                    if local(o) not in names:
                        names.append(local(o))
        text = " ".join(str(g.value(p, RDFS.comment) or "").split())
        rng = g.value(p, TRN.range)
        if rng is not None and not text:
            text = "Range: " + str(rng)
        elif rng is not None and re.search(r"[A-Za-z]", str(rng)):
            text = f"{text} Values: {rng}."
        if targets:
            if text:
                for t in targets:
                    notes[t] = text
        elif text:
            label = str(g.value(p, RDFS.label) or symbol)
            loose.append(f"{label}: {text}")
    if loose:
        c["parameter_notes"] = loose
    for entry in aspects.values():
        for names in entry.values():
            names.sort()
    return c, notes, state_notes, aspects


def build(lv2_dir, probe_dir, root):
    profiles = profile_graphs(root)
    dirs = plugin_dirs(root)
    ini = {}
    reaper_ini = Path.home() / ".config/REAPER/reaper-vstplugins64.ini"
    if reaper_ini.exists():
        for line in reaper_ini.read_text(errors="replace").splitlines():
            m = re.match(r"(.+\.vst3)=[^,]*,(-?\d+)\{([0-9A-F]{32})", line)
            if m:
                ini[m[3]] = m[2]
    plugins, problems = [], []
    for bundle in sorted(lv2_dir.glob("*.lv2")):
        name = bundle.stem
        g, subject, ports = lv2_plugin(bundle)
        probe = json.loads((probe_dir / f"{name}.json").read_text()) if (probe_dir / f"{name}.json").exists() else None
        info = read_info_header(dirs[name]) if name in dirs else {}
        controls = [p for p in ports if "ControlPort" in p["types"] and p["symbol"] != "lv2_latency"]
        params = [control_parameter(g, p, i) for i, p in enumerate(controls)]
        for p in params:
            if p["symbol"] == "lv2_enabled":
                # DPF's bypass control: LV2 calls it Enabled (1 = on), VST3 hosts see Bypass (1 = bypassed).
                p.update(symbol="bypass", name="Bypass", default=0, note="Host bypass, added by DPF: 1 bypasses the plugin.")
        offset = None
        if probe:
            offset = len(probe["parameters"]) - len(params)
            host_names = [p["name"] for p in probe["parameters"][offset:]]
            if host_names != [p["name"] for p in params]:
                problems.append(f"{name}: VST3 parameter names do not line up with the LV2 export")
                offset = None
        for p in params:
            if offset is not None:
                p["host_index"] = offset + p["index"]
            if "minimum" in p and "maximum" in p and p["maximum"] > p["minimum"] and "default" in p:
                p["default_normalized"] = round((p["default"] - p["minimum"]) / (p["maximum"] - p["minimum"]), 6)

        audio_in = [p for p in ports if {"AudioPort", "InputPort"} <= p["types"]]
        audio_out = [p for p in ports if {"AudioPort", "OutputPort"} <= p["types"]]
        sidechain = [p for p in audio_in if (p["node"], LV2.portProperty, LV2.isSideChain) in g]
        events_in = [p for p in ports if {"AtomPort", "InputPort"} <= p["types"]]
        events_out = [p for p in ports if {"AtomPort", "OutputPort"} <= p["types"]]
        midi_in = any((p["node"], ATOM.supports, MIDI.MidiEvent) in g for p in events_in)
        midi_out = any((p["node"], ATOM.supports, MIDI.MidiEvent) in g for p in events_out)
        transport = any((p["node"], ATOM.supports, TIME.Position) in g for p in events_in)

        label = str(g.value(subject, DOAP.name))
        maker = "danja"
        maintainer = g.value(subject, DOAP.maintainer)
        if maintainer is not None and g.value(maintainer, FOAF.name) is not None:
            maker = str(g.value(maintainer, FOAF.name))
        class_id = vst3_class_id(dirs.get(name), info)
        # REAPER lists a VST3 whose category names Instrument as "VST3i:". DPF's default category follows IS_SYNTH.
        categories = info.get("DISTRHO_PLUGIN_VST3_CATEGORIES", "").strip('"') or (
            "Instrument" if info.get("DISTRHO_PLUGIN_IS_SYNTH", "0").strip() == "1" else "Fx")
        entry = {
            "id": name,
            "label": label,
            "bundle": f"{name}.vst3",
            "version": plugin_version(dirs.get(name), info),
            "description": " ".join(str(g.value(subject, RDFS.comment) or "").split()),
            "reaper": {
                "fx_name": f"{'VST3i' if 'Instrument' in categories else 'VST3'}: {label} ({maker})",
                "vst3_categories": categories,
                "vst3_class_id": class_id,
                "parameter_offset": offset,
            },
            "ports": {
                "audio_in": len(audio_in) - len(sidechain),
                "sidechain_in": len(sidechain),
                "audio_out": len(audio_out),
                "midi_in": midi_in,
                "midi_out": midi_out,
                "host_transport": transport,
                "reports_latency": any(p["symbol"] == "lv2_latency" for p in ports),
            },
        }
        if len(audio_out) > 2:  # REAPER names a plugin with more than two outputs by its channels too
            entry["reaper"]["fx_name"] += f" ({len(audio_in)}->{len(audio_out)}ch)"
        if class_id in ini:
            entry["reaper"]["reaper_plugin_id"] = ini[class_id]
        if probe and probe["programs"]:
            entry["programs"] = probe["programs"]

        symbols = {p["symbol"] for p in params}
        prof = profiles.pop(f"{name}.vst3", None)
        if prof is None:
            problems.append(f"{name}: no profile.ttl names {name}.vst3")
            state_notes = {}
        else:
            path, pg, psubject = prof
            c, notes, state_notes, aspects = curated(pg, psubject, [p["symbol"] for p in params], None)
            entry["profile"] = str(path.relative_to(root))
            entry["id"] = c.pop("id")
            if c["description"]:
                entry["description"] = c.pop("description")
            else:
                c.pop("description")
            c.pop("label")
            for key, value in c.items():
                if value:
                    entry[key] = value
            for p in params:
                if p["symbol"] in notes:
                    p["note"] = notes[p["symbol"]]
                p.update(aspects.get(p["symbol"], {}))
        if probe and probe["state"]:
            state = {}
            for key, default in sorted(probe["state"].items()):
                s = {"default": default if len(default) <= 200 else default[:200] + "..."}
                if key in symbols:
                    s["parameter"] = key
                if key in state_notes:
                    s["note"] = state_notes[key]
                state[key] = s
            entry["state"] = state
            for p in params:
                if p["symbol"] in state and not p["automatable"] and not p["output"]:
                    p["set_via_state"] = True
        entry["parameters"] = params
        plugins.append(entry)
    for bundle, (path, _, _) in profiles.items():
        problems.append(f"{path.relative_to(root)}: names {bundle}, which is not built")
    return plugins, problems


def stable_bnodes(g, prefix):
    """Name each blank node after a hash of what it says, so regenerating gives the same file."""
    import hashlib

    def digest(node, depth=0):
        parts = sorted(f"{p} {digest(o, depth + 1) if isinstance(o, BNode) and depth < 4 else o}"
                       for p, o in g.predicate_objects(node))
        return hashlib.sha1("\n".join(parts).encode()).hexdigest()[:12]

    return {n: BNode(f"{prefix}_{digest(n)}") for n in set(g.all_nodes()) if isinstance(n, BNode)}


def to_turtle(plugins, root):
    """The merged catalog as RDF: each profile as written, plus the generated facts."""
    g = Graph()
    for prefix, ns in (("trn", TRN), ("dsp", DSP), ("lv2", LV2), ("pprops", PPROPS), ("foaf", FOAF), ("pu", PU),
                       ("xsd", XSD)):
        g.bind(prefix, ns)
    for entry in plugins:
        subject = DSP[entry["id"]]
        profile_state = {}      # state key -> the profile's node for it, which the generated default joins
        if "profile" in entry:
            pg = Graph()
            pg.parse(root / entry["profile"], format="turtle")
            curated_params = set(pg.objects(subject, TRN.parameter))
            names = stable_bnodes(pg, entry["id"])
            for t in pg:
                if t[0] == subject and t[1] == TRN.parameter:
                    continue
                if t[0] in curated_params:
                    continue
                g.add(tuple(names.get(x, x) for x in t))
            for node in pg.objects(subject, TRN.state):
                key = pg.value(node, TRN.stateKey)
                if key is not None:
                    profile_state[str(key)] = names.get(node, node)
            # Parameter descriptions that name no real symbol, and their nested nodes, are dropped here; the
            # JSON keeps their text as parameter_notes.
        else:
            g.add((subject, RDF.type, TRN.PluginProfile))
            g.add((subject, RDFS.label, Literal(entry["label"])))
            g.add((subject, TRN.bundleName, Literal(entry["bundle"])))
        g.add((subject, TRN.version, Literal(entry["version"])))
        g.add((subject, TRN.reaperName, Literal(entry["reaper"]["fx_name"])))
        if entry["reaper"]["vst3_class_id"]:
            g.add((subject, TRN.vstClassId, Literal(entry["reaper"]["vst3_class_id"])))
        # Terms Transmission's vocabulary declares (http://purl.org/stuff/transmissions/), or LV2's. The parameter
        # offset and the transport flag are only in the JSON: each trn:paramId and the profiles' trn:requires say them.
        ports = entry["ports"]
        for key, pred in (("audio_in", TRN.audioInputs), ("sidechain_in", TRN.sidechainInputs),
                          ("audio_out", TRN.audioOutputs)):
            g.add((subject, pred, Literal(ports[key])))
        g.add((subject, TRN.midiInputs, Literal(int(ports["midi_in"]))))
        g.add((subject, TRN.midiOutputs, Literal(int(ports["midi_out"]))))
        for p in entry["parameters"]:
            node = BNode(f"{entry['id']}_p{p['index']}")
            g.add((subject, TRN.parameter, node))
            g.add((node, TRN.symbol, Literal(p["symbol"])))
            g.add((node, RDFS.label, Literal(p["name"])))
            g.add((node, LV2["index"], Literal(p["index"])))
            if "host_index" in p:
                g.add((node, TRN.paramId, Literal(p["host_index"])))   # DPF's VST3 parameter id is the host index
            for key, pred in (("minimum", LV2.minimum), ("maximum", LV2.maximum), ("default", TRN.default)):
                if key in p:
                    g.add((node, pred, Literal(p[key])))
            if "unit" in p:
                g.add((node, TRN.unit, Literal(p["unit"])))
            if p.get("output"):
                g.add((node, TRN.readonly, Literal(True)))
            if p.get("set_via_state"):
                g.add((node, TRN.setViaState, Literal(True)))
            for flag, prop in (("integer", LV2.integer), ("toggle", LV2.toggled), ("logarithmic", PPROPS.logarithmic)):
                if p.get(flag):
                    g.add((node, LV2.portProperty, prop))
            if not p["automatable"] and not p["output"]:
                g.add((node, LV2.portProperty, PPROPS.notAutomatic))
            for v in p.get("values", []):
                point = BNode(f"{entry['id']}_p{p['index']}_v{v['value']}".replace(".", "_").replace("-", "m"))
                g.add((node, LV2.scalePoint, point))
                g.add((point, RDF.value, Literal(v["value"])))
                g.add((point, RDFS.label, Literal(v["label"])))
            if "note" in p:
                g.add((node, RDFS.comment, Literal(p["note"])))
            for key, pred in (("raises", TRN.raises), ("lowers", TRN.lowers)):
                for name in p.get(key, []):
                    g.add((node, pred, TRN[name]))
        for key, s in entry.get("state", {}).items():
            node = profile_state.get(key)
            if node is None:
                node = BNode(f"{entry['id']}_state_{re.sub(r'[^A-Za-z0-9_]', '_', key)}")
                g.add((subject, TRN.state, node))
                g.add((node, TRN.stateKey, Literal(key)))
            g.add((node, TRN.default, Literal(s["default"])))
    return g.serialize(format="turtle")


def main():
    lv2_dir, probe_dir, root = (Path(a).resolve() for a in sys.argv[1:4])
    plugins, problems = build(lv2_dir, probe_dir, root)
    catalog = {
        "generated_by": "scripts/generate-catalog.sh",
        "about": "docs/catalog.md",
        "plugin_count": len(plugins),
        "plugins": plugins,
    }
    (root / "docs/catalog.json").write_text(json.dumps(catalog, indent=1, ensure_ascii=False) + "\n")
    header = ("# Generated by scripts/generate-catalog.sh from the built plugins and plugins/*/profile.ttl.\n"
              "# Do not edit: change the plugin or its profile and regenerate. See docs/catalog.md.\n")
    (root / "docs/catalog.ttl").write_text(header + to_turtle(plugins, root))
    for p in problems:
        print("warning:", p, file=sys.stderr)
    print(f"catalog: {len(plugins)} plugins, {sum(len(p['parameters']) for p in plugins)} parameters")


if __name__ == "__main__":
    main()
