"""Headless SNES emulator harness (snes9x libretro core + ctypes frontend).

    from tools.emu import Emulator
    emu = Emulator("baserom_usa.sfc")
    emu.run(600)
    emu.screenshot("select.png")

See docs/emulator.md.
"""

from .frontend import (  # noqa: F401
    BUTTONS, COV_DMAREAD, COV_EMU, COV_EXEC, COV_M8, COV_M16, COV_OPERAND, COV_READ,
    COV_WRITE, COV_X8, COV_X16, Emulator, Hit, buttons_mask, canon, lorom_address,
    lorom_offset,
)
