package com.flatplay.lab;

import android.annotation.TargetApi;
import android.content.ComponentName;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.content.pm.ApplicationInfo;
import android.content.pm.ComponentInfo;
import android.content.pm.FeatureInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.PermissionInfo;
import android.content.pm.ProviderInfo;
import android.content.pm.ResolveInfo;
import android.content.pm.ServiceInfo;
import android.content.pm.Signature;
import android.content.pm.SigningInfo;
import android.content.res.Resources;
import android.graphics.drawable.Drawable;

import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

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
    // installed. Here that is this one, and they are told so. Games made with Oculus' own
    // framework look for their letters in it, which each brings itself as well: they find those.
    private static final String PROVIDER = "com.oculus.systemactivities";
    private String known(String name) { return PROVIDER.equals(name) && GameContext.game().has("libunity.so") ? ours : name; }
    private boolean isForLetters(String name) {
        return PROVIDER.equals(name) && GameContext.current().getResources().getIdentifier("efigs", "raw", about.packageName) != 0;
    }
    private ApplicationInfo letters() {
        ApplicationInfo info = new ApplicationInfo(about.applicationInfo);
        info.packageName = PROVIDER;
        return info;
    }

    // Google's services on a phone turn away a game that they do not know as installed, some with an error that ends it.
    // A headset has none, and games go on without them: so for the game they are not there.
    static boolean isGoogles(String name) { return "com.google.android.gms".equals(name) || "com.google.android.gsf".equals(name) || "com.android.vending".equals(name); }
    private static String there(String name) throws NameNotFoundException {
        if (isGoogles(name)) throw new NameNotFoundException(name);
        return name;
    }
    private static boolean isGoogles(ResolveInfo found) {
        ComponentInfo part = found == null ? null : found.serviceInfo != null ? found.serviceInfo : found.providerInfo;
        return part != null && isGoogles(part.packageName);
    }
    private static List<ResolveInfo> without(List<ResolveInfo> found) {
        List<ResolveInfo> rest = new ArrayList<>(found);
        rest.removeIf(GamePackages::isGoogles);
        return rest;
    }
    @Override public List<PackageInfo> getInstalledPackages(int flags) {
        List<PackageInfo> all = new ArrayList<>(super.getInstalledPackages(flags));
        all.removeIf(one -> isGoogles(one.packageName));
        return all;
    }
    @Override public List<ApplicationInfo> getInstalledApplications(int flags) {
        List<ApplicationInfo> all = new ArrayList<>(super.getInstalledApplications(flags));
        all.removeIf(one -> isGoogles(one.packageName));
        return all;
    }

    @Override public PackageInfo getPackageInfo(String name, int flags) throws NameNotFoundException {
        return isGame(name) ? about(flags) : super.getPackageInfo(known(there(name)), flags);
    }
    @TargetApi(33) @Override public PackageInfo getPackageInfo(String name, PackageInfoFlags flags) throws NameNotFoundException {
        return isGame(name) ? about(flags.getValue()) : super.getPackageInfo(known(there(name)), flags);
    }
    @Override public ApplicationInfo getApplicationInfo(String name, int flags) throws NameNotFoundException {
        return isGame(name) ? about.applicationInfo : isForLetters(name) ? letters() : super.getApplicationInfo(known(there(name)), flags);
    }
    @TargetApi(33) @Override public ApplicationInfo getApplicationInfo(String name, ApplicationInfoFlags flags)
            throws NameNotFoundException {
        return isGame(name) ? about.applicationInfo : isForLetters(name) ? letters() : super.getApplicationInfo(known(there(name)), flags);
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
    // Godot's games look a permission up before they ask for it. A headset's own are unknown to a phone.
    @Override public PermissionInfo getPermissionInfo(String name, int flags) throws NameNotFoundException {
        if (!GameContext.namesHeadsets(name)) return super.getPermissionInfo(name, flags);
        PermissionInfo info = new PermissionInfo();
        info.name = name;
        info.packageName = ours;
        info.protectionLevel = PermissionInfo.PROTECTION_DANGEROUS;
        return info;
    }
    // What a headset says it has, as far as this app stands in for it; everything else is the phone's own. Without the
    // first, Godot's games and those that also have a flat side stay flat.
    private static final Map<String, Integer> HAS = new HashMap<>();
    static {
        for (String name : new String[] {"oculus.hardware.standalone_vr", "oculus.software.handtracking", "oculus.software.guardian",
                "horizonos.software.horizon_os", "metavr.hardware.controllers", "metavr.hardware.hands"}) HAS.put(name, 0);
        HAS.put("oculus.software.vr.app.hybrid", 2);
    }
    // Its cameras, for a game that can use them (PhoneSettings.room).
    private boolean names(String name) {
        if ("com.oculus.feature.PASSTHROUGH".equals(name) && about.reqFeatures != null) for (FeatureInfo f : about.reqFeatures) if (name.equals(f.name)) return true;
        return false;
    }
    /** Android answers this only to apps whose manifest names that permission, as the game's own may, and ends any other with an error. */
    @Override public boolean canRequestPackageInstalls() {
        try {
            return super.canRequestPackageInstalls();
        } catch (SecurityException notNamed) {
            return false;
        }
    }

    @Override public boolean hasSystemFeature(String name) { return HAS.containsKey(name) || names(name) || super.hasSystemFeature(name); }
    @Override public boolean hasSystemFeature(String name, int version) {
        Integer has = HAS.get(name);
        return has != null ? version <= has : super.hasSystemFeature(name, version);
    }
    @Override public FeatureInfo[] getSystemAvailableFeatures() {
        List<FeatureInfo> all = new ArrayList<>(Arrays.asList(super.getSystemAvailableFeatures()));
        HAS.forEach((name, version) -> {
            FeatureInfo one = new FeatureInfo();
            one.name = name;
            one.version = version;
            all.add(one);
        });
        return all.toArray(new FeatureInfo[0]);
    }

    // By the signature in the game's own file.
    @Override public boolean hasSigningCertificate(String name, byte[] certificate, int type) {
        if (!isGame(name)) return super.hasSigningCertificate(name, certificate, type);
        SigningInfo info = about(GET_SIGNING_CERTIFICATES).signingInfo;
        if (info == null) return false;
        for (Signature one : info.hasMultipleSigners() ? info.getApkContentsSigners() : info.getSigningCertificateHistory()) {
            try {
                byte[] own = one.toByteArray();
                if (Arrays.equals(certificate, type == CERT_INPUT_SHA256 ? MessageDigest.getInstance("SHA-256").digest(own) : own)) return true;
            } catch (NoSuchAlgorithmException never) {
                return false;
            }
        }
        return false;
    }
    @Override public int checkSignatures(String one, String other) {
        return isGame(one) && isGame(other) ? SIGNATURE_MATCH : isGame(one) || isGame(other) ? SIGNATURE_NO_MATCH : super.checkSignatures(one, other);
    }
    @TargetApi(31) @Override public int getTargetSdkVersion(String name) throws NameNotFoundException {
        return isGame(name) ? about.applicationInfo.targetSdkVersion : super.getTargetSdkVersion(name);
    }
    @Override public int getApplicationEnabledSetting(String name) {
        return isGame(name) ? COMPONENT_ENABLED_STATE_DEFAULT : super.getApplicationEnabledSetting(name);
    }
    @Override public Drawable getActivityIcon(ComponentName name) throws NameNotFoundException {
        return isGame(name) ? super.getApplicationIcon(about.applicationInfo) : super.getActivityIcon(name);
    }
    @Override public Drawable getApplicationLogo(String name) throws NameNotFoundException { return isGame(name) ? null : super.getApplicationLogo(name); }
    @Override public Drawable getApplicationBanner(String name) throws NameNotFoundException { return isGame(name) ? null : super.getApplicationBanner(name); }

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
    private static ProviderInfo withoutGoogles(ProviderInfo found) { return found != null && isGoogles(found.packageName) ? null : found; }
    @Override public ProviderInfo resolveContentProvider(String authority, int flags) {
        ProviderInfo part = provider(authority);
        return part != null ? part : withoutGoogles(super.resolveContentProvider(authority, flags));
    }
    @TargetApi(33) @Override public ProviderInfo resolveContentProvider(String authority, ComponentInfoFlags flags) {
        ProviderInfo part = provider(authority);
        return part != null ? part : withoutGoogles(super.resolveContentProvider(authority, flags));
    }

    // Is there a screen, a service for this? The game's own are there when they are named, or answer to it (Answers).
    private Answers answers;
    private synchronized List<ResolveInfo> own(Intent intent, Answers.Kind kind, long flags) {
        if (intent == null) return Collections.emptyList();
        ComponentName name = intent.getComponent();
        if (name != null) {
            ResolveInfo found = new ResolveInfo();
            switch (kind) {
                case SCREEN: found.activityInfo = screen(name); break;
                case SERVICE: found.serviceInfo = service(name); break;
                case RECEIVER: found.activityInfo = receiver(name); break;
                default: found.providerInfo = provider(name); break;
            }
            return found.activityInfo == null && found.serviceInfo == null && found.providerInfo == null ? Collections.emptyList() : Collections.singletonList(found);
        }
        if (intent.getPackage() != null && !isGame(intent.getPackage()) && !ours.equals(intent.getPackage())) return Collections.emptyList();
        if (answers == null) answers = new Answers(about, GameContext.current().getResources());
        return answers.to(intent, kind, flags, GameContext.current().getContentResolver());
    }
    // One that names no game's part, nor the game, is also for the phone's other apps.
    private boolean ownOnly(Intent intent) {
        return intent != null && (isGame(intent.getComponent()) || isGame(intent.getPackage()) || ours.equals(intent.getPackage()));
    }
    private ResolveInfo first(Intent intent, Answers.Kind kind, long flags, ResolveInfo others) {
        if (others != null && !isGoogles(others)) return others;
        List<ResolveInfo> own = own(intent, kind, flags);
        return own.isEmpty() ? null : own.get(0);
    }
    private List<ResolveInfo> every(Intent intent, Answers.Kind kind, long flags, List<ResolveInfo> others) {
        List<ResolveInfo> own = own(intent, kind, flags);
        if (own.isEmpty()) return without(others);
        List<ResolveInfo> all = new ArrayList<>(own);
        all.addAll(without(others));
        return all;
    }

    /** The screen of the game that answers a call within the game; null when none does. */
    ActivityInfo screenFor(Intent intent) {
        List<ResolveInfo> own = own(intent, Answers.Kind.SCREEN, 0);
        return own.isEmpty() ? null : own.get(0).activityInfo;
    }
    /** The same for its services. */
    ServiceInfo serviceFor(Intent intent) {
        List<ResolveInfo> own = own(intent, Answers.Kind.SERVICE, 0);
        return own.isEmpty() ? null : own.get(0).serviceInfo;
    }

    private static final List<ResolveInfo> NONE = Collections.emptyList();
    @Override public ResolveInfo resolveActivity(Intent intent, int flags) {
        return first(intent, Answers.Kind.SCREEN, flags, ownOnly(intent) ? null : super.resolveActivity(intent, flags));
    }
    @TargetApi(33) @Override public ResolveInfo resolveActivity(Intent intent, ResolveInfoFlags flags) {
        return first(intent, Answers.Kind.SCREEN, flags.getValue(), ownOnly(intent) ? null : super.resolveActivity(intent, flags));
    }
    @Override public List<ResolveInfo> queryIntentActivities(Intent intent, int flags) {
        return every(intent, Answers.Kind.SCREEN, flags, ownOnly(intent) ? NONE : super.queryIntentActivities(intent, flags));
    }
    @TargetApi(33) @Override public List<ResolveInfo> queryIntentActivities(Intent intent, ResolveInfoFlags flags) {
        return every(intent, Answers.Kind.SCREEN, flags.getValue(), ownOnly(intent) ? NONE : super.queryIntentActivities(intent, flags));
    }
    @Override public ResolveInfo resolveService(Intent intent, int flags) {
        return first(intent, Answers.Kind.SERVICE, flags, ownOnly(intent) ? null : super.resolveService(intent, flags));
    }
    @TargetApi(33) @Override public ResolveInfo resolveService(Intent intent, ResolveInfoFlags flags) {
        return first(intent, Answers.Kind.SERVICE, flags.getValue(), ownOnly(intent) ? null : super.resolveService(intent, flags));
    }
    @Override public List<ResolveInfo> queryIntentServices(Intent intent, int flags) {
        return every(intent, Answers.Kind.SERVICE, flags, ownOnly(intent) ? NONE : super.queryIntentServices(intent, flags));
    }
    @TargetApi(33) @Override public List<ResolveInfo> queryIntentServices(Intent intent, ResolveInfoFlags flags) {
        return every(intent, Answers.Kind.SERVICE, flags.getValue(), ownOnly(intent) ? NONE : super.queryIntentServices(intent, flags));
    }
    @Override public List<ResolveInfo> queryBroadcastReceivers(Intent intent, int flags) {
        return every(intent, Answers.Kind.RECEIVER, flags, ownOnly(intent) ? NONE : super.queryBroadcastReceivers(intent, flags));
    }
    @TargetApi(33) @Override public List<ResolveInfo> queryBroadcastReceivers(Intent intent, ResolveInfoFlags flags) {
        return every(intent, Answers.Kind.RECEIVER, flags.getValue(), ownOnly(intent) ? NONE : super.queryBroadcastReceivers(intent, flags));
    }
    @Override public List<ResolveInfo> queryIntentContentProviders(Intent intent, int flags) {
        return every(intent, Answers.Kind.PROVIDER, flags, ownOnly(intent) ? NONE : super.queryIntentContentProviders(intent, flags));
    }
    @TargetApi(33) @Override public List<ResolveInfo> queryIntentContentProviders(Intent intent, ResolveInfoFlags flags) {
        return every(intent, Answers.Kind.PROVIDER, flags.getValue(), ownOnly(intent) ? NONE : super.queryIntentContentProviders(intent, flags));
    }
    @Override public Intent getLaunchIntentForPackage(String name) {
        if (!isGame(name)) return isGoogles(name) ? null : super.getLaunchIntentForPackage(name);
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
