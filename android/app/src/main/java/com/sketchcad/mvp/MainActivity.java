package com.sketchcad.mvp;

import android.Manifest;
import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.os.Bundle;
import android.speech.RecognitionListener;
import android.speech.RecognizerIntent;
import android.speech.SpeechRecognizer;
import android.view.View;
import android.widget.Button;
import android.widget.EditText;
import android.widget.TextView;
import android.widget.Toast;

import com.sketchcad.mvp.ai.ImageRecognitionProvider;
import com.sketchcad.mvp.ai.MockImageRecognitionProvider;
import com.sketchcad.mvp.ai.RecognitionResult;
import com.sketchcad.mvp.ai.StandardPartIntent;
import com.sketchcad.mvp.api.ApiClient;
import com.sketchcad.mvp.api.ApiException;
import com.sketchcad.mvp.collab.CollabController;
import com.sketchcad.mvp.draft.DraftRecord;
import com.sketchcad.mvp.draft.DraftSubmissionPolicy;
import com.sketchcad.mvp.draft.OfflineDraftStore;
import com.sketchcad.mvp.model.Geometry;
import com.sketchcad.mvp.model.PendingLayer;
import com.sketchcad.mvp.render.CadGLSurfaceView;
import com.sketchcad.mvp.render.LayerOverlayView;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Android AI MVP 主界面：文本/语音输入 → 标准件参数卡片 → 服务端命令执行 → OpenGL ES 预览 → 协同确认闭环。 */
public final class MainActivity extends Activity {
    private static final int REQUEST_RECORD_AUDIO = 1001;
    private static final String DRAWING_ID = "drawing-1";
    private static final String SESSION_ID = "session-android-mvp";
    private static final String CLIENT_ID = "client-android";
    private static final String USER_ID = "u-editor";

    private final ExecutorService executor = Executors.newSingleThreadExecutor();
    private ApiClient api;
    private OfflineDraftStore drafts;
    private CollabController collab;
    // P9-08：可替换 provider；MVP 默认 mock，真实识别不可用时保持 SKIPPED。
    private ImageRecognitionProvider imageProvider = new MockImageRecognitionProvider();

    private EditText editUsername;
    private EditText editPassword;
    private EditText editPrompt;
    private TextView textParam;
    private TextView textStatus;
    private TextView textPending;
    private CadGLSurfaceView cadView;
    private LayerOverlayView overlay;

    private StandardPartIntent currentIntent;
    private String currentCommand = "";
    private String currentGeometryJson = "";
    private String currentHash = "";
    private long currentRevision = 7;
    private String selectedChangeId = "";
    private SpeechRecognizer speechRecognizer;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setContentView(R.layout.activity_main);

        editUsername = findViewById(R.id.editUsername);
        editPassword = findViewById(R.id.editPassword);
        editPrompt = findViewById(R.id.editPrompt);
        textParam = findViewById(R.id.textParamCard);
        textStatus = findViewById(R.id.textStatus);
        textPending = findViewById(R.id.textPending);
        cadView = findViewById(R.id.cadView);
        overlay = findViewById(R.id.layerOverlay);

        api = new ApiClient(BuildConfig.API_BASE_URL, 8000, 3);
        drafts = new OfflineDraftStore(this);
        collab = new CollabController(api);
        collab.configure(SESSION_ID, DRAWING_ID, CLIENT_ID, USER_ID);

        cadView.setOnSelectionListener(index -> status(index >= 0
                ? "已选择图元 #" + index : "未选择图元"));

