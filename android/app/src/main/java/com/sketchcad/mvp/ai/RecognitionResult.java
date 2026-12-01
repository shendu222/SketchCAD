package com.sketchcad.mvp.ai;

/** 图片识别结果：自然语言提示 + 置信度 + 来源 provider，不直接执行绘图。 */
public final class RecognitionResult {
    public final String prompt;
    public final double confidence;
    public final String provider;
    public final boolean mock;

    public RecognitionResult(String prompt, double confidence, String provider, boolean mock) {
        this.prompt = prompt;
        this.confidence = confidence;
        this.provider = provider;
        this.mock = mock;
    }
}
