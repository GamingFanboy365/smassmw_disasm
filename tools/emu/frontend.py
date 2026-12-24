"""Minimal headless libretro frontend for the snes9x core (ctypes).

Build the core first with ``make emu`` (tools/setup_emu.sh). The core keeps
global state, so only one Emulator can be alive per process; use separate
processes to run several at once.

Addresses given to read()/write()/watch() are SNES CPU addresses ($BB:AAAA as
0xBBAAAA). Mirrors are folded the same way as in the core hooks: banks
$80-$FD map to $00-$7D and $0000-$1FFF of banks $00-$3F map to $7E.
"""

import ctypes as C
import os
import sys
from dataclasses import dataclass

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_CORE = os.path.join(HERE, "..", "bin", "snes9x_libretro.so")

# libretro.h constants used here
ENV_GET_CAN_DUPE = 3
ENV_SET_PIXEL_FORMAT = 10
ENV_GET_VARIABLE = 15
ENV_GET_VARIABLE_UPDATE = 17
ENV_GET_AUDIO_VIDEO_ENABLE = 47 | 0x10000
ENV_GET_INPUT_BITMASKS = 51 | 0x10000
ENV_GET_CORE_OPTIONS_VERSION = 52
DEVICE_JOYPAD = 1
DEVICE_ID_JOYPAD_MASK = 256
MEMORY_SAVE_RAM = 0
MEMORY_SYSTEM_RAM = 2
MEMORY_VIDEO_RAM = 3
MEMORY_ROM = 4
PIXEL_0RGB1555, PIXEL_XRGB8888, PIXEL_RGB565 = 0, 1, 2

# Joypad bits = libretro RETRO_DEVICE_ID_JOYPAD_* ids (bit n of the mask).
BUTTONS = {
    "b": 0, "y": 1, "select": 2, "start": 3, "up": 4, "down": 5,
    "left": 6, "right": 7, "a": 8, "x": 9, "l": 10, "r": 11,
}

# Coverage flags (tools/emu/snes9x_hooks.patch, s9xhooks.h)
COV_EXEC, COV_OPERAND, COV_READ, COV_WRITE, COV_DMAREAD = 0x1, 0x2, 0x4, 0x8, 0x10
COV_M8, COV_M16, COV_X8, COV_X16, COV_EMU = 0x20, 0x40, 0x80, 0x100, 0x200

# Watch kinds
W_EXEC, W_READ, W_WRITE, W_BREAK = 1, 2, 4, 0x100
MAXWATCH = 64
KIND_NAMES = {W_EXEC: "exec", W_READ: "read", W_WRITE: "write"}


def buttons_mask(spec):
    """'start+a' / ['start', 'a'] / int -> joypad bit mask."""
    if spec is None:
        return 0
    if isinstance(spec, int):
        return spec
    if isinstance(spec, str):
        spec = [s for s in spec.replace(",", "+").split("+") if s]
    mask = 0
    for name in spec:
        mask |= 1 << BUTTONS[name.strip().lower()]
    return mask


def canon(addr):
    """Fold SNES address mirrors like the core hooks do."""
    b, o = (addr >> 16) & 0xFF, addr & 0xFFFF
    if 0x80 <= b < 0xFE:
        b -= 0x80
    if b < 0x40 and o < 0x2000:
        b = 0x7E
    return (b << 16) | o


def lorom_offset(addr):
    """Canonical LoROM address -> file offset, or None if not ROM."""
    b, o = (canon(addr) >> 16), addr & 0xFFFF
    if o < 0x8000 or b >= 0x7E:
        return None
    return (b << 15) | (o & 0x7FFF)


def lorom_address(offset):
    """ROM file offset -> canonical LoROM address."""
    return ((offset >> 15) << 16) | 0x8000 | (offset & 0x7FFF)


class _quiet_stdout:
    """Send C-level stdout to /dev/null for the duration of a with block."""

    def __enter__(self):
        sys.stdout.flush()
        self.libc = C.CDLL(None)
        self.libc.fflush(None)
        self.saved = os.dup(1)
        devnull = os.open(os.devnull, os.O_WRONLY)
        os.dup2(devnull, 1)
        os.close(devnull)

    def __exit__(self, *exc):
        self.libc.fflush(None)
        os.dup2(self.saved, 1)
        os.close(self.saved)