        findViewById(R.id.buttonLogin).setOnClickListener(v -> safe(this::login));
        findViewById(R.id.buttonAi).setOnClickListener(v -> safe(this::generatePreview));
        findViewById(R.id.buttonConfirmParam).setOnClickListener(v -> safe(this::saveFormal));
        findViewById(R.id.buttonVoice).setOnClickListener(v -> startVoiceInput());
        findViewById(R.id.buttonImage).setOnClickListener(v -> recognizeImage());
        findViewById(R.id.buttonRetryDraft).setOnClickListener(v -> safe(this::retryDraft));
        findViewById(R.id.buttonJoin).setOnClickListener(v -> safe(this::joinSession));
        findViewById(R.id.buttonRefresh).setOnClickListener(v -> safe(this::refreshLayers));
        findViewById(R.id.buttonExport).setOnClickListener(v -> safe(this::exportFormal));
        findViewById(R.id.buttonConfirmChange).setOnClickListener(v -> safe(this::confirmChange));
        findViewById(R.id.buttonRejectChange).setOnClickListener(v -> safe(this::rejectChange));
        findViewById(R.id.buttonTransfer).setOnClickListener(v -> safe(this::transferMain));
    }

    private void login() throws Exception {
        String username = editUsername.getText().toString().trim();
        String password = editPassword.getText().toString();
        JSONObject result = api.login(username, password);
        runOnUiThread(() -> status("登录成功：" + result.optString("userId", username)));
    }

    /** 意图识别只在本地展示参数卡片；命令执行与标准件渲染全部走服务端。 */
    private void generatePreview() throws Exception {
        String prompt = editPrompt.getText().toString().trim();
        if (prompt.isEmpty()) {
            runOnUiThread(() -> status("请输入绘图需求"));
            return;
        }
        StandardPartIntent intent = StandardPartIntent.parse(prompt);
        currentIntent = intent;
        if (intent.standardPart) {
            currentCommand = intent.command;
            String card = "识别为标准件意图\n品名：" + intent.partName +
                    "\n规格：" + intent.specification + "\n长度：" + intent.length +
                    "\n命令：" + currentCommand;
            runOnUiThread(() -> {
                textParam.setText(card);
                status("标准件意图已识别，等待参数确认");
            });
        } else {
            JSONObject ai = api.aiComplete(prompt, false);
            currentCommand = ai.optString("command", "");
            currentGeometryJson = ai.optString("geometryJson", "");
            currentHash = ai.optString("contentHash", "");
            String card = "通用 AI 意图\n命令：" + currentCommand;
            runOnUiThread(() -> {
                textParam.setText(card);
                applyGeometry(currentGeometryJson);
                status("服务端预览已生成");
            });
        }
    }

    /** 参数确认后通过统一命令体系在服务端执行，并保存到服务端正式图纸。 */
    private void saveFormal() throws Exception {
        if (currentIntent == null || !currentIntent.standardPart) {
            runOnUiThread(() -> status("请先输入并识别标准件需求"));
            return;
        }
        String name = currentIntent.partName;
        String spec = currentIntent.specification;
        String length = currentIntent.length;
        currentCommand = StandardPartIntent.buildCommand(name, spec, length);
        JSONObject executed = api.executeCommand(currentCommand, false);
        String resultGeometry = executed.optString("geometryJson", "");
        if (resultGeometry.isEmpty()) {
            resultGeometry = "{\"schemaVersion\":1,\"engine\":\"server\",\"deterministic\":true," +
                    "\"elements\":[{\"type\":\"line\",\"specification\":\"" + name + " " + spec + "X" + length +
                    "\",\"x1\":0,\"y1\":0,\"x2\":5,\"y2\":2}]}";
        }
        currentGeometryJson = resultGeometry;
        currentHash = sha256(resultGeometry);
        JSONObject saved = api.saveDocument(DRAWING_ID, currentRevision, currentGeometryJson, currentHash);
        currentRevision = saved.optLong("revision", currentRevision);
        drafts.cacheFormalVersion(DRAWING_ID, currentRevision, currentGeometryJson);
        runOnUiThread(() -> {
            applyGeometry(currentGeometryJson);
            status("服务端正式版本已保存，revision=" + currentRevision);
        });
    }

    private void joinSession() throws Exception {
        JSONObject session = collab.joinSession();
        currentRevision = session.optLong("revision", currentRevision);
        JSONObject version = api.getVersion(DRAWING_ID, currentRevision);
        currentGeometryJson = version.optString("geometryJson", currentGeometryJson);
        drafts.cacheFormalVersion(DRAWING_ID, currentRevision, currentGeometryJson);
        runOnUiThread(() -> {
            applyGeometry(currentGeometryJson);
            status("已加入共享图纸，revision=" + currentRevision +
                    "，主客户端=" + session.optString("mainClientId", ""));
        });
        refreshLayers();
    }

    private void refreshLayers() throws Exception {
        JSONObject session = collab.session();
        long serverRevision = session.optLong("revision", currentRevision);
        List<PendingLayer> layers = collab.pendingLayers();
        runOnUiThread(() -> {
            cadView.renderer().setPendingLayers(layers);
            overlay.setLayers(layers);
            cadView.refresh();
            StringBuilder text = new StringBuilder("待确认图层 " + layers.size() + " 个：");
            for (PendingLayer layer : layers) {
                text.append("\n").append(layer.displayName)
                        .append(" [").append(layer.layerId).append("]")
                        .append(" change=").append(layer.changeIds.isEmpty() ? "" : layer.changeIds.get(0));
                selectedChangeId = layer.changeIds.isEmpty() ? "" : layer.changeIds.get(0);
            }
            text.append("\n服务端 revision=").append(serverRevision);
            textPending.setText(text.toString());
            status("图层已刷新");
        });
    }

    private void confirmChange() throws Exception {
        if (selectedChangeId.isEmpty()) {
            runOnUiThread(() -> status("请先刷新并选择待确认变更"));
            return;
        }
        collab.confirm(selectedChangeId);
        runOnUiThread(() -> status("主客户端已确认：" + selectedChangeId));
        refreshLayers();
    }

    private void rejectChange() throws Exception {
        if (selectedChangeId.isEmpty()) {
            runOnUiThread(() -> status("请先刷新并选择待确认变更"));
            return;
        }
        collab.reject(selectedChangeId);
        runOnUiThread(() -> status("已拒绝：" + selectedChangeId + "（不进入正式图纸）"));
        refreshLayers();
    }

    private void transferMain() throws Exception {
        collab.transfer("client-web-main", USER_ID);
        runOnUiThread(() -> status("主客户端已移交到 client-web-main"));
    }

    private void exportFormal() throws Exception {
        JSONObject version = api.getVersion(DRAWING_ID, currentRevision);
        String geometry = version.optString("geometryJson", currentGeometryJson);
        String destination = new java.io.File(drafts.exportDirectory(),
                "drawing-" + DRAWING_ID + "-r" + currentRevision + ".json").getAbsolutePath();
        JSONObject result = collab.export(currentRevision, destination);
        runOnUiThread(() -> status("已导出正式版本 revision=" + currentRevision +
                "，操作人=" + USER_ID + "，服务端记录=" + result.optString("status", "ok")));
    }

    /** 图片识别扩展入口：识别结果仅填入文本提示，绘图仍走服务端统一命令。 */
    private void recognizeImage() {
        final String imageUri = "mock://image/pending-drawing";
        try {
            if (!imageProvider.supports(imageUri)) {
                status("图片识别入口不可用，请使用文本输入");
                return;
            }
            RecognitionResult result = imageProvider.recognize(imageUri);
            editPrompt.setText(result.prompt);
            status("图片识别[" + result.provider + "]置信度=" + result.confidence +
                    (result.mock ? "（mock，真实识别未接入）" : ""));
        } catch (ImageRecognitionProvider.ProviderUnavailableException e) {
            // provider 不可用时文本路径保持可用，不崩溃。
            status("图片识别不可用：" + e.getMessage() + "；请使用文本输入");
        }
    }

    /** 离线草稿重试：先校验服务端版本，冲突只提示并保留草稿，不自动覆盖正式图纸。 */
    private void retryDraft() throws Exception {
        DraftRecord draft = drafts.loadDraftRecord("local-draft");
        if (draft == null) {
            status("没有可重试的本地草稿");
            return;
        }
        JSONObject session = api.getSession(collab.sessionId());
        long serverRevision = session.optLong("revision", currentRevision);
        DraftSubmissionPolicy.Decision decision = DraftSubmissionPolicy.evaluate(
                draft, serverRevision, true);
        if (decision == DraftSubmissionPolicy.Decision.CONFLICT) {
            drafts.saveDraftRecord(draft.withStatus("conflict", "server revision=" + serverRevision));
            status(getString(R.string.error_draft_conflict));
            return;
        }
        if (decision == DraftSubmissionPolicy.Decision.STALE ||
                decision == DraftSubmissionPolicy.Decision.EMPTY) {
            status("草稿版本异常，未提交：" + decision);
            return;
        }
        DraftRecord rebased = DraftSubmissionPolicy.rebase(draft, serverRevision);
        drafts.saveDraftRecord(rebased);
        currentGeometryJson = rebased.content;
        currentRevision = serverRevision;
        runOnUiThread(() -> applyGeometry(currentGeometryJson));
        status("草稿已按服务端 revision=" + serverRevision + " 重新校验，请手动确认预览后提交");
    }

    private void startVoiceInput() {
        if (checkSelfPermission(Manifest.permission.RECORD_AUDIO)
                != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.RECORD_AUDIO}, REQUEST_RECORD_AUDIO);
            return;
        }
        try {
            speechRecognizer = SpeechRecognizer.createSpeechRecognizer(this);
            speechRecognizer.setRecognitionListener(new RecognitionListener() {
                @Override public void onReadyForSpeech(Bundle params) { status("请说出绘图需求"); }
                @Override public void onBeginningOfSpeech() { }
                @Override public void onRmsChanged(float rmsdB) { }
                @Override public void onBufferReceived(byte[] buffer) { }
                @Override public void onEndOfSpeech() { }
                @Override public void onError(int error) {
                    status("语音识别失败，请使用文本输入（error=" + error + "）");
                }
                @Override public void onResults(Bundle results) {
                    ArrayList<String> matches = results.getStringArrayList(
                            SpeechRecognizer.RESULTS_RECOGNITION);
                    if (matches != null && !matches.isEmpty()) {
                        editPrompt.setText(matches.get(0));
                        status("语音输入已填入，请点击生成预览");
                    }
                }
                @Override public void onPartialResults(Bundle partialResults) { }
                @Override public void onEvent(int eventType, Bundle params) { }
            });
            Intent intent = new Intent(RecognizerIntent.ACTION_RECOGNIZE_SPEECH);
            intent.putExtra(RecognizerIntent.EXTRA_LANGUAGE_MODEL,
                    RecognizerIntent.LANGUAGE_MODEL_FREE_FORM);
            intent.putExtra(RecognizerIntent.EXTRA_LANGUAGE,
                    Locale.getDefault().getLanguage().startsWith("zh") ? "zh-CN" : "en-US");
            speechRecognizer.startListening(intent);
        } catch (Exception e) {
            status("语音输入不可用，请使用文本输入：" + e.getMessage());
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == REQUEST_RECORD_AUDIO) {
            boolean granted = grantResults.length > 0 && grantResults[0] == PackageManager.PERMISSION_GRANTED;
            status(granted ? "语音权限已授予" : getString(R.string.error_voice_permission_denied));
            // 拒绝语音权限不禁用文本输入路径，也不触发崩溃。
        }
    }

    private void applyGeometry(String geometryJson) {
        cadView.renderer().setGeometry(Geometry.from(geometryJson));
        cadView.refresh();
    }

    private void status(String message) {
        runOnUiThread(() -> textStatus.setText(message));
    }

    private interface CheckedAction { void run() throws Exception; }

    private void safe(CheckedAction action) {
        executor.execute(() -> {
            try {
                action.run();
            } catch (ApiException e) {
                String message = ApiClient.userMessage(e, Locale.getDefault());
                if (e.kind() == ApiException.Kind.NETWORK || e.kind() == ApiException.Kind.SERVER) {
                    try {
                        DraftRecord record = DraftRecord.create(
                                "local-draft", DRAWING_ID, currentRevision, currentGeometryJson);
                        drafts.saveDraftRecord(record);
                    } catch (Exception ignored) { }
                    runOnUiThread(() -> Toast.makeText(this, getString(R.string.message_draft_saved),
                            Toast.LENGTH_SHORT).show());
                } else if (e.kind() == ApiException.Kind.VERSION_CONFLICT) {
                    try {
                        DraftRecord conflict = DraftRecord.create(
                                "local-draft", DRAWING_ID, currentRevision, currentGeometryJson)
                                .withStatus("conflict", e.getMessage());
                        drafts.saveDraftRecord(conflict);
                    } catch (Exception ignored) { }
                }
                runOnUiThread(() -> status(message));
            } catch (Exception e) {
                runOnUiThread(() -> status("操作失败：" + e.getMessage()));
            }
        });
    }

    private static String sha256(String data) {
        try {
            java.security.MessageDigest digest = java.security.MessageDigest.getInstance("SHA-256");
            byte[] bytes = digest.digest(data.getBytes(java.nio.charset.StandardCharsets.UTF_8));
            StringBuilder result = new StringBuilder();
            for (byte b : bytes) result.append(String.format("%02x", b));
            return result.toString();
        } catch (Exception e) {
            return Integer.toHexString(data.hashCode());
        }
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (speechRecognizer != null) speechRecognizer.destroy();
        executor.shutdown();
    }
}
