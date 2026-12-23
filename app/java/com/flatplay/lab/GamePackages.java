package com.flatplay.lab;

import android.annotation.TargetApi;
import android.content.ComponentName;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.res.Resources;
import android.graphics.drawable.Drawable;

/**
 * Android's package manager, which does not know the opened game because it is
 * not installed. Questions about the game itself are answered from its own APK;
 * all others go to Android.
 */
final class GamePackages extends PassingPackages {
    private final PackageInfo about;
    private final String ours;

    GamePackages(PackageManager real, PackageInfo about, String ours) {
        super(real);
        this.about = about;
        this.ours = ours;
    }

    private boolean isGame(String name) { return about.packageName.equals(name); }

    @Override public PackageInfo getPackageInfo(String name, int flags) throws NameNotFoundException {
        return isGame(name) ? about : super.getPackageInfo(name, flags);
    }
    @TargetApi(33) @Override public PackageInfo getPackageInfo(String name, PackageInfoFlags flags) throws NameNotFoundException {
        return isGame(name) ? about : super.getPackageInfo(name, flags);
    }
    @Override public ApplicationInfo getApplicationInfo(String name, int flags) throws NameNotFoundException {
        return isGame(name) ? about.applicationInfo : super.getApplicationInfo(name, flags);
    }
    @TargetApi(33) @Override public ApplicationInfo getApplicationInfo(String name, ApplicationInfoFlags flags)
            throws NameNotFoundException {
        return isGame(name) ? about.applicationInfo : super.getApplicationInfo(name, flags);
    }

    // The start screen's own entry, asked for by the game's name or by the one it runs under.
    private ActivityInfo screen(ComponentName name) {
        if (name == null || !(isGame(name.getPackageName()) || ours.equals(name.getPackageName()))) return null;
        if (about.activities != null)
            for (ActivityInfo a : about.activities) if (a.name.equals(name.getClassName())) return a;
        return GameContext.screenInfo();
    }
    @Override public ActivityInfo getActivityInfo(ComponentName name, int flags) throws NameNotFoundException {
        ActivityInfo screen = screen(name);
        return screen != null ? screen : super.getActivityInfo(name, flags);
    }
    @TargetApi(33) @Override public ActivityInfo getActivityInfo(ComponentName name, ComponentInfoFlags flags)
            throws NameNotFoundException {
        ActivityInfo screen = screen(name);
        return screen != null ? screen : super.getActivityInfo(name, flags);
    }

    @Override public Resources getResourcesForApplication(String name) throws NameNotFoundException {
        return isGame(name) ? GameContext.current().getResources() : super.getResourcesForApplication(name);
    }
    @Override public CharSequence getApplicationLabel(ApplicationInfo info) {
        return isGame(info.packageName) ? GameContext.game().label : super.getApplicationLabel(info);
    }
    @Override public Drawable getApplicationIcon(String name) throws NameNotFoundException {
        return isGame(name) ? super.getApplicationIcon(about.applicationInfo) : super.getApplicationIcon(name);
    }
    // What this app may do is what the game may do.
    @Override public int checkPermission(String permission, String name) {
        return super.checkPermission(permission, isGame(name) ? ours : name);
    }
    // Not installed, so by nobody.
    @Override public String getInstallerPackageName(String name) {
        return isGame(name) ? null : super.getInstallerPackageName(name);
    }
    @Override public int[] getPackageGids(String name) throws NameNotFoundException {
        return super.getPackageGids(isGame(name) ? ours : name);
    }
    @Override public int getPackageUid(String name, int flags) throws NameNotFoundException {
        return super.getPackageUid(isGame(name) ? ours : name, flags);
    }
}
