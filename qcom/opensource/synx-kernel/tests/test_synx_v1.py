#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Fresh host-only exact-source Synx v1 contract witnesses, never a device test.

Kernel allocation/locks/refcounts/workqueues/dma_fence/RPMSG are explicit checked
host boundaries. Function bodies and API/private/UAPI declarations are bound to
the production files by line and SHA-256; they are not rewritten. Real kernel
ABI/CRC/BTF is checked separately by build-synx.py. These deterministic tests
cannot establish scheduler/RCU/rpmsg/firmware correctness or camera frame success.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT.parents[3]
REVIEW = BASE / "android_kernel_xiaomi_liuqin-6.6/dist/host-v68-eva-review-20261126-01"
CLANG = BASE / "toolchains/clang-r510928/bin/clang"
RECORD = {"source_sha256": {}, "production_functions": [], "production_headers": [],
          "production_function_bodies_rewritten": False, "hardware_executed": False,
          "old_tests_replayed": False, "passed_cases": [], "negative_controls": [],
          "boundaries": ["allocation and deterministic failure injection", "checked mutex/spinlock/kref/bitmap",
                         "FIFO workqueue", "checked DMA fence reference/status/callback/wait boundary",
                         "RPMSG send return boundary; no physical IPC"],
          "limitations": ["Host test doubles are not real kernel execution or concurrency proof",
                          "No tablet tests, live binding, firmware or camera frame execution",
                          "DMA fence/RPMSG implementation correctness is outside these unit witnesses"]}


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


def load(path):
    raw = path.read_bytes()
    RECORD["source_sha256"][str(path)] = digest(raw)
    return raw.decode()


def function(path, signature, *, record=True):
    text = load(path)
    match = re.search(r"(?m)^" + re.escape(signature), text)
    if not match:
        raise ValueError("function not found: " + signature)
    start = match.start()
    body = text.index("{", start)
    depth, end = 1, body + 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    result = text[start:end] + "\n"
    line = text[:start].count("\n") + 1
    if record:
        RECORD["production_functions"].append({"path": str(path), "signature": signature,
                                                "line": line, "sha256": digest(result.encode())})
    return "\n#line " + str(line) + " " + json.dumps(str(path), ensure_ascii=False) + "\n" + result


def header(name):
    path = ROOT / name
    text = load(path)
    RECORD["production_headers"].append({"path": str(path), "sha256": digest(text.encode()),
                                         "only_include_directives_removed": True})
    return re.sub(r"^#include[^\n]*\n", "", text, flags=re.M)


SYNX_FUNCTIONS = [
    "void synx_external_callback(", "bool synx_fence_enable_signaling(", "const char *synx_fence_driver_name(",
    "void synx_fence_release(", "struct dma_fence *synx_get_fence(", "int synx_create(",
    "int synx_signal_core(", "static void synx_ipc_signal(", "int synx_signal_global(",
    "void synx_fence_signal_work(", "void synx_fence_callback(", "int synx_signal_fence(",
    "static int synx_signal_handler(", "int synx_signal(", "static int synx_match_payload(",
    "int synx_register_callback(", "int synx_deregister_callback(", "int synx_release(", "int synx_wait(",
    "int synx_bind(", "int synx_get_status(", "int synx_addrefcount(", "int synx_import(", "int synx_export(",
    "int synx_initialize(", "int synx_uninitialize(", "int synx_ipc_callback("]
UTIL_FUNCTIONS = [
    "int synx_util_init_coredata(", "static void synx_util_destroy_coredata(", "void synx_util_get_object(",
    "void synx_util_put_object(", "void synx_util_object_destroy(", "long synx_util_get_free_handle(",
    "int synx_util_init_handle(", "int synx_util_activate(", "static u32 __fence_state(",
    "static u32 __fence_group_state(", "u32 synx_util_get_object_status(", "u32 synx_util_get_object_status_locked(",
    "struct synx_handle_coredata *synx_util_acquire_handle(", "int synx_util_update_handle(",
    "static void synx_util_destroy_handle(", "void synx_util_destroy_import_handle(",
    "void synx_util_destroy_internal_handle(", "void synx_util_release_handle(", "struct bind_operations *synx_util_get_bind_ops(",
    "int synx_util_alloc_cb_entry(", "int synx_util_clear_cb_entry(", "void synx_util_default_user_callback(",
    "void synx_util_callback_dispatch(", "void synx_util_cb_dispatch(",
    "struct synx_coredata *synx_util_import_object(", "static int synx_util_export_internal(",
    "static int synx_util_export_external(", "int synx_util_export_global(", "int synx_util_export_local(",
    "struct synx_client *synx_get_client(", "void synx_client_cleanup(", "static void synx_client_destroy(",
    "void synx_put_client(", "int synx_util_init_table(", "int synx_util_save_data(",
    "struct hash_key_data *synx_util_retrieve_data(", "struct synx_coredata *synx_util_find_camera_object(",
    "void synx_util_clear_tables("]
