package com.sketchcad.mvp;

import com.sketchcad.mvp.ai.ImageRecognitionProvider;
import com.sketchcad.mvp.ai.MockImageRecognitionProvider;
import com.sketchcad.mvp.ai.RecognitionResult;
import com.sketchcad.mvp.draft.DraftRecord;
import com.sketchcad.mvp.draft.DraftSubmissionPolicy;

import org.junit.Test;

import static org.junit.Assert.*;

public class EnhancedFeaturesTest {
    @Test
    public void mockImageProviderProducesPromptWithoutExecutingDrawing() throws Exception {
        ImageRecognitionProvider provider = new MockImageRecognitionProvider();
        assertTrue(provider.supports("mock://image/x"));
        RecognitionResult result = provider.recognize("mock://image/x");
        assertTrue(result.mock);
        assertTrue(result.prompt.contains("螺栓"));
        assertTrue(result.confidence > 0.9);
    }

    @Test
    public void unsupportedImageThrowsProviderUnavailable() {
        ImageRecognitionProvider provider = new MockImageRecognitionProvider();
        assertFalse(provider.supports(""));
        try {
            provider.recognize("");
            fail("expected ProviderUnavailableException");
        } catch (ImageRecognitionProvider.ProviderUnavailableException expected) {
            assertTrue(expected.getMessage().contains("empty"));
        }
    }

    @Test
    public void draftConflictDoesNotAutoSubmit() {
        DraftRecord draft = DraftRecord.create("d1", "drawing-1", 7, "geometry");
        assertEquals(DraftSubmissionPolicy.Decision.CONFLICT,
                DraftSubmissionPolicy.evaluate(draft, 8, true));
        assertEquals(DraftSubmissionPolicy.Decision.STALE,
                DraftSubmissionPolicy.evaluate(draft, 6, true));
        assertEquals(DraftSubmissionPolicy.Decision.CONFLICT,
                DraftSubmissionPolicy.evaluate(draft, 7, false));
    }

    @Test
    public void draftAllowsExplicitRetryOnlyAtMatchingRevision() {
        DraftRecord draft = DraftRecord.create("d1", "drawing-1", 7, "geometry");
        assertEquals(DraftSubmissionPolicy.Decision.ALLOW,
                DraftSubmissionPolicy.evaluate(draft, 7, true));
        DraftRecord rebased = DraftSubmissionPolicy.rebase(draft, 9);
        assertEquals(9, rebased.baseRevision);
        assertEquals("geometry", rebased.content);
        assertEquals("local", rebased.status);
    }

    @Test
    public void emptyDraftIsRejected() {
        DraftRecord draft = DraftRecord.create("d1", "drawing-1", 7, "  ");
        assertEquals(DraftSubmissionPolicy.Decision.EMPTY,
                DraftSubmissionPolicy.evaluate(draft, 7, true));
    }
}
