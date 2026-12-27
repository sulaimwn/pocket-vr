package com.flatplay.lab;

import java.io.ByteArrayOutputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collection;
import java.util.Collections;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;
import java.util.TreeSet;
import java.util.zip.Adler32;

/**
 * Android makes a game's screens, services and application itself, and only their
 * own classes can say what they see around them (attachBaseContext). This writes
 * such classes for any game: children of the game's own, as Android's class file
 * (dex), each saying no more than
 *
 *   public class TheirScreen$FlatPlay extends TheirScreen {
 *       public void attachBaseContext(Context c) { super.attachBaseContext(Shell.wrap(c)); }
 *       public void onCreate(Bundle b) { Shell.before(this); super.onCreate(b); Shell.after(this); }
 *       ...
 *   }
 *
 * The game's APK stays as it is. Uses only java.*.
 */
final class ClassMaker {
    static final String CHILD = "$FlatPlay";
    private static final String NUMBERS = "[I", WORDS = "[Ljava/lang/String;", INTENTS = "[Landroid/content/Intent;", SHELL = "Lcom/flatplay/lab/Shell;", CONTEXT = "Landroid/content/Context;", BUNDLE = "Landroid/os/Bundle;",
            INTENT = "Landroid/content/Intent;", ACTIVITY = "Landroid/app/Activity;", APPLICATION = "Landroid/app/Application;", SERVICE = "Landroid/app/Service;", BINDER = "Landroid/os/IBinder;";
    /** By these names a service's child calls the game's own methods, for Shell. */
    static final String CREATE = "flat$onCreate", START = "flat$onStartCommand", BIND = "flat$onBind", DESTROY = "flat$onDestroy";

    private final List<Made> made = new ArrayList<>();
    private final Map<String, Method> methods = new TreeMap<>();

    /** In the package of the class it stands for, which may keep things to itself; Android's own packages take no more classes. */
    static String child(String type) {
        return type.startsWith("android.") ? "com.flatplay.lab.made." + type.substring(type.lastIndexOf('.') + 1) : type + CHILD;
    }

    /** The class a child stands for; the name itself for any other class. */
    static String parent(String type) { return type.endsWith(CHILD) ? type.substring(0, type.length() - CHILD.length()) : type; }

    // --- What the children say. v0 is the object, v1 and on what it was called with; with values of its own (saysWith), those come first. ---
    /** `locked` holds the names of methods the game does not let a child replace; `halved`: .NET has another half of it (Shell.made). */
    void screen(String type, Collection<String> locked, boolean halved) {
        Made c = begin(type, halved);
        c.passes("attachBaseContext", CONTEXT, "wrap", locked);
        c.says("onCreate", "V", new String[] {BUNDLE}, locked,
                0x1071, shell("before", "V", ACTIVITY), 0x0000, 0x206f, c.parents("onCreate", "V", BUNDLE), 0x0010,
                0x1071, shell("after", "V", ACTIVITY), 0x0000, 0x000e);
        c.passes("onNewIntent", INTENT, "received", locked);
        c.passes("setRequestedOrientation", "I", "turned", locked);
        c.says("startActivityForResult", "V", new String[] {INTENT, "I", BUNDLE}, locked,
                0x1071, shell("sent", INTENT, INTENT), 0x0001, 0x010c,
                0x406f, c.parents("startActivityForResult", "V", INTENT, "I", BUNDLE), 0x3210, 0x000e);
        c.says("startActivityIfNeeded", "Z", new String[] {INTENT, "I", BUNDLE}, locked,
                0x1071, shell("sent", INTENT, INTENT), 0x0001, 0x010c,
                0x406f, c.parents("startActivityIfNeeded", "Z", INTENT, "I", BUNDLE), 0x3210, 0x000a, 0x000f);
        c.says("startActivities", "V", new String[] {INTENTS, BUNDLE}, locked,
                0x1071, shell("sent", INTENTS, INTENTS), 0x0001, 0x010c,
                0x306f, c.parents("startActivities", "V", INTENTS, BUNDLE), 0x0210, 0x000e);
        // if (Shell.leaves(this)) super.finishAndRemoveTask();
        c.saysWith(1, "finishAndRemoveTask", "V", new String[0], locked,
                0x1071, shell("leaves", "Z", ACTIVITY), 0x0001, 0x000a, 0x0038, 0x0005,
                0x106f, c.parents("finishAndRemoveTask", "V"), 0x0001, 0x000e);
        c.says("onRequestPermissionsResult", "V", new String[] {"I", WORDS, NUMBERS}, locked,
                0x2071, shell("allowed", NUMBERS, WORDS, NUMBERS), 0x0032, 0x030c,
                0x406f, c.parents("onRequestPermissionsResult", "V", "I", WORDS, NUMBERS), 0x3210, 0x000e);
    }

