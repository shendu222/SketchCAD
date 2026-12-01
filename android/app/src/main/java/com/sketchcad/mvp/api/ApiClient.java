package com.sketchcad.mvp.api;

import org.json.JSONObject;

import java.io.BufferedReader;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.Locale;

/**
 * Android 客户端适配层：复用 P9-04 /v1 API，不新增服务端语义。
 * 负责 Bearer token、超时、弱网退避重试、401 登录失效与业务码映射。
 */
public class ApiClient {
    private final String baseUrl;
    private final int timeoutMs;
    private final int maxRetries;
    private String token = "";

    public ApiClient(String baseUrl, int timeoutMs, int maxRetries) {
        this.baseUrl = baseUrl.endsWith("/") ? baseUrl.substring(0, baseUrl.length() - 1) : baseUrl;
        this.timeoutMs = timeoutMs;
        this.maxRetries = Math.max(1, maxRetries);
    }

    public void setToken(String token) { this.token = token == null ? "" : token; }
    public String token() { return token; }
    public String baseUrl() { return baseUrl; }

    public JSONObject login(String username, String password) throws ApiException {
        JSONObject body = new JSONObject();
        try {
            body.put("username", username);
            body.put("password", password);
        } catch (Exception e) {
            throw ApiException.server("login payload error: " + e.getMessage(), 0);
        }
        JSONObject result = request("POST", "/v1/auth/login", body, false);
        String newToken = result.optString("token", "");
        if (!newToken.isEmpty()) setToken(newToken);
        return result;
    }

    public JSONObject health() throws ApiException {
        return request("GET", "/health", null, false);
    }

    public JSONObject commands() throws ApiException {
        return request("GET", "/v1/commands", null, true);
    }

    public JSONObject aiComplete(String prompt, boolean confirmed) throws ApiException {
        JSONObject body = new JSONObject();
        try {
            body.put("prompt", prompt);
            body.put("confirmed", confirmed);
        } catch (Exception e) {
            throw ApiException.server("ai payload error: " + e.getMessage(), 0);
        }
        return request("POST", "/v1/ai/completions", body, true);
    }

    public JSONObject executeCommand(String command, boolean confirmed) throws ApiException {
        JSONObject body = new JSONObject();
        try {
            body.put("command", command);
            body.put("confirmed", confirmed);
        } catch (Exception e) {
            throw ApiException.server("command payload error: " + e.getMessage(), 0);
        }
        return request("POST", "/v1/commands/execute", body, true);
    }

    public JSONObject standardTemplates() throws ApiException {
        return request("GET", "/v1/stdpart/templates", null, true);
    }

    public JSONObject getSession(String sessionId) throws ApiException {
        return request("GET", "/v1/sessions/" + encode(sessionId), null, true);
    }

    public JSONObject createSession(String sessionId, String drawingId,
                                    String mainClientId, String mainUserId) throws ApiException {
        JSONObject body = new JSONObject();
        try {
            body.put("sessionId", sessionId);
            body.put("drawingId", drawingId);
            body.put("mainClientId", mainClientId);
            body.put("mainUserId", mainUserId);
        } catch (Exception e) {
            throw ApiException.server("session payload error: " + e.getMessage(), 0);
        }
        return request("POST", "/v1/sessions", body, true);
    }

    public JSONObject getVersion(String drawingId, long revision) throws ApiException {
        return request("GET", "/v1/documents/" + encode(drawingId) +
                "/versions?revision=" + revision, null, true);
    }

    public JSONObject saveDocument(String drawingId, long revision,
                                   String geometryJson, String contentHash) throws ApiException {
        JSONObject body = new JSONObject();
        try {
            body.put("drawingId", drawingId);
            body.put("revision", revision);
            body.put("geometryJson", geometryJson);
            body.put("contentHash", contentHash);
        } catch (Exception e) {
            throw ApiException.server("save payload error: " + e.getMessage(), 0);
        }
        return request("POST", "/v1/documents/save", body, true);
    }

    public JSONObject listPendingChanges(String sessionId) throws ApiException {
        return request("GET", "/v1/sessions/" + encode(sessionId) + "/changes", null, true);
    }

    public JSONObject submitChange(String sessionId, JSONObject change) throws ApiException {
        JSONObject body = new JSONObject();
        try {
            body.put("change", change);
        } catch (Exception e) {
            throw ApiException.server("change payload error: " + e.getMessage(), 0);
        }
        return request("POST", "/v1/sessions/" + encode(sessionId) + "/changes", body, true);
    }

    public JSONObject confirmChange(String sessionId, String changeId, String clientId) throws ApiException {
        JSONObject body = new JSONObject();
        try { body.put("clientId", clientId); } catch (Exception ignored) { }
        return request("POST", "/v1/sessions/" + encode(sessionId) +
                "/changes/" + encode(changeId) + "/confirm", body, true);
    }

    public JSONObject rejectChange(String sessionId, String changeId, String clientId) throws ApiException {
        JSONObject body = new JSONObject();
        try { body.put("clientId", clientId); } catch (Exception ignored) { }
        return request("POST", "/v1/sessions/" + encode(sessionId) +
                "/changes/" + encode(changeId) + "/reject", body, true);
    }

    public JSONObject transferMainClient(String sessionId, String newClientId, String newUserId) throws ApiException {
        JSONObject body = new JSONObject();
        try {
            body.put("newClientId", newClientId);
            body.put("newUserId", newUserId);
        } catch (Exception ignored) { }
        return request("POST", "/v1/sessions/" + encode(sessionId) + "/main-client/transfer", body, true);
    }

