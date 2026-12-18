#!/usr/bin/env python3
"""Check plugins/*/profile.ttl against the vocabulary in docs/catalog.md and the generated docs/catalog.json.

Usage: check_profiles.py [repo root]      (exit status 1 when there are errors)

Errors: Turtle that does not parse, a term outside the vocabulary, a missing required field, a parameter, CC target
or Conductor parameter that the plugin does not have, a link to a plugin that does not exist, a profile for a bundle
that is not built. Warnings: a numeric range or default that differs from the code (the code wins, and the catalog
already carries the right value; fix the profile or drop the number).
"""
import json
import sys
from pathlib import Path

from rdflib import Graph, Namespace, URIRef

sys.dont_write_bytecode = True  # importing generate_catalog must not leave __pycache__ in scripts/
sys.path.insert(0, str(Path(__file__).resolve().parent))
from generate_catalog import expand_symbols  # noqa: E402
from rdflib.namespace import RDF, RDFS

TRN = Namespace("http://purl.org/stuff/transmissions/")
LV2 = Namespace("http://lv2plug.in/ns/lv2core#")
DSP = "http://purl.org/stuff/transmissions/plugins/downspout/"

# The profile vocabulary (see docs/catalog.md). Anything else in the trn: namespace is an error.
PLUGIN_TERMS = {
    "PluginProfile", "bundleName", "vendor", "role", "accepts", "produces", "requires", "genre", "caution",
    "recommendedBefore", "recommendedAfter", "companion", "feeds", "feedsControls", "busRole",
    "conductorChannelParam", "conductorSceneParam", "ccMapping", "parameter", "state", "fillsPart",
}
NODE_TERMS = {
    "symbol", "default", "unit", "range", "readonly", "raises", "lowers",  # parameter (ranges are lv2:minimum, lv2:maximum)
    "ccNumber", "ccRole", "targetParameter", "targetPlugin", "ccGate", "ccTriggerValue",  # ccMapping
    "stateKey",                                                                         # state
}
ROLES = {"MidiGenerator", "MidiProcessor", "Instrument", "AudioEffect", "Controller", "Utility",
         "DrumInstrument", "BassInstrument", "PerformanceInstrument", "AudioMixer"}
SIGNALS = {"Audio", "AudioSidechain", "Midi", "ControlMidi", "DrumMidi", "BassMidi", "MelodyMidi", "HarmonyMidi",
           "MultiPartMidi"}
REQUIREMENTS = {"HostTransport", "Launchpad"}
BUS_ROLES = {"BusReceiver", "BusProducer"}
ASPECTS = {"Density", "Energy", "Brightness", "Complexity", "Register", "Space", "Movement"}
PARTS = {"DrumPart", "BassPart", "KeysPart", "GuitarPart", "StabsPart", "PadPart", "ArpPart", "MelodyPart", "LeadPart",
         "FxPart", "VocalPart"}
CLASSES = {"PluginProfile"} | ROLES | SIGNALS | REQUIREMENTS | BUS_ROLES | ASPECTS | PARTS
ALLOWED = PLUGIN_TERMS | NODE_TERMS | CLASSES


