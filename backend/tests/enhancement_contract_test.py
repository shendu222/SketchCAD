#!/usr/bin/env python3
"""P9-08 增强契约测试：权限矩阵、历史版本只读、审计过滤。

通过真实后端 HTTP API 验证服务端校验，而非仅界面按钮。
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
PORT = int(os.environ.get("SKETCHCAD_P9P08_PORT", "18089"))
BASE = f"http://127.0.0.1:{PORT}"
LOG = ROOT / "tools" / "enhancement_backend.log"
SESSION_ID = "session-p9-08-contract"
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
            check(wait_health(), "backend ready for P9-08 enhancement contract")
            _, editor = request("POST", "/v1/auth/login",
                                {"username": "editor", "password": "test-editor"})
            editor_token = editor.get("token", "")
            _, viewer = request("POST", "/v1/auth/login",
                                {"username": "viewer", "password": "test-viewer"})
            viewer_token = viewer.get("token", "")
            check(bool(editor_token), "editor authenticated")
            check(bool(viewer_token), "viewer(readonly) authenticated")

            # 权限矩阵 API
            code, matrix = request("GET", "/v1/permissions/matrix", token=editor_token)
            check(code == 200 and matrix.get("status") == "ok",
                  "permission matrix endpoint available")
            roles = matrix.get("matrix", {})
            check(not roles.get("readonly", {}).get("execute", True),
                  "matrix: readonly cannot execute")
            check(roles.get("main_client", {}).get("confirm") is True,
                  "matrix: main_client can confirm")
            check(not roles.get("editor", {}).get("confirm", True),
                  "matrix: editor cannot confirm")

            # 创建会话
            code, _ = request("POST", "/v1/sessions", {
                "sessionId": SESSION_ID, "drawingId": DRAWING_ID,
                "mainClientId": "client-main", "mainUserId": "u-editor",
            }, editor_token)
            check(code == 200, "session created for permission tests")

            # 会话角色 API
            code, role = request("GET", f"/v1/sessions/{SESSION_ID}/role?clientId=client-main",
                                 token=editor_token)
            check(code == 200 and role.get("role") == "main_client",
                  "session role resolves editor+mainClient to main_client")
            code, viewer_role = request(
                "GET", f"/v1/sessions/{SESSION_ID}/role?clientId=client-other", token=viewer_token)
            check(code == 200 and viewer_role.get("role") == "readonly",
                  "session role resolves viewer to readonly")
            check(viewer_role.get("canConfirm") is False, "viewer cannot confirm")

            # 服务端写权限校验（不是只隐藏按钮）
            code, denied = request("POST", "/v1/commands/execute",
                                   {"command": "line 0,0 1,1", "confirmed": False}, viewer_token)
            check(code == 403 or denied.get("code") == 3 or
                  str(denied.get("error", {}).get("message", "")).startswith("FORBIDDEN"),
                  "server rejects readonly command execution")

            # 历史版本列表只读
            code, versions = request(
                "GET", f"/v1/documents/{DRAWING_ID}/versions", token=viewer_token)
            check(code == 200 and versions.get("count", 0) >= 1,
                  "readonly can list history versions")
            check(all(v.get("immutable") for v in versions.get("versions", [])),
                  "all history versions marked immutable")
            revs = [v["revision"] for v in versions.get("versions", [])]
            check(len(revs) == len(set(revs)), "version list has unique revisions")

            # 版本 diff 只读
            if len(revs) >= 2:
                code, diff = request(
                    "GET", f"/v1/documents/{DRAWING_ID}/versions/{revs[-1]}/diff?base={revs[0]}",
                    token=editor_token)
                check(code == 200 and diff.get("readOnly") is True,
                      "version diff endpoint is read-only")

            # 历史版本不可覆盖：重复保存同一 revision 必须失败
            code, overwrite = request("POST", "/v1/documents/save", {
                "drawingId": DRAWING_ID, "revision": revs[0],
                "geometryJson": "{}", "contentHash": "overwrite-attempt",
            }, editor_token)
            check(code == 409 or code == 400 or overwrite.get("status") == "error",
                  "historical version cannot be overwritten")

            # 审计覆盖提交/确认/拒绝/移交/导出/版本生成
            change = {
                "changeId": "p08-change-1", "clientId": "client-main",
                "layerId": "layer-p08", "payloadJson": '{"schemaVersion":1}',
                "contentHash": "hash-p08", "idempotencyKey": "idem-p08",
                "expectedRevision": max(revs),
            }
            request("POST", f"/v1/sessions/{SESSION_ID}/changes", {"change": change}, editor_token)
            request("POST", f"/v1/sessions/{SESSION_ID}/changes/p08-change-1/confirm",
                    {"clientId": "client-main"}, editor_token)
            code, audit = request("GET", f"/v1/sessions/{SESSION_ID}/audit", token=editor_token)
            check(code == 200 and audit.get("count", 0) >= 3,
                  "audit covers submit/confirm/version generation")
            check(all(a.get("timestamp") for a in audit.get("records", [])),
                  "audit records carry timestamps for filtering")

            # 审计过滤
            code, filtered = request(
                "GET", f"/v1/sessions/{SESSION_ID}/audit?actorUserId=u-editor", token=viewer_token)
            check(code == 200 and filtered.get("count", 0) >= 1,
                  "readonly can filter audit by actorUserId")
            code, filtered2 = request(
                "GET", f"/v1/sessions/{SESSION_ID}/audit?targetId=p08-change-1", token=editor_token)
            check(code == 200 and filtered2.get("count", 0) >= 1,
                  "audit can be filtered by targetId")

            if failures:
                print(f"[FAIL] P9-08 enhancement contract failures={len(failures)}")
                return 1
            print("[PASS] P9-08 enhancement contract completed")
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
