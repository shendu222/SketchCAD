package com.sketchcad.mvp.ai;

/**
 * P9-08：可替换的图片识别 provider 接口。
 * MVP 用 MockImageRecognitionProvider 完成接口与流程测试；真实模型/云端识别未接入时保持 SKIPPED。
 */
public interface ImageRecognitionProvider {
    /** provider 名称，用于界面显示与测试断言。 */
    String name();

    /** 图片是否可被该 provider 处理。 */
    boolean supports(String imageUri);

    /**
     * 识别图片并输出可直接送入 AI 编排的自然语言提示。
     * 真实 provider 不可用时应抛出 ProviderUnavailableException，调用方保留文本输入路径。
     */
    RecognitionResult recognize(String imageUri) throws ProviderUnavailableException;

    final class ProviderUnavailableException extends Exception {
        public ProviderUnavailableException(String message) {
            super(message);
        }
    }
}