CASES = ["session-validation", "handle-validation", "export-key", "wrong-key", "stale-import", "zero-key",
         "unexported-import", "import-once", "import-pending-release", "cross-client-sharing",
         "create-allocation-failure", "import-handle-exhaustion", "wait-timeout", "wait-negative",
         "wait-success", "wait-error", "wait-cancel", "signal-invalid", "signal-already",
         "signal-callback", "cancel-callback", "cancel-no-callback", "cancel-invalid",
         "fence-get-reference", "external-dma-callback", "global-ipc-failure", "global-allocation-failure",
         "ipc-invalid-status", "duplicate-uninitialize", "cleanup-outstanding", "callback-release-reclaims"]


def compile_unit(work, name, source):
    directory = work / name
    directory.mkdir()
    path, binary = directory / "production.c", directory / "production"
    path.write_text(source)
    command = [str(CLANG), "-std=gnu11", "-g", "-O1", "-Wall", "-Werror",
               "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer",
               "-fno-pie", "-no-pie", str(path), "-o", str(binary)]
    result = subprocess.run(command, capture_output=True, timeout=90)
    (directory / "compile.stdout").write_bytes(result.stdout)
    (directory / "compile.stderr").write_bytes(result.stderr)
    RECORD.setdefault("translation_units", []).append({"path": str(path), "sha256": digest(source.encode()),
                                                       "command": command, "returncode": result.returncode})
    if result.returncode:
        raise AssertionError(result.stderr.decode())
    return binary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag", required=True)
    args = parser.parse_args()
    if not re.fullmatch(r"synx-fixture[0-9]{2,3}", args.tag):
        raise ValueError("fresh tag required")
    work = REVIEW / "persistent-artifacts" / args.tag
    work.mkdir(exist_ok=False)
    try:
        source = load(ROOT / "tests/host-boundaries.h")
        source += header("include/uapi/media/synx.h") + header("synx_api.h")
        source += header("synx_private.h") + header("synx_util.h")
        source += "\nstruct synx_device *synx_dev;\n"
        source += "static DECLARE_HASHTABLE(synx_global_key_tbl, 8);\nstatic DECLARE_HASHTABLE(synx_camera_id_tbl, 8);\n"
        source += "spinlock_t camera_tbl_lock, global_tbl_lock;\n"
        source += "void synx_external_callback(s32,int,void *);\n"
        source += "static struct dma_fence_ops synx_fence_ops;\n"
        source += "static void synx_ipc_signal_handler(struct work_struct *);\n"
        prefix = source
        util_bodies = {f: function(ROOT / "synx_util.c", f) for f in UTIL_FUNCTIONS}
        synx_bodies = {f: function(ROOT / "synx.c", f) for f in SYNX_FUNCTIONS}
        source += "".join(util_bodies.values())
        source += "".join(synx_bodies.values())
        suffix = ""
        suffix += function(ROOT / "synx.c", "static void synx_ipc_signal_handler(")
        suffix += "\nstatic struct dma_fence_ops synx_fence_ops = { .wait=dma_fence_default_wait, .enable_signaling=synx_fence_enable_signaling, .get_driver_name=synx_fence_driver_name, .get_timeline_name=synx_fence_driver_name, .release=synx_fence_release };\n"
        suffix += load(ROOT / "tests/host-cases.c")
        source += suffix
        binary = compile_unit(work, "contracts", source)
        for case in CASES:
            result = subprocess.run([str(binary), case], capture_output=True, timeout=15,
                                    env={**os.environ, "ASAN_OPTIONS": "detect_leaks=1:abort_on_error=1"})
            (binary.parent / (case + ".stdout")).write_bytes(result.stdout)
            (binary.parent / (case + ".stderr")).write_bytes(result.stderr)
            if result.returncode or result.stdout.strip() != b"ok":
                raise AssertionError(case + ": " + result.stderr.decode())
            RECORD["passed_cases"].append(case)
        # The durable pre-port snapshots, not edited production, are controls.
        stock = REVIEW / "before/synx-stock"
        for name, filename, signature, case, marker in [
                ("stock-auth", "synx_util.c", "struct synx_coredata *synx_util_import_object(", "wrong-key", "import_key(h,k)==-EINVAL"),
                ("stock-stale", "synx_util.c", "struct synx_coredata *synx_util_import_object(", "stale-import", "import_key(h,k)==-EINVAL"),
                ("stock-wait", "synx.c", "int synx_wait(", "wait-negative", "synx_wait(producer,handle,100)==-EINTR"),
                ("stock-release", "synx.c", "int synx_release(", "handle-validation", "synx_release(producer,handle ^ 0x100)==-EINVAL")]:
            u, s = dict(util_bodies), dict(synx_bodies)
            (u if filename == "synx_util.c" else s)[signature] = function(stock / filename, signature, record=False)
            control = compile_unit(work, name, prefix + "".join(u.values()) + "".join(s.values()) + suffix)
            result = subprocess.run([str(control), case], capture_output=True, timeout=15,
                                    env={**os.environ, "ASAN_OPTIONS": "detect_leaks=1:abort_on_error=1"})
            (control.parent / "control.stdout").write_bytes(result.stdout)
            (control.parent / "control.stderr").write_bytes(result.stderr)
            witnessed = result.returncode != 0 and marker in result.stderr.decode(errors="replace")
            RECORD["negative_controls"].append({"name": name, "case": case, "historical_source": str(stock / filename),
                                                  "historical_signature": signature, "expected_failure_observed": witnessed,
                                                  "returncode": result.returncode, "stderr_sha256": digest(result.stderr)})
            if not witnessed:
                raise AssertionError(name + ": historical defect not witnessed")
        rpmsg_source = load(ROOT / "tests/rpmsg-boundaries.h")
        rpmsg_source += header("qcom_ipc_lite.h")
        rpmsg_source += "\nstatic struct ipc_lite_channel channel_info;\nstatic struct mutex ipc_channel_lock, ipc_client_lock;\nstatic int ipc_callback_srcu;\nstatic struct ipc_lite_client *ipc_client;\n"
        rpmsg_source += "".join(function(ROOT / "qcom_ipc_lite.c", f) for f in [
            "int ipc_lite_register_client(", "int ipc_lite_unregister_client(", "int ipc_lite_msg_send(",
            "static int ipc_lite_rpmsg_callback(", "static int ipc_lite_rpmsg_probe(", "static void ipc_lite_rpmsg_remove("])
        rpmsg_source += load(ROOT / "tests/rpmsg-cases.c")
        rpmsg_binary = compile_unit(work, "rpmsg", rpmsg_source)
        for case in ["unbound", "destination", "send-errno", "try-send", "remove", "callback-register",
                     "callback-length", "callback-unaligned", "callback-errno", "unregister-auth", "unregister-quiesce"]:
            result = subprocess.run([str(rpmsg_binary), case], capture_output=True, timeout=15,
                                    env={**os.environ, "ASAN_OPTIONS": "detect_leaks=1:abort_on_error=1"})
            (rpmsg_binary.parent / (case + ".stdout")).write_bytes(result.stdout)
            (rpmsg_binary.parent / (case + ".stderr")).write_bytes(result.stderr)
            if result.returncode or result.stdout.strip() != b"ok":
                raise AssertionError(case + ": " + result.stderr.decode())
            RECORD["passed_cases"].append("rpmsg-" + case)
        RECORD["status"] = "passed_host_synx_contracts"
    except BaseException as error:
        RECORD["status"] = "failed_host_synx_contracts"
        RECORD["error"] = repr(error)
        raise
    finally:
        RECORD["test_script_sha256"] = digest(Path(__file__).read_bytes())
        (work / "report.json").write_text(json.dumps(RECORD, ensure_ascii=False, indent=2) + "\n")
        print(json.dumps({"path": str(work / "report.json"), "status": RECORD["status"],
                          "passed_cases": len(RECORD["passed_cases"]), "bound_functions": len(RECORD["production_functions"])}, indent=2))


if __name__ == "__main__":
    main()
