#!/usr/bin/env python3

# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import subprocess
import time


def adb_shell(serial, command, capture=False):
    adb_command = ["adb"]
    if serial:
        adb_command.extend(["-s", serial])
    adb_command.extend(["shell", command])
    return subprocess.run(
        adb_command,
        check=True,
        capture_output=capture,
        text=True,
    )


def find_mainui(serial):
    result = adb_shell(serial, "ps", capture=True)
    for line in result.stdout.splitlines():
        if "MainUI" in line:
            return line.split()[0]
    raise RuntimeError("MainUI process not found")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--serial")
    parser.add_argument("--duration", type=int, default=30)
    parser.add_argument("--core", required=True)
    parser.add_argument("--config", required=True)
    parser.add_argument("--content", required=True)
    parser.add_argument("--bootrom", required=True)
    parser.add_argument("--firmware", required=True)
    parser.add_argument("--remote-core", default="/mnt/SDCARD/RetroArch/.retroarch/cores/thumbulator_libretro_benchmark.so")
    parser.add_argument("--remote-content", default="/mnt/SDCARD/RetroArch/.tmp/thumbulator/benchmark-content.py")
    parser.add_argument("--remote-config", default="/mnt/SDCARD/RetroArch/.tmp/thumbulator/benchmark.cfg")
    parser.add_argument("--audio-model", choices=("LLE", "HLE"))
    args = parser.parse_args()
    local_config = args.config

    serial = args.serial
    mainui_pid = find_mainui(serial)
    adb_shell(serial, "kill -STOP " + mainui_pid)
    try:
        adb_shell(serial, "grep -E \"^(State|Pid|Name):\" /proc/" + mainui_pid + "/status")
        adb_shell(serial, "mkdir -p /mnt/SDCARD/RetroArch/.tmp/thumbulator "
                          "/mnt/SDCARD/BIOS/thumby")
        subprocess.run(
            ["adb"] + (["-s", serial] if serial else []) +
            ["push", args.core, args.remote_core],
            check=True,
        )
        subprocess.run(
            ["adb"] + (["-s", serial] if serial else []) +
            ["push", args.content, args.remote_content],
            check=True,
        )
        if local_config:
            subprocess.run(
                ["adb"] + (["-s", serial] if serial else []) +
                ["push", local_config, args.remote_config],
                check=True,
            )
        if args.audio_model:
            option_file = '"/.config/retroarch/config/Thumbulator (Experimental)/Thumbulator (Experimental).opt"'
            adb_shell(
                serial,
                "mkdir -p '/.config/retroarch/config/Thumbulator (Experimental)'; "
                "printf '%s\\n' "
                "'thumbulator_palette = \"Default\"' "
                "'thumbulator_use_parent = \"Disabled\"' "
                "'thumbulator_audio_model = \"" + args.audio_model + "\"' "
                "> " + option_file,
            )
        adb_shell(
            serial,
            "mkdir -p /mnt/SDCARD/RetroArch/.tmp/thumbulator; "
            "echo 'system_directory = \"/mnt/SDCARD/BIOS\"' >> " + args.remote_config,
        )
        subprocess.run(
            ["adb"] + (["-s", serial] if serial else []) +
            ["push", args.bootrom,
             "/mnt/SDCARD/BIOS/thumby/bootrom.bin"],
            check=True,
        )
        subprocess.run(
            ["adb"] + (["-s", serial] if serial else []) +
            ["push", args.firmware,
             "/mnt/SDCARD/BIOS/thumby/ThumbyFirmware.uf2"],
            check=True,
        )

        start = time.monotonic()
        adb_shell(
            serial,
            "cd /mnt/SDCARD/RetroArch; "
            "LD_LIBRARY_PATH=/mnt/SDCARD/App/PyUI/dll-mali:"
            "/mnt/SDCARD/Emu/NDS/lib64_Flip:"
            "/usr/lib/aarch64-linux-gnu:/usr/lib "
            "timeout -k 2 -s TERM " + str(args.duration) +
            " ./ra64.h700 -v -c " + args.remote_config +
            " -L " + args.remote_core +
            " " + args.remote_content,
        )
        elapsed = time.monotonic() - start
        print("elapsed=%.3f seconds" % elapsed)
    finally:
        adb_shell(serial, "kill -CONT " + mainui_pid)
        adb_shell(serial, "grep -E \"^(State|Pid|Name):\" /proc/" + mainui_pid + "/status")


if __name__ == "__main__":
    main()
