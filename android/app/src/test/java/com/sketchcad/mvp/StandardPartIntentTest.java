package com.sketchcad.mvp;

import com.sketchcad.mvp.ai.StandardPartIntent;

import org.junit.Test;

import static org.junit.Assert.*;

public class StandardPartIntentTest {
    @Test
    public void tSlotBoltIsStandardPartIntent() {
        StandardPartIntent intent = StandardPartIntent.parse("绘制一个 T 形槽用螺栓 M10X100");
        assertTrue(intent.standardPart);
        assertEquals("T形槽用螺栓", intent.partName);
        assertEquals("M10", intent.specification);
        assertEquals("100", intent.length);
        assertEquals("stdpart T形槽用螺栓 M10X100", intent.command);
        assertTrue(intent.hasCompleteParameters());
    }

    @Test
    public void tSlotBoltWithoutSpaceIsRecognized() {
        StandardPartIntent intent = StandardPartIntent.parse("画一个T形槽用螺栓M12X60");
        assertTrue(intent.standardPart);
        assertEquals("stdpart T形槽用螺栓 M12X60", intent.command);
    }

    @Test
    public void genericDrawingIsNotStandardPart() {
        StandardPartIntent intent = StandardPartIntent.parse("画一条从原点到 10,0 的直线");
        assertFalse(intent.standardPart);
        assertEquals("", intent.command);
    }

    @Test
    public void parameterCardRebuildsCommand() {
        assertEquals("stdpart T形槽用螺栓 M10X80",
                StandardPartIntent.buildCommand("T形槽用螺栓", "M10", "80"));
    }
}
