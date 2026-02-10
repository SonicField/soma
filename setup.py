import os
from setuptools import setup, Extension

# right-foot: inline caches for CPython slow paths (sibling project)
RIGHT_FOOT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                              "..", "right-foot", "right_foot")

soma_c_ext = Extension(
    "soma_c",
    sources=[
        "soma_c/module.c",
        "soma_c/lexer.c",
        "soma_c/parser.c",
        "soma_c/token.c",
        "soma_c/token_kind.c",
    ],
    include_dirs=["soma_c"],
    extra_compile_args=["-O3", "-Wall", "-Wextra"],
)

soma_c_vm_ext = Extension(
    "soma_c_vm",
    sources=[
        "soma_c_vm/module.c",
        "soma_c_vm/helpers.c",
        "soma_c_vm/cell.c",
        "soma_c_vm/store.c",
        "soma_c_vm/register.c",
        "soma_c_vm/runnode.c",
        "soma_c_vm/block.c",
        "soma_c_vm/dispatch.c",
        "soma_c_vm/compile.c",
        "soma_c_vm/cvmbase.c",
        "soma_c_vm/cbuiltin.c",
    ],
    include_dirs=["soma_c_vm", RIGHT_FOOT_DIR],
    extra_compile_args=["-O3", "-Wall", "-Wextra"],
)

setup(
    name="soma",
    version="0.1.0",
    description="SOMA language lexer and parser",
    ext_modules=[soma_c_ext, soma_c_vm_ext],
)