class _GameInfo(C.Structure):
    _fields_ = [("path", C.c_char_p), ("data", C.c_void_p),
                ("size", C.c_size_t), ("meta", C.c_char_p)]


class _Variable(C.Structure):
    _fields_ = [("key", C.c_char_p), ("value", C.c_char_p)]


class _Geometry(C.Structure):
    _fields_ = [("base_width", C.c_uint), ("base_height", C.c_uint),
                ("max_width", C.c_uint), ("max_height", C.c_uint),
                ("aspect_ratio", C.c_float)]


class _Timing(C.Structure):
    _fields_ = [("fps", C.c_double), ("sample_rate", C.c_double)]


class _AVInfo(C.Structure):
    _fields_ = [("geometry", _Geometry), ("timing", _Timing)]


_ENV_CB = C.CFUNCTYPE(C.c_bool, C.c_uint, C.c_void_p)
_VIDEO_CB = C.CFUNCTYPE(None, C.c_void_p, C.c_uint, C.c_uint, C.c_size_t)
APU_LOG = 4000000               # records of sound port writes kept
_AUDIO_CB = C.CFUNCTYPE(None, C.c_int16, C.c_int16)
_AUDIO_BATCH_CB = C.CFUNCTYPE(C.c_size_t, C.c_void_p, C.c_size_t)
_POLL_CB = C.CFUNCTYPE(None)
_STATE_CB = C.CFUNCTYPE(C.c_int16, C.c_uint, C.c_uint, C.c_uint, C.c_uint)


@dataclass
class Hit:
    """A watch that fired: the instruction at `pc` executed / read / wrote `addr`."""
    watch: int      # index returned by Emulator.watch()
    kind: str       # 'exec', 'read' or 'write'
    pc: int         # PB:PC of the instruction (for exec: about to execute)
    addr: int       # address accessed (raw, not folded)
    value: int      # byte read/written; for a DMA source read: count << 8 | $21xx
    frame: int = 0  # Emulator.frame when it fired

    def __str__(self):
        return (f"{self.kind} ${self.addr >> 16:02X}:{self.addr & 0xFFFF:04X} "
                f"by ${self.pc >> 16:02X}:{self.pc & 0xFFFF:04X} value=${self.value:02X} "
                f"frame={self.frame} (watch {self.watch})")


