package com.flatplay.lab;

import android.content.ContentResolver;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ActivityInfo;
import android.content.pm.ComponentInfo;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.ProviderInfo;
import android.content.pm.ResolveInfo;
import android.content.pm.ServiceInfo;
import android.content.res.Resources;
import android.content.res.XmlResourceParser;

import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

/**
 * Which calls the game's parts answer to, as its manifest says. Android knows that of
 * installed apps alone, and some games ask it about themselves: Unreal's look for a
 * screen of their own with the headset's mark, and play flat when there is none.
 */
final class Answers {
    private static final String ANDROID = "http://schemas.android.com/apk/res/android";
    enum Kind { SCREEN, SERVICE, RECEIVER, PROVIDER }

    private static final class One {
        final Kind kind;
        final ComponentInfo part;
        final IntentFilter filter = new IntentFilter();

        One(Kind kind, ComponentInfo part) {
            this.kind = kind;
            this.part = part;
        }
    }

    private final Resources resources;
    private final List<One> all = new ArrayList<>();

    Answers(PackageInfo about, Resources resources) {
        this.resources = resources;
        for (int cookie = 1; cookie < 32; cookie++) {
            try (XmlResourceParser xml = resources.getAssets().openXmlResourceParser(cookie, "AndroidManifest.xml")) {
                if (read(xml, about)) return;
            } catch (IOException | XmlPullParserException | RuntimeException none) {
                // Android's own files have none, or another.
            }
        }
    }

    /** The parts that answer `intent`, without a look at the parts it names itself. */
    List<ResolveInfo> to(Intent intent, Kind kind, long flags, ContentResolver content) {
        List<ResolveInfo> found = new ArrayList<>();
        for (One one : all) {
            if (one.kind != kind || !one.part.enabled) continue;
            boolean usual = one.filter.hasCategory(Intent.CATEGORY_DEFAULT);
            if (kind == Kind.SCREEN && (flags & PackageManager.MATCH_DEFAULT_ONLY) != 0 && !usual) continue;
            int match = one.filter.match(content, intent, false, "FlatPlay");
            if (match < 0) continue;
            ResolveInfo info = new ResolveInfo();
            if (kind == Kind.SERVICE) info.serviceInfo = (ServiceInfo) one.part;
            else if (kind == Kind.PROVIDER) info.providerInfo = (ProviderInfo) one.part;
            else info.activityInfo = (ActivityInfo) one.part;
            info.match = match;
            info.isDefault = usual;
            info.priority = one.filter.getPriority();
            if ((flags & PackageManager.GET_RESOLVED_FILTER) != 0) info.filter = one.filter;
            found.add(info);
        }
        found.sort((a, b) -> Integer.compare(b.priority, a.priority));
        return found;
    }

    private boolean read(XmlResourceParser xml, PackageInfo about) throws IOException, XmlPullParserException {
        ComponentInfo part = null;
        Kind kind = null;
        One one = null;
        for (int event = xml.getEventType(); event != XmlPullParser.END_DOCUMENT; event = xml.next()) {
            String tag = xml.getName();
            if (event == XmlPullParser.END_TAG && tag.equals("manifest")) break;
            if (event == XmlPullParser.END_TAG && tag.equals("intent-filter")) one = null;
            if (event != XmlPullParser.START_TAG) continue;
            switch (tag) {
                case "manifest":
                    if (!about.packageName.equals(xml.getAttributeValue(null, "package"))) return false;
                    break;
                case "activity":
                case "activity-alias": part = named(about.activities, about, xml); kind = Kind.SCREEN; break;
                case "service": part = named(about.services, about, xml); kind = Kind.SERVICE; break;
                case "receiver": part = named(about.receivers, about, xml); kind = Kind.RECEIVER; break;
                case "provider": part = named(about.providers, about, xml); kind = Kind.PROVIDER; break;
                case "intent-filter":
                    if (part == null) break;
                    one = new One(kind, part);
                    one.filter.setPriority(xml.getAttributeIntValue(ANDROID, "priority", 0));
                    all.add(one);
                    break;
                case "action": if (one != null) one.filter.addAction(text(xml, "name")); break;
                case "category": if (one != null) one.filter.addCategory(text(xml, "name")); break;
                case "data": if (one != null) data(one.filter, xml); break;
                case "application": break;
                default: if (one == null && xml.getDepth() <= 3) part = null; break;  // <queries> and others hold filters that are not the game's
            }
        }
        return true;
    }

    private void data(IntentFilter filter, XmlResourceParser xml) {
        String scheme = text(xml, "scheme"), host = text(xml, "host"), type = text(xml, "mimeType");
        if (scheme != null) filter.addDataScheme(scheme);
        if (host != null) filter.addDataAuthority(host, text(xml, "port"));
        String[] paths = {"path", "pathPrefix", "pathPattern"};  // in the order of PatternMatcher's numbers
        for (int i = 0; i < paths.length; i++) {
            String path = text(xml, paths[i]);
            if (path != null) filter.addDataPath(path, i);
        }
        try {
            if (type != null) filter.addDataType(type);
        } catch (IntentFilter.MalformedMimeTypeException none) {
            // Android leaves it out too.
        }
    }

    private String text(XmlResourceParser xml, String name) {
        int id = xml.getAttributeResourceValue(ANDROID, name, 0);
        return id != 0 ? resources.getString(id) : xml.getAttributeValue(ANDROID, name);
    }

    private static <T extends ComponentInfo> T named(T[] all, PackageInfo about, XmlResourceParser xml) {
        String name = xml.getAttributeValue(ANDROID, "name");
        if (name == null || all == null) return null;
        if (name.startsWith(".")) name = about.packageName + name;
        else if (!name.contains(".")) name = about.packageName + "." + name;
        for (T part : all) if (part.name.equals(name)) return part;
        return null;
    }
}
