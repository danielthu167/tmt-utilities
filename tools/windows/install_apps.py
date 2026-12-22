#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
"""Build, test and install the prod TMT apps on Windows, then start them again.

Usage: python tools/windows/install_apps.py [--product <id>]... [--allow-unreleased] [--no-start]

The Windows counterpart of the macOS release install: for each product (default: every
Windows product) it configures a prod build in build-win-prod-<id> (MSVC + Ninja from the
newest Visual Studio, found with vswhere), builds it, runs ctest once, closes the running copy
(WM_CLOSE to its hidden host window, so it quits cleanly), runs `cmake --install` into
%LOCALAPPDATA%\\Programs\\TMT Utilities and starts it again. As on macOS, only the Hub and the
apps that were running before are started; the others start at the next sign-in when their
"Launch at startup" is on (each app sets it on first run from the Hub defaults, which match
resources/macos/AppDefaults.plist), or from the Hub's Start All.

Prod is released code: the script refuses unless the tree is a clean `main`, or
--allow-unreleased is given. Missing .ico files are generated with make_app_icon.py.
"""
import ctypes
import ctypes.wintypes as wt
import os
import re
import shutil
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
HOST_CLASS = "TMTUtilitiesTrayWindow"   # app/windows/HostWindow.h
WM_CLOSE = 0x0010


def fail(message):
    print("error: " + message, file=sys.stderr)
    sys.exit(1)


def git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True).stdout.strip()


def windows_products():
    text = open(os.path.join(ROOT, "cmake", "windows_products.cmake"), encoding="utf-8").read()
    match = re.search(r"set\(TMT_WINDOWS_PRODUCTS ([^)]*)\)", text)
    if not match:
        fail("TMT_WINDOWS_PRODUCTS not found in cmake/windows_products.cmake")
    found = match.group(1).split()
    # The Hub first: it is the one that lists the others.
    return ["hub"] + [p for p in found if p != "hub"]


def msvc_env():
    """The environment of vcvars64.bat from the newest Visual Studio with C++ tools."""
    vswhere = os.path.join(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)"),
                           "Microsoft Visual Studio", "Installer", "vswhere.exe")
    if not os.path.exists(vswhere):
        fail("vswhere.exe not found: install Visual Studio 2022 with 'Desktop development with C++'")
    vs = subprocess.run([vswhere, "-latest", "-products", "*", "-requires",
                         "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property",
                         "installationPath"], capture_output=True, text=True).stdout.strip()
    vcvars = os.path.join(vs, "VC", "Auxiliary", "Build", "vcvars64.bat")
    if not vs or not os.path.exists(vcvars):
        fail("no Visual Studio with the C++ x64 tools found")
    out = subprocess.run('call "%s" >nul && set' % vcvars, shell=True, capture_output=True, text=True).stdout
    env = {}
    for line in out.splitlines():
        if "=" in line:
            key, value = line.split("=", 1)
            env[key.upper() if key.upper() == "PATH" else key] = value
    cmake_bin = os.path.join(vs, "Common7", "IDE", "CommonExtensions", "Microsoft", "CMake", "CMake", "bin")
    if os.path.isdir(cmake_bin):
        env["PATH"] = cmake_bin + os.pathsep + env.get("PATH", "")
    return env


def run(cmd, env):
    print("+ " + " ".join(cmd), flush=True)
    # CreateProcess searches this process's PATH, not env's: resolve the tool first.
    exe = shutil.which(cmd[0], path=env.get("PATH"))
    if not exe:
        fail(cmd[0] + " not found (Visual Studio CMake/Ninja missing?)")
    if subprocess.run([exe] + cmd[1:], cwd=ROOT, env=env).returncode != 0:
        fail("command failed: " + " ".join(cmd))


