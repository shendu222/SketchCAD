package com.sketchcad.mvp.ai;

import java.util.regex.Matcher;
import java.util.regex.Pattern;

/**
 * 标准件意图识别（客户端输入适配层）。
 * 只负责把自然语言拆成参数卡片与候选命令；真正的标准件模板渲染仍由服务端统一命令体系执行。
 */
public final class StandardPartIntent {
    private static final Pattern SPEC = Pattern.compile("M\\s*(\\d+(?:\\.\\d+)?)", Pattern.CASE_INSENSITIVE);
    private static final Pattern LENGTH = Pattern.compile("M\\s*\\d+(?:\\.\\d+)?\\s*[Xx×*]\\s*(\\d+(?:\\.\\d+)?)");
    private static final String[] PART_KEYWORDS = {
            "T形槽用螺栓", "T型槽用螺栓", "六角头螺栓", "螺栓", "螺钉", "螺母",
            "垫圈", "销轴", "开口销", "平键", "轴承", "铆钉"
    };
    private static final String[] ACTION_KEYWORDS = {"绘制", "画", "生成", "创建", "来一个", "需要"};

    public final boolean standardPart;
    public final String partName;
    public final String specification;
    public final String length;
    public final String command;

    private StandardPartIntent(boolean standardPart, String partName, String specification,
                               String length, String command) {
        this.standardPart = standardPart;
        this.partName = partName;
        this.specification = specification;
        this.length = length;
        this.command = command;
    }

    public static StandardPartIntent parse(String input) {
        if (input == null || input.trim().isEmpty()) {
            return new StandardPartIntent(false, "", "", "", "");
        }
        String text = input.trim();
        String normalized = text.replaceAll("\\s+", "");
        if (!hasAction(normalized)) {
            return new StandardPartIntent(false, "", "", "", "");
        }
        String name = detectPartName(normalized);
        if (name.isEmpty()) {
            return new StandardPartIntent(false, "", "", "", "");
        }

        String spec = "";
        Matcher specMatcher = SPEC.matcher(normalized);
        if (specMatcher.find()) spec = "M" + specMatcher.group(1);

        String len = "";
        Matcher lengthMatcher = LENGTH.matcher(normalized);
        if (lengthMatcher.find()) len = lengthMatcher.group(1);

        StringBuilder command = new StringBuilder("stdpart ").append(name);
        if (!spec.isEmpty()) command.append(' ').append(spec);
        if (!len.isEmpty()) command.append('X').append(len);

        return new StandardPartIntent(true, name, spec, len, command.toString());
    }

    /** 用参数卡片中的值重新生成命令，保证用户修改参数后重新预览。 */
    public static String buildCommand(String partName, String specification, String length) {
        StringBuilder command = new StringBuilder("stdpart ");
        command.append(partName == null || partName.trim().isEmpty() ? "螺栓" : partName.trim());
        if (specification != null && !specification.trim().isEmpty()) {
            command.append(' ').append(specification.trim());
        }
        if (length != null && !length.trim().isEmpty()) {
            String spec = specification == null ? "" : specification.trim();
            command.append(spec.isEmpty() ? ' ' : 'X');
            command.append(length.trim());
        }
        return command.toString();
    }

    private static boolean hasAction(String text) {
        for (String keyword : ACTION_KEYWORDS) {
            if (text.contains(keyword)) return true;
        }
        return false;
    }

    private static String detectPartName(String text) {
        for (String keyword : PART_KEYWORDS) {
            if (text.contains(keyword)) return keyword;
        }
        return "";
    }

    public boolean hasCompleteParameters() {
        return !specification.isEmpty() && !length.isEmpty();
    }
}
