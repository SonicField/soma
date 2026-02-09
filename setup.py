from setuptools import setup, Extension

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

setup(
    name="soma",
    version="0.1.0",
    description="SOMA language lexer and parser",
    ext_modules=[soma_c_ext],
)
