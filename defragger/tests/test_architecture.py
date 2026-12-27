#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""High-level architectural contracts for Defragmenter.

Prefer observable public contracts over source-shape assertions. Structural checks
are kept only where the directory/dependency boundary itself is the contract.
"""

from __future__ import annotations

import json
import os
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GUI = ROOT / "gui"
CAP_DEFRAG = 1 << 2


def _read(path: Path) -> str:
    return path.read_text(encoding="utf-8")


def _cmake_source() -> str:
    paths = [ROOT / "CMakeLists.txt", *sorted((ROOT / "cmake").glob("*.cmake"))]
    return "\n".join(_read(path) for path in paths if path.is_file())


def _build_dir() -> Path:
    configured = os.environ.get("DEFRAGMENTER_BUILD_DIR")
    if configured:
        return Path(configured)
    return ROOT / "build"


def _consumer(name: str) -> Path:
    # Production binaries never honour the staging-directory override.
    suffix = "-v2-test" if os.environ.get("IFS_TEST_MODULE_PARENT") else ""
    return _build_dir() / ("defragmenter-" + name + suffix)


def _installed() -> dict[str, dict]:
    payload = json.loads(subprocess.check_output(
        [_consumer("operation-engine"), "--list-installed-modules"], text=True))
    assert payload["schema"] == 1 and payload["authority_available"]
    modules = payload["modules"]
    assert all(m["abi"] == 2 for m in modules)
    result = {m["format_id"]: m for m in modules}
    assert len(result) == len(modules)
    # Use the complete integration catalogue. Only the documentation-only
    # VMFS6 release is optional and it must be visible if present.
    fixture = _read(ROOT / "tests" / "test_media_catalogue_fixture.c")
    wanted = set(re.findall(r'\{"([a-z0-9]+)", "LD_', fixture))
    assert len(wanted) == 44
    assert wanted - {"vmfs6"} <= set(result), sorted(wanted - set(result))
    return result


def _registry_manifest() -> dict[str, object]:
    engine = _consumer("operation-engine")
    assert engine.is_file(), f"native operation engine is unavailable: {engine}"
    completed = subprocess.run(
        [str(engine), "--list-plugins"],
        check=True,
        capture_output=True,
        text=True,
    )
    payload = json.loads(completed.stdout)
    assert isinstance(payload, dict)
    assert payload.get("schema") == 3
    backends = payload.get("backends")
    assert isinstance(backends, list)
    return payload


def _backends_by_id() -> dict[str, dict[str, object]]:
    payload = _registry_manifest()
    result: dict[str, dict[str, object]] = {}
    for entry in payload["backends"]:
        assert isinstance(entry, dict)
        backend_id = entry.get("id")
        assert isinstance(backend_id, str) and backend_id
        assert backend_id not in result, f"duplicate backend id: {backend_id}"
        result[backend_id] = entry
    return result


def _operation_workers(backend: dict[str, object]) -> set[str]:
    operations = backend.get("operations")
    assert isinstance(operations, list)
    workers = {
        operation.get("worker")
        for operation in operations
        if isinstance(operation, dict)
    }
    assert all(isinstance(worker, str) and worker for worker in workers)
    return workers


def test_native_languages_are_declared_at_the_project_boundary() -> None:
    cmake = _read(ROOT / "CMakeLists.txt")
    declaration = re.search(r"project\s*\((?P<body>[^)]*)\)", cmake, re.S)
    assert declaration is not None
    body = declaration.group("body")
    languages = re.search(r"\bLANGUAGES\b(?P<items>.*)", body, re.S)
    assert languages is not None
    tokens = set(re.findall(r"[A-Za-z0-9_+.-]+", languages.group("items")))
    assert {"C", "CXX"} <= tokens


def test_registry_manifest_is_the_capability_authority() -> None:
    backends = _backends_by_id()
    installed = _installed()
    assert set(backends) == set(installed)

    writable = 0
    read_only = 0
    for backend_id, backend in backends.items():
        capabilities = backend.get("capabilities")
        operations = backend.get("operations")
        assert isinstance(capabilities, int)
        assert isinstance(operations, list)

        flags = installed[backend_id]["capabilities"]
        expected = set()
        if flags & 14 == 14:  # plan, execute and verify
            expected.update(("defrag", "growth-defrag"))
        if flags & 16:  # recovery
            expected.add("recover")
        assert {op["name"] for op in operations} == expected, backend_id
        assert len(operations) == len(expected)
        if operations:
            writable += 1
            assert capabilities & CAP_DEFRAG, (
                f"{backend_id} exposes mutation operations without CAP_DEFRAG"
            )
            workers = _operation_workers(backend)
            assert len(workers) == 1, (
                f"{backend_id} operation worker drift: {workers!r}"
            )
        else:
            read_only += 1
            assert not capabilities & CAP_DEFRAG, (
                f"{backend_id} advertises CAP_DEFRAG without operations"
            )

    assert writable > 0
    assert read_only > 0


def test_registry_exposes_mapper_policy_without_hidden_source_lists() -> None:
    backends = _backends_by_id()
    for backend_id, backend in backends.items():
        operations = backend.get("operations")
        mode = backend.get("qualification_mode")
        accepted = backend.get("accepted_map_accuracies")
        accuracy = backend.get("map_accuracy")
        auxiliary = backend.get("map_auxiliary_worker")

        assert mode in {"none", "worker-preflight", "map-or-worker-preflight"}
        assert isinstance(accepted, list) and accepted
        assert all(isinstance(item, str) and item for item in accepted)
        assert len(accepted) == len(set(accepted))
        assert isinstance(accuracy, str) and accuracy
        assert isinstance(auxiliary, str)

        if not operations:
            assert mode == "none", (
                f"read-only backend {backend_id} declares mutation qualification"
            )


def test_filesystem_policy_remains_owned_by_native_packages() -> None:
    # Applications only provide trusted SO loaders and format-neutral services.
    # No source tree of filesystem-specific algorithms may remain in gui/.
    backends = _backends_by_id()
    assert set(backends) == set(_installed())
    dispatcher = _read(ROOT / "native" / "common_v2_worker.h")
    assert "ifs_filesystem_module_find_readonly_v2(" in dispatcher
    assert "ifs_filesystem_module_run(" in dispatcher
    # The registry is dynamic. Legacy worker front ends still present in
    # source must use the shared host even if no longer installed.
    loaders = list((ROOT / "native").glob("*_module_loader.c"))
    assert loaders
    for loader in loaders:
        contents = _read(loader)
        assert "dlopen(" not in contents and "dlsym(" not in contents, loader
        assert ("ifs_v2_worker_dispatch(" in contents or
                "ifs_filesystem_module_run(" in contents), loader
        for group in re.findall(r'formats\[\]\s*=\s*\{([^}]+)\}', contents):
            assert set(re.findall(r'"([^"]+)"', group)) <= set(backends), loader
    filesystem_dir = GUI / "filesystems"
    if filesystem_dir.exists():
        leftover = [
            p for p in filesystem_dir.rglob("*")
            if p.is_file() and p.suffix.lower() in {".c", ".h", ".cpp", ".hpp"}
        ]
        assert not leftover, f"filesystem engines still embedded in Defragmenter: {leftover!r}"
    assert not list(GUI.rglob("plugin.py")), (
        "Retired Python filesystem-control graph must remain absent"
    )
    for obsolete in ("fat12", "fat16", "fat32"):
        assert not (filesystem_dir / obsolete).exists()


def test_desktop_tests_use_public_boundaries_not_private_implementation() -> None:
    source = _read(ROOT / "tests" / "test_desktop_analysis.cpp")
    assert '#include "../native/desktop.cpp"' not in source
    assert "LD_DESKTOP_ANALYSIS_TEST" not in source
    assert "friend struct DesktopAnalysisTest" not in source
    assert "desktop_policy.hpp" in source


def test_module_host_uses_bounded_hardware_identity_refresh() -> None:
    host = _read(ROOT / "native" / "filesystem_module_host.c")
    assert "TARGET_IDENTITY_REFRESH_WRITES = 128" in host
    assert "target_fd_matches_binding(t, target)" in host
    assert "fstat(t->device.fd, &opened)" in host
    assert "opened.st_rdev == t->device.device_number" in host
    assert "out->bytes != t->device.size_bytes" in host
    assert "memcmp(out->identity, t->bound_identity" in host
    assert "t->writes_since_identity_refresh >= TARGET_IDENTITY_REFRESH_WRITES" in host
    assert "if (!r) ++t->writes_since_identity_refresh;" in host
    # Hardware-identity refresh also precedes every write durability barrier.
    sync = host.split("static int target_sync(", 1)[1].split(
        "static int file_exists(", 1
    )[0]
    assert "ld_device_matches_identity(" in sync
    assert "ld_sync_fd(" in sync
    # Do not substitute a naked pathname comparison or remove O_EXCL.
    assert "ld_device_try_open(" in host
    assert "LOCK_EX" in host and "LOCK_NB" in host
    # MMC identity refresh must remain hardware-bound without scanning
    # device aliases at each durability barrier.
    device = _read(ROOT / "src" / "core" / "ld_device.c")
    assert "ld_mmc_cid_from_sysfs" in device
    assert "ld_mmc_identity_from_sysfs" in device
    assert "opened.st_rdev != device->device_number" in device
    assert "ld_fd_size_bytes(device->fd, &actual_bytes)" in device
    assert 'infiltratr_string_starts_with(expected_identity,' in device


def test_media_uses_only_the_generic_common_v2_corpus_host() -> None:
    media = _read(ROOT / "test_media" / "test_media_common_v2.c")
    raw = _read(ROOT / "test_media" / "test_media_raw.c")
    assert "IFS_FS_COMMON_EXPORT_V2" in media
    assert "ifs_filesystem_target_runtime_v2" in media
    assert "volume->format(" in media
    assert "core->create(" in media and "core->write(" in media
    assert "core->read(" in media and "map->map(" in media
    assert "volume->check(" in media and "host->sync_target(" in media
    assert "ldtm_common_v2_fixture(spec,path,create)" in raw
    for retired in ("test_media_v2_wrappers.c", "test_media_fat12_common.c",
                    "test_media_swap_module.c", "test_media_amiga_dispatch.c",
                    "test_media_amiga_mkfs.c"):
        assert not (ROOT / "test_media" / retired).exists()


def test_common_is_a_versioned_dependency_not_copied_source() -> None:
    common = ROOT / "shared" / "infiltratr-common"
    assert common.is_dir()
    expected = subprocess.check_output(
        ["git", "-C", ROOT.parent, "rev-parse", "HEAD:defragger/shared/infiltratr-common"],
        text=True).strip()
    actual = subprocess.check_output(["git", "-C", common, "rev-parse", "HEAD"],
                                     text=True).strip()
    assert expected == actual
    assert _read(common / "VERSION") == subprocess.check_output(
        ["git", "-C", common, "show", expected + ":VERSION"], text=True)

    # One repository-level declaration owns the gitlink. Do not mirror
    # .gitmodules inside the application directory.
    assert not (ROOT / ".gitmodules").exists()
    gitmodules = _read(ROOT.parent / ".gitmodules")
    assert "defragger/shared/infiltratr-common" in gitmodules
    assert "Infiltrator-Projects/Libraries.git" in gitmodules

    cmake = _cmake_source()
    assert "add_subdirectory" in cmake
    assert "InfiltratrCommon::Common" in cmake
    assert not (ROOT / "vendor").exists()


def test_production_control_plane_is_native() -> None:
    architecture = _read(ROOT.parent / "docs" / "ARCHITECTURE.md")
    assert "native/runtime.cpp" in architecture
    assert "single application registry" in architecture

    # The retired Python application/model compatibility graph must stay gone.
    # Python remains valid under tests/ as an independent fixture/driver language,
    # but no Python source belongs inside the production gui/ tree.
    python_product_files = sorted(GUI.rglob("*.py"))
    assert not python_product_files, (
        f"Python application/control code returned: {python_product_files!r}"
    )
    for retired in (
        ROOT / "packaging" / "generated" / "version.py.in",
        ROOT / "tests" / "run_typecheck.sh",
        ROOT / "tests" / "pyrightconfig.json",
        ROOT / "pytest.ini",
        ROOT / "tools" / "update-theme-tokens.py",
    ):
        assert not retired.exists(), f"retired Python compatibility artefact returned: {retired}"


def main() -> None:
    tests = [
        value for name, value in sorted(globals().items())
        if name.startswith("test_") and callable(value)
    ]
    for test in tests:
        test()
    print(f"architecture contracts: {len(tests)} passed")


if __name__ == "__main__":
    main()
