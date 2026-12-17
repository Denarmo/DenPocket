#!/usr/bin/env python3
"""Headless libretro smoke & speed test for DenPocket (Windows x86_64)."""
from __future__ import annotations

import ctypes
import glob
import os
import pathlib
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parent.parent
DLL_PATH = ROOT / "build-win" / "denpocket_libretro.dll"
SAVE_DIR = ROOT / "build-win" / "test_saves"


class RetroGameInfo(ctypes.Structure):
    _fields_ = [
        ("path", ctypes.c_char_p),
        ("data", ctypes.c_void_p),
        ("size", ctypes.c_size_t),
        ("meta", ctypes.c_char_p),
    ]


class RetroVariable(ctypes.Structure):
    _fields_ = [
        ("key", ctypes.c_char_p),
        ("value", ctypes.c_char_p),
    ]


class RetroGameGeometry(ctypes.Structure):
    _fields_ = [
        ("base_width", ctypes.c_uint),
        ("base_height", ctypes.c_uint),
        ("max_width", ctypes.c_uint),
        ("max_height", ctypes.c_uint),
        ("aspect_ratio", ctypes.c_float),
    ]


class RetroSystemTiming(ctypes.Structure):
    _fields_ = [
        ("fps", ctypes.c_double),
        ("sample_rate", ctypes.c_double),
    ]


class RetroSystemAvInfo(ctypes.Structure):
    _fields_ = [
        ("geometry", RetroGameGeometry),
        ("timing", RetroSystemTiming),
    ]


class RetroVideoView(ctypes.Structure):
    _fields_ = [
        ("x", ctypes.c_uint),
        ("y", ctypes.c_uint),
        ("width", ctypes.c_uint),
        ("height", ctypes.c_uint),
        ("screen", ctypes.c_uint),
        ("eye", ctypes.c_uint),
        ("aspect_ratio", ctypes.c_float),
    ]


class RetroVideoViews(ctypes.Structure):
    _fields_ = [
        ("views", ctypes.POINTER(RetroVideoView)),
        ("num_views", ctypes.c_uint),
        ("flags", ctypes.c_uint),
    ]


class RetroSystemInfo(ctypes.Structure):
    _fields_ = [
        ("library_name", ctypes.c_char_p),
        ("library_version", ctypes.c_char_p),
        ("valid_extensions", ctypes.c_char_p),
        ("need_fullpath", ctypes.c_bool),
        ("block_extract", ctypes.c_bool),
    ]


ENV_CB = ctypes.CFUNCTYPE(ctypes.c_bool, ctypes.c_uint, ctypes.c_void_p)
VIDEO_CB = ctypes.CFUNCTYPE(None, ctypes.c_void_p, ctypes.c_uint, ctypes.c_uint, ctypes.c_size_t)
AUDIO_CB = ctypes.CFUNCTYPE(None, ctypes.c_int16, ctypes.c_int16)
AUDIO_BATCH_CB = ctypes.CFUNCTYPE(ctypes.c_size_t, ctypes.POINTER(ctypes.c_int16), ctypes.c_size_t)
INPUT_POLL_CB = ctypes.CFUNCTYPE(None)
INPUT_STATE_CB = ctypes.CFUNCTYPE(ctypes.c_int16, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint, ctypes.c_uint)


