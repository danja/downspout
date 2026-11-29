# Inbox

* check all plugins have a suitable entry in the GitHub Pages source

* the energise plugin needs to persist its state - it currently resets between runs. It also appears to mist the first beat in a loop. Think of ways the timbre could be controlled.

* Currently the plugins which use scales have both a Major and Ionian listed, which is redundant. So change the Ionian into one with a #5 note & rename to Ionian #5.

* new plugin : Genie. This will feature algorithms ported from https://github.com/magenta/ddsp - ~/github/ddsp locally. It will be a user-driven instrument/effect generator with a neural network at its core. An initial choice will be made whether the target is to be an effect or instrument. Then a user interface will offer 5 options via preview buttons, each corresponding to a different network configuration, starting with a set that mimics standard instruments. The user will choose one of the instruments/effects and the system will then generate variants. The algorithm for creating variants is TBD, think about what might be feasible with ddsp and possibly a generative algorithm. There will need to be a persistence format for saving the configurations as files/presets.