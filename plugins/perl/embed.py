#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""A text file as a C string: embed.py OUT IN NAME"""
import sys

out, source, name = sys.argv[1:]
data = open(source, "rb").read() + b"\0"
with open(out, "w") as f:
    f.write(f"static const char {name}[] = {{\n")
    for i in range(0, len(data), 24):
        f.write(",".join(str(b if b < 128 else b - 256) for b in data[i:i + 24]) + ",\n")
    f.write("};\n")
