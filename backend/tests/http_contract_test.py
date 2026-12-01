#!/usr/bin/env python3
"""P9-04 HTTP API contract test. Starts the backend and verifies the v1 API."""

import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build-backend" / "sketchcad_backend.exe"
BASE = "http://127.0.0.1:18081"

failures = []


def request(method, path, payload=None, token=None):
    data = None
    headers = {"Content-Type": "application/json"}
    if payload is not None:
        data = json.dumps(payload).encode("utf-8")
    if token:
        headers["Authorization"] = "Bearer " + token
    req = urllib.request.Request(BASE + path, data=data, headers=headers, method=method)
    try:
        with urllib.request.urlopen(req, timeout=5) as response:
            return response.status, json.loads(response.read().decode("utf-8"))
    except urllib.error.HTTPError as exc:
        return exc.code, json.loads(exc.read().decode("utf-8"))


def check(condition, message):
    status = "PASS" if condition else "FAIL"
    print(f"[{status}] {message}")
    if not condition:
        failures.append(message)


def main():
    if not EXE.exists():
        print(f"[FAIL] backend executable missing: {EXE}")
        return 1

    env = os.environ.copy()
    env["SKETCHCAD_BACKEND_HOST"] = "127.0.0.1"
    env["SKETCHCAD_BACKEND_PORT"] = "18081"
    process = subprocess.Popen(
        [str(EXE)],
        cwd=str(EXE.parent),
        env=env,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )

    try:
        for _ in range(40):
            try:
                code, health = request("GET", "/health")
                if code == 200:
                    break
            except Exception:
                time.sleep(0.25)
        else:
            print("[FAIL] backend did not become ready")
            if process.stdout:
                print(process.stdout.read())
            return 1

        check(health.get("status") == "ok", "GET /health returns ok")
        check(health.get("commandCount") == 223, "health reports 223 commands")

        code, login = request("POST", "/v1/auth/login",
                              {"username": "editor", "password": "test-editor"})
        check(code == 200 and "token" in login, "POST /v1/auth/login returns token")
        token = login.get("token", "")

        code, _ = request("GET", "/v1/commands")
        check(code == 401, "GET /v1/commands without token is 401")

        code, commands = request("GET", "/v1/commands", token=token)
        check(code == 200 and commands.get("count") == 223,
              "GET /v1/commands returns 223 commands")

        code, executed = request("POST", "/v1/commands/execute",
                                 {"command": "line 0,0 10,0", "confirmed": False},
                                 token)
        check(code == 200 and executed.get("status") == "ok",
              "POST /v1/commands/execute runs registered command")

        code, dangerous = request("POST", "/v1/commands/execute",
                                  {"command": "delete all", "confirmed": False},
                                  token)
        check(code == 200 and dangerous.get("code") == "CONFIRMATION_REQUIRED",
              "dangerous command requires confirmation via API")

        code, ai = request("POST", "/v1/ai/completions",
                           {"prompt": "use tool", "confirmed": False}, token)
        check(code == 200 and ai.get("source") == "tool_call",
              "POST /v1/ai/completions returns tool_call source")

        code, templates = request("GET", "/v1/stdpart/templates", token=token)
        check(code == 200 and templates.get("categoryCount") == 193,
              "GET /v1/stdpart/templates returns catalog version/count")

        code, session = request("POST", "/v1/sessions",
                                {
                                    "sessionId": "session-http-api",
                                    "drawingId": "drawing-1",
                                    "mainClientId": "client-desktop-1",
                                    "mainUserId": "u-editor",
                                },
                                token)
        check(code == 200 and session.get("status") == "ok", "POST /v1/sessions creates session")

        change = {
            "changeId": "change-http-api-1",
            "clientId": "client-web-1",
            "layerId": "layer-http-api-1",
            "payloadJson": '{"elements":[{"type":"line"}]}',
            "contentHash": "hash-api-8",
            "idempotencyKey": "idem-http-api-1",
            "expectedRevision": 7,
        }
        code, submitted = request("POST", "/v1/sessions/session-http-api/changes",
                                  {"change": change}, token)
        check(code == 200 and submitted.get("status") == "ok",
              "POST /v1/sessions/{id}/changes accepts pending change")

        code, nonMain = request(
            "POST", "/v1/sessions/session-http-api/changes/change-http-api-1/confirm",
            {"clientId": "client-web-b"}, token)
        check(code == 200 and nonMain.get("code") == 3,
              "non-main clientId cannot confirm via API")

        code, confirmed = request(
            "POST", "/v1/sessions/session-http-api/changes/change-http-api-1/confirm",
            {"clientId": "client-desktop-1"}, token)
        check(code == 200 and confirmed.get("status") == "ok",
              "POST confirm merges pending change")

        code, version = request("GET", "/v1/documents/drawing-1/versions?revision=8",
                                token=token)
        check(code == 200 and version.get("contentHash") == "hash-api-8",
              "GET formal version returns confirmed hash")

        code, audit = request("GET", "/v1/sessions/session-http-api/audit", token=token)
        check(code == 200 and audit.get("count", 0) >= 3,
              "GET /v1/sessions/{id}/audit returns audit records")

        code, exported = request("POST", "/v1/export",
                                 {
                                     "sessionId": "session-http-api",
                                     "drawingId": "drawing-1",
                                     "revision": 8,
                                     "format": 0,
                                     "destination": "http_contract_export.json",
                                 },
                                 token)
        check(code == 200 and exported.get("status") == "ok",
              "POST /v1/export exports formal version with audit")

        return 1 if failures else 0
    finally:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(timeout=5)


if __name__ == "__main__":
    sys.exit(main())
