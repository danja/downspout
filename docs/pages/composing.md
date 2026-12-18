---
layout: default
title: Composing with agents
description: How an AI agent finds, loads and sets up Downspout plugins in REAPER, through reaper-mcp and Valis.
permalink: /composing/
---

# Composing with agents

Downspout's plugins describe themselves in a machine-readable catalog. Two other projects read it, so an AI agent
can pick plugins for a job, put them on REAPER tracks and set them up without guessing parameter numbers:

- [reaper-mcp](https://github.com/danja/reaper-mcp) controls a running [REAPER](https://www.reaper.fm/) over the
  [Model Context Protocol](https://modelcontextprotocol.io/) (MCP).
- [Valis](https://danja.github.io/valis) writes songs as data and turns them into REAPER projects.
- [Transmission](https://danja.github.io/transmission/), a generative VST3 host for Linux, uses the catalog as
  its plugin profiles.

## The catalog

[`docs/catalog.json`](https://github.com/danja/downspout/blob/main/docs/catalog.json) has one entry per plugin
(an RDF version is in `docs/catalog.ttl`). Each entry gives:

- REAPER's name for the plugin (`VST3i: Sam (danja)`), its VST3 class id and the id REAPER gave it;
- its ports: audio in and out, sidechain, MIDI in and out, whether it follows the host transport;
- its role, what it accepts and produces (`Midi`, `DrumMidi`, `Audio` and so on), what goes well before and after it,
  and cautions;
- its state keys, such as SAM's `text`;
- every parameter with its symbol, range, default, unit, value names and REAPER host index.

The descriptive half comes from each plugin's `profile.ttl`, and the numbers come from the built plugins themselves.
[`docs/catalog.md`](https://github.com/danja/downspout/blob/main/docs/catalog.md) describes every field. For prose
about which plugin to choose, see the [plugin reference]({{ '/plugins-summary/' | relative_url }}).

## Setup

1. Install the plugins (see the [releases](https://github.com/danja/downspout/releases)) and let REAPER scan them.
2. Clone this repository to `~/github/downspout`, where both tools look for the catalog. Elsewhere, set
   `DOWNSPOUT_CATALOG` to the path of `docs/catalog.json`.
3. Set up reaper-mcp as its README says (REAPER's distant API must be on) and add it to your agent's MCP servers.
   Valis needs only its command line tool, `valis-song`.

## Live: reaper-mcp

With REAPER running, the agent uses four tools:

| Tool | Arguments | Does |
| --- | --- | --- |
| `find_downspout_plugins` | `query`, `role`, `accepts`, `produces` (all optional) | Lists matching plugins with their REAPER names |
| `describe_downspout_plugin` | `plugin`, `parameter_filter`, `include_outputs` | Gives the full entry for one plugin |
| `set_downspout_parameter` | `track_index`, `fx_index`, `parameter`, `value` | Sets a parameter in real units and reads it back |
| `get_downspout_parameters` | `track_index`, `fx_index`, `parameters`, `include_outputs` | Reads parameters in real units |

A typical exchange:

```text
find_downspout_plugins(query="growl", role="AudioEffect")      -> skream, fx_name "VST3: Skream (danja)"
add_fx(track_index=0, fx_name="VST3: Skream (danja)")
set_downspout_parameter(track_index=0, fx_index=0, parameter="throat", value=70)
set_downspout_parameter(track_index=1, fx_index=0, parameter="mode", value="Transport")   # SAM: a value name
```

Values are in the units the plugin shows: decibels, percent, a value name such as `"Transport"`, or `true`/`false`.
The tool converts them to REAPER's 0 to 1 range and skips the hidden parameters that DPF, the plugins' framework,
places before the plugin's own. It refuses read-only outputs such as meters. It also refuses parameters the plugin
keeps in its saved state (`set_via_state` in the catalog), because those ignore host writes. Set them in the
plugin's panel, or write the project with Valis.

## Patches: Transmission

Transmission loads the catalog's Turtle file as its Downspout plugin profiles. It reads `$DOWNSPOUT_CATALOG`
(the `.ttl` beside a `.json`), then `~/github/downspout/docs/catalog.ttl`, then a snapshot it ships. Its MCP tools
then search and check plugins by what they do:

```text
plugins_search(roles=["MidiGenerator"], produces=["DrumMidi"])
plugin_describe(identifier="drumgen.vst3")
plugin_validate_chain(identifiers=["drumgen.vst3", "drumkit.vst3", "rift.vst3"])
```

`plugin_validate_chain` checks that each plugin produces something the next accepts, and reports the pairings and
cautions the profiles give. A plugin Transmission finds in its own scan is matched to its catalog entry by VST3
class id. Transmission's own `parameter_set` takes a VST3 parameter id and a normalised value; for these
plugins that id is the catalog's `host_index`. Its catalog tools take names and real units instead:

```text
plugin_parameters_set(expectedRevision=3, nodeId="sam", values={"mode": "Transport", "speed": 90})
plugin_state_set(expectedRevision=4, nodeId="sam", values={"text": "Ring a ring o roses"})
plugin_parameters_get(nodeId="sam", parameters=["mode", "speed"])
```

A value can be a number in the parameter's range, one of its value names, or true/false. Output parameters are
refused, and so are parameters the plugin keeps in its saved state (`trn:setViaState`, such as Skream's `growl`),
with a pointer to `plugin_state_set`, which writes state keys into the node's saved state.

To find plugins for a part the arrangement still lacks, search by the part (the catalog's `fills`, from each profile's
`trn:fillsPart`): Drum, Bass, Keys, Guitar, Stabs, Pad, Arp, Melody, Lead, Fx or Vocal.

```text
plugins_search(parts=["Pad"])                          # canticle, fathom, fontana, harmonic-atlas, pratt, strata, wheelhouse
plugins_search(parts=["Bass"], roles=["MidiGenerator"])  # bassgen, ground, luma
```

To change how a part sounds without knowing its parameters, ask for more or less of a musical aspect:

```text
plugin_adjust(expectedRevision=5, nodeId="melgen", aspect="Density", direction="less")
```

This moves every parameter the profile marks with `trn:raises` or `trn:lowers` for that aspect (here Melgen's
Density down and Rest up) by 15 % of its range, and reports each change. The aspects are Density, Energy,
Brightness, Complexity, Register, Space and Movement: "less busy" is less Density, "darker" is less Brightness,
"simpler" is less Complexity. A parameter's `raises` and `lowers` are in the catalog too.

## Written: Valis songs

A Valis song file (`song.ttl`) can give a part to a Downspout plugin, with its settings:

```turtle
:voice a val:Part ; val:plugin "sam" ; val:circuit "circuits/voice-vocoder.ttl" ; val:level -22 ;
    val:pluginSetting "mode=Transport" , "step=1/4" ; val:pluginSettingFile "text=voice.txt" .
```

```sh
valis-song reaper song.ttl --midi --output song-midi.rpp
```

The project opens with SAM on the `voice` track, already speaking the words in `voice.txt` in Transport mode, and
the vocoder circuit after it as a Valis effect. A setting names a state key or a parameter symbol from the catalog.
A setting the plugin does not have, or a value out of range, is refused before anything is written.

`valis-song render` leaves plugin parts out. To render them without REAPER, use Transmission:

```sh
valis-song transmission song.ttl
```

This writes a Transmission project for each plugin part in `transmission/<part>.json`: the plugin with its settings,
playing the part's MIDI file if it names one, then the circuit as the Valis plugin after it. Transmission renders it to
`wavs/<part>.wav`, and `valis-song mix` levels it with the rest. It needs a Transmission checkout with its native addon
built, and the plugins installed in `~/.vst3`. You can also render the voice in REAPER to `wavs/voice.wav`.
The song format is described in Valis's
[`docs/songs.md`](https://github.com/danja/valis/blob/main/docs/songs.md).

## Keeping the catalog current

When a plugin's parameters, ranges, defaults or routing change, update its `profile.ttl`, build its VST3 target,
then run:

```sh
scripts/generate-catalog.sh
```

This takes about ten seconds. It needs Python with [rdflib](https://rdflib.readthedocs.io/) and
[Carla](https://kx.studio/Applications:Carla). It writes both catalog files and then runs
`scripts/catalog/check_profiles.py`. The checker also runs in CI and as the `catalog_profiles` test. It reports
unknown terms, missing fields, symbols that do not exist and claims that do not match the ports.
