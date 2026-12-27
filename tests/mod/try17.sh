#!/usr/bin/env bash
# What Android 17's emulator does, for a few minutes: try17.sh <label>
mkdir -p seen; adb wait-for-device; adb shell 'getprop ro.build.version.release; getprop ro.build.fingerprint; dumpsys SurfaceFlinger | grep -E "^GLES" | cut -c1-160'
[ "$1" != buttons ] || adb shell 'cmd overlay enable-exclusive --category com.android.internal.systemui.navbar.threebutton; settings put secure navigation_mode 0'
adb shell 'settings put system screen_off_timeout 1800000; input keyevent KEYCODE_WAKEUP; wm dismiss-keyguard'
for i in 1 2 3 4 5 6; do sleep 20; echo "$i: $(adb logcat -d | grep -c 'Assertion failed: !rcEnc') faults, surfaceflinger $(adb shell pidof surfaceflinger), system $(adb shell pidof system_server)"; done
adb install -r apks/pocket-vr-x86_64.apk; adb shell 'appops set --uid com.flatplay.lab MANAGE_EXTERNAL_STORAGE allow; am start -n com.flatplay.lab/.Orders --es add demo --es open com.flatplay.demo.vulkan'; sleep 40
timeout 30 adb exec-out screencap -p > seen/screen.png; ls -la seen/screen.png; echo "after the demo: $(adb logcat -d | grep -c 'Assertion failed: !rcEnc') faults"
adb logcat -d > seen/log.txt; grep -aE "FlatDemo|FlatPlay|FlatPhone: (Vulkan output|session)" seen/log.txt | cut -c1-200 | tail -30; grep -aE "F DEBUG +: +(pid|Abort|#0[0-3])" seen/log.txt | cut -c32-200 | sort | uniq -c | sort -rn | head -12
