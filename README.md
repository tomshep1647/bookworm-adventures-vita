# bookworm-vita

Work in progress: running the scripts of an old PopCap PC game on the PS Vita through a small custom engine and Lua VM.
Needs your own legitimate copy of the game (`input/main.pak`). Nothing from the game is included in this repository.

    make extract   # unpack input/main.pak into build/extracted
    make test      # build the VM and run it over every script

See CLAUDE.md for the project notes, and docs/opcodes.md for the bytecode format.