    void service(String type, Collection<String> locked, boolean halved) {
        Made c = begin(type, halved);
        c.passes("attachBaseContext", CONTEXT, "wrap", locked);
        // Shell calls the game's own by another name: void flat$onCreate() { super.onCreate(); }
        c.says("onCreate", "V", new String[0], locked, 0x1071, shell("created", "V", SERVICE), 0x0000, 0x000e);
        if (!locked.contains("onCreate")) c.says(CREATE, "V", new String[0], locked, 0x106f, c.parents("onCreate", "V"), 0x0000, 0x000e);
        // Whatever the game answers: its own process may not come back for a service alone, without its screen
        // (Shell.begun(this, i, a, b); return START_NOT_STICKY;).
        c.says("onStartCommand", "I", new String[] {INTENT, "I", "I"}, locked, 0x4071, shell("begun", "V", SERVICE, INTENT, "I", "I"), 0x3210, 0x2012, 0x000f);
        if (!locked.contains("onStartCommand"))
            c.says(START, "I", new String[] {INTENT, "I", "I"}, locked, 0x406f, c.parents("onStartCommand", "I", INTENT, "I", "I"), 0x3210, 0x000a, 0x000f);
        c.says("onDestroy", "V", new String[0], locked, 0x1071, shell("destroyed", "V", SERVICE), 0x0000, 0x000e);
        if (!locked.contains("onDestroy")) c.says(DESTROY, "V", new String[0], locked, 0x106f, c.parents("onDestroy", "V"), 0x0000, 0x000e);
        // return Shell.bound(this, i);
        c.says("onBind", BINDER, new String[] {INTENT}, locked, 0x2071, shell("bound", BINDER, SERVICE, INTENT), 0x0010, 0x000c, 0x0011);
        if (!locked.contains("onBind")) c.says(BIND, BINDER, new String[] {INTENT}, locked, 0x206f, c.parents("onBind", BINDER, INTENT), 0x0010, 0x000c, 0x0011);
    }

    void application(String type, Collection<String> locked) {
        Made c = begin(type, false);
        c.passes("attachBaseContext", CONTEXT, "open", locked);
        c.says("onCreate", "V", new String[0], locked,
                0x1071, shell("before", "V", APPLICATION), 0x0000, 0x106f, c.parents("onCreate", "V"), 0x0000, 0x000e);
    }

    // --- Collecting --------------------------------------------------------------------
    private static final class Method implements Comparable<Method> {
        final String type, name, returns;
        final String[] takes;
        int[] order;  // type, name and prototype by number

        Method(String type, String name, String returns, String[] takes) {
            this.type = type;
            this.name = name;
            this.returns = returns;
            this.takes = takes;
        }
        String shorty() {
            StringBuilder s = new StringBuilder(returns.length() == 1 ? returns : "L");
            for (String t : takes) s.append(t.length() == 1 ? t : "L");
            return s.toString();
        }
        @Override public int compareTo(Method other) { return compare(order, other.order); }
    }

    // As Arrays.compare, which Android has only since 13.
    private static int compare(int[] a, int[] b) {
        for (int i = 0; i < Math.min(a.length, b.length); i++) if (a[i] != b[i]) return Integer.compare(a[i], b[i]);
        return a.length - b.length;
    }

    private static final class Body {
        final Method method;
        final int hands;       // the object and what the method takes, each one value wide
        final int spare;       // values of its own
        final Object[] units;  // of 16 bits: numbers, and methods for theirs
        int at;

        Body(Method method, int spare, Object[] units) {
            this.method = method;
            this.spare = spare;
            this.units = units;
            hands = 1 + method.takes.length;
        }
    }

    private final class Made {
        final String own, parent;
        final Body maker;
        final List<Body> bodies = new ArrayList<>();
        int inside;

        Made(String type, boolean halved) {
            parent = descriptor(type);
            own = descriptor(child(type));
            Method first = method(parent, "<init>", "V");
            maker = new Body(method(own, "<init>", "V"), 0, halved
                    ? new Object[] {0x1070, first, 0x0000, 0x1071, shell("made", "V", "Ljava/lang/Object;"), 0x0000, 0x000e}
                    : new Object[] {0x1070, first, 0x0000, 0x000e});
        }
        Method parents(String name, String returns, String... takes) { return method(parent, name, returns, takes); }
        void says(String name, String returns, String[] takes, Collection<String> locked, Object... units) { saysWith(0, name, returns, takes, locked, units); }
        void saysWith(int spare, String name, String returns, String[] takes, Collection<String> locked, Object... units) {
            if (!locked.contains(name)) bodies.add(new Body(method(own, name, returns, takes), spare, units));
        }
        // name(x) { super.name(Shell.through(x)); }
        void passes(String name, String takes, String through, Collection<String> locked) {
            says(name, "V", new String[] {takes}, locked, 0x1071, shell(through, takes, takes), 0x0001,
                    takes.length() == 1 ? 0x010a : 0x010c, 0x206f, parents(name, "V", takes), 0x0010, 0x000e);
        }
    }

