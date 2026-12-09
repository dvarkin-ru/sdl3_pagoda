#!/usr/bin/env python3
"""Compile GLSL -> SPIR-V and embed the binaries as C headers.

Usage: ./gen_shaders.py
Produces shaders/vert_spv.inc and shaders/frag_spv.inc with the arrays
`shaders_vert_spv` / `shaders_frag_spv` (and matching `_len` counters) that
main.c includes.
"""
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SHADERS = HERE


def compile_spv(src, dst):
    subprocess.run(
        ["glslc", "-fentry-point=main", "--target-env=vulkan", "-O",
         src, "-o", dst],
        check=True,
    )


def emit_inc(spv_path, inc_path, array_name):
    with open(spv_path, "rb") as f:
        data = f.read()
    hex_bytes = "".join("0x%02x, " % b for b in data)
    with open(inc_path, "w") as f:
        f.write("unsigned char %s[] = {\n" % array_name)
        f.write(hex_bytes + "};\n")
        f.write("unsigned int %s_len = %d;\n" % (array_name, len(data)))
    print("wrote %s (%d bytes)" % (inc_path, len(data)))


def main():
    vert = os.path.join(SHADERS, "vert.vert")
    frag = os.path.join(SHADERS, "frag.frag")
    vert_spv = os.path.join(SHADERS, "vert.spv")
    frag_spv = os.path.join(SHADERS, "frag.spv")

    compile_spv(vert, vert_spv)
    compile_spv(frag, frag_spv)

    emit_inc(vert_spv, os.path.join(SHADERS, "vert_spv.inc"), "shaders_vert_spv")
    emit_inc(frag_spv, os.path.join(SHADERS, "frag_spv.inc"), "shaders_frag_spv")


if __name__ == "__main__":
    sys.exit(main())