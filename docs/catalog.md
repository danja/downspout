# Plugin catalog for agents

`docs/catalog.json` and `docs/catalog.ttl` describe every Downspout plugin in one place, for agents that compose
with them: through [reaper-mcp](https://github.com/bonfire-systems/reaper-mcp) in REAPER, or by writing REAPER
projects as `valis-song reaper` does. Read `docs/summary.md` to choose plugins; read the catalog to place and set them.

Both files are generated. Do not edit them: change the plugin or its `profile.ttl` and run

```sh
cmake --build build --target <plugin>-vst3     # the bundles the probe loads
scripts/generate-catalog.sh                    # about 10 s once the LV2 copies are built
```

Then commit both files with the change. `scripts/catalog/check_profiles.py` (no build needed) checks every profile
against the committed catalog. Run it after editing a profile. It also runs as the `catalog_profiles` ctest
(registered when CMake finds Python with rdflib) and as a blocking step in the CI workflow's bundle-lists job.
How agents use the catalog is described in [docs/pages/composing.md](pages/composing.md).

## Where each fact comes from

| Fact | Source |
|---|---|
| Parameters: index, symbol, name, range, default, unit, value labels, integer/toggle/log/output/automatable | DPF's LV2 metadata export of the plugin's DSP (`scripts/catalog/CMakeLists.txt` builds LV2 copies for this only) |
| Host parameter index, state keys and their saved defaults, program names | The built VST3 loaded in Carla (`scripts/catalog/probe_vst3.py`) |
| Ports: audio, sidechain, MIDI in/out, host transport, latency | LV2 export |
| VST3 class id | `getUniqueId()` and `DISTRHO_PLUGIN_BRAND_ID`, as DPF forms it; matches REAPER's plugin cache for all 110 |
| Version | `DOWNSPOUT_PLUGIN_VERSION_*` or `d_version(...)` |
| Role, accepts, produces, requires, genres, what goes before/after, companions, CC map, Conductor parameters, cautions, parameter notes | `plugins/*/profile.ttl`, written by hand |

The code wins: a profile states no range the catalog does not already take from the code, and the checker warns
when a profile's number disagrees.

## JSON

```jsonc
{
  "id": "skream",                         // the profile's dsp: name
  "label": "Skream", "bundle": "skream.vst3", "version": "0.2.0",
  "description": "...",
  "reaper": {
    "fx_name": "VST3: Skream (danja)",    // REAPER's name: "VST3i:" for instruments, channels added past 2 outputs
    "vst3_categories": "Fx|Distortion",
    "vst3_class_id": "2046504473616C636D726B5370536E44",
    "parameter_offset": 2082,             // host index of parameter 0
    "reaper_plugin_id": "1638121474"      // from this machine's REAPER plugin cache, when it was there
  },
  "ports": { "audio_in": 2, "sidechain_in": 0, "audio_out": 2, "midi_in": true, "midi_out": false,
             "host_transport": true, "reports_latency": false },
  "roles": ["AudioEffect"], "accepts": ["Audio", "ControlMidi"], "produces": ["Audio"],
  "requires": [], "genres": [], "fills": ["FxPart"], "recommended_before": [], "recommended_after": [], "companions": [],
  "conductor": { "channel_parameter": "conductor_ch", "scene_parameter": "conductor_scene" },
  "cc_map": [ { "cc": 21, "role": "Density", "parameter": "density", "plugin": "loopdelay", "note": "..." } ],
  "cautions": ["..."],
  "state": { "growl": { "default": "100", "parameter": "growl" } },
  "parameters": [ {
    "index": 11, "host_index": 2093, "symbol": "growl", "name": "Growl",
    "minimum": 0, "maximum": 100, "default": 100, "default_normalized": 1.0, "unit": "%",
    "integer": false, "toggle": false, "logarithmic": false, "trigger": false,
    "automatable": false, "output": false, "set_via_state": true,
    "values": [ { "value": 0, "label": "Off" } ],
    "note": "...",
    "raises": ["Brightness"], "lowers": []  // musical aspects, from the profile
  } ]
}
```

Empty lists and absent facts are left out. `cc_map[].plugin` appears when the CC goes to another plugin (Mixgen's
macros drive Loopdelay and Lightverb); `parameter` may name several (`"free_time_ms, sync_length"`).

## Setting a parameter in REAPER

1. `add_fx(track, reaper.fx_name)`.
2. Host index = `parameter_offset + index` (already given as `host_index`). The offset is DPF's internal VST3
   parameters: 2 (buffer size, sample rate) for plugins with an editor, plus 2080 MIDI CC slots (16 x 130) when the
   plugin takes MIDI, plus 1 for latency or programs where those exist. Confirm the name with `get_fx_parameter`
   before writing: REAPER can add its own controls.
3. Normalised value = `(value - minimum) / (maximum - minimum)`. DPF's VST3 normalisation is linear, also for
   logarithmic and integer parameters; integers are rounded by the plugin.
4. `output: true` parameters are read-only meters and status.
5. `set_via_state: true` (Skream's filter controls and Growl, and some controls of Chipper, Damiano, Ghost and
   Helterskelter) are saved as plugin state and ignore host writes. Change them in the plugin's panel or by
   writing its state; `set_fx_parameter` has no effect on them.
6. `automatable: false` without `set_via_state` (request counters, some selectors) are not meant to be automated;
   whether a host write takes effect depends on the plugin, so read the parameter's `note`.

## Writing a REAPER project

A VST3 line in a `.RPP` file is

```
<VST "VST3: Skream (danja)" skream.vst3 0 "" 1638121474{2046504473616C636D726B5370536E44} ""
```

`reaper_plugin_id` is the number before the class id. It is copied from the local REAPER cache
(`~/.config/REAPER/reaper-vstplugins64.ini`) and is absent for a plugin REAPER has not scanned there.

The state block that follows is REAPER's VST3 wrapper around DPF's own state. DPF's VST3 state is NUL-separated text:

```
__dpf_state_begin__ \0 key \0 value \0 ... __dpf_state_end__ \0
__dpf_parameters_begin__ \0 symbol \0 value \0 ... __dpf_parameters_end__ \0
```

`state` in the catalog lists each key with the value a fresh instance saves; long values are cut at 200 characters.
Parameters are saved by symbol. Notes on what a key holds come from the profile's `trn:state` entries.

## Profile vocabulary

Profiles use the transmissions vocabulary (`trn:`, `http://purl.org/stuff/transmissions/`), one `trn:PluginProfile`
per file, named `dsp:<id>`, with [LV2](https://lv2plug.in/ns/lv2core) terms where Transmission's vocabulary points
to them. The terms are declared in the Transmission repository (`vocabs/*.ttl`) and served at the namespace IRI; a
term used here must be declared there. The checker rejects any other `trn:` term, including deprecated ones such as
`trn:minimum` (use `lv2:minimum`).

**Plugin:** `rdfs:label`, `rdfs:comment`, `trn:bundleName`, `trn:vendor`, `foaf:homepage`, `pu:supportedPlatform`
(required: label, bundleName, vendor, role, produces).

| Term | Values |
|---|---|
| `trn:role` | `MidiGenerator`, `MidiProcessor`, `Instrument`, `AudioEffect`, `Controller`, `Utility`, `AudioMixer`; refinements `DrumInstrument`, `BassInstrument`, `PerformanceInstrument` |
| `trn:accepts`, `trn:produces` | `Audio`, `AudioSidechain`, `Midi`, `ControlMidi`, `DrumMidi`, `BassMidi`, `MelodyMidi`, `HarmonyMidi`, `MultiPartMidi` |
| `trn:requires` | `HostTransport`, `Launchpad` |
| `trn:fillsPart` | `DrumPart`, `BassPart`, `KeysPart`, `GuitarPart`, `StabsPart` (chord stabs), `PadPart`, `ArpPart`, `MelodyPart`, `LeadPart` (hook or lead), `FxPart`, `VocalPart`: the parts of an arrangement the plugin can fill, as the catalog JSON's `fills` |
| `trn:busRole` | `BusReceiver`, `BusProducer` |
| `trn:recommendedBefore`, `trn:recommendedAfter`, `trn:companion`, `trn:feeds`, `trn:feedsControls` | another `dsp:` plugin |
| `trn:genre`, `trn:caution` | text |
| `trn:conductorChannelParam`, `trn:conductorSceneParam` | a parameter symbol |

**`trn:parameter [ ... ]`:** `trn:symbol` (required), `rdfs:label`, `rdfs:comment`, `trn:range` (text, e.g. value
names), `lv2:minimum`, `lv2:maximum`, `trn:default`, `trn:unit`, `trn:readonly`, `trn:raises`, `trn:lowers`. The comment becomes the
catalog parameter's `note`. A symbol may be a comma list or a range `a .. b` (every parameter from `a` to `b` in index order),
so one note can cover a bank of similar controls.

**Musical aspects:** `trn:raises` and `trn:lowers` on a parameter say what turning it up does to the part, so an
agent can act on "less busy" or "darker" without knowing the plugin. The aspects are `trn:Density` (how many notes
or hits), `trn:Energy` (accents, velocity, drive, fills), `trn:Brightness`, `trn:Complexity` (syncopation, leaps,
surprise), `trn:Register` (how high), `trn:Space` (reverb and echo) and `trn:Movement` (change over time on its own).
For example `trn:parameter [ trn:symbol "rest" ; trn:lowers trn:Density ]` in Melgen. Mark only parameters whose
effect on the aspect goes one way across their whole range; a read-only parameter cannot be marked. Transmission's
`plugin_adjust` tool moves every marked parameter of a node at once.

**`trn:ccMapping [ ... ]`:** `trn:ccNumber`, `trn:ccRole`, `trn:targetParameter` (symbols as above), `trn:targetPlugin`
(when the CC is sent to another plugin), `trn:ccGate`, `trn:ccTriggerValue`, `rdfs:comment`.

**`trn:state [ ... ]`:** `trn:stateKey` (must be a key the plugin saves), `rdfs:label`, `rdfs:comment`.

The generated `docs/catalog.ttl` adds, per plugin: `trn:version`, `trn:reaperName`, `trn:vstClassId`,
`trn:audioInputs`, `trn:sidechainInputs`, `trn:audioOutputs`, `trn:midiInputs`, `trn:midiOutputs` (0 or 1), and a
`trn:default` on each `trn:state [ trn:stateKey ]` (a node of its own for keys the profile does not describe). Per
parameter it gives `lv2:index`, `trn:paramId` (the VST3 parameter id, which for DPF is the host index),
`lv2:minimum`, `lv2:maximum`, `trn:default`, `trn:unit`, `trn:readonly` for outputs, `trn:setViaState`,
`lv2:portProperty` (`lv2:integer`, `lv2:toggled`, `pprops:logarithmic`, `pprops:notAutomatic`),
`lv2:scalePoint [ rdf:value ; rdfs:label ]` and the profile's `trn:raises`/`trn:lowers`. Profile parameter entries are replaced by the generated ones. The
parameter offset and whether the plugin reads the host transport are only in the JSON.

Transmission loads `docs/catalog.ttl` as its Downspout plugin profiles, from this checkout when it finds one.
Its fallback copy, `profiles/downspout.ttl`, is refreshed with `scripts/sync-downspout-catalog.sh` in the
Transmission repository; run that after regenerating here (`profiles/README.md` there).