    private Made begin(String type, boolean halved) {
        Made c = new Made(type, halved);
        made.add(c);
        return c;
    }
    private Method shell(String name, String returns, String... takes) { return method(SHELL, name, returns, takes); }
    private Method method(String type, String name, String returns, String... takes) {
        return methods.computeIfAbsent(type + name + returns + String.join("", takes), key -> new Method(type, name, returns, takes));
    }
    private static String descriptor(String type) { return "L" + type.replace('.', '/') + ";"; }

    // --- The class file ----------------------------------------------------------------
    // https://source.android.com/docs/core/runtime/dex-format
    byte[] write() throws IOException {
        // A method that is replaced nowhere may have left a mention behind: keep only what is used.
        TreeSet<String> names = new TreeSet<>(), types = new TreeSet<>();
        List<Method> used = new ArrayList<>();
        List<Body> bodies = new ArrayList<>();
        for (Made c : made) {
            Collections.addAll(types, c.own, c.parent);
            bodies.add(c.maker);
            bodies.addAll(c.bodies);
        }
        for (Body b : bodies) {
            if (!used.contains(b.method)) used.add(b.method);
            for (Object unit : b.units) if (unit instanceof Method && !used.contains((Method) unit)) used.add((Method) unit);
        }
        for (Method m : used) {
            Collections.addAll(names, m.name, m.shorty());
            Collections.addAll(types, m.type, m.returns);
            Collections.addAll(types, m.takes);
        }
        names.addAll(types);

        // Every table is sorted, each by the numbers of the one before.
        List<String> strings = new ArrayList<>(names), typeList = new ArrayList<>(types);
        TreeMap<int[], Method> prototypes = new TreeMap<>(ClassMaker::compare);
        for (Method m : used) prototypes.put(prototype(m, typeList), m);
        List<int[]> prototypeList = new ArrayList<>(prototypes.keySet());
        for (Method m : used) {
            int number = 0;
            while (!Arrays.equals(prototypeList.get(number), prototype(m, typeList))) number++;
            m.order = new int[] {typeList.indexOf(m.type), strings.indexOf(m.name), number};
        }
        Collections.sort(used);

        int stringsAt = 0x70, typesAt = stringsAt + 4 * strings.size(), prototypesAt = typesAt + 4 * typeList.size();
        int methodsAt = prototypesAt + 12 * prototypeList.size(), classesAt = methodsAt + 8 * used.size(), dataAt = classesAt + 32 * made.size();
        int room = dataAt + 1024 + 64 * bodies.size() + 32 * prototypeList.size();
        for (String s : strings) room += 8 + 3 * s.length();
        ByteBuffer out = ByteBuffer.allocate(room).order(ByteOrder.LITTLE_ENDIAN);
        List<int[]> map = new ArrayList<>();  // kind, how many, where
        Collections.addAll(map, new int[] {0, 1, 0}, new int[] {1, strings.size(), stringsAt}, new int[] {2, typeList.size(), typesAt},
                new int[] {3, prototypeList.size(), prototypesAt}, new int[] {5, used.size(), methodsAt}, new int[] {6, made.size(), classesAt});
        out.position(dataAt);

        int codeAt = align(out);
        for (Body b : bodies) {
            b.at = align(out);
            int calls = 0;  // the most values one of its calls hands on
            for (Object unit : b.units) if (unit instanceof Integer && (((Integer) unit & 0xff) >= 0x6e && ((Integer) unit & 0xff) <= 0x72)) calls = Math.max(calls, (Integer) unit >> 12);
            out.putShort((short) (b.spare + b.hands)).putShort((short) b.hands).putShort((short) calls).putShort((short) 0).putInt(0).putInt(b.units.length);
            for (Object unit : b.units) out.putShort((short) (unit instanceof Method ? used.indexOf((Method) unit) : (Integer) unit));
        }
        map.add(new int[] {0x2001, bodies.size(), codeAt});

        // The lists of what methods take.
        int listsAt = align(out), lists = 0;
        int[] takesAt = new int[prototypeList.size()];
        for (int i = 0; i < takesAt.length; i++) {
            int[] p = prototypeList.get(i);
            if (p.length == 1) continue;
            takesAt[i] = align(out);
            out.putInt(p.length - 1);
            for (int t = 1; t < p.length; t++) out.putShort((short) p[t]);
            lists++;
        }
        map.add(new int[] {0x1001, lists, listsAt});

        int wordsAt = out.position();
        int[] wordAt = new int[strings.size()];
        for (int i = 0; i < wordAt.length; i++) {
            wordAt[i] = out.position();
            number(out, strings.get(i).length());
            ByteArrayOutputStream word = new ByteArrayOutputStream();
            new DataOutputStream(word).writeUTF(strings.get(i));  // the same encoding, after two bytes of length
            out.put(word.toByteArray(), 2, word.size() - 2).put((byte) 0);
        }
        map.add(new int[] {0x2002, wordAt.length, wordsAt});

        // Each class's own methods: first the one that makes it, then the others in their order.
        int insideAt = out.position();
        for (Made c : made) {
            c.inside = out.position();
            for (int count : new int[] {0, 0, 1, c.bodies.size()}) number(out, count);
            number(out, used.indexOf(c.maker.method));
            number(out, 0x10001);
            number(out, c.maker.at);
            c.bodies.sort((a, b) -> used.indexOf(a.method) - used.indexOf(b.method));
            int last = 0;
            for (Body b : c.bodies) {
                int index = used.indexOf(b.method);
                number(out, index - last);
                number(out, 1);
                number(out, b.at);
                last = index;
            }
        }
        map.add(new int[] {0x2000, made.size(), insideAt});

        int mapAt = align(out);
        map.add(new int[] {0x1000, 1, mapAt});
        out.putInt(map.size());
        for (int[] part : map) out.putInt(part[0]).putInt(part[1]).putInt(part[2]);
        int size = out.position();

        out.position(stringsAt);
        for (int at : wordAt) out.putInt(at);
        for (String type : typeList) out.putInt(strings.indexOf(type));
        for (int i = 0; i < takesAt.length; i++)
            out.putInt(strings.indexOf(prototypes.get(prototypeList.get(i)).shorty())).putInt(prototypeList.get(i)[0]).putInt(takesAt[i]);
        for (Method m : used) out.putShort((short) m.order[0]).putShort((short) m.order[2]).putInt(m.order[1]);
        for (Made c : made)
            out.putInt(typeList.indexOf(c.own)).putInt(1).putInt(typeList.indexOf(c.parent)).putInt(0).putInt(-1).putInt(0).putInt(c.inside).putInt(0);

        out.position(0);
        out.put(new byte[] {'d', 'e', 'x', '\n', '0', '3', '5', 0}).position(32);
        out.putInt(size).putInt(0x70).putInt(0x12345678).putInt(0).putInt(0).putInt(mapAt);
        out.putInt(strings.size()).putInt(stringsAt).putInt(typeList.size()).putInt(typesAt);
        out.putInt(prototypeList.size()).putInt(prototypesAt).putInt(0).putInt(0);
        out.putInt(used.size()).putInt(methodsAt).putInt(made.size()).putInt(classesAt).putInt(size - dataAt).putInt(dataAt);
        return seal(Arrays.copyOf(out.array(), size));
    }