    public JSONObject queryAudit(String sessionId) throws ApiException {
        return request("GET", "/v1/sessions/" + encode(sessionId) + "/audit", null, true);
    }

    public JSONObject exportVersion(String sessionId, String drawingId,
                                    long revision, String destination) throws ApiException {
        JSONObject body = new JSONObject();
        try {
            body.put("sessionId", sessionId);
            body.put("drawingId", drawingId);
            body.put("revision", revision);
            body.put("format", 0);
            body.put("destination", destination);
        } catch (Exception e) {
            throw ApiException.server("export payload error: " + e.getMessage(), 0);
        }
        return request("POST", "/v1/export", body, true);
    }

    /** 执行一次 HTTP 请求；仅对连接类失败做退避重试，业务错误不重试。 */
    public JSONObject request(String method, String path, JSONObject body, boolean authorized)
            throws ApiException {
        ApiException last = null;
        for (int attempt = 1; attempt <= maxRetries; attempt++) {
            HttpURLConnection connection = null;
            try {
                URL url = new URL(baseUrl + path);
                connection = (HttpURLConnection) url.openConnection();
                connection.setRequestMethod(method);
                connection.setConnectTimeout(timeoutMs);
                connection.setReadTimeout(timeoutMs);
                connection.setRequestProperty("Accept", "application/json");
                if (authorized && !token.isEmpty()) {
                    connection.setRequestProperty("Authorization", "Bearer " + token);
                }
                if (body != null) {
                    connection.setDoOutput(true);
                    connection.setRequestProperty("Content-Type", "application/json; charset=utf-8");
                    byte[] payload = body.toString().getBytes(StandardCharsets.UTF_8);
                    connection.setFixedLengthStreamingMode(payload.length);
                    try (OutputStream os = connection.getOutputStream()) {
                        os.write(payload);
                    }
                }
                int status = connection.getResponseCode();
                InputStream stream = status >= 200 && status < 300
                        ? connection.getInputStream() : connection.getErrorStream();
                String text = readAll(stream);
                JSONObject payload = parseObject(text);

                if (status == 401) throw ApiException.loginExpired("HTTP 401");
                if (status >= 500) throw ApiException.server("HTTP " + status, status);
                if (status < 200 || status >= 300) {
                    throw ApiException.server("HTTP " + status + ": " + text, status);
                }

                String apiStatus = payload.optString("status", "ok");
                if ("error".equals(apiStatus)) {
                    JSONObject error = payload.optJSONObject("error");
                    int code = error == null ? 0 : error.optInt("code", 0);
                    String message = error == null ? payload.toString() : error.optString("message", "");
                    if (code == 3) throw ApiException.permission(message);
                    if (code == 4) throw ApiException.conflict(message);
                    throw ApiException.server(message, status);
                }
                return payload;
            } catch (ApiException e) {
                if (e.kind() == ApiException.Kind.NETWORK && attempt < maxRetries) {
                    last = e;
                    sleepBackoff(attempt);
                    continue;
                }
                throw e;
            } catch (Exception e) {
                last = ApiException.network(e.getClass().getSimpleName() + ": " + e.getMessage());
                if (attempt < maxRetries) {
                    sleepBackoff(attempt);
                    continue;
                }
            } finally {
                if (connection != null) connection.disconnect();
            }
        }
        throw last == null ? ApiException.network("network request failed") : last;
    }

    private static JSONObject parseObject(String text) throws ApiException {
        try {
            return new JSONObject(text == null || text.trim().isEmpty() ? "{}" : text);
        } catch (Exception e) {
            throw ApiException.server("invalid JSON response: " + e.getMessage(), 0);
        }
    }

    private static String readAll(InputStream stream) throws Exception {
        if (stream == null) return "";
        StringBuilder buffer = new StringBuilder();
        try (BufferedReader reader = new BufferedReader(
                new InputStreamReader(stream, StandardCharsets.UTF_8))) {
            String line;
            while ((line = reader.readLine()) != null) buffer.append(line);
        }
        return buffer.toString();
    }

    private static void sleepBackoff(int attempt) {
        try {
            Thread.sleep(300L * attempt);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }

    private static String encode(String value) {
        return java.net.URLEncoder.encode(value == null ? "" : value, StandardCharsets.UTF_8);
    }

    public static String statusText(ApiException exception) {
        switch (exception.kind()) {
            case NETWORK: return "network";
            case LOGIN_EXPIRED: return "login_expired";
            case VERSION_CONFLICT: return "version_conflict";
            case PERMISSION: return "permission_denied";
            case NOT_FOUND: return "not_found";
            default: return "server";
        }
    }

    public static String userMessage(ApiException exception, Locale locale) {
        boolean zh = locale.getLanguage().toLowerCase(Locale.ROOT).startsWith("zh");
        switch (exception.kind()) {
            case NETWORK: return zh ? "网络异常，草稿已本地保存，未提交正式图纸" : "Network error: draft saved locally";
            case LOGIN_EXPIRED: return zh ? "登录已失效，请重新登录" : "Session expired, please sign in again";
            case VERSION_CONFLICT: return zh ? "版本冲突，请刷新后重试" : "Version conflict, refresh and retry";
            case PERMISSION: return zh ? "无主客户端权限，修改未进入正式图纸" : "Not the main client; change was not merged";
            case NOT_FOUND: return zh ? "图纸或会话不存在" : "Drawing or session not found";
            default: return zh ? "服务异常，请稍后重试" : "Server error, please retry";
        }
    }
}
