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
 * them. Nothing else in it changes. Uses only java.*.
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
