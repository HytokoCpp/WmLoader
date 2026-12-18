#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Hytoko_cpp
# SPDX-License-Identifier: PolyForm-Strict-1.0.0
"""Печатает window id самого крупного окна процесса (для `screencapture -x -l<id>`).

Зачем: снимать окно игры, а не весь рабочий стол — на машине открыты чужие окна,
и полный скриншот утащил бы их в артефакты прогона. Работает без pyobjc: только
ctypes и системные CoreGraphics/CoreFoundation.

    window-id.py <pid> [подстрока в заголовке]

Код возврата 1 — окно не найдено (тогда run.sh пишет в лог ограничение и живёт дальше).
"""

import ctypes
import ctypes.util
import sys

K_ON_SCREEN_ONLY = 1
K_EXCLUDE_DESKTOP = 16
K_NULL = 0
K_CFSTRING_ENCODING_UTF8 = 0x08000100
K_CFNUMBER_DOUBLE = 13

CG = ctypes.cdll.LoadLibrary(ctypes.util.find_library("CoreGraphics"))
CF = ctypes.cdll.LoadLibrary(ctypes.util.find_library("CoreFoundation"))

CG.CGWindowListCopyWindowInfo.restype = ctypes.c_void_p
CG.CGWindowListCopyWindowInfo.argtypes = [ctypes.c_uint32, ctypes.c_uint32]
CF.CFArrayGetCount.restype = ctypes.c_long
CF.CFArrayGetCount.argtypes = [ctypes.c_void_p]
CF.CFArrayGetValueAtIndex.restype = ctypes.c_void_p
CF.CFArrayGetValueAtIndex.argtypes = [ctypes.c_void_p, ctypes.c_long]
CF.CFDictionaryGetValue.restype = ctypes.c_void_p
CF.CFDictionaryGetValue.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
CF.CFStringCreateWithCString.restype = ctypes.c_void_p
CF.CFStringCreateWithCString.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_uint32]
CF.CFNumberGetValue.restype = ctypes.c_bool
CF.CFNumberGetValue.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_void_p]
CF.CFStringGetCString.restype = ctypes.c_bool
CF.CFStringGetCString.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_long, ctypes.c_uint32]
CF.CFRelease.argtypes = [ctypes.c_void_p]


class CGRect(ctypes.Structure):
    _fields_ = [("x", ctypes.c_double), ("y", ctypes.c_double),
                ("w", ctypes.c_double), ("h", ctypes.c_double)]


CG.CGRectMakeWithDictionaryRepresentation.restype = ctypes.c_bool
CG.CGRectMakeWithDictionaryRepresentation.argtypes = [
    ctypes.c_void_p, ctypes.POINTER(CGRect)]


class Key:
    """CFString-ключ, создаётся один раз и живёт до конца процесса."""

    def __init__(self, name):
        self.ref = CF.CFStringCreateWithCString(None, name.encode(), K_CFSTRING_ENCODING_UTF8)


def number(entry, key):
    ref = CF.CFDictionaryGetValue(entry, key.ref)
    if not ref:
        return None
    out = ctypes.c_double()
    if not CF.CFNumberGetValue(ref, K_CFNUMBER_DOUBLE, ctypes.byref(out)):
        return None
    return out.value


def text(entry, key):
    ref = CF.CFDictionaryGetValue(entry, key.ref)
    if not ref:
        return ""
    buf = ctypes.create_string_buffer(2048)
    if not CF.CFStringGetCString(ref, buf, len(buf), K_CFSTRING_ENCODING_UTF8):
        return ""
    return buf.value.decode("utf-8", "replace")


def main():
    if len(sys.argv) < 2:
        print("usage: window-id.py <pid> [title-substring]", file=sys.stderr)
        return 2
    pid = int(sys.argv[1])
    needle = sys.argv[2].lower() if len(sys.argv) > 2 else None

    pid_key = Key("kCGWindowOwnerPID")
    layer_key = Key("kCGWindowLayer")
    number_key = Key("kCGWindowNumber")
    bounds_key = Key("kCGWindowBounds")
    name_key = Key("kCGWindowName")

    listing = CG.CGWindowListCopyWindowInfo(K_ON_SCREEN_ONLY | K_EXCLUDE_DESKTOP, K_NULL)
    if not listing:
        return 1
    try:
        best = None
        for i in range(CF.CFArrayGetCount(listing)):
            entry = CF.CFArrayGetValueAtIndex(listing, i)
            if entry is None or number(entry, pid_key) != pid:
                continue
            if number(entry, layer_key) not in (0, None):
                continue
            title = text(entry, name_key)
            if needle is not None and needle not in title.lower():
                continue
            rect = CGRect()
            bounds = CF.CFDictionaryGetValue(entry, bounds_key.ref)
            if not bounds or not CG.CGRectMakeWithDictionaryRepresentation(bounds, ctypes.byref(rect)):
                continue
            wid = number(entry, number_key)
            if wid is None:
                continue
            area = rect.w * rect.h
            if best is None or area > best[0]:
                best = (area, int(wid), title)
    finally:
        CF.CFRelease(listing)
    if best is None:
        return 1
    print(best[1])
    return 0


if __name__ == "__main__":
    sys.exit(main())
