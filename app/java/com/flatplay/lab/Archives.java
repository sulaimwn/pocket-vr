package com.flatplay.lab;

import java.io.File;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;

/** Why Android cannot read a file that a player takes for a game: most are fine, and only packed in another way. Uses only java.*. */
final class Archives {
    private static final String AGAIN = " Unpack it on a computer and copy the files over, or pack them again as an ordinary ZIP, for example with 7-Zip.";

    private Archives() {}

    /** By how a file begins; null for one that may be a game or an archive of games. */
    static String strange(byte[] head) {
        String kind = head.length >= 6 && head[0] == '7' && head[1] == 'z' && (head[2] & 0xff) == 0xbc ? "7z" : new String(head, StandardCharsets.ISO_8859_1).startsWith("Rar!") ? "RAR" : null;
        return kind == null ? null : "This is a " + kind + " archive, which Pocket VR cannot open." + AGAIN;
    }

    /** Looks at the list at the end of a ZIP that Android refused; null when nothing is known. */
    static String why(File file) {
        try (RandomAccessFile in = new RandomAccessFile(file, "r")) {
            int size = (int) Math.min(in.length(), 22 + 0xffff);
            ByteBuffer end = read(in, in.length() - size, size);
            for (int at = size - 22; at >= 0; at--) {
                if (end.getInt(at) != 0x06054b50) continue;
                long length = end.getInt(at + 12) & 0xffffffffL, start = end.getInt(at + 16) & 0xffffffffL;
                if ((length == 0xffffffffL || start == 0xffffffffL) && at >= 20 && end.getInt(at - 20) == 0x07064b50) {  // larger than 4 GB
                    ByteBuffer large = read(in, end.getLong(at - 12), 56);
                    length = large.getLong(40);
                    start = large.getLong(48);
                }
                return length <= 0 || length > 64 << 20 ? null : among(read(in, start, (int) length));
            }
        } catch (IOException | RuntimeException damaged) {
            // Then it is that.
        }
        return null;
    }

    private static ByteBuffer read(RandomAccessFile in, long at, int size) throws IOException {
        byte[] all = new byte[size];
        in.seek(at);
        in.readFully(all);
        return ByteBuffer.wrap(all).order(ByteOrder.LITTLE_ENDIAN);
    }

    private static String among(ByteBuffer list) {
        for (int at = 0; at + 46 <= list.limit() && list.getInt(at) == 0x02014b50; ) {
            int flags = list.getShort(at + 8), method = list.getShort(at + 10), name = list.getShort(at + 28) & 0xffff;
            byte[] says = new byte[name];
            for (int i = 0; i < name; i++) says[i] = list.get(at + 46 + i);
            if (new String(says, StandardCharsets.UTF_8).equals("base/manifest/AndroidManifest.xml"))
                return "This is a bundle for an app store (.aab), not a game file. It has to be made into an APK first.";
            if ((flags & 1) != 0) return "This archive has a password." + AGAIN;
            if (method != 0 && method != 8) return "This archive is packed in a way that Android cannot read. Windows does that with very big files." + AGAIN;
            at += 46 + name + (list.getShort(at + 30) & 0xffff) + (list.getShort(at + 32) & 0xffff);
        }
        return null;
    }
}
