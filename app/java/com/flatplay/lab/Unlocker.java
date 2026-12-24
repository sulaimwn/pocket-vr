package com.flatplay.lab;

import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.Map;
import java.util.Set;

/**
 * Kotlin marks a class "final", which allows it no children, unless told
 * otherwise, and nobody told it about ClassMaker's. This takes the mark off the
 * classes and methods asked for, in a copy of the class file (dex) that holds
 * them. Nothing else in it changes. It also reads what .NET needs to know. Uses only java.*.
 */
final class Unlocker {
    private static final int FINAL = 0x10;

    private final ByteBuffer dex;
    private boolean changed;

    private Unlocker(byte[] file) { dex = ByteBuffer.wrap(file).order(ByteOrder.LITTLE_ENDIAN); }

    /** `wanted`: classes by name, each with the names of its methods to unlock too. Null when the file has none of them locked. */
    static byte[] unlock(byte[] file, Map<String, Set<String>> wanted) throws IOException {
        if (file.length < 0x70 || file[0] != 'd' || file[1] != 'e' || file[2] != 'x') return null;
        Unlocker u = new Unlocker(file);
        int classes = u.dex.getInt(96), at = u.dex.getInt(100);
        for (int i = 0; i < classes; i++, at += 32) {
            String type = u.type(u.dex.getInt(at));
            Set<String> methods = wanted.get(type.substring(1, type.length() - 1).replace('/', '.'));
            if (methods == null) continue;
            int access = u.dex.getInt(at + 4);
            if ((access & FINAL) != 0) {
                u.dex.putInt(at + 4, access & ~FINAL);
                u.changed = true;
            }
            int inside = u.dex.getInt(at + 24);
            if (inside != 0 && !methods.isEmpty()) u.methods(inside, methods);
        }
        return u.changed ? ClassMaker.seal(file) : null;
    }

    /**
     * What .NET calls its half of these classes: their constructors, which Xamarin's tools wrote, hand that name on.
     * `names` has the classes as its keys; those found in this file get theirs.
     */
    static void readNames(byte[] file, Map<String, String> names) {
        if (file.length < 0x70 || file[0] != 'd' || file[1] != 'e' || file[2] != 'x') return;
        Unlocker u = new Unlocker(file);
        int classes = u.dex.getInt(96), at = u.dex.getInt(100);
        for (int i = 0; i < classes; i++, at += 32) {
            String type = u.type(u.dex.getInt(at)), name = type.substring(1, type.length() - 1).replace('/', '.');
            int inside = u.dex.getInt(at + 24);
            if (inside == 0 || !names.containsKey(name)) continue;
            String found = u.nameInMaker(inside);
            if (found != null) names.put(name, found);
        }
    }

    // The words "Its.Space.MainActivity, ItsAssembly" in the constructor that takes nothing.
    private String nameInMaker(int at) {
        dex.position(at);
        int statics = number(), fields = number(), direct = number();
        number();
        for (int i = 0; i < 2 * (statics + fields); i++) number();
        for (int i = 0, method = 0; i < direct; i++) {
            method += number();
            number();
            int code = number(), about = dex.getInt(92) + 8 * method, prototype = dex.getInt(76) + 12 * (dex.getShort(about + 2) & 0xffff);
            if (code == 0 || dex.getInt(prototype + 8) != 0 || !word(dex.getInt(about + 4)).equals("<init>")) continue;
            for (int unit = code + 16, end = unit + 2 * dex.getInt(code + 12); unit < end; ) {
                int kind = dex.get(unit) & 0xff;
                if (kind == 0x1a || kind == 0x1b) {
                    String word = word(kind == 0x1a ? dex.getShort(unit + 2) & 0xffff : dex.getInt(unit + 2));
                    if (word.contains(", ")) return word;
                }
                unit += 2 * WIDTHS[kind];
            }
        }
        return null;
    }

    // How many units of 16 bits an instruction takes, by its number: a width, and how often it comes.
    // https://source.android.com/docs/core/runtime/dalvik-bytecode
    private static final byte[] WIDTHS = widths("1:2 2 3 1 2 3 1 2 3 1:9 2 3 2:2 3 5 2:2 3 2 1:2 2:2 1 2:2 3:3 1:2 2 3:3 2:17 1:6 2:42 3:5 1 3:5 1:23 2:32 1:32 2:19 1:23 4:2 3:2 2:2");
    private static byte[] widths(String all) {
        byte[] out = new byte[256];
        int at = 0;
        for (String one : all.split(" ")) {
            int colon = one.indexOf(':');
            for (int i = colon < 0 ? 1 : Integer.parseInt(one.substring(colon + 1)); i > 0; i--) out[at++] = Byte.parseByte(colon < 0 ? one : one.substring(0, colon));
        }
        return out;
    }

    private void methods(int at, Set<String> wanted) {
        dex.position(at);
        int statics = number(), fields = number(), direct = number(), virtual = number();
        for (int i = 0; i < 2 * (statics + fields); i++) number();
        for (int list : new int[] {direct, virtual}) {
            int method = 0;
            for (int i = 0; i < list; i++) {
                method += number();
                int flagsAt = dex.position(), flags = number();
                number();
                // The mark is in the first of the number's bytes, whose length stays the same.
                if ((flags & FINAL) != 0 && wanted.contains(word(dex.getInt(dex.getInt(92) + 8 * method + 4)))) {
                    dex.put(flagsAt, (byte) (dex.get(flagsAt) & ~FINAL));
                    changed = true;
                }
            }
        }
    }

    private String type(int index) { return word(dex.getInt(dex.getInt(68) + 4 * index)); }

    private String word(int index) {
        int back = dex.position();
        dex.position(dex.getInt(dex.getInt(60) + 4 * index));
        number();  // its length in letters
        int from = dex.position(), to = from;
        while (dex.get(to) != 0) to++;
        dex.position(back);
        return new String(dex.array(), from, to - from, StandardCharsets.UTF_8);
    }

    private int number() {
        int value = 0;
        for (int shift = 0; ; shift += 7) {
            byte b = dex.get();
            value |= (b & 0x7f) << shift;
            if (b >= 0) return value;
        }
    }
}