def ensure_icon(product):
    path = os.path.join(ROOT, "assets", "icons", "windows", product, "app.ico")
    art = os.path.join(ROOT, "assets", "brand", "images", product, "tmt-%s-logo.png" % product)
    hub_ico = os.path.join(ROOT, "assets", "icons", "windows", "hub", "app.ico")
    script = os.path.join(ROOT, "tools", "brand", "make_app_icon.py")
    if not os.path.exists(hub_ico):
        subprocess.run([sys.executable, script, "--windows"], cwd=ROOT, check=True)
    if product != "hub" and os.path.exists(art) and not os.path.exists(path):
        subprocess.run([sys.executable, script, "--windows", "--module", product], cwd=ROOT, check=True)


def built_exe(build_dir):
    folder = os.path.join(build_dir, "app", "windows")
    exes = [f for f in os.listdir(folder) if f.lower().endswith(".exe")]
    if len(exes) != 1:
        fail("expected one exe in " + folder)
    return exes[0]


user32 = ctypes.WinDLL("user32", use_last_error=True)
user32.FindWindowW.restype = wt.HWND
user32.FindWindowW.argtypes = [wt.LPCWSTR, wt.LPCWSTR]
user32.PostMessageW.argtypes = [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]


def host_window(app_name):
    return user32.FindWindowW(HOST_CLASS, app_name)


def close_app(app_name):
    """Asks a running app to quit; True when it was running."""
    hwnd = host_window(app_name)
    if not hwnd:
        return False
    user32.PostMessageW(hwnd, WM_CLOSE, 0, 0)
    for _ in range(100):
        if not host_window(app_name):
            time.sleep(0.3)   # let the process release its exe
            return True
        time.sleep(0.1)
    fail(app_name + " did not quit; close it from its tray menu and run again")


def main(argv):
    products, allow_unreleased, start = [], False, True
    i = 0
    while i < len(argv):
        if argv[i] == "--product" and i + 1 < len(argv):
            products.append(argv[i + 1])
            i += 2
        elif argv[i] == "--allow-unreleased":
            allow_unreleased = True
            i += 1
        elif argv[i] == "--no-start":
            start = False
            i += 1
        else:
            fail("usage: install_apps.py [--product <id>]... [--allow-unreleased] [--no-start]")
    known = windows_products()
    for p in products:
        if p not in known:
            fail("unknown product %s (known: %s)" % (p, " ".join(known)))
    products = [p for p in known if p in products] if products else known

    branch, dirty = git("rev-parse", "--abbrev-ref", "HEAD"), git("status", "--porcelain")
    if (branch != "main" or dirty) and not allow_unreleased:
        fail("prod installs released code: check out a clean main, or pass --allow-unreleased")
    if branch != "main" or dirty:
        print("warning: installing prod from '%s'%s (not released)" % (branch, ", with local changes" if dirty else ""))

    env = msvc_env()
    install_dir = os.path.join(os.environ["LOCALAPPDATA"], "Programs", "TMT Utilities")
    built = []
    for p in products:
        ensure_icon(p)
        build = os.path.join(ROOT, "build-win-prod-" + p)
        run(["cmake", "-S", ".", "-B", build, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
             "-DTMT_RELEASE_CHANNEL=prod", "-DTMT_PRODUCT=" + p], env)
        run(["cmake", "--build", build], env)
        built.append((p, build, built_exe(build)))
    run(["ctest", "--test-dir", built[0][1], "--output-on-failure"], env)

    to_start = []
    for p, build, exe in built:
        name = exe[:-4]
        was_running = close_app(name)
        run(["cmake", "--install", build], env)
        if p == "hub" or was_running:
            to_start.append((exe, "hub" if p == "hub" else "was running"))
    if start:
        for exe, reason in to_start:
            os.startfile(os.path.join(install_dir, exe))
            print("started %s (%s)" % (exe, reason), flush=True)
    print("installed %d app(s) in %s" % (len(built), install_dir))


if __name__ == "__main__":
    if os.name != "nt":
        fail("Windows only")
    main(sys.argv[1:])
