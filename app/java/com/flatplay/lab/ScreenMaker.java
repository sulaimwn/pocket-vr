package com.flatplay.lab;

import java.io.ByteArrayOutputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.TreeMap;
import java.util.TreeSet;
import java.util.zip.Adler32;

/**
 * Android makes a game's start screen itself, and only the screen's own class can
 * say what it sees around it (attachBaseContext). This writes that class for any
 * game: a child of the game's screen, as Android's own class file (dex), saying
 *
 *   public class TheirScreen$FlatPlay extends TheirScreen {
 *       public void attachBaseContext(Context c) { super.attachBaseContext(Screens.wrap(c)); }
 *       public void onCreate(Bundle b) { Screens.before(this); super.onCreate(b); Screens.after(this); }
 *       public void setRequestedOrientation(int way) { super.setRequestedOrientation(Screens.turned(way)); }
 *   }
 *
 * The game's APK stays as it is. Uses only java.*, for GameFactory.
 */
final class ScreenMaker {
    private static final String FILE = "screen-2.dex";  // a new number when what is written changes
    private static final String OURS = "Lcom/flatplay/lab/Screens;", CONTEXT = "Landroid/content/Context;",
            BUNDLE = "Landroid/os/Bundle;", ACTIVITY = "Landroid/app/Activity;";

    private ScreenMaker() {}

    /** In the package of the screen it stands for, which may keep things to itself; Android's own packages take no more classes. */
    static String name(String screen) {
        return screen.startsWith("android.") ? "com.flatplay.lab.made.Screen" : screen + "$FlatPlay";
    }

    /** The file with that class, written once. Android 14 loads only code that nobody can write to any more. */
    static File file(Game game) throws IOException {
        File file = new File(game.home, FILE);
        if (file.isFile() && !file.canWrite()) return file;
        File fresh = new File(game.home, FILE + ".new");
        fresh.delete();
        try (FileOutputStream out = new FileOutputStream(fresh)) {
            out.write(write(game.screen));
        }
        if (!fresh.setReadOnly() || !fresh.renameTo(file)) throw new IOException("the game's start screen cannot be written");
        return file;
    }

    // --- The class file ----------------------------------------------------------------
    // https://source.android.com/docs/core/runtime/dex-format
    private static final class Method implements Comparable<Method> {
        final String type, name, returns;
        final String[] takes;
        int[] order;  // type, name and prototype by number

        Method(String type, String name, String returns, String... takes) {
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
        String prototype() { return returns + " " + String.join(" ", takes); }
        @Override public int compareTo(Method other) { return Arrays.compare(order, other.order); }
    }

