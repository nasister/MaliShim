package com.malishim;

import android.app.Activity;
import android.content.pm.ApplicationInfo;
import android.content.pm.FeatureInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.opengl.EGL14;
import android.opengl.EGLConfig;
import android.opengl.EGLContext;
import android.opengl.EGLDisplay;
import android.opengl.EGLSurface;
import android.opengl.GLES20;
import android.os.Build;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.util.Locale;

public class MainActivity extends Activity {

    private static final int COLOR_BG = Color.rgb(15, 17, 21);
    private static final int COLOR_SURFACE = Color.rgb(23, 26, 33);
    private static final int COLOR_STROKE = Color.rgb(38, 43, 54);
    private static final int COLOR_DIVIDER = Color.rgb(32, 36, 46);
    private static final int COLOR_TEXT = Color.rgb(230, 233, 239);
    private static final int COLOR_MUTED = Color.rgb(138, 147, 163);
    private static final int COLOR_OK = Color.rgb(61, 220, 132);
    private static final int COLOR_WARN = Color.rgb(245, 165, 36);

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        getWindow().setStatusBarColor(COLOR_BG);
        getWindow().setNavigationBarColor(COLOR_BG);
        setContentView(buildPage());
    }

    private View buildPage() {
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(COLOR_BG);
        scroll.setFillViewport(true);

        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setPadding(dp(20), dp(20), dp(20), dp(24));
        scroll.addView(page, new ScrollView.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));

        try {
            PackageManager pm = getPackageManager();
            String pkg = getPackageName();
            PackageInfo pi = pm.getPackageInfo(pkg, 0);
            ApplicationInfo ai = pm.getApplicationInfo(pkg, PackageManager.GET_META_DATA);
            Bundle meta = ai.metaData;

            String fclPlugin = valueOf(meta, "fclPlugin");
            String driver = valueOf(meta, "driver");
            String driverLib = valueOf(meta, "driver_lib");
            String driverGpu = valueOf(meta, "driver_gpu");

            boolean metaOk = meta != null
                    && meta.getBoolean("fclPlugin", false)
                    && !isBlank(driver)
                    && !isBlank(driverLib)
                    && !isBlank(driverGpu);

            String libDir = ai.nativeLibraryDir;
            String libName = isBlank(driverLib) ? null : driverLib;
            File libFile = (libDir != null && libName != null) ? new File(libDir, libName) : null;
            boolean libOk = libFile != null && libFile.isFile();

            String version = pi.versionName == null ? "-" : pi.versionName;
            long versionCode = Build.VERSION.SDK_INT >= 28 ? pi.getLongVersionCode() : pi.versionCode;
            version = version + " (" + versionCode + ")";

            LinearLayout header = new LinearLayout(this);
            header.setOrientation(LinearLayout.HORIZONTAL);
            header.setGravity(Gravity.CENTER_VERTICAL);

            LinearLayout titleBox = new LinearLayout(this);
            titleBox.setOrientation(LinearLayout.VERTICAL);
            TextView title = new TextView(this);
            title.setText("MaliShim");
            title.setTextSize(TypedValue.COMPLEX_UNIT_SP, 24f);
            title.setTextColor(COLOR_TEXT);
            title.setTypeface(Typeface.DEFAULT_BOLD);
            titleBox.addView(title);

            TextView subtitle = new TextView(this);
            subtitle.setText("FCL 驱动插件 · com.malishim");
            subtitle.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
            subtitle.setTextColor(COLOR_MUTED);
            subtitle.setPadding(0, dp(2), 0, 0);
            titleBox.addView(subtitle);
            header.addView(titleBox, new LinearLayout.LayoutParams(
                    0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

            boolean allOk = metaOk && libOk;
            TextView badge = new TextView(this);
            badge.setText(allOk ? "配置完整" : "配置不完整");
            badge.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
            badge.setTextColor(allOk ? COLOR_OK : COLOR_WARN);
            badge.setTypeface(Typeface.DEFAULT_BOLD);
            badge.setPadding(dp(10), dp(5), dp(10), dp(5));
            badge.setBackground(rounded(allOk
                    ? Color.rgb(22, 48, 36) : Color.rgb(52, 40, 20), 6));
            header.addView(badge);
            page.addView(header, lp(0, 0, 0, 18));

            LinearLayout appCard = addSection(page, "应用");
            addRow(appCard, "包名", pkg);
            addRow(appCard, "版本", version);

            String[] gl = queryGlInfo();
            String[] vk = queryVulkanInfo();
            LinearLayout hwCard = addSection(page, "硬件 / 驱动");
            addRow(hwCard, "CPU 型号", queryCpuModel());
            addRow(hwCard, "GPU 型号",
                    (vk != null && isUsable(vk[2])) ? vk[2] : gl[1]);
            addRow(hwCard, "GPU 厂商", gl[0]);
            addRow(hwCard, "GPU 驱动", gl[2]);
            String vkVersionText;
            if (vk != null && isUsable(vk[1])) {
                vkVersionText = vk[1];
            } else {
                String declared = queryVulkanVersion(pm);
                vkVersionText = "系统未声明".equals(declared)
                        ? declared : declared + " [系统特性]";
            }
            addRow(hwCard, "Vulkan 版本", vkVersionText);
            addRow(hwCard, "Vulkan 加载器",
                    (vk != null && isUsable(vk[0])) ? vk[0] : "不可用");
            addRow(hwCard, "Vulkan 驱动", buildVulkanDriverText(vk));

            LinearLayout metaCard = addSection(page, "插件声明");
            addRow(metaCard, "fclPlugin", display(fclPlugin));
            addRow(metaCard, "driver", display(driver));
            addRow(metaCard, "driver_lib", display(driverLib));
            addRow(metaCard, "driver_gpu", display(driverGpu));

            LinearLayout libCard = addSection(page, "原生库");
            addRow(libCard, "文件", libName == null ? "未声明" : libName);
            addRow(libCard, "大小", libOk ? libFile.length() + " 字节" : "-");

        } catch (Exception e) {
            LinearLayout errCard = addSection(page, "读取失败");
            addRow(errCard, "异常", e.getClass().getName() + ": " + e.getMessage());
        }
        return scroll;
    }

    private static String valueOf(Bundle meta, String key) {
        if (meta == null || !meta.containsKey(key)) return null;
        Object v = meta.get(key);
        return v == null ? null : String.valueOf(v);
    }

    private static String queryCpuModel() {
        String modelName = null;
        String hardware = null;
        String processor = null;
        BufferedReader br = null;
        try {
            br = new BufferedReader(new FileReader("/proc/cpuinfo"));
            String line;
            while ((line = br.readLine()) != null) {
                int idx = line.indexOf(':');
                if (idx < 0) continue;
                String key = line.substring(0, idx).trim();
                String val = line.substring(idx + 1).trim();
                if (!isCpuValue(val)) continue;
                if (modelName == null && "model name".equalsIgnoreCase(key)) {
                    modelName = val;
                } else if (hardware == null && "Hardware".equalsIgnoreCase(key)) {
                    hardware = val;
                } else if (processor == null && key.equals("Processor")) {
                    processor = val;
                }
            }
        } catch (Exception ignored) {
        } finally {
            if (br != null) {
                try { br.close(); } catch (Exception ignored) { }
            }
        }
        if (isCpuValue(modelName)) return modelName;
        if (isCpuValue(hardware)) return hardware;
        if (isCpuValue(processor)) return processor;
        if (Build.VERSION.SDK_INT >= 31 && isCpuValue(Build.SOC_MODEL)) return Build.SOC_MODEL;
        if (isCpuValue(Build.HARDWARE)) return Build.HARDWARE;
        return "不可用";
    }

    private static boolean isCpuValue(String s) {
        if (isBlank(s)) return false;
        String t = s.trim();
        if ("0".equals(t) || "-".equals(t)
                || "unknown".equalsIgnoreCase(t) || "null".equalsIgnoreCase(t)
                || "none".equalsIgnoreCase(t)) {
            return false;
        }
        boolean hasLetter = false;
        for (int i = 0; i < t.length(); i++) {
            if (Character.isLetter(t.charAt(i))) {
                hasLetter = true;
                break;
            }
        }
        return hasLetter;
    }

    private static String[] queryGlInfo() {
        String vendor = "不可用";
        String renderer = "不可用";
        String version = "不可用";
        EGLDisplay display = EGL14.EGL_NO_DISPLAY;
        EGLContext context = EGL14.EGL_NO_CONTEXT;
        EGLSurface surface = EGL14.EGL_NO_SURFACE;
        try {
            display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY);
            if (display == EGL14.EGL_NO_DISPLAY) return new String[]{vendor, renderer, version};
            int[] maj = new int[1];
            int[] min = new int[1];
            if (!EGL14.eglInitialize(display, maj, 0, min, 0)) {
                return new String[]{vendor, renderer, version};
            }
            int[] configAttribs = {
                    EGL14.EGL_RENDERABLE_TYPE, EGL14.EGL_OPENGL_ES2_BIT,
                    EGL14.EGL_SURFACE_TYPE, EGL14.EGL_PBUFFER_BIT,
                    EGL14.EGL_NONE
            };
            EGLConfig[] configs = new EGLConfig[1];
            int[] numConfig = new int[1];
            if (!EGL14.eglChooseConfig(display, configAttribs, 0, configs, 0, 1, numConfig, 0)
                    || numConfig[0] == 0) {
                return new String[]{vendor, renderer, version};
            }
            int[] ctxAttribs = {EGL14.EGL_CONTEXT_CLIENT_VERSION, 2, EGL14.EGL_NONE};
            context = EGL14.eglCreateContext(display, configs[0],
                    EGL14.EGL_NO_CONTEXT, ctxAttribs, 0);
            if (context == null || context == EGL14.EGL_NO_CONTEXT) {
                return new String[]{vendor, renderer, version};
            }
            int[] surfAttribs = {
                    EGL14.EGL_WIDTH, 1,
                    EGL14.EGL_HEIGHT, 1,
                    EGL14.EGL_NONE
            };
            surface = EGL14.eglCreatePbufferSurface(display, configs[0], surfAttribs, 0);
            if (surface == null || surface == EGL14.EGL_NO_SURFACE) {
                return new String[]{vendor, renderer, version};
            }
            if (!EGL14.eglMakeCurrent(display, surface, surface, context)) {
                return new String[]{vendor, renderer, version};
            }
            vendor = nonNull(GLES20.glGetString(GLES20.GL_VENDOR));
            renderer = nonNull(GLES20.glGetString(GLES20.GL_RENDERER));
            version = nonNull(GLES20.glGetString(GLES20.GL_VERSION));
        } catch (Exception e) {
            vendor = "不可用: " + e.getClass().getSimpleName();
            renderer = vendor;
            version = vendor;
        } finally {
            try {
                if (display != EGL14.EGL_NO_DISPLAY) {
                    EGL14.eglMakeCurrent(display, EGL14.EGL_NO_SURFACE,
                            EGL14.EGL_NO_SURFACE, EGL14.EGL_NO_CONTEXT);
                    if (surface != EGL14.EGL_NO_SURFACE) {
                        EGL14.eglDestroySurface(display, surface);
                    }
                    if (context != EGL14.EGL_NO_CONTEXT) {
                        EGL14.eglDestroyContext(display, context);
                    }
                    EGL14.eglTerminate(display);
                }
            } catch (Exception ignored) {
            }
        }
        return new String[]{vendor, renderer, version};
    }

    private static String nonNull(String s) {
        return isBlank(s) ? "不可用" : s;
    }

    private static native String[] nativeVulkanInfo();

    private static final Object VK_LOCK = new Object();
    private static boolean vkProbeTried = false;
    private static String[] vkProbeResult = null;

    private static String[] queryVulkanInfo() {
        synchronized (VK_LOCK) {
            if (!vkProbeTried) {
                vkProbeTried = true;
                try {
                    System.loadLibrary("malishim_vkprobe");
                    String[] r = nativeVulkanInfo();
                    if (r != null && r.length >= 6) vkProbeResult = r;
                } catch (Throwable ignored) {
                    vkProbeResult = null;
                }
            }
            return vkProbeResult;
        }
    }

    private static boolean isUsable(String s) {
        return !isBlank(s) && !"不可用".equals(s);
    }

    private static String buildVulkanDriverText(String[] vk) {
        if (vk == null) return "不可用";
        StringBuilder sb = new StringBuilder();
        appendVkPart(sb, vk[3]);
        appendVkPart(sb, vk[4]);
        if (isUsable(vk[5]) && !"0x00000000".equals(vk[5])) appendVkPart(sb, vk[5]);
        return sb.length() == 0 ? "不可用" : sb.toString();
    }

    private static void appendVkPart(StringBuilder sb, String value) {
        if (!isUsable(value)) return;
        if (sb.length() > 0) sb.append(" · ");
        sb.append(value);
    }

    private static String queryVulkanVersion(PackageManager pm) {
        try {
            FeatureInfo[] features = pm.getSystemAvailableFeatures();
            if (features != null) {
                for (FeatureInfo f : features) {
                    if (f != null && "android.hardware.vulkan.version".equals(f.name)) {
                        int v = f.version;
                        int major = (v >> 22) & 0x3ff;
                        int minor = (v >> 12) & 0x3ff;
                        int patch = v & 0xfff;
                        return major + "." + minor + "." + patch
                                + " (0x" + String.format(Locale.US, "%08x", v) + ")";
                    }
                }
            }
        } catch (Exception ignored) {
        }
        return "系统未声明";
    }

    private static String display(String value) {
        return value == null ? "未声明" : (value.isEmpty() ? "（空）" : value);
    }

    private static boolean isBlank(String s) {
        return s == null || s.trim().isEmpty();
    }

    private LinearLayout addSection(LinearLayout parent, String name) {
        TextView header = new TextView(this);
        header.setText(name);
        header.setTextSize(TypedValue.COMPLEX_UNIT_SP, 12f);
        header.setTextColor(COLOR_MUTED);
        header.setTypeface(Typeface.DEFAULT_BOLD);
        header.setPadding(dp(4), 0, 0, dp(6));
        parent.addView(header);

        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setBackground(cardBackground());
        card.setPadding(dp(14), dp(4), dp(14), dp(4));
        parent.addView(card, lp(0, 0, 0, 16));
        return card;
    }

    private TextView addRow(LinearLayout card, String label, String value) {
        if (card.getChildCount() > 0) {
            View divider = new View(this);
            divider.setBackgroundColor(COLOR_DIVIDER);
            card.addView(divider, new LinearLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, dp(1)));
        }

        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setPadding(0, dp(9), 0, dp(9));

        TextView labelView = new TextView(this);
        labelView.setText(label);
        labelView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        labelView.setTextColor(COLOR_MUTED);
        row.addView(labelView, new LinearLayout.LayoutParams(dp(92),
                ViewGroup.LayoutParams.WRAP_CONTENT));

        TextView valueView = new TextView(this);
        valueView.setText(value);
        valueView.setTextSize(TypedValue.COMPLEX_UNIT_SP, 13f);
        valueView.setTextColor(COLOR_TEXT);
        valueView.setTypeface(Typeface.MONOSPACE);
        valueView.setTextIsSelectable(true);
        row.addView(valueView, new LinearLayout.LayoutParams(
                0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f));

        card.addView(row);
        return valueView;
    }

    private GradientDrawable cardBackground() {
        GradientDrawable d = rounded(COLOR_SURFACE, 10);
        d.setStroke(dp(1), COLOR_STROKE);
        return d;
    }

    private GradientDrawable rounded(int color, float radiusDp) {
        GradientDrawable d = new GradientDrawable();
        d.setColor(color);
        d.setCornerRadius(dp(radiusDp));
        return d;
    }

    private LinearLayout.LayoutParams lp(int l, int t, int r, int b) {
        LinearLayout.LayoutParams p = new LinearLayout.LayoutParams(
                ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        p.setMargins(l, t, r, b);
        return p;
    }

    private int dp(float value) {
        return Math.round(TypedValue.applyDimension(
                TypedValue.COMPLEX_UNIT_DIP, value, getResources().getDisplayMetrics()));
    }
}
