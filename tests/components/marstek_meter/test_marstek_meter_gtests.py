"""Pytest wrapper around the marstek_meter host gtests.

Builds and runs them with cmake. They skip (not fail) without cmake and a C++
compiler on PATH.
"""

from __future__ import annotations

import os
import shutil
import subprocess
from pathlib import Path

import pytest

HERE = Path(__file__).parent

pytestmark = pytest.mark.skipif(
    not (shutil.which("cmake") and (shutil.which("g++") or shutil.which("clang++"))),
    reason="cmake and a C++ compiler are required for the marstek_meter host gtests",
)

# A host gtest is milliseconds of work; a minute means it hung.
GTEST_TIMEOUT_S = 60

HOST_GTESTS = ["host_reader_test"]


@pytest.fixture(scope="module")
def cmake_build(tmp_path_factory: pytest.TempPathFactory) -> Path:
    build_dir = tmp_path_factory.mktemp("marstek_meter_host_build")
    configure = ["cmake", "-S", str(HERE), "-B", str(build_dir)]
    configure.append("-DCMAKE_BUILD_TYPE=Release")
    # A local googletest checkout, for where the release tarball can't be
    # fetched (a TLS-intercepting proxy answers it with 403).
    if local := os.environ.get("FETCHCONTENT_SOURCE_DIR_GOOGLETEST"):
        configure.append(f"-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST={local}")
    subprocess.run(configure, check=True)
    subprocess.run(["cmake", "--build", str(build_dir), "--parallel"], check=True)
    return build_dir


@pytest.mark.parametrize("binary", HOST_GTESTS)
def test_host_gtest(cmake_build: Path, binary: str) -> None:
    """Run one gtest binary. Every target CMake builds needs a row here."""
    subprocess.run([str(cmake_build / binary)], check=True, timeout=GTEST_TIMEOUT_S)


def test_every_built_gtest_is_listed(cmake_build: Path) -> None:
    """A target added to CMakeLists but not above would be built and never run."""
    built = {path.name for path in cmake_build.glob("host_*_test") if path.is_file()}
    assert built == set(HOST_GTESTS)
