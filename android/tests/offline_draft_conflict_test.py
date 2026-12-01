#!/usr/bin/env python3
"""P9-08 离线草稿冲突测试：草稿不自动覆盖正式图纸，冲突后显式重试。

模拟 Android 本地草稿以 baseRevision 提交，服务端版本前进后必须返回 Conflict，
草稿保留；用户重新以服务端 revision 提交才成功。
"""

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
PORT = int(os.environ.get("SKETCHCAD_DRAFT_CONFLICT_PORT", "18090"))
BASE = f"http://127.0.0.1:{PORT}"
LOG = ROOT / "android" / "build" / "draft_conflict_backend.log"
SESSION_ID = "session-android-draft-conflict"
DRAWING_ID = "drawing-1"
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
        print(f"[FAIL] backend missing: {BACKEND}")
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
            check(wait_health(), "backend ready for draft conflict test")
            _, login = request("POST", "/v1/auth/login",
                               {"username": "editor", "password": "test-editor"})
            token = login.get("token", "")
            check(bool(token), "android client authenticated")

            _, session = request("POST", "/v1/sessions", {
                "sessionId": SESSION_ID, "drawingId": DRAWING_ID,
                "mainClientId": "client-android", "mainUserId": "u-editor",
            }, token)
            base_revision = session.get("revision", 0)
            check(base_revision > 0, "draft baseline revision captured")

            # 本地草稿：以 baseRevision 建立，模拟离线保存。
            draft = {
                "changeId": "draft-change-1", "clientId": "client-android",
                "layerId": "layer-draft", "payloadJson": '{"schemaVersion":1,"engine":"android"}',
                "contentHash": "draft-hash-1", "idempotencyKey": "draft-idem-1",
                "expectedRevision": base_revision,
            }
            code, first = request("POST", f"/v1/sessions/{SESSION_ID}/changes",
                                  {"change": draft}, token)
            check(code == 200 and first.get("status") == "ok",
                  "draft submitted while version is current")

            # 另一个客户端推进正式版本，令草稿基准过期。
            advanced = dict(draft)
            advanced.update({
                "changeId": "other-change", "idempotencyKey": "other-idem",
                "payloadJson": '{"schemaVersion":1,"engine":"server"}',
            })
            request("POST", f"/v1/sessions/{SESSION_ID}/changes", {"change": advanced}, token)
            request("POST", f"/v1/sessions/{SESSION_ID}/changes/other-change/confirm",
                    {"clientId": "client-android"}, token)
            _, current = request("GET", f"/v1/sessions/{SESSION_ID}", token=token)
            check(current.get("revision") == base_revision + 1,
                  "server formal version advanced by another change")

            # 再次提交原草稿（固定 idempotency key 已存在 → 幂等；这里用新 key 测版本冲突）。
            stale = dict(draft)
            stale.update({"changeId": "draft-change-stale", "idempotencyKey": "draft-idem-stale"})
            code, conflict = request("POST", f"/v1/sessions/{SESSION_ID}/changes",
                                     {"change": stale}, token)
            check(code == 200 and conflict.get("code") == 4,
                  "stale draft rejected with Conflict(4); not auto-merged")

            # 用户显式 rebase 到服务端当前 revision 后重试成功。
            rebased = dict(stale)
            rebased.update({
                "changeId": "draft-change-retry", "idempotencyKey": "draft-idem-retry",
                "expectedRevision": current.get("revision"),
            })
            code, retry = request("POST", f"/v1/sessions/{SESSION_ID}/changes",
                                  {"change": rebased}, token)
            check(code == 200 and retry.get("status") == "ok",
                  "rebased draft retried successfully after user confirmation")

            _, pending = request("GET", f"/v1/sessions/{SESSION_ID}/changes", token=token)
            ids = [item.get("changeId") for item in pending.get("changes", [])]
            check("draft-change-retry" in ids,
                  "retried draft appears in pending layer, not silently merged into formal")

            if failures:
                print(f"[FAIL] offline draft conflict failures={len(failures)}")
                return 1
            print("[PASS] offline draft conflict test completed")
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
