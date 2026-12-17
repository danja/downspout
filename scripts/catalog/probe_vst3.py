#!/usr/bin/env python3
"""Load one VST3 bundle in Carla and print what a host sees, as JSON.

Usage: probe_vst3.py <bundle.vst3> <output.json>

Reports the host parameter list (names in host order, so the offset of the plugin's own parameters behind DPF's
internal ones can be checked), audio and MIDI port counts, program names, and the DPF state keys with the
values a fresh instance saves. Run it under a display (xvfb-run): some plugins need X even without their editor.
Used by scripts/generate-catalog.sh; one process per plugin so a crash affects only that plugin.
"""
import base64
import json
import os
import re
import sys
import tempfile
import time

sys.path.insert(0, "/usr/share/carla")
from carla_backend import (  # noqa: E402
    BINARY_NATIVE, ENGINE_OPTION_PATH_BINARIES, ENGINE_OPTION_PROCESS_MODE, ENGINE_PROCESS_MODE_CONTINUOUS_RACK,
    PLUGIN_VST3, PARAMETER_OUTPUT, CarlaHostDLL)

# Carla stores a VST3 component's state as "<IComponent>size.data" in this little-endian six-bit encoding.
_ALPHABET = ".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"


def _decode_component(text):
    size, data = re.search(r"<IComponent>(\d+)\.([^<]*)", text).groups()
    value = 0
    for k, ch in enumerate(data):
        value |= _ALPHABET.index(ch) << (6 * k)
    return value.to_bytes(len(data) * 6 // 8 + 1, "little")[: int(size)]


def _dpf_state(raw):
    """DPF's VST3 state: NUL-separated key/value pairs between __dpf_state_begin__ and __dpf_state_end__."""
    fields = raw.decode("latin1").split("\0")
    if "__dpf_state_begin__" not in fields:
        return {}
    begin = fields.index("__dpf_state_begin__") + 1
    end = fields.index("__dpf_state_end__", begin)
    pairs = fields[begin:end]
    return dict(zip(pairs[0::2], pairs[1::2]))


def main():
    bundle = os.path.abspath(sys.argv[1])
    lib = next(p for p in ("/usr/lib/carla/libcarla_standalone2.so", "/usr/local/lib/carla/libcarla_standalone2.so")
               if os.path.exists(p))
    host = CarlaHostDLL(lib, True)
    host.set_engine_option(ENGINE_OPTION_PATH_BINARIES, 0, os.path.dirname(lib))
    host.set_engine_option(ENGINE_OPTION_PROCESS_MODE, ENGINE_PROCESS_MODE_CONTINUOUS_RACK, "")
    if not host.engine_init("Dummy", "downspout-catalog"):
        raise SystemExit("carla engine: " + host.get_last_error())
    try:
        if not host.add_plugin(BINARY_NATIVE, PLUGIN_VST3, bundle, None, None, 0, None, 0):
            raise SystemExit("load failed: " + host.get_last_error())
        host.set_active(0, True)
        end = time.time() + 0.5
        while time.time() < end:
            host.engine_idle()
            time.sleep(0.01)
        info = host.get_plugin_info(0)
        params = []
        for i in range(host.get_parameter_count(0)):
            data = host.get_parameter_data(0, i)
            params.append({"name": host.get_parameter_info(0, i)["name"], "output": data["type"] == PARAMETER_OUTPUT})
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "state.carxs")
            host.save_plugin_state(0, path)
            text = open(path, encoding="utf-8", errors="replace").read()
        chunk = re.search(r"<Chunk>(.*?)</Chunk>", text, re.S)
        state = {}
        if chunk:
            inner = base64.b64decode(re.sub(r"\s", "", chunk[1])).decode("latin1")
            if "<IComponent>" in inner:
                state = _dpf_state(_decode_component(inner))
        report = {
            "name": info["name"],
            "maker": info["maker"],
            "audio": host.get_audio_port_count_info(0),
            "midi": host.get_midi_port_count_info(0),
            "programs": [host.get_program_name(0, i) for i in range(host.get_program_count(0))],
            "parameters": params,
            "state": state,
        }
        with open(sys.argv[2], "w", encoding="utf-8") as out:
            json.dump(report, out)
    finally:
        host.engine_close()


if __name__ == "__main__":
    main()