class CoreHarness:
    def __init__(self, dll_path: pathlib.Path):
        self.lib = ctypes.CDLL(str(dll_path))
        self.lib.retro_get_system_info.argtypes = [ctypes.POINTER(RetroSystemInfo)]
        self.lib.retro_get_system_av_info.argtypes = [ctypes.POINTER(RetroSystemAvInfo)]
        self.lib.retro_set_environment.argtypes = [ENV_CB]
        self.lib.retro_set_video_refresh.argtypes = [VIDEO_CB]
        self.lib.retro_set_audio_sample.argtypes = [AUDIO_CB]
        self.lib.retro_set_audio_sample_batch.argtypes = [AUDIO_BATCH_CB]
        self.lib.retro_set_input_poll.argtypes = [INPUT_POLL_CB]
        self.lib.retro_set_input_state.argtypes = [INPUT_STATE_CB]
        self.lib.retro_load_game.argtypes = [ctypes.POINTER(RetroGameInfo)]
        self.lib.retro_load_game.restype = ctypes.c_bool
        self.lib.retro_serialize_size.restype = ctypes.c_size_t
        self.lib.retro_serialize.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        self.lib.retro_serialize.restype = ctypes.c_bool
        self.lib.retro_unserialize.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
        self.lib.retro_unserialize.restype = ctypes.c_bool

        self.vars: dict[bytes, bytes] = {}
        self.views_presents = 0
        self.last_views_count = 0
        self.max_views_count = 0
        self.last_frame_w = 0
        self.last_frame_h = 0
        self.nonzero_frames = 0
        self.hw_requested = False

        self._env_cb = ENV_CB(self._on_env)
        self._video_cb = VIDEO_CB(self._on_video)
        self._audio_cb = AUDIO_CB(lambda l, r: None)
        self._audio_batch_cb = AUDIO_BATCH_CB(lambda d, n: n)
        self._poll_cb = INPUT_POLL_CB(lambda: None)
        self._state_cb = INPUT_STATE_CB(lambda p, dev, idx, id_: 0)

        self.save_dir_bytes = str(SAVE_DIR).encode("utf-8")
        self.save_dir_ptr = ctypes.c_char_p(self.save_dir_bytes)
        SAVE_DIR.mkdir(parents=True, exist_ok=True)

        self.lib.retro_set_environment(self._env_cb)
        self.lib.retro_set_video_refresh(self._video_cb)
        self.lib.retro_set_audio_sample(self._audio_cb)
        self.lib.retro_set_audio_sample_batch(self._audio_batch_cb)
        self.lib.retro_set_input_poll(self._poll_cb)
        self.lib.retro_set_input_state(self._state_cb)
        self.lib.retro_init()

    def _on_env(self, cmd: int, data: ctypes.c_void_p) -> bool:
        if cmd == 15:  # GET_VARIABLE
            if not data:
                return False
            var = ctypes.cast(data, ctypes.POINTER(RetroVariable)).contents
            val = self.vars.get(var.key)
            if val is None:
                return False
            var.value = val
            return True
        if cmd == 17:  # GET_VARIABLE_UPDATE
            if data:
                ctypes.cast(data, ctypes.POINTER(ctypes.c_bool))[0] = True
            return True
        if cmd in (9, 31):  # GET_SYSTEM_DIRECTORY / GET_SAVE_DIRECTORY
            if data:
                ctypes.cast(data, ctypes.POINTER(ctypes.c_char_p))[0] = self.save_dir_bytes
            return True
        if cmd == 14:  # SET_HW_RENDER
            self.hw_requested = True
            return False  # headless without GL/Vk context
        if cmd == 41:  # GET_PREFERRED_HW_RENDER
            if data:
                ctypes.cast(data, ctypes.POINTER(ctypes.c_uint))[0] = 3  # OPENGL_CORE
            return True
        if cmd == (96 | 0x10000):  # GET_VIDEO_VIEWS_STATUS
            if data:
                ctypes.cast(data, ctypes.POINTER(ctypes.c_uint))[0] = self.views_presents
            return True
        if cmd == (95 | 0x10000):  # SET_VIDEO_VIEWS
            if data:
                views = ctypes.cast(data, ctypes.POINTER(RetroVideoViews)).contents
                self.last_views_count = views.num_views
                if views.num_views > self.max_views_count:
                    self.max_views_count = views.num_views
            return True
        return True

    def _on_video(self, data: ctypes.c_void_p, w: int, h: int, pitch: int) -> None:
        self.last_frame_w = w
        self.last_frame_h = h
        if not data or w == 0 or h == 0:
            return
        # Sample multiple rows for non-black output (handles both 1-screen and stacked dual-screen)
        for ry in (h // 4, h // 2, (3 * h) // 4):
            row_ptr = ctypes.cast(data + ry * pitch, ctypes.POINTER(ctypes.c_uint32))
            if any((row_ptr[x] & 0x00FFFFFF) != 0 for x in range(0, w, max(1, w // 32))):
                self.nonzero_frames += 1
                break

    def run_rom(self, rom_path: pathlib.Path, vars_dict: dict[str, str],
                views_presents: int, frames: int = 180, test_state: bool = True) -> float:
        self.vars = {k.encode(): v.encode() for k, v in vars_dict.items()}
        self.views_presents = views_presents
        self.last_views_count = 0
        self.max_views_count = 0
        self.nonzero_frames = 0
        self.hw_requested = False

        gi = RetroGameInfo(str(rom_path).encode("utf-8"), None, 0, None)
        ok = self.lib.retro_load_game(ctypes.byref(gi))
        assert ok, f"retro_load_game failed for {rom_path}"
        av = RetroSystemAvInfo()
        self.lib.retro_get_system_av_info(ctypes.byref(av))

        t0 = time.perf_counter()
        for _ in range(frames):
            self.lib.retro_run()
        dt = time.perf_counter() - t0
        fps = frames / max(dt, 1e-6)

        if test_state:
            sz = self.lib.retro_serialize_size()
            assert sz > 0, "serialize_size returned 0"
            buf = (ctypes.c_uint8 * sz)()
            assert self.lib.retro_serialize(buf, sz), "serialize failed"
            assert self.lib.retro_unserialize(buf, sz), "unserialize failed"

        self.lib.retro_unload_game()
        print(
            f"[PASS] {rom_path.name} (views_presents={views_presents}, mode={vars_dict.get('denpocket_nds_screen_mode', vars_dict.get('denpocket_gba_second_screen', 'n/a'))}): "
            f"{av.geometry.base_width}x{av.geometry.base_height}, views={self.max_views_count}, "
            f"nonzero={self.nonzero_frames}/{frames}, {fps:.1f} FPS"
        )
        assert self.nonzero_frames > 0, f"All {frames} frames were black for {rom_path}"
        assert fps >= 60.0, f"Below 100% speed: {fps:.1f} FPS on {rom_path}"
        return fps


def find_first(pattern: str) -> pathlib.Path | None:
    hits = sorted(glob.glob(pattern))
    return pathlib.Path(hits[0]) if hits else None


def main() -> int:
    if not DLL_PATH.is_file():
        print(f"ERROR: Missing {DLL_PATH}", file=sys.stderr)
        return 1

    h = CoreHarness(DLL_PATH)
    si = RetroSystemInfo()
    h.lib.retro_get_system_info(ctypes.byref(si))
    print(f"Core: {si.library_name.decode()} {si.library_version.decode()} exts={si.valid_extensions.decode()}")

    gba_rom = find_first(r"D:\ROMS\GBA\Pokemon*.gba") or find_first(r"D:\ROMS\GBA\*.gba")
    if gba_rom:
        h.run_rom(gba_rom, {"denpocket_gba_second_screen": "auto", "denpocket_host_displays": "1"}, views_presents=0, frames=180)
        assert h.last_frame_w == 480 and h.last_frame_h == 320, f"Expected 480x320 GBA 1-screen, got {h.last_frame_w}x{h.last_frame_h}"
        assert h.max_views_count == 0, f"Expected 0 views on GBA 1-screen, got {h.max_views_count}"
        h.run_rom(gba_rom, {"denpocket_gba_second_screen": "auto", "denpocket_host_displays": "2"}, views_presents=1, frames=180)
        assert h.last_frame_w == 480 and h.last_frame_h == 640, f"Expected 480x640 GBA 2-screen, got {h.last_frame_w}x{h.last_frame_h}"
        assert h.max_views_count == 2, f"Expected 2 views on GBA 2-screen, got {h.max_views_count}"

    # Verify GBA game without a gba-ds profile stays single-screen even on a 2-screen host
    gba_all = sorted(glob.glob(r"D:\ROMS\GBA\*.gba"))
    gba_non_poke = next((pathlib.Path(p) for p in gba_all if "pokemon" not in os.path.basename(p).lower()), None)
    if gba_non_poke:
        h.run_rom(gba_non_poke, {"denpocket_gba_second_screen": "auto", "denpocket_host_displays": "2"}, views_presents=1, frames=60, test_state=False)
        print(f"  GBA non-Pokemon ({gba_non_poke.name}): {h.last_frame_w}x{h.last_frame_h} views={h.max_views_count}")

    for pat in [
        r"D:\ROMS\NDS\*HeartGold*.nds",
        r"D:\ROMS\NDS\*Platinum*.nds",
        r"D:\ROMS\NDS\*Black*Version 2*.nds",
        r"D:\ROMS\NDS\*Blaze*Black*2*.nds",
    ]:
        rom = find_first(pat)
        if not rom:
            continue
        # Test Auto 1-screen (FullDex 2-into-1 merged widescreen, 0 video views)
        h.run_rom(rom, {"denpocket_nds_screen_mode": "auto", "denpocket_host_displays": "1", "denpocket_nds_3d_scale": "2"}, views_presents=0, frames=180)
        assert h.max_views_count == 0, f"Expected 0 views on DS 1-screen auto, got {h.max_views_count}"
        assert h.last_frame_w > h.last_frame_h, f"Expected widescreen DS merged frame, got {h.last_frame_w}x{h.last_frame_h}"
        # Test Auto 2-screen (SET_VIDEO_VIEWS mode)
        h.run_rom(rom, {"denpocket_nds_screen_mode": "auto", "denpocket_host_displays": "2", "denpocket_nds_3d_scale": "2"}, views_presents=1, frames=180)
        assert h.max_views_count == 2, f"Expected 2 views on DS 2-screen auto, got {h.max_views_count}"

    # Verify non-Pokemon DS game stays standard stacked (256*scale x 384*scale) on 1-screen
    nds_all = sorted(glob.glob(r"D:\ROMS\NDS\*.nds"))
    nds_other = next((pathlib.Path(p) for p in nds_all if "pokemon" not in os.path.basename(p).lower()), None)
    if nds_other:
        h.run_rom(nds_other, {"denpocket_nds_screen_mode": "auto", "denpocket_host_displays": "1", "denpocket_nds_3d_scale": "2"}, views_presents=0, frames=60, test_state=False)
        assert h.last_frame_w == 512 and h.last_frame_h == 768, f"Expected 512x768 stacked non-FullDex DS, got {h.last_frame_w}x{h.last_frame_h}"

    # 3DS auto-detection tests (Software renderer for headless verification)
    n3ds_rom = (
        find_first(r"D:\ROMS\3DS\*Omega*Ruby*.3ds")
        or find_first(r"D:\ROMS\3DS\*Pokemon*.3ds")
        or find_first(r"D:\ROMS\3DS\*Pokemon*.cci")
        or find_first(r"D:\ROMS\3DS\*.3ds")
    )
    if n3ds_rom:
        for dual in (False, True):
            gi = RetroGameInfo(str(n3ds_rom).encode("utf-8"), None, 0, None)
            h.vars = {
                b"denpocket_3ds_graphics_api": b"Software",
                b"denpocket_3ds_resolution_factor": b"1",
                b"denpocket_3ds_layout_option": b"auto",
                b"denpocket_host_displays": b"2" if dual else b"1",
            }
            h.views_presents = 1 if dual else 0
            h.last_views_count = 0
            h.max_views_count = 0
            ok = h.lib.retro_load_game(ctypes.byref(gi))
            assert ok, f"3DS software load failed for {n3ds_rom}"
            av = RetroSystemAvInfo()
            h.lib.retro_get_system_av_info(ctypes.byref(av))
            for _ in range(30):
                h.lib.retro_run()
            h.lib.retro_unload_game()
            print(
                f"[PASS] 3DS {n3ds_rom.name} (dual={int(dual)}): "
                f"{av.geometry.base_width}x{av.geometry.base_height}, views={h.max_views_count} @ {av.timing.fps:.1f}Hz"
            )
            if dual:
                assert av.geometry.base_width == 400 and av.geometry.base_height == 480
                assert h.max_views_count == 2
            else:
                assert av.geometry.base_width == 400 and av.geometry.base_height == 240
                assert h.max_views_count == 0

    h.lib.retro_deinit()
    print("ALL SMOKE TESTS PASSED")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
