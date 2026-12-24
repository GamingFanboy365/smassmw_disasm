# Super Mario All-Stars + Super Mario World disassembly
#
#   make            build both regions and verify them against the base ROMs
#   make usa / eur  build one region
#   make disasm     regenerate src/ from the ROMs + config/ annotations
#                   (names are carried SMB1 -> Lost Levels and USA -> EUR)
#   make progress   refresh PROGRESS.md (also done by `make disasm`)
#   make assets     extract graphics, sprites, palettes and samples from your ROM (docs/assets.md)
#   make app        build the native program (port/README.md)
#   make emu        build the snes9x libretro core for tools/emu (docs/emulator.md)
#
# Base ROMs (not included, bring your own):
#   baserom_usa.sfc  SHA-1 d245e41a2b590f7d63666b0772cbddfb26f254a2
#   baserom_eur.sfc  SHA-1 be560f0a8de05e432b34be768198ef3defb13cb6

PYTHON ?= python3
ASAR   ?= tools/bin/asar
REGIONS := usa eur

SHA1_usa := d245e41a2b590f7d63666b0772cbddfb26f254a2
SHA1_eur := be560f0a8de05e432b34be768198ef3defb13cb6

.PHONY: all $(REGIONS) disasm progress clean check emu port app gba port-check assets

all: $(REGIONS)

$(ASAR):
	sh tools/setup_asar.sh

# What the sound CPU gets (docs/sound.md): the same in both versions.
SOUND := $(patsubst src/spc/%.asm,build/spc/%.bin,$(wildcard src/spc/*.asm))
SOUND_ROM = $(abspath $(firstword $(wildcard baserom_usa.sfc baserom_eur.sfc)))
build/spc/%.bin: src/spc/%.asm | $(ASAR)
	@mkdir -p build/spc
	$(ASAR) --fix-checksum=off -Dbaserom=$(SOUND_ROM) $< $@

define REGION_RULES
$(1): build/smas_smw_$(1).sfc
	@echo "$$(SHA1_$(1))  build/smas_smw_$(1).sfc" | sha1sum -c -

build/smas_smw_$(1).sfc: $$(wildcard src/$(1)/*.asm) $$(SOUND) baserom_$(1).sfc | $(ASAR)
	@mkdir -p build
	$(ASAR) --fix-checksum=off -Dbaserom=$$(abspath baserom_$(1).sfc) src/$(1)/main.asm $$@

baserom_$(1).sfc:
	@echo "Missing $$@ - copy your $(1) ROM here (see README.md)." >&2; exit 1
endef
$(foreach r,$(REGIONS),$(eval $(call REGION_RULES,$(r))))

disasm:
	$(PYTHON) -m tools.disasm.spc
	@# both regions at once
	$(PYTHON) -m tools.disasm usa --quiet & u=$$!; $(PYTHON) -m tools.disasm eur --quiet && wait $$u
	$(PYTHON) -m tools.disasm.portnames usa usa --banks 03:0D,04:0E,05:0F --rename SMB1_:SMBLL_ --out 91_ported_smb1_to_smbll.cfg
	$(PYTHON) -m tools.disasm.portnames usa usa --banks 04:00 --rename SMB1_:SMBLL_ --out 92_ported_smb1_to_bank00.cfg
	$(PYTHON) -m tools.disasm.portnames usa eur
	$(PYTHON) -m tools.disasm usa & u=$$!; $(PYTHON) -m tools.disasm eur && wait $$u
	$(PYTHON) tools/romdiff.py
	$(PYTHON) tools/progress.py

progress:
	$(PYTHON) tools/progress.py

emu:
	sh tools/setup_emu.sh

check: all

clean:
	rm -f build/smas_smw_usa.sfc build/smas_smw_eur.sfc

# Native port (docs/ports.md): generate the C code from the trace and build it.
PORT_REGION ?= usa
port: build/$(PORT_REGION)/trace.pkl
	$(PYTHON) -m tools.port.gen $(PORT_REGION)
	$(MAKE) -C port REGION=$(PORT_REGION)

build/%/trace.pkl:
	$(PYTHON) -m tools.disasm $*

# The cartridge image for the Game Boy Advance (needs arm-none-eabi-gcc): build/port/gba/smas-usa.gba.
# LOGO=game.gba copies the boot logo that a real GBA wants from another game.
gba: port
	$(PYTHON) -m tools.port.gba $(PORT_REGION) game $(if $(LOGO),--logo "$(LOGO)")

# The playable program (needs SDL 2): build/port/smas-usa or smas-eur.
app: build/$(PORT_REGION)/trace.pkl
	$(PYTHON) -m tools.port.gen $(PORT_REGION)
	$(MAKE) -C port REGION=$(PORT_REGION) app

# Everything goes to build/assets/, which is never committed.
assets: port
	$(PYTHON) -m tools.extract $(PORT_REGION) --zip

# Compare the port with the original ROM, frame by frame (needs `make emu`).
port-check:
	$(PYTHON) -m tools.port.compare $(PORT_REGION) --script smb1
