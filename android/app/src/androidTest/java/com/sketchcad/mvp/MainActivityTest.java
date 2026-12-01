package com.sketchcad.mvp;

import androidx.test.ext.junit.runners.AndroidJUnit4;
import androidx.test.rule.ActivityTestRule;

import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;

import static androidx.test.espresso.Espresso.onView;
import static androidx.test.espresso.action.ViewActions.click;
import static androidx.test.espresso.action.ViewActions.typeText;
import static androidx.test.espresso.assertion.ViewAssertions.matches;
import static androidx.test.espresso.matcher.ViewMatchers.withId;
import static androidx.test.espresso.matcher.ViewMatchers.withText;
import static org.junit.Assert.assertTrue;

/** 界面测试：登录入口、标准件参数卡片、文本输入路径在无语音权限时仍可用。 */
@RunWith(AndroidJUnit4.class)
public class MainActivityTest {
    @Rule
    public ActivityTestRule<MainActivity> activityRule =
            new ActivityTestRule<>(MainActivity.class);

    @Test
    public void appLaunchesWithLoginAndTextInput() {
        onView(withId(R.id.buttonLogin)).check(matches(withText(R.string.button_login)));
        onView(withId(R.id.editPrompt)).check(matches(androidx.test.espresso.matcher.ViewMatchers.isDisplayed()));
        assertTrue(activityRule.getActivity() != null);
    }

    @Test
    public void standardPartPromptProducesParamCard() {
        onView(withId(R.id.editPrompt)).perform(
                typeText("绘制一个 T 形槽用螺栓 M10X100"));
        onView(withId(R.id.buttonAi)).perform(click());
        // 参数卡片由本地意图识别即时生成，不依赖语音权限。
        onView(withId(R.id.textParamCard)).check(matches(
                androidx.test.espresso.matcher.ViewMatchers.withText(
                        org.hamcrest.Matchers.containsString("标准件意图"))));
    }
}