class Emulator:
    _alive = False

    def __init__(self, rom, core=None, srm=None, options=None, render=True, audio=False):
        if Emulator._alive:
            raise RuntimeError("only one Emulator per process (the core has global state)")
        core = core or os.environ.get("SNES9X_CORE") or DEFAULT_CORE
        if not os.path.exists(core):
            raise FileNotFoundError(f"{core} missing - run `make emu` first")
        self.lib = lib = C.CDLL(os.path.abspath(core))
        self._options = {k.encode(): v.encode() for k, v in (options or {}).items()}
        self._optbufs = []
        self.pixel_format = PIXEL_0RGB1555
        self.render = render           # False: skip PPU rendering (faster, no screenshots)
        self.audio = [] if audio else None  # blocks of raw 16-bit stereo samples
        self.buttons = 0               # joypad 1 mask used by the next frames
        self.buttons2 = 0              # joypad 2
        self.frame = 0                 # frames completed since load
        self._last_video = None        # (bytes, w, h, pitch, fmt)
        self.video_frame = -1          # self.frame of the last rendered picture

        self._cbs = [
            _ENV_CB(self._env), _VIDEO_CB(self._video), _AUDIO_CB(lambda l, r: None),
            _AUDIO_BATCH_CB(self._sound), _POLL_CB(lambda: None), _STATE_CB(self._input),
        ]
        lib.retro_set_environment(self._cbs[0])
        lib.retro_set_video_refresh(self._cbs[1])
        lib.retro_set_audio_sample(self._cbs[2])
        lib.retro_set_audio_sample_batch(self._cbs[3])
        lib.retro_set_input_poll(self._cbs[4])
        lib.retro_set_input_state(self._cbs[5])
        lib.retro_get_memory_data.restype = C.c_void_p
        lib.retro_get_memory_size.restype = C.c_size_t
        lib.retro_serialize_size.restype = C.c_size_t
        lib.retro_serialize.restype = C.c_bool
        lib.retro_serialize.argtypes = [C.c_void_p, C.c_size_t]
        lib.retro_unserialize.restype = C.c_bool
        lib.retro_unserialize.argtypes = [C.c_void_p, C.c_size_t]
        lib.retro_load_game.restype = C.c_bool
        lib.retro_load_game.argtypes = [C.POINTER(_GameInfo)]
        lib.retro_init()

        with open(rom, "rb") as f:
            self._rom = f.read()
        self._rombuf = C.create_string_buffer(self._rom, len(self._rom))
        info = _GameInfo(os.path.abspath(rom).encode(), C.cast(self._rombuf, C.c_void_p),
                         len(self._rom), None)
        with _quiet_stdout():   # the core printf()s its memory map name
            ok = lib.retro_load_game(C.byref(info))
        if not ok:
            raise RuntimeError(f"core refused {rom}")
        Emulator._alive = True
        av = _AVInfo()
        lib.retro_get_system_av_info(C.byref(av))
        self.fps = av.timing.fps

        self.wram = self._memory(MEMORY_SYSTEM_RAM)
        self.sram = self._memory(MEMORY_SAVE_RAM)
        self.vram = self._memory(MEMORY_VIDEO_RAM)
        self.rom = self._memory(MEMORY_ROM)
        if srm:
            self.load_srm(srm)

        # hook globals
        g = lambda t, n: t.in_dll(lib, n)
        self._h_on = g(C.c_int32, "s9xh_on")
        self._h_cov = g(C.c_void_p, "s9xh_cov")
        self._h_nwatch = g(C.c_int32, "s9xh_nwatch")
        self._h_wlo = g(C.c_uint32 * MAXWATCH, "s9xh_wlo")
        self._h_whi = g(C.c_uint32 * MAXWATCH, "s9xh_whi")
        self._h_wkind = g(C.c_uint32 * MAXWATCH, "s9xh_wkind")
        self._h_hit = g(C.c_int32, "s9xh_hit")
        self._h_hit_pc = g(C.c_uint32, "s9xh_hit_pc")
        self._h_hit_addr = g(C.c_uint32, "s9xh_hit_addr")
        self._h_hit_kind = g(C.c_uint32, "s9xh_hit_kind")
        self._h_hit_value = g(C.c_uint32, "s9xh_hit_value")
        self._h_broke = g(C.c_int32, "s9xh_broke")
        self._h_log = g(C.c_void_p, "s9xh_log")
        self._h_log_cap = g(C.c_int32, "s9xh_log_cap")
        self._h_log_n = g(C.c_int32, "s9xh_log_n")
        self._apu_log = None
        if self.audio is not None:
            self._apu_log = (C.c_uint32 * (2 * APU_LOG))()
            g(C.c_int32, "s9xh_apu_cap").value = APU_LOG
            g(C.c_void_p, "s9xh_apu_log").value = C.addressof(self._apu_log)
            self._h_apu_n = g(C.c_int32, "s9xh_apu_n")
        lib.s9xh_get_regs.argtypes = [C.POINTER(C.c_uint32)]
        self._cov = None
        self._logbuf = None
        self._watches = []      # (lo, hi, kind) or None for free slots
        self.stopped = None     # Hit if the CPU is stopped mid-frame

    # ---------------------------------------------------------------- callbacks
    def _env(self, cmd, data):
        if cmd == ENV_SET_PIXEL_FORMAT:
            self.pixel_format = C.cast(data, C.POINTER(C.c_int)).contents.value
            return True
        if cmd == ENV_GET_CAN_DUPE:
            C.cast(data, C.POINTER(C.c_bool))[0] = True
            return True
        if cmd == ENV_GET_INPUT_BITMASKS:
            return True
        if cmd == ENV_GET_AUDIO_VIDEO_ENABLE:
            if data:
                # bit 0 video, bit 3 hard-disable audio (state is still exact)
                C.cast(data, C.POINTER(C.c_int))[0] = (1 if self.render else 0) | (8 if self.audio is None else 2)
            return True
        if cmd == ENV_GET_VARIABLE:
            var = C.cast(data, C.POINTER(_Variable)).contents
            val = self._options.get(var.key)
            if val is None:
                return False
            buf = C.create_string_buffer(val)
            self._optbufs.append(buf)
            var.value = C.cast(buf, C.c_char_p)
            return True
        if cmd == ENV_GET_VARIABLE_UPDATE:
            C.cast(data, C.POINTER(C.c_bool))[0] = False
            return True
        if cmd == ENV_GET_CORE_OPTIONS_VERSION:
            C.cast(data, C.POINTER(C.c_uint))[0] = 0
            return True
        return False

    def _video(self, data, w, h, pitch):
        if data:
            self._last_video = (C.string_at(data, pitch * h), w, h, pitch, self.pixel_format)
            self.video_frame = self.frame

    def _sound(self, data, n):
        if self.audio is not None:
            self.audio.append(C.string_at(data, n * 4))
        return n

    def apu_writes(self):
        """With audio=True: the main CPU's writes to the sound CPU so far, as
        (sound CPU cycles since power-on, port, value)."""
        log = self._apu_log
        return [(log[2 * n], log[2 * n + 1] >> 8, log[2 * n + 1] & 255) for n in range(self._h_apu_n.value)]

    @staticmethod
    def mask(buttons):
        return buttons_mask(buttons)

    def unplug_second(self):
        """Take out the second controller.  The games ask for it when they start."""
        self.lib.retro_set_controller_port_device(C.c_uint(1), C.c_uint(0))

    def _input(self, port, device, index, ident):
        mask = self.buttons if port == 0 else self.buttons2 if port == 1 else 0
        if device != DEVICE_JOYPAD:
            return 0
        if ident == DEVICE_ID_JOYPAD_MASK:
            return mask
        return (mask >> ident) & 1

    def _memory(self, kind):
        ptr = self.lib.retro_get_memory_data(kind)
        size = self.lib.retro_get_memory_size(kind)
        if not ptr or not size:
            return memoryview(bytearray(0))
        return memoryview((C.c_uint8 * size).from_address(ptr)).cast("B")

    # ---------------------------------------------------------------- running
    def _retro_run(self):
        """One retro_run; True if a frame completed, False if a watch stopped the CPU."""
        self.lib.retro_run()
        if self._h_broke.value:
            self.stopped = self._take_hit()
            return False
        self.frame += 1
        return True

    def _take_hit(self):
        h = Hit(self._h_hit.value - 1, KIND_NAMES.get(self._h_hit_kind.value, "?"),
                self._h_hit_pc.value, self._h_hit_addr.value, self._h_hit_value.value,
                self.frame)
        self._h_hit.value = 0     # acknowledge; the next run continues from here
        return h

    def step(self, buttons=None):
        """Run to the end of the current frame. Returns a Hit if a breaking watch
        fired (the CPU is then stopped mid-frame; call step()/run() to continue)."""
        if buttons is not None:
            self.buttons = buttons_mask(buttons)
        self.stopped = None
        return None if self._retro_run() else self.stopped

    def run(self, frames=1, buttons=None, until=None):
        """Run `frames` frames holding `buttons`. Stops early and returns a Hit
        when a breaking watch fires, or True when `until(emu)` (polled after
        each frame) becomes true. Returns None after all frames ran."""
        if buttons is not None:
            self.buttons = buttons_mask(buttons)
        for _ in range(frames):
            hit = self.step()
            if hit:
                return hit
            if until is not None and until(self):
                return True
        return None

    def press(self, buttons, frames=2, release=2):
        """Hold `buttons` for `frames` frames, then release for `release` frames."""
        hit = self.run(frames, buttons)
        if hit:
            return hit
        return self.run(release, 0)

    def run_until(self, cond, max_frames=600):
        """Poll cond(emu) after each frame; returns the frame count it took, or None."""
        start = self.frame
        for _ in range(max_frames):
            if self.step() is not None:
                continue
            if cond(self):
                return self.frame - start
        return None

    def reset(self):
        """Soft reset (like the console's reset button); SRAM is kept."""
        self.lib.retro_reset()

    # ---------------------------------------------------------------- memory
    def _locate(self, addr):
        """SNES address -> (memoryview, offset) for WRAM, SRAM or ROM."""
        c = canon(addr)
        b, o = c >> 16, c & 0xFFFF
        if b in (0x7E, 0x7F):
            return self.wram, ((b - 0x7E) << 16) | o
        if 0x70 <= b < 0x7E and o < 0x8000 and len(self.sram):
            return self.sram, (((b - 0x70) << 15) | o) % len(self.sram)
        off = lorom_offset(c)
        if off is not None:
            return self.rom, off
        raise ValueError(f"${addr:06X} is not WRAM, SRAM or ROM")

    def read(self, addr, n=1):
        mem, off = self._locate(addr)
        return bytes(mem[off:off + n])

    def write(self, addr, data):
        if isinstance(data, int):
            data = bytes([data])
        mem, off = self._locate(addr)
        mem[off:off + len(data)] = data

    def u8(self, addr):
        return self.read(addr, 1)[0]

    def u16(self, addr):
        return int.from_bytes(self.read(addr, 2), "little")

    def load_srm(self, path):
        with open(path, "rb") as f:
            data = f.read()
        n = min(len(data), len(self.sram))
        self.sram[:n] = data[:n]

    def save_srm(self, path):
        with open(path, "wb") as f:
            f.write(bytes(self.sram))

    # ---------------------------------------------------------------- states
    def save_state(self, path=None):
        size = self.lib.retro_serialize_size()
        buf = C.create_string_buffer(size)
        if not self.lib.retro_serialize(buf, size):
            raise RuntimeError("retro_serialize failed")
        data = buf.raw
        if path:
            with open(path, "wb") as f:
                f.write(data)
        return data

    def load_state(self, data_or_path):
        data = data_or_path
        if isinstance(data, (str, os.PathLike)):
            with open(data, "rb") as f:
                data = f.read()
        buf = C.create_string_buffer(data, len(data))
        if not self.lib.retro_unserialize(buf, len(data)):
            raise RuntimeError("retro_unserialize failed")

    # ---------------------------------------------------------------- CPU
    def regs(self):
        """CPU registers as of the last stop (mid-frame hit or end of frame)."""
        out = (C.c_uint32 * 12)()
        self.lib.s9xh_get_regs(out)
        pb, pc, a, x, y, s, d, db, p, v, cyc, fr = out
        return {"pb": pb, "pc": pc, "pbpc": (pb << 16) | pc, "a": a, "x": x, "y": y,
                "s": s, "d": d, "db": db, "p": p & 0xFF, "e": (p >> 8) & 1,
                "m8": bool(p & 0x20), "x8": bool(p & 0x10), "vcount": v, "cycles": cyc}

    # ---------------------------------------------------------------- hooks
    def _sync_hooks(self):
        live = [w for w in self._watches if w]
        n = 0
        for i, w in enumerate(self._watches):
            if w:
                n = i + 1
        for i in range(n):
            lo, hi, kind = self._watches[i] or (1, 0, 0)  # empty range for free slots
            self._h_wlo[i], self._h_whi[i], self._h_wkind[i] = lo, hi, kind
        self._h_nwatch.value = n
        self._h_on.value = 1 if (live or self._cov is not None or self._logbuf is not None) else 0

    def watch(self, lo, hi=None, kind="x", brk=True):
        """Add a watch on [lo, hi] (inclusive SNES addresses, mirrors folded).
        kind: any of 'x' (execute), 'r' (read, incl. DMA source), 'w' (write).
        brk=True stops the CPU mid-frame (run()/step() return a Hit);
        brk=False only records into the log (see log_start). Returns its index."""
        hi = lo if hi is None else hi
        k = (W_EXEC if "x" in kind else 0) | (W_READ if "r" in kind else 0) | \
            (W_WRITE if "w" in kind else 0) | (W_BREAK if brk else 0)
        clo, chi = canon(lo), canon(hi)
        if clo > chi or (clo >> 16 == 0x7E) != (chi >> 16 == 0x7E):
            # A range that only partly lies in a low-WRAM mirror: fold banks only.
            fold = lambda a: a - 0x800000 if 0x80 <= a >> 16 < 0xFE else a
            clo, chi = fold(lo), fold(hi)
        entry = (clo, chi, k)
        for i, w in enumerate(self._watches):
            if w is None:
                self._watches[i] = entry
                break
        else:
            if len(self._watches) >= MAXWATCH:
                raise ValueError("too many watches")
            self._watches.append(entry)
            i = len(self._watches) - 1
        self._sync_hooks()
        return i

    def unwatch(self, index=None):
        """Remove one watch, or all of them."""
        if index is None:
            self._watches = []
        else:
            self._watches[index] = None
        self._sync_hooks()

    def coverage_start(self):
        """Start recording the 16M-entry coverage map (uint16 flags per address)."""
        if self._cov is None:
            self._cov = (C.c_uint16 * 0x1000000)()
            self._h_cov.value = C.addressof(self._cov)
        self._sync_hooks()

    def coverage_stop(self):
        self._h_cov.value = None
        cov, self._cov = self._cov, None
        self._sync_hooks()
        return cov

    def coverage(self):
        """numpy uint16 view of the live coverage map (index = canonical address)."""
        import numpy as np
        return np.ctypeslib.as_array(self._cov)

    def rom_coverage(self):
        """numpy uint16 array indexed by ROM file offset (LoROM)."""
        import numpy as np
        cov = self.coverage()
        n = len(self._rom)
        offs = np.arange(n)
        addrs = ((offs >> 15) << 16) | 0x8000 | (offs & 0x7FFF)
        return cov[addrs]

    def coverage_clear(self):
        C.memset(self._cov, 0, C.sizeof(self._cov))

    def log_start(self, capacity=100000):
        """Record every watch hit (breaking or not) into a log."""
        self._logbuf = (C.c_uint32 * (4 * capacity))()
        self._h_log_cap.value = capacity
        self._h_log_n.value = 0
        self._h_log.value = C.addressof(self._logbuf)
        self._sync_hooks()

    def log(self, clear=True):
        """List of Hit records logged so far (frame = frame they were read back)."""
        n = min(self._h_log_n.value, self._h_log_cap.value)
        buf = self._logbuf
        out = [Hit(buf[4 * i + 2] >> 8, KIND_NAMES.get(buf[4 * i + 2] & 0xFF, "?"),
                   buf[4 * i], buf[4 * i + 1], buf[4 * i + 3], self.frame) for i in range(n)]
        if self._h_log_n.value > n:
            out.append(None)   # marks overflow
        if clear:
            self._h_log_n.value = 0
        return out

    def log_array(self, clear=True):
        """Logged hits as a numpy (n, 4) uint32 array: pc, addr, kind | watch << 8, value."""
        import numpy as np
        n = min(self._h_log_n.value, self._h_log_cap.value)
        out = np.ctypeslib.as_array(self._logbuf)[:4 * n].reshape(n, 4).copy()
        if clear:
            self._h_log_n.value = 0
        return out

    def log_stop(self):
        self._h_log.value = None
        self._logbuf = None
        self._sync_hooks()

    # ---------------------------------------------------------------- video
    def image(self):
        """PIL image of the last rendered frame."""
        from PIL import Image
        if self._last_video is None:
            raise RuntimeError("no frame rendered yet (render=False?)")
        data, w, h, pitch, fmt = self._last_video
        if fmt == PIXEL_XRGB8888:
            return Image.frombuffer("RGB", (w, h), data, "raw", "BGRX", pitch, 1)
        import numpy as np
        px = np.frombuffer(data, dtype="<u2").reshape(h, pitch // 2)[:, :w].astype(np.uint32)
        if fmt == PIXEL_RGB565:
            r, g, b = (px >> 11) & 31, (px >> 5) & 63, px & 31
            g = (g << 2) | (g >> 4)
        else:
            r, g, b = (px >> 10) & 31, (px >> 5) & 31, px & 31
            g = (g << 3) | (g >> 2)
        r, b = (r << 3) | (r >> 2), (b << 3) | (b >> 2)
        rgb = np.dstack([r, g, b]).astype(np.uint8)
        return Image.fromarray(rgb, "RGB")

    def screenshot(self, path):
        img = self.image()
        d = os.path.dirname(path)
        if d:
            os.makedirs(d, exist_ok=True)
        img.save(path)
        return img

    def close(self):
        if Emulator._alive:
            self.lib.retro_unload_game()
            self.lib.retro_deinit()
            Emulator._alive = False