    static byte[] write(String screen) throws IOException {
        String parent = "L" + screen.replace('.', '/') + ";", own = "L" + name(screen).replace('.', '/') + ";";
        Method parentNew = new Method(parent, "<init>", "V"), ownNew = new Method(own, "<init>", "V");
        Method parentAttach = new Method(parent, "attachBaseContext", "V", CONTEXT), ownAttach = new Method(own, "attachBaseContext", "V", CONTEXT);
        Method parentCreate = new Method(parent, "onCreate", "V", BUNDLE), ownCreate = new Method(own, "onCreate", "V", BUNDLE);
        Method parentTurn = new Method(parent, "setRequestedOrientation", "V", "I"), ownTurn = new Method(own, "setRequestedOrientation", "V", "I");
        Method wrap = new Method(OURS, "wrap", CONTEXT, CONTEXT), turned = new Method(OURS, "turned", "I", "I");
        Method before = new Method(OURS, "before", "V", ACTIVITY), after = new Method(OURS, "after", "V", ACTIVITY);
        List<Method> methods = new ArrayList<>(Arrays.asList(parentNew, ownNew, parentAttach, ownAttach, parentCreate, ownCreate, parentTurn, ownTurn,
                wrap, before, after, turned));

        // Every table is sorted, each by the numbers of the one before.
        TreeSet<String> names = new TreeSet<>(), types = new TreeSet<>();
        for (Method m : methods) {
            Collections.addAll(names, m.name, m.shorty());
            Collections.addAll(types, m.type, m.returns);
            Collections.addAll(types, m.takes);
        }
        names.addAll(types);
        List<String> strings = new ArrayList<>(names), typeList = new ArrayList<>(types);
        TreeMap<int[], Method> prototypes = new TreeMap<>(Arrays::compare);
        for (Method m : methods) prototypes.put(prototype(m, typeList), m);
        List<int[]> prototypeList = new ArrayList<>(prototypes.keySet());
        for (Method m : methods) {
            int number = 0;
            while (!Arrays.equals(prototypeList.get(number), prototype(m, typeList))) number++;
            m.order = new int[] {typeList.indexOf(m.type), strings.indexOf(m.name), number};
        }
        Collections.sort(methods);

        int stringsAt = 0x70, typesAt = stringsAt + 4 * strings.size(), prototypesAt = typesAt + 4 * typeList.size();
        int methodsAt = prototypesAt + 12 * prototypeList.size(), classAt = methodsAt + 8 * methods.size(), dataAt = classAt + 32;
        ByteBuffer out = ByteBuffer.allocate(dataAt + 4096 + 8 * screen.length()).order(ByteOrder.LITTLE_ENDIAN);
        List<int[]> map = new ArrayList<>();  // kind, how many, where
        Collections.addAll(map, new int[] {0, 1, 0}, new int[] {1, strings.size(), stringsAt}, new int[] {2, typeList.size(), typesAt},
                new int[] {3, prototypeList.size(), prototypesAt}, new int[] {5, methods.size(), methodsAt}, new int[] {6, 1, classAt});
        out.position(dataAt);

        // What the methods do. v0 is the screen, v1 what it was called with.
        int codeAt = out.position();
        int newCode = code(out, 1, 1, 0x1070, methods.indexOf(parentNew), 0x0000, 0x000e);
        int attachCode = code(out, 2, 2, 0x1071, methods.indexOf(wrap), 0x0001, 0x010c, 0x206f, methods.indexOf(parentAttach), 0x0010, 0x000e);
        int createCode = code(out, 2, 2, 0x1071, methods.indexOf(before), 0x0000, 0x206f, methods.indexOf(parentCreate), 0x0010,
                0x1071, methods.indexOf(after), 0x0000, 0x000e);
        int turnCode = code(out, 2, 2, 0x1071, methods.indexOf(turned), 0x0001, 0x010a, 0x206f, methods.indexOf(parentTurn), 0x0010, 0x000e);
        map.add(new int[] {0x2001, 4, codeAt});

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

        // The words.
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

        // The class's own methods: first the one that makes it, then the others in their order.
        int insideAt = out.position();
        for (int count : new int[] {0, 0, 1, 3}) number(out, count);
        number(out, methods.indexOf(ownNew)); number(out, 0x10001); number(out, newCode);
        TreeMap<Integer, Integer> others = new TreeMap<>();
        others.put(methods.indexOf(ownAttach), attachCode);
        others.put(methods.indexOf(ownCreate), createCode);
        others.put(methods.indexOf(ownTurn), turnCode);
        int last = 0;
        for (Integer method : others.keySet()) {
            number(out, method - last); number(out, 1); number(out, others.get(method));
            last = method;
        }
        map.add(new int[] {0x2000, 1, insideAt});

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
        for (Method m : methods) out.putShort((short) m.order[0]).putShort((short) m.order[2]).putInt(m.order[1]);
        out.putInt(typeList.indexOf(own)).putInt(1).putInt(typeList.indexOf(parent)).putInt(0).putInt(-1).putInt(0).putInt(insideAt).putInt(0);

        out.position(0);
        out.put(new byte[] {'d', 'e', 'x', '\n', '0', '3', '5', 0}).position(32);
        out.putInt(size).putInt(0x70).putInt(0x12345678).putInt(0).putInt(0).putInt(mapAt);
        out.putInt(strings.size()).putInt(stringsAt).putInt(typeList.size()).putInt(typesAt);
        out.putInt(prototypeList.size()).putInt(prototypesAt).putInt(0).putInt(0);
        out.putInt(methods.size()).putInt(methodsAt).putInt(1).putInt(classAt).putInt(size - dataAt).putInt(dataAt);

        byte[] file = Arrays.copyOf(out.array(), size);
        try {
            MessageDigest sha = MessageDigest.getInstance("SHA-1");
            sha.update(file, 32, size - 32);
            System.arraycopy(sha.digest(), 0, file, 12, 20);
        } catch (NoSuchAlgorithmException e) {
            throw new IOException(e);
        }
        Adler32 sum = new Adler32();
        sum.update(file, 12, size - 12);
        ByteBuffer.wrap(file).order(ByteOrder.LITTLE_ENDIAN).putInt(8, (int) sum.getValue());
        return file;
    }

    private static int[] prototype(Method m, List<String> types) {
        int[] numbers = new int[1 + m.takes.length];
        numbers[0] = types.indexOf(m.returns);
        for (int i = 0; i < m.takes.length; i++) numbers[1 + i] = types.indexOf(m.takes[i]);
        return numbers;
    }

    private static int code(ByteBuffer out, int values, int hands, int... units) {
        int at = align(out);
        out.putShort((short) values).putShort((short) values).putShort((short) hands).putShort((short) 0).putInt(0).putInt(units.length);
        for (int unit : units) out.putShort((short) unit);
        return at;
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
