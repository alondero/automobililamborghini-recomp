package io.github.alondero.lamborghinirecomp;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Typeface;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.LayerDrawable;
import android.graphics.drawable.RippleDrawable;
import android.graphics.drawable.StateListDrawable;
import android.view.Gravity;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

/**
 * Look of the Android launcher: the desktop launcher's "paddock" palette
 * (src/ui/lambo_launcher_menu.cpp) and the few widgets the screen is built from.
 * Views are built in code, so the launcher needs no layout resources.
 */
final class LauncherUi {
    static final int GIALLO = 0xFFFFC400, INK = 0xFFF3F1E9, MUTED = 0xFFA9B0B9, LINE = 0xFF2B3038;
    static final int GROUND = 0xFF0B0C0E, RAIL = 0xFF000000, FOCUS = 0xFF1B1E24, READY = 0xFF3DDC84;
    private static final int ON_GIALLO = 0xFF14110A, PRESSED = 0x33FFFFFF;
    /** Opacity of a control that cannot be used right now. */
    static final float DISABLED = 0.38f;

    private final Context context;
    private final float density;
    final Typeface regular, bold;

    LauncherUi(Context context) {
        this.context = context;
        density = context.getResources().getDisplayMetrics().density;
        // The desktop frontend's font, already packaged for the game.
        regular = font("assets/LatoLatin-Regular.ttf", Typeface.create("sans-serif", Typeface.NORMAL));
        bold = font("assets/LatoLatin-Bold.ttf", Typeface.create("sans-serif", Typeface.BOLD));
    }

    private Typeface font(String asset, Typeface fallback) {
        try { return Typeface.createFromAsset(context.getAssets(), asset); }
        catch (RuntimeException missing) { return fallback; }
    }

    int dp(float value) { return Math.round(value * density); }

    TextView text(CharSequence value, float sp, int color, boolean strong) {
        TextView view = new TextView(context);
        view.setText(value);
        view.setTextSize(sp);
        view.setTextColor(color);
        view.setTypeface(strong ? bold : regular);
        view.setLineSpacing(0, 1.15f);
        return view;
    }

    /** Small spaced capitals: section headings and the ROM state line. */
    TextView eyebrow(CharSequence value, int color) {
        TextView view = text(value, 12, color, true);
        view.setAllCaps(true);
        view.setLetterSpacing(0.12f);
        return view;
    }

    TextView sectionHeading(CharSequence value) {
        TextView view = eyebrow(value, MUTED);
        view.setPadding(dp(20), dp(28), dp(20), dp(8));
        view.setAccessibilityHeading(true);
        return view;
    }

    View divider() {
        View line = new View(context);
        line.setBackgroundColor(LINE);
        line.setLayoutParams(new LinearLayout.LayoutParams(LinearLayout.LayoutParams.MATCH_PARENT, Math.max(1, dp(1))));
        return line;
    }

