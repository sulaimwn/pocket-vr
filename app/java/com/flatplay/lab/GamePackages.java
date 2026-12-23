package com.flatplay.lab;

import android.annotation.TargetApi;
import android.content.ComponentName;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.ComponentInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.ProviderInfo;
import android.content.pm.ResolveInfo;
import android.content.pm.ServiceInfo;
import android.content.res.Resources;
import android.graphics.drawable.Drawable;

import java.util.Collections;
import java.util.List;

/**
 * Android's package manager, which does not know the opened game because it is
 * not installed. Questions about the game itself are answered from its own APK;
 * all others go to Android.
 */
final class GamePackages extends PassingPackages {
    private static final int SIGNED = GET_SIGNATURES | GET_SIGNING_CERTIFICATES;

    private final PackageManager real;
    private final PackageInfo about;
    private final String ours;

    GamePackages(PackageManager real, PackageInfo about, String ours) {
        super(real);
        this.real = real;
        this.about = about;
        this.ours = ours;
    }

    private boolean isGame(String name) { return about.packageName.equals(name); }
    private boolean isGame(ComponentName name) { return name != null && (isGame(name.getPackageName()) || ours.equals(name.getPackageName())); }

    // --- The game as a whole ------------------------------------------------------------
    private PackageInfo about(long flags) {
        // Who signed the game's file is in the file, which is as its maker made it.
        if ((flags & SIGNED) == 0 || (flags & GET_SIGNATURES) != 0 && about.signatures != null || (flags & GET_SIGNING_CERTIFICATES) != 0 && about.signingInfo != null)
            return about;
        PackageInfo signed = real.getPackageArchiveInfo(about.applicationInfo.sourceDir, SIGNED);
        if (signed != null) {
            about.signatures = signed.signatures;
            about.signingInfo = signed.signingInfo;
        }
        return about;
    }
    // Unity's older versions begin with VR only where the app that provides a headset's is
    // installed. Here that is this one, and they are told so.
    private static final String PROVIDER = "com.oculus.systemactivities";
    private String known(String name) { return PROVIDER.equals(name) ? ours : name; }

