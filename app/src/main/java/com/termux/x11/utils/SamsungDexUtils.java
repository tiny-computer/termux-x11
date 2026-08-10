package com.termux.x11.utils;

import android.app.Activity;
import android.content.Context;
import android.content.res.Configuration;
import android.util.Log;

import java.lang.reflect.Method;

public class SamsungDexUtils {
    private static final String TAG = SamsungDexUtils.class.getSimpleName();
    private static Method requestMetaKeyEventMethod;
    private static Object manager;

    static {
        try {
            Class<?> clazz = Class.forName("com.samsung.android.view.SemWindowManager");
            Method obtain = clazz.getMethod("getInstance");
            requestMetaKeyEventMethod = clazz.getDeclaredMethod("requestMetaKeyEvent", android.content.ComponentName.class, boolean.class);
            manager = obtain.invoke(null);
            android.util.Log.d(TAG, "com.samsung.android.view.SemWindowManager is available");
        } catch (Exception ignored) {
            requestMetaKeyEventMethod = null;
            manager = null;
            android.util.Log.d(TAG, "com.samsung.android.view.SemWindowManager is not available");
        }
    }

    static public boolean available() {
        return requestMetaKeyEventMethod != null && manager != null;
    }

    static public void dexMetaKeyCapture(Activity activity, boolean enable) {
        if (!available())
            return;

        try {
            requestMetaKeyEventMethod.invoke(manager, activity.getComponentName(), enable);
        } catch (Exception it) {
            Log.d(TAG, "Could not call com.samsung.android.view.SemWindowManager.requestMetaKeyEvent");
            Log.d(TAG, it.getClass().getCanonicalName() + ": " + it.getMessage());
        }
    }

    @SuppressWarnings("JavaReflectionMemberAccess")
    public static boolean checkDeXEnabled(Context ctx) {
        // 修复：调用方 (LorieView.sendWindowChange) 可能传 null（Activity 已销毁但 X server 仍在运行），
        // 直接解引用会在主进程抛 NPE；这里判空按"未启用 DeX"处理即可。
        if (ctx == null)
            return false;
        Configuration config = ctx.getResources().getConfiguration();
        try {
            Class<?> c = config.getClass();
            return c.getField("SEM_DESKTOP_MODE_ENABLED").getInt(c)
                    == c.getField("semDesktopModeEnabled").getInt(config);
        } catch (NoSuchFieldException | IllegalArgumentException | IllegalAccessException ignored) {}
        return false;
    }
}