    private GradientDrawable shape(int fill, int stroke, float radiusDp) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(fill);
        shape.setCornerRadius(dp(radiusDp));
        if (stroke != 0) shape.setStroke(dp(2), stroke);
        return shape;
    }

    private Button button(CharSequence label, float sp, int minHeightDp) {
        Button button = new Button(context);
        button.setText(label);
        button.setAllCaps(false);
        button.setTextSize(sp);
        button.setTypeface(bold);
        button.setStateListAnimator(null);
        button.setMinHeight(dp(minHeightDp));
        button.setMinimumHeight(dp(minHeightDp));
        button.setPadding(dp(20), dp(8), dp(20), dp(8));
        return button;
    }

    /** The one filled button on screen: Import ROM on first run, Play afterwards. */
    Button primaryButton(CharSequence label) {
        Button button = button(label, 18, 56);
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[] {-android.R.attr.state_enabled}, shape(LINE, 0, 12));
        states.addState(new int[] {android.R.attr.state_focused}, shape(GIALLO, INK, 12));
        states.addState(new int[0], shape(GIALLO, 0, 12));
        button.setBackground(new RippleDrawable(ColorStateList.valueOf(PRESSED), states, null));
        button.setTextColor(new ColorStateList(
            new int[][] {{-android.R.attr.state_enabled}, {}}, new int[] {MUTED, ON_GIALLO}));
        return button;
    }

    /** One choice in a row of choices; the selected one is filled. */
    Button choiceButton(CharSequence label) {
        Button button = button(label, 15, 48);
        button.setPadding(dp(8), dp(8), dp(8), dp(8));
        StateListDrawable states = new StateListDrawable();
        states.addState(new int[] {android.R.attr.state_selected, android.R.attr.state_focused}, shape(GIALLO, INK, 10));
        states.addState(new int[] {android.R.attr.state_selected}, shape(GIALLO, 0, 10));
        states.addState(new int[] {android.R.attr.state_focused}, shape(FOCUS, GIALLO, 10));
        states.addState(new int[0], shape(0, 0, 10));
        button.setBackground(new RippleDrawable(ColorStateList.valueOf(PRESSED), states, shape(0xFFFFFFFF, 0, 10)));
        button.setTextColor(new ColorStateList(
            new int[][] {{android.R.attr.state_selected}, {}}, new int[] {ON_GIALLO, INK}));
        return button;
    }

    /** Outline that holds a row of choiceButtons. */
    LinearLayout choiceGroup() {
        LinearLayout group = new LinearLayout(context);
        group.setOrientation(LinearLayout.HORIZONTAL);
        group.setBackground(shape(0, LINE, 12));
        group.setPadding(dp(3), dp(3), dp(3), dp(3));
        return group;
    }

    /** Black rail with a soft yellow glow behind the logo. */
    Drawable railBackground(int glowRadiusPx) {
        GradientDrawable glow = new GradientDrawable();
        glow.setGradientType(GradientDrawable.RADIAL_GRADIENT);
        glow.setColors(new int[] {0x30FFC400, 0x00FFC400});
        glow.setGradientRadius(glowRadiusPx);
        glow.setGradientCenter(0.5f, 0f);
        return new LayerDrawable(new Drawable[] {new ColorDrawable(RAIL), glow});
    }

    /** A tappable list entry: title, explanation, an optional line of current state, and a chevron. */
    final class Row extends LinearLayout {
        final TextView title, detail, state;

        Row(CharSequence name, CharSequence explanation) {
            super(context);
            setOrientation(HORIZONTAL);
            setGravity(Gravity.CENTER_VERTICAL);
            setMinimumHeight(dp(68));
            setPadding(dp(20), dp(14), dp(16), dp(14));
            setClickable(true);
            setFocusable(true);

            // Same cue as the desktop list: a yellow bar on the focused entry.
            LayerDrawable focused = new LayerDrawable(new Drawable[] {new ColorDrawable(GIALLO), new ColorDrawable(FOCUS)});
            focused.setLayerInset(1, dp(4), 0, 0, 0);
            StateListDrawable states = new StateListDrawable();
            states.addState(new int[] {android.R.attr.state_focused}, focused);
            states.addState(new int[0], new ColorDrawable(0));
            setBackground(new RippleDrawable(ColorStateList.valueOf(PRESSED), states, new ColorDrawable(0xFFFFFFFF)));

            LinearLayout words = new LinearLayout(context);
            words.setOrientation(VERTICAL);
            title = text(name, 17, INK, true);
            detail = text(explanation, 14, MUTED, false);
            detail.setPadding(0, dp(3), 0, 0);
            words.addView(title);
            words.addView(detail);
            state = text("", 14, INK, false);
            state.setPadding(0, dp(6), 0, 0);
            state.setVisibility(GONE);
            words.addView(state);
            addView(words, new LayoutParams(0, LayoutParams.WRAP_CONTENT, 1));

            TextView chevron = text("›", 24, GIALLO, true);
            chevron.setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
            chevron.setPadding(dp(12), 0, dp(4), 0);
            addView(chevron);
        }

        /** Progress, result or error for this entry; the explanation above it stays. */
        void setState(CharSequence value) {
            state.setText(value);
            state.setVisibility(value.length() == 0 ? GONE : VISIBLE);
        }

        @Override public CharSequence getAccessibilityClassName() { return Button.class.getName(); }

        @Override public void setEnabled(boolean enabled) {
            super.setEnabled(enabled);
            setFocusable(enabled);
            setAlpha(enabled ? 1f : DISABLED);
        }
    }

    Row row(CharSequence title, CharSequence detail) { return new Row(title, detail); }
}
