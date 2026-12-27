// SPDX-License-Identifier: GPL-3.0-or-later
// From Venture (https://github.com/Villagers654/Venture), src/runtime/java/bridge/com/venture/runtime/NativeLoader.java; changed December 2026.
package com.venture.runtime;

import com.flatplay.lab.Shell;

import java.lang.reflect.Executable;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Modifier;
import java.util.ArrayList;

/**
 * What the translator for 32-bit games asks of Java, by this name (libventure_a32.so, from
 * https://github.com/sulaimwn/Venture, src/android_translator and src/runtime/java).
 */
public final class NativeLoader {
  private NativeLoader() {}

  private static native void load0(String name, ClassLoader loader);

  private static native void exit0(int status);

  static native void bindClass(Class<?> cls);

  /** Who the game is and where its things are: eight values, in the order that Shell.environment has them. */
  static String[] environment() {
    return Shell.environment();
  }

  /** Where 32-bit code finds what stands in for Meta's store app (cpp/phone/platform.h). */
  static void platform(long address) {
    Shell.platform32 = address;
  }

  private static void append(StringBuilder out, Class<?> type) {
    while (type.isArray()) {
      out.append('[');
      type = type.getComponentType();
    }
    if (type == void.class) out.append('V');
    else if (type == boolean.class) out.append('Z');
    else if (type == byte.class) out.append('B');
    else if (type == char.class) out.append('C');
    else if (type == short.class) out.append('S');
    else if (type == int.class) out.append('I');
    else if (type == long.class) out.append('J');
    else if (type == float.class) out.append('F');
    else if (type == double.class) out.append('D');
    else out.append('L').append(type.getName().replace('.', '/')).append(';');
  }

  static String descriptor(Executable method) {
    StringBuilder out = new StringBuilder("(");
    for (Class<?> parameter : method.getParameterTypes()) append(out, parameter);
    out.append(')');
    append(out, method instanceof Method ? ((Method) method).getReturnType() : void.class);
    return out.toString();
  }

  /** 1 loadLibrary, 2 load, 3 Method.invoke, 0 anything else (LoadRedirect in java/internal.h). */
  static int loadKind(Executable method) {
    Class<?> owner = method.getDeclaringClass();
    String name = method.getName();
    if (owner == Method.class && name.equals("invoke")) return 3;
    if ((owner == System.class || owner == Runtime.class)
        && descriptor(method).equals("(Ljava/lang/String;)V")) {
      if (name.equals("loadLibrary")) return 1;
      if (name.equals("load")) return 2;
    }
    return 0;
  }

  /** Method.invoke for native code; a reflected library load goes to the 32-bit linker. */
  static Object invokeWithLoader(Method method, Object target, Object[] args, ClassLoader loader)
      throws IllegalAccessException, InvocationTargetException {
    int kind = loadKind(method);
    if (kind == 0 || kind == 3 || args == null || args.length != 1 || !(args[0] instanceof String))
      return method.invoke(target, args);
    try {
      load0(kind == 1 ? "lib" + args[0] + ".so" : (String) args[0], loader);
      return null;
    } catch (Throwable e) {
      throw new InvocationTargetException(e);
    }
  }

  /** Name and descriptor pairs of every native method. */
  static String[] nativeMethods(Class<?> cls) {
    ArrayList<String> out = new ArrayList<>();
    for (Method method : cls.getDeclaredMethods())
      if (Modifier.isNative(method.getModifiers())) {
        out.add(method.getName());
        out.add(descriptor(method));
      }
    return out.toArray(new String[0]);
  }

  /** CriticalNative has build retention: ART knows it, reflection does not. No 32-bit game is known to use it. */
  static String[] criticalNatives(Class<?> cls) {
    return null;
  }
}
