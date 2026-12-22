package com.ziran.modules;

import android.app.Activity;
import android.app.Application;
import android.content.ComponentCallbacks;
import android.content.Context;
import android.content.res.ColorStateList;
import android.content.res.Configuration;
import android.content.res.TypedArray;
import android.database.ContentObserver;
import android.graphics.Color;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;
import android.view.ContextThemeWrapper;
import com.ziran.app.ZxActivity;
import java.lang.ref.WeakReference;
import java.util.concurrent.atomic.AtomicInteger;
import org.json.JSONObject;

/** Live system appearance, independent of the application's Material palette. */
public final class SystemTheme {
    private static final int[] ENABLED = {android.R.attr.state_enabled};
    private static final String CONTRAST = "high_text_contrast_enabled";
    private final Context application;
    /** Counts possible changes, so an app builds a theme only after one. */
    private final AtomicInteger revision = new AtomicInteger();
    /** The window that sleeps until a change. */
    private volatile WeakReference<Activity> screen = new WeakReference<>(null);
    /** Dark mode, font size and, from Android 12, the dynamic palette. */
    private final ComponentCallbacks configuration = new ComponentCallbacks() {
        @Override
        public void onConfigurationChanged(Configuration config) {
            changed();
        }
        @Override
        public void onLowMemory() {
        }
    };
    /** Contrast and animation settings, reported on a binder thread. */
    private final ContentObserver settings = new ContentObserver(null) {
        @Override
        public void onChange(boolean self) {
            changed();
        }
    };
    /** An accent can change without an event while the app is in the background. */
    private final Application.ActivityLifecycleCallbacks resumes =
        new Application.ActivityLifecycleCallbacks() {
            @Override
            public void onActivityResumed(Activity activity) {
                changed();
            }
            @Override
            public void onActivityCreated(Activity activity, Bundle state) {
            }
            @Override
            public void onActivityStarted(Activity activity) {
            }
            @Override
            public void onActivityPaused(Activity activity) {
            }
            @Override
            public void onActivityStopped(Activity activity) {
            }
            @Override
            public void onActivitySaveInstanceState(Activity activity, Bundle state) {
            }
            @Override
            public void onActivityDestroyed(Activity activity) {
            }
        };
    public SystemTheme(Context context) {
        application = context.getApplicationContext();
        if (context instanceof Activity)
            screen = new WeakReference<>((Activity) context);
        application.registerComponentCallbacks(configuration);
        ((Application) application).registerActivityLifecycleCallbacks(resumes);
        application.getContentResolver().registerContentObserver(
            Settings.Secure.getUriFor(CONTRAST), false, settings);
        application.getContentResolver().registerContentObserver(
            Settings.Global.getUriFor(Settings.Global.ANIMATOR_DURATION_SCALE), false,
            settings);
    }
    private void changed() {
        revision.incrementAndGet();
        Activity window = screen.get();
        if (window instanceof ZxActivity)
            window.runOnUiThread(((ZxActivity) window)::requestFrame);
    }
    private static String hex(int color) {
        return String.format(java.util.Locale.ROOT, "#%06x", color & 0xffffff);
    }
    private static int opaque(int color, int background) {
        int alpha = Color.alpha(color), inverse = 255 - alpha;
        return Color.rgb(
            (Color.red(color) * alpha + Color.red(background) * inverse + 127) / 255,
            (Color.green(color) * alpha + Color.green(background) * inverse + 127)
                / 255,
            (Color.blue(color) * alpha + Color.blue(background) * inverse + 127) / 255);
    }
    private static int attribute(Context context, int id) {
        TypedArray attributes = context.obtainStyledAttributes(new int[] {id});
        try {
            ColorStateList colors = attributes.getColorStateList(0);
            if (colors == null)
                throw new IllegalStateException("Missing system color");
            return colors.getColorForState(ENABLED, colors.getDefaultColor());
        } finally {
            attributes.recycle();
        }
    }
    private static double linear(int channel) {
        double n = channel / 255.0;
        return n <= 0.04045 ? n / 12.92 : Math.pow((n + 0.055) / 1.055, 2.4);
    }
    private static int tone(Context context, int resource) {
        return context.getResources().getColor(resource, context.getTheme());
    }
    public String call(String input) {
        if ("{\"op\":\"revision\"}".equals(input))
            return Integer.toString(revision.get());
        if ("{\"op\":\"wakes\"}".equals(input))
            return screen.get() instanceof ZxActivity ? "1" : "0";
        try {
            if (!"read".equals(new JSONObject(input).optString("op")))
                return "{\"state\":\"error\",\"error\":\"protocol\"}";
            Configuration config =
                new Configuration(application.getResources().getConfiguration());
            boolean dark = (config.uiMode & Configuration.UI_MODE_NIGHT_MASK)
                == Configuration.UI_MODE_NIGHT_YES;
            Context context =
                new ContextThemeWrapper(application.createConfigurationContext(config),
                    dark ? android.R.style.Theme_Material_NoActionBar
                         : android.R.style.Theme_Material_Light_NoActionBar);
            int background = attribute(context, android.R.attr.colorBackground);
            int text =
                opaque(attribute(context, android.R.attr.textColorPrimary), background);
            int accent = attribute(context, android.R.attr.colorAccent);
            // Android 12+ exposes the user's dynamic tonal palette as system resources.
            if (Build.VERSION.SDK_INT >= 31)
                accent = context.getResources().getColor(dark
                        ? android.R.color.system_accent1_200
                        : android.R.color.system_accent1_600,
                    context.getTheme());
            double luminance = 0.2126 * linear(Color.red(accent))
                + 0.7152 * linear(Color.green(accent))
                + 0.0722 * linear(Color.blue(accent));
            int accentText = luminance > 0.179 ? Color.BLACK : Color.WHITE;
            int selection = opaque(
                attribute(context, android.R.attr.textColorHighlight), background);
            int selectionText = text;
            int surface = background, surfaceContainer = background,
                surfaceRaised = background;
            int outline = opaque(
                attribute(context, android.R.attr.textColorSecondary), background);
            if (Build.VERSION.SDK_INT >= 34) {
                background = tone(context,
                    dark ? android.R.color.system_surface_dark
                         : android.R.color.system_surface_light);
                surface = background;
                surfaceContainer = tone(context,
                    dark ? android.R.color.system_surface_container_dark
                         : android.R.color.system_surface_container_light);
                surfaceRaised = tone(context,
                    dark ? android.R.color.system_surface_container_high_dark
                         : android.R.color.system_surface_container_high_light);
                text = tone(context,
                    dark ? android.R.color.system_on_surface_dark
                         : android.R.color.system_on_surface_light);
                outline = tone(context,
                    dark ? android.R.color.system_outline_dark
                         : android.R.color.system_outline_light);
                accent = tone(context,
                    dark ? android.R.color.system_primary_dark
                         : android.R.color.system_primary_light);
                accentText = tone(context,
                    dark ? android.R.color.system_on_primary_dark
                         : android.R.color.system_on_primary_light);
                selection = tone(context,
                    dark ? android.R.color.system_primary_container_dark
                         : android.R.color.system_primary_container_light);
                selectionText = tone(context,
                    dark ? android.R.color.system_on_primary_container_dark
                         : android.R.color.system_on_primary_container_light);
            }
            JSONObject colors =
                new JSONObject()
                    .put("window", hex(background))
                    .put("text", hex(text))
                    .put("surface", hex(surface))
                    .put("surfaceContainer", hex(surfaceContainer))
                    .put("surfaceRaised", hex(surfaceRaised))
                    .put("surfaceText", hex(text))
                    .put("field", hex(surfaceContainer))
                    .put("fieldText", hex(text))
                    .put("border", hex(outline))
                    .put("accent", hex(accent))
                    .put("accentText", hex(accentText))
                    .put("accentInk", hex(accent))
                    .put("selection", hex(selection))
                    .put("selectionText", hex(selectionText))
                    .put("disabledText",
                        hex(opaque(Color.argb(97, Color.red(text), Color.green(text),
                                       Color.blue(text)),
                            background)));
            JSONObject metrics = new JSONObject()
                                     .put("buttonHeight", 48)
                                     .put("buttonPaddingX", 24)
                                     .put("buttonPaddingY", 10)
                                     .put("fieldHeight", 56)
                                     .put("fieldPaddingX", 16)
                                     .put("fieldPaddingY", 12);
            // High text contrast is a secure system setting available to ordinary apps.
            boolean contrast =
                Settings.Secure.getInt(application.getContentResolver(), CONTRAST, 0)
                != 0;
            boolean reduced = Settings.Global.getFloat(application.getContentResolver(),
                                  Settings.Global.ANIMATOR_DURATION_SCALE, 1f)
                == 0;
            int fontWeight = 400;
            if (Build.VERSION.SDK_INT >= 31
                && config.fontWeightAdjustment != Integer.MAX_VALUE)
                fontWeight =
                    Math.max(100, Math.min(1000, 400 + config.fontWeightAdjustment));
            JSONObject theme =
                new JSONObject()
                    .put("source", "android")
                    .put("name",
                        Build.VERSION.SDK_INT >= 31 ? "Android system dynamic colors"
                                                    : "Android system appearance")
                    .put("mode", dark ? "dark" : "light")
                    .put("highContrast", contrast)
                    .put("reducedMotion", reduced)
                    .put("fontFamily", "sans-serif")
                    .put("fontSize", 14 * config.fontScale)
                    .put("fontWeight", fontWeight)
                    .put("colors", colors)
                    .put("metrics", metrics);
            return new JSONObject()
                .put("state", "ready")
                .put("theme", theme)
                .toString();
        } catch (Exception error) {
            return "{\"state\":\"error\",\"error\":\"unavailable\"}";
        }
    }
    public void close() {
        application.getContentResolver().unregisterContentObserver(settings);
        ((Application) application).unregisterActivityLifecycleCallbacks(resumes);
        application.unregisterComponentCallbacks(configuration);
    }
}