def local(uri):
    return str(uri)[len(str(TRN)):] if str(uri).startswith(str(TRN)) else None


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).resolve().parents[2])
    catalog = json.loads((root / "docs/catalog.json").read_text())
    by_bundle = {p["bundle"]: p for p in catalog["plugins"]}
    ids = {p["id"] for p in catalog["plugins"]}
    errors, warnings = [], []
    seen_bundles = set()

    for path in sorted(root.glob("plugins/*/profile.ttl")):
        rel = path.relative_to(root)
        g = Graph()
        try:
            g.parse(path, format="turtle")
        except Exception as e:  # noqa: BLE001 - any parse failure is reported, not raised
            errors.append(f"{rel}: does not parse: {str(e).splitlines()[0][:160]}")
            continue
        unknown = set()
        for triple in g:
            for term in triple:
                name = local(term) if isinstance(term, URIRef) and not str(term).startswith(DSP) else None
                if name is not None and name not in ALLOWED:
                    unknown.add(name)
        errors.extend(f"{rel}: trn:{name} is not in the profile vocabulary" for name in sorted(unknown))
        subjects = list(g.subjects(RDF.type, TRN.PluginProfile))
        if len(subjects) != 1:
            errors.append(f"{rel}: declares {len(subjects)} trn:PluginProfile subjects, not one")
            continue
        s = subjects[0]
        if not str(s).startswith(DSP):
            errors.append(f"{rel}: subject {s} is not in the dsp: namespace")
        for pred in (RDFS.label, TRN.bundleName, TRN.vendor, TRN.role, TRN.produces):
            if g.value(s, pred) is None:
                errors.append(f"{rel}: missing {g.namespace_manager.normalizeUri(pred)}")
        bundle = str(g.value(s, TRN.bundleName) or "")
        plugin = by_bundle.get(bundle)
        if plugin is None:
            errors.append(f"{rel}: bundle {bundle!r} is not in docs/catalog.json (not built, or renamed)")
            continue
        seen_bundles.add(bundle)
        for pred, allowed in ((TRN.role, ROLES), (TRN.accepts, SIGNALS), (TRN.produces, SIGNALS),
                              (TRN.requires, REQUIREMENTS), (TRN.busRole, BUS_ROLES), (TRN.fillsPart, PARTS)):
            for o in g.objects(s, pred):
                if local(o) not in allowed:
                    errors.append(f"{rel}: {g.namespace_manager.normalizeUri(pred)} {o} is not one of {sorted(allowed)}")
        for pred in (TRN.recommendedBefore, TRN.recommendedAfter, TRN.companion, TRN.feeds, TRN.feedsControls):
            for o in g.objects(s, pred):
                if not str(o).startswith(DSP) or str(o)[len(DSP):] not in ids:
                    errors.append(f"{rel}: {g.namespace_manager.normalizeUri(pred)} names {o}, which is not a plugin")

        # What the profile says flows in and out must match the plugin's real ports.
        midi = SIGNALS - {"Audio", "AudioSidechain"}
        accepts = {local(o) for o in g.objects(s, TRN.accepts)}
        produces = {local(o) for o in g.objects(s, TRN.produces)}
        ports = plugin["ports"]
        for claim, port, text in ((bool(accepts & midi), ports["midi_in"], "MIDI input"),
                                  (bool(produces & midi), ports["midi_out"], "MIDI output"),
                                  ("AudioSidechain" in accepts, ports["sidechain_in"] > 0, "sidechain input"),
                                  ("Audio" in produces, ports["audio_out"] > 0, "audio output")):
            if claim and not port:
                errors.append(f"{rel}: claims a {text}, but {bundle} has none")
            elif port and not claim and text != "audio output":
                errors.append(f"{rel}: {bundle} has a {text} that trn:accepts/trn:produces does not mention")

        params = {p["symbol"]: p for p in plugin["parameters"]}
        order = [p["symbol"] for p in plugin["parameters"]]
        by_id = {p["id"]: p for p in catalog["plugins"]}

        def known(text, what, of=plugin):
            symbols = expand_symbols(text, [p["symbol"] for p in of["parameters"]])
            if symbols is None:
                errors.append(f"{rel}: {what} {text!r} names no parameter of {of['bundle']}")
            return symbols or []

        for pred in (TRN.conductorChannelParam, TRN.conductorSceneParam):
            for o in g.objects(s, pred):
                known(str(o), g.namespace_manager.normalizeUri(pred))
        for m in g.objects(s, TRN.ccMapping):
            target = g.value(m, TRN.targetParameter)
            other = g.value(m, TRN.targetPlugin)
            of = plugin
            if other is not None:
                of = by_id.get(str(other)[len(DSP):]) if str(other).startswith(DSP) else None
                if of is None:
                    errors.append(f"{rel}: trn:targetPlugin {other} is not a plugin")
                    continue
            if target is not None:
                known(str(target), "trn:targetParameter", of)
        for p in g.objects(s, TRN.parameter):
            symbol = g.value(p, TRN.symbol)
            if symbol is None:
                errors.append(f"{rel}: a trn:parameter has no trn:symbol")
                continue
            symbols = known(str(symbol), "trn:parameter symbol")
            for pred in (TRN.raises, TRN.lowers):
                for o in g.objects(p, pred):
                    if local(o) not in ASPECTS:
                        errors.append(f"{rel}: {symbol} {g.namespace_manager.normalizeUri(pred)} {o} is not one of "
                                      f"{sorted(ASPECTS)}")
                    for sym in symbols:
                        if params[sym].get("output"):
                            errors.append(f"{rel}: {sym} is read-only, so it cannot raise or lower an aspect")
            if len(symbols) != 1:
                continue  # ranges and lists carry notes, not numbers
            code = params[symbols[0]]
            for pred, key in ((LV2.minimum, "minimum"), (LV2.maximum, "maximum"), (TRN.default, "default")):
                value = g.value(p, pred)
                if value is None or key not in code:
                    continue
                try:
                    number = float(value)
                except ValueError:
                    continue
                if abs(number - float(code[key])) > 1e-4 * max(1.0, abs(float(code[key]))):
                    warnings.append(f"{rel}: {symbol} {key} is {value} here, {code[key]} in the code")
        state_keys = set(plugin.get("state", {}))
        for st in g.objects(s, TRN.state):
            key = g.value(st, TRN.stateKey)
            if key is None:
                errors.append(f"{rel}: a trn:state has no trn:key")
            elif state_keys and str(key) not in state_keys:
                errors.append(f"{rel}: state key {str(key)!r} is not saved by {bundle}")

    for bundle in sorted(set(by_bundle) - seen_bundles):
        errors.append(f"{bundle}: no plugins/*/profile.ttl describes it")
    for w in warnings:
        print("warning:", w)
    for e in errors:
        print("error:", e)
    print(f"profiles: {len(errors)} errors, {len(warnings)} warnings")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
