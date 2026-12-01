#!/usr/bin/env python3
"""Android 跨端协同测试：待确认图层隔离、主客户端确认、版本冲突与导出审计。"""

import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BACKEND = ROOT / "build-backend" / "sketchcad_backend.exe"
PORT = int(os.environ.get("SKETCHCAD_ANDROID_COLLAB_PORT", "18088"))
BASE = f"http://127.0.0.1:{PORT}"
SESSION_ID = "session-android-cross-end"
DRAWING_ID = "drawing-1"
ANDROID_CLIENT = "client-android"
ANDROID_USER = "u-editor"
LOG = ROOT / "android" / "build" / "android_collab_backend.log"
failures = []


def check(condition, message):
    print(f"[{'PASS' if condition else 'FAIL'}] {message}")
    if not condition:
        failures.append(message)


def request(method, path, payload=None, token=None):
    data = json.dumps(payload).encode("utf-8") if payload is not None else None
    headers = {"Content-Type": "application/json"}
    if token:
        headers["Authorization"] = "Bearer " + token
    req = urllib.request.Request(BASE + path, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=10) as response:
            return response.status, json.loads(response.read().decode("utf-8"))
    except urllib.error.HTTPError as exc:
        return exc.code, json.loads(exc.read().decode("utf-8"))


def wait_health(timeout=25):
    deadline = time.time() + timeout
    while time.time() < deadline:
        try:
            code, body = request("GET", "/health")
            if code == 200 and body.get("status") == "ok":
                return True
        except Exception:
            pass
        time.sleep(0.3)
    return False


def main():
    if not BACKEND.exists():
        print(f"[FAIL] backend executable missing: {BACKEND}")
        return 1
    LOG.parent.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    env["SKETCHCAD_BACKEND_HOST"] = "127.0.0.1"
    env["SKETCHCAD_BACKEND_PORT"] = str(PORT)
    with LOG.open("w", encoding="utf-8") as log_file:
        backend = subprocess.Popen(
            [str(BACKEND)], cwd=str(ROOT), env=env,
            stdout=log_file, stderr=subprocess.STDOUT,
        )
        try:
            check(wait_health(), "backend ready for android cross-end test")
            code, login = request("POST", "/v1/auth/login",
                                  {"username": "editor", "password": "test-editor"})
            token = login.get("token", "")
            check(code == 200 and bool(token), "android client authenticated")

            code, session = request("POST", "/v1/sessions", {
                "sessionId": SESSION_ID,
                "drawingId": DRAWING_ID,
                "mainClientId": ANDROID_CLIENT,
                "mainUserId": ANDROID_USER,
            }, token)
            base_revision = session.get("revision", 0)
            check(code == 200 and base_revision > 0,
                  "android client joined shared drawing session")

            change = {
                "changeId": "android-change-1",
                "clientId": ANDROID_CLIENT,
                "layerId": "layer-android-1",
                "payloadJson": '{"schemaVersion":1,"engine":"android","deterministic":true,'
                               '"elements":[{"type":"line","specification":"M10X100",'
                               '"x1":0,"y1":0,"x2":10,"y2":0,"layerId":"layer-android-1"}]}',
                "contentHash": "hash-android-1",
                "idempotencyKey": "idem-android-1",
                "expectedRevision": base_revision,
            }
            code, submitted = request(
                "POST", f"/v1/sessions/{SESSION_ID}/changes", {"change": change}, token)
            check(code == 200 and submitted.get("status") == "ok",
                  "android modification submitted as pending change")

            code, pending = request("GET", f"/v1/sessions/{SESSION_ID}/changes", token=token)
            ids = [item.get("changeId") for item in pending.get("changes", [])]
            check("android-change-1" in ids,
                  "pending layer visible with android source identity")

            code, current = request("GET", f"/v1/sessions/{SESSION_ID}", token=token)
            check(current.get("revision") == base_revision,
                  "pending change did not enter formal drawing before confirmation")

            stale = dict(change)
            stale.update({"changeId": "android-stale", "idempotencyKey": "idem-android-stale",
                          "expectedRevision": base_revision + 5})
            code, conflict = request("POST", f"/v1/sessions/{SESSION_ID}/changes",
                                     {"change": stale}, token)
            check(code == 200 and conflict.get("code") == 4,
                  "stale expectedRevision rejected with Conflict(4)")

            code, denied = request(
                "POST", f"/v1/sessions/{SESSION_ID}/changes/android-change-1/confirm",
                {"clientId": "client-web-nonmain"}, token)
            check(code == 200 and denied.get("code") == 3,
                  "non-main client cannot confirm pending change")

            code, confirmed = request(
                "POST", f"/v1/sessions/{SESSION_ID}/changes/android-change-1/confirm",
                {"clientId": ANDROID_CLIENT}, token)
            check(code == 200 and confirmed.get("status") == "ok",
                  "main client confirmed pending change")

            code, after = request("GET", f"/v1/sessions/{SESSION_ID}", token=token)
            check(after.get("revision") == base_revision + 1,
                  "formal revision advanced after confirmation")

            code, version = request(
                "GET", f"/v1/documents/{DRAWING_ID}/versions?revision={base_revision + 1}",
                token=token)
            geometry = version.get("geometryJson", "")
            check("android" in geometry and "M10X100" in geometry,
                  "confirmed geometry keeps android semantics and dimensions")

            destination = str(ROOT / "android" / "build" / "android-export.json")
            code, exported = request("POST", "/v1/export", {
                "sessionId": SESSION_ID,
                "drawingId": DRAWING_ID,
                "revision": base_revision + 1,
                "format": 0,
                "destination": destination,
            }, token)
            check(code == 200 and exported.get("status") == "ok",
                  "formal version exported for android with server audit")

            code, audit = request("GET", f"/v1/sessions/{SESSION_ID}/audit", token=token)
            check(code == 200 and audit.get("count", 0) >= 3,
                  "audit records confirm/reject/export trail")

            if failures:
                print(f"[FAIL] android cross-end collab failures={len(failures)}")
                return 1
            print("[PASS] android cross-end collab completed")
            return 0
        finally:
            backend.terminate()
            try:
                backend.wait(timeout=5)
            except subprocess.TimeoutExpired:
                backend.kill()
                backend.wait(timeout=5)


if __name__ == "__main__":
    sys.exit(main())
