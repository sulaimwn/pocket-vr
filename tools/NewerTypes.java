// Unity's C# asks an object of Java for all methods of its class before it calls one (AndroidJavaObject.Call), and Java answers with an
// error as soon as one of them names a class that the phone does not have. This app's own stand-ins for Android's classes name some from
// newer Androids than it runs on. So it brings those along as empty ones; a phone that has the real one never looks at them.
//   java tools/NewerTypes.java <api-versions.xml> <oldest Android> <android.jar> <the app's classes> <folder for them>
import java.io.DataOutputStream;
import java.io.IOException;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.net.URL;
import java.net.URLClassLoader;
import java.nio.file.Files;
import java.nio.file.Path;
import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.TreeMap;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import java.util.stream.Stream;

public class NewerTypes {
    public static void main(String[] a) throws Exception {
        Map<String, Integer> since = new HashMap<>();
        Matcher m = Pattern.compile("<class name=\"([^\"]+)\"[^>]*? since=\"(\\d+)").matcher(Files.readString(Path.of(a[0])));
        while (m.find()) since.put(m.group(1).replace('/', '.'), Integer.parseInt(m.group(2)));
        int oldest = Integer.parseInt(a[1]);
        Path own = Path.of(a[3]), out = Path.of(a[4]);
        List<String> classes = new ArrayList<>();
        try (Stream<Path> all = Files.walk(own)) {
            all.filter(p -> p.toString().endsWith(".class")).forEach(p -> classes.add(own.relativize(p).toString().replaceAll("\\.class$", "").replaceAll("[/\\\\]", ".")));
        }
        Map<String, Class<?>> newer = new TreeMap<>();
        try (URLClassLoader loader = new URLClassLoader(new URL[] {own.toUri().toURL(), Path.of(a[2]).toUri().toURL()})) {
            for (String name : classes) {
                Class<?> one = Class.forName(name, false, loader);
                List<Class<?>> named = new ArrayList<>();
                for (Method method : one.getDeclaredMethods()) {
                    named.add(method.getReturnType());
                    Collections.addAll(named, method.getParameterTypes());
                }
                for (Constructor<?> made : one.getDeclaredConstructors()) Collections.addAll(named, made.getParameterTypes());
                for (Field field : one.getDeclaredFields()) named.add(field.getType());
                for (Class<?> type : named) {
                    while (type.isArray()) type = type.getComponentType();
                    if (since.getOrDefault(type.getName(), 1) > oldest) newer.put(type.getName(), type);
                }
            }
        }
        for (Map.Entry<String, Class<?>> one : newer.entrySet()) write(out, one.getKey().replace('.', '/'), one.getValue().isInterface());
        System.out.println(newer.size() + " of Android's newer classes: " + String.join(" ", newer.keySet()));
    }

    private static void write(Path folder, String name, boolean isInterface) throws IOException {
        Path file = folder.resolve(name + ".class");
        Files.createDirectories(file.getParent());
        try (DataOutputStream out = new DataOutputStream(Files.newOutputStream(file))) {
            out.writeInt(0xCAFEBABE);
            out.writeInt(52);  // Java 8
            out.writeShort(5);
            for (String text : new String[] {name, "java/lang/Object"}) {
                out.writeByte(1);
                out.writeUTF(text);
                out.writeByte(7);
                out.writeShort(text.equals(name) ? 1 : 3);
            }
            out.writeShort(isInterface ? 0x0601 : 0x0021);
            for (int i : new int[] {2, 4, 0, 0, 0, 0}) out.writeShort(i);  // itself, its parent, and no interfaces, fields, methods, notes
        }
    }
}
