package com.sketchcad.mvp.ai;

/** 可注入的 mock provider：仅用于接口与流程测试，不代表真实识别能力。 */
public final class MockImageRecognitionProvider implements ImageRecognitionProvider {
    private final String cannedPrompt;

    public MockImageRecognitionProvider() {
        this("绘制一个 T 形槽用螺栓 M10X100");
    }

    public MockImageRecognitionProvider(String cannedPrompt) {
        this.cannedPrompt = cannedPrompt == null ? "" : cannedPrompt;
    }

    @Override
    public String name() {
        return "mock-image-provider";
    }

    @Override
    public boolean supports(String imageUri) {
        return imageUri != null && !imageUri.trim().isEmpty();
    }

    @Override
    public RecognitionResult recognize(String imageUri) throws ProviderUnavailableException {
        if (!supports(imageUri)) {
            throw new ProviderUnavailableException("empty image uri");
        }
        return new RecognitionResult(cannedPrompt, 0.99, name(), true);
    }
}