    @Override public PackageInfo getPackageInfo(String name, int flags) throws NameNotFoundException {
        return isGame(name) ? about(flags) : super.getPackageInfo(known(name), flags);
    }
    @TargetApi(33) @Override public PackageInfo getPackageInfo(String name, PackageInfoFlags flags) throws NameNotFoundException {
        return isGame(name) ? about(flags.getValue()) : super.getPackageInfo(known(name), flags);
    }
    @Override public ApplicationInfo getApplicationInfo(String name, int flags) throws NameNotFoundException {
        return isGame(name) ? about.applicationInfo : super.getApplicationInfo(known(name), flags);
    }
    @TargetApi(33) @Override public ApplicationInfo getApplicationInfo(String name, ApplicationInfoFlags flags)
            throws NameNotFoundException {
        return isGame(name) ? about.applicationInfo : super.getApplicationInfo(known(name), flags);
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
        return isGame(name) ? GameContext.allowed(permission, super.checkPermission(permission, ours)) : super.checkPermission(permission, name);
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

    // --- Its parts: by the game's name or by the one it runs under -----------------------
    private static <T extends ComponentInfo> T find(T[] all, String type) {
        if (all != null) for (T part : all) if (part.name.equals(type)) return part;
        return null;
    }
    private ActivityInfo screen(ComponentName name) {
        if (!isGame(name)) return null;
        String type = Parts.screenAt(GameContext.game(), name.getClassName());
        return GameContext.screen(type != null ? type : ClassMaker.parent(name.getClassName()));
    }
    private ServiceInfo service(ComponentName name) {
        if (!isGame(name)) return null;
        String type = Parts.serviceAt(GameContext.game(), name.getClassName());
        return find(about.services, type != null ? type : ClassMaker.parent(name.getClassName()));
    }
    private ActivityInfo receiver(ComponentName name) { return isGame(name) ? find(about.receivers, name.getClassName()) : null; }
    private ProviderInfo provider(ComponentName name) { return isGame(name) ? find(about.providers, name.getClassName()) : null; }
    private ProviderInfo provider(String authority) {
        if (about.providers != null) for (ProviderInfo p : about.providers)
            if (p.authority != null) for (String one : p.authority.split(";")) if (one.equals(authority)) return p;
        return null;
    }

    @Override public ActivityInfo getActivityInfo(ComponentName name, int flags) throws NameNotFoundException {
        ActivityInfo part = screen(name);
        return part != null ? part : super.getActivityInfo(name, flags);
    }
    @TargetApi(33) @Override public ActivityInfo getActivityInfo(ComponentName name, ComponentInfoFlags flags) throws NameNotFoundException {
        ActivityInfo part = screen(name);
        return part != null ? part : super.getActivityInfo(name, flags);
    }
    @Override public ServiceInfo getServiceInfo(ComponentName name, int flags) throws NameNotFoundException {
        ServiceInfo part = service(name);
        return part != null ? part : super.getServiceInfo(name, flags);
    }
    @TargetApi(33) @Override public ServiceInfo getServiceInfo(ComponentName name, ComponentInfoFlags flags) throws NameNotFoundException {
        ServiceInfo part = service(name);
        return part != null ? part : super.getServiceInfo(name, flags);
    }
    @Override public ActivityInfo getReceiverInfo(ComponentName name, int flags) throws NameNotFoundException {
        ActivityInfo part = receiver(name);
        return part != null ? part : super.getReceiverInfo(name, flags);
    }
    @TargetApi(33) @Override public ActivityInfo getReceiverInfo(ComponentName name, ComponentInfoFlags flags) throws NameNotFoundException {
        ActivityInfo part = receiver(name);
        return part != null ? part : super.getReceiverInfo(name, flags);
    }
    @Override public ProviderInfo getProviderInfo(ComponentName name, int flags) throws NameNotFoundException {
        ProviderInfo part = provider(name);
        return part != null ? part : super.getProviderInfo(name, flags);
    }
    @TargetApi(33) @Override public ProviderInfo getProviderInfo(ComponentName name, ComponentInfoFlags flags) throws NameNotFoundException {
        ProviderInfo part = provider(name);
        return part != null ? part : super.getProviderInfo(name, flags);
    }
    @Override public ProviderInfo resolveContentProvider(String authority, int flags) {
        ProviderInfo part = provider(authority);
        return part != null ? part : super.resolveContentProvider(authority, flags);
    }
    @TargetApi(33) @Override public ProviderInfo resolveContentProvider(String authority, ComponentInfoFlags flags) {
        ProviderInfo part = provider(authority);
        return part != null ? part : super.resolveContentProvider(authority, flags);
    }

    // Is there a screen, a service for this? The game's own are there when they are named.
    private ResolveInfo screenFor(Intent intent) {
        ActivityInfo part = intent == null ? null : screen(intent.getComponent());
        if (part == null) return null;
        ResolveInfo found = new ResolveInfo();
        found.activityInfo = part;
        return found;
    }
    private ResolveInfo serviceFor(Intent intent) {
        ServiceInfo part = intent == null ? null : service(intent.getComponent());
        if (part == null) return null;
        ResolveInfo found = new ResolveInfo();
        found.serviceInfo = part;
        return found;
    }
    @Override public ResolveInfo resolveActivity(Intent intent, int flags) {
        ResolveInfo own = screenFor(intent);
        return own != null ? own : super.resolveActivity(intent, flags);
    }
    @TargetApi(33) @Override public ResolveInfo resolveActivity(Intent intent, ResolveInfoFlags flags) {
        ResolveInfo own = screenFor(intent);
        return own != null ? own : super.resolveActivity(intent, flags);
    }
    @Override public List<ResolveInfo> queryIntentActivities(Intent intent, int flags) {
        ResolveInfo own = screenFor(intent);
        return own != null ? Collections.singletonList(own) : super.queryIntentActivities(intent, flags);
    }
    @TargetApi(33) @Override public List<ResolveInfo> queryIntentActivities(Intent intent, ResolveInfoFlags flags) {
        ResolveInfo own = screenFor(intent);
        return own != null ? Collections.singletonList(own) : super.queryIntentActivities(intent, flags);
    }
    @Override public ResolveInfo resolveService(Intent intent, int flags) {
        ResolveInfo own = serviceFor(intent);
        return own != null ? own : super.resolveService(intent, flags);
    }
    @TargetApi(33) @Override public ResolveInfo resolveService(Intent intent, ResolveInfoFlags flags) {
        ResolveInfo own = serviceFor(intent);
        return own != null ? own : super.resolveService(intent, flags);
    }
    @Override public List<ResolveInfo> queryIntentServices(Intent intent, int flags) {
        ResolveInfo own = serviceFor(intent);
        return own != null ? Collections.singletonList(own) : super.queryIntentServices(intent, flags);
    }
    @TargetApi(33) @Override public List<ResolveInfo> queryIntentServices(Intent intent, ResolveInfoFlags flags) {
        ResolveInfo own = serviceFor(intent);
        return own != null ? Collections.singletonList(own) : super.queryIntentServices(intent, flags);
    }
    @Override public Intent getLaunchIntentForPackage(String name) {
        if (!isGame(name)) return super.getLaunchIntentForPackage(name);
        return new Intent(Intent.ACTION_MAIN).addCategory(Intent.CATEGORY_LAUNCHER)
                .setComponent(new ComponentName(about.packageName, GameContext.game().screen)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
    }

    // Libraries switch parts of their app off and on. There is nothing to switch here.
    @Override public void setComponentEnabledSetting(ComponentName name, int state, int flags) {
        if (!isGame(name)) super.setComponentEnabledSetting(name, state, flags);
    }
    @Override public int getComponentEnabledSetting(ComponentName name) {
        return isGame(name) ? COMPONENT_ENABLED_STATE_DEFAULT : super.getComponentEnabledSetting(name);
    }
}
