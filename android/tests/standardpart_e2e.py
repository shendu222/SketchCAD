#!/usr/bin/env python3
"""Android 标准件意图端到端测试：自然语言 → 服务端 AI → 统一命令 → 几何预览。"""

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
PORT = int(os.environ.get("SKETCHCAD_ANDROID_AI_PORT", "18087"))
BASE = f"http://127.0.0.1:{PORT}"
LOG = ROOT / "android" / "build" / "android_stdpart_backend.log"
PROMPT = "绘制一个 T 形槽用螺栓 M10X100"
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
            check(wait_health(), "backend ready for android standard-part e2e")
            code, login = request("POST", "/v1/auth/login",
                                  {"username": "editor", "password": "test-editor"})
            token = login.get("token", "")
            check(code == 200 and bool(token), "android client authenticated")

            code, ai = request("POST", "/v1/ai/completions",
                               {"prompt": PROMPT, "confirmed": False}, token)
            command = ai.get("command", "")
            print(f"[INFO] ai source={ai.get('source')} command={command}")
            check(code == 200, "AI completion succeeded")
            check("stdpart" in command, "standard part intent generated stdpart command")
            check("T形槽用螺栓" in command, "part name preserved")
            check("M10X100" in command, "specification and length preserved")
            check(not command.startswith("line "), "intent was not split into generic drawing steps")

            code, executed = request("POST", "/v1/commands/execute",
                                     {"command": command, "confirmed": False}, token)
            check(code == 200 and executed.get("status") == "ok",
                  "standard part command executed through server command gateway")
            geometry = executed.get("geometry", {})
            check(bool(geometry), "server returned preview geometry")

            code, templates = request("GET", "/v1/stdpart/templates", token=token)
            check(code == 200 and templates.get("categoryCount", 0) >= 193,
                  "standard part catalog version available to android")

            if failures:
                print(f"[FAIL] android standard-part e2e failures={len(failures)}")
                return 1
            print("[PASS] android standard-part e2e completed")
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