    /** Works out a class file's two checksums anew. */
    static byte[] seal(byte[] file) throws IOException {
        try {
            MessageDigest sha = MessageDigest.getInstance("SHA-1");
            sha.update(file, 32, file.length - 32);
            System.arraycopy(sha.digest(), 0, file, 12, 20);
        } catch (NoSuchAlgorithmException e) {
            throw new IOException(e);
        }
        Adler32 sum = new Adler32();
        sum.update(file, 12, file.length - 12);
        ByteBuffer.wrap(file).order(ByteOrder.LITTLE_ENDIAN).putInt(8, (int) sum.getValue());
        return file;
    }

    private static int[] prototype(Method m, List<String> types) {
        int[] numbers = new int[1 + m.takes.length];
        numbers[0] = types.indexOf(m.returns);
        for (int i = 0; i < m.takes.length; i++) numbers[1 + i] = types.indexOf(m.takes[i]);
        return numbers;
    }

    private static int align(ByteBuffer out) {
        while (out.position() % 4 != 0) out.put((byte) 0);
        return out.position();
    }

    private static void number(ByteBuffer out, int value) {  // seven bits at a time, the lowest first
        for (; (value & ~0x7f) != 0; value >>>= 7) out.put((byte) (value & 0x7f | 0x80));
        out.put((byte) value);
    }
}
