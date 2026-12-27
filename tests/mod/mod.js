// A mod as players make them with Frida: it looks around in the test game (demo/unity) and changes what the game's own code answers,
// in Java and in native code. tests/mod/mod.py builds it into the game. It says what worked in Android's log, with the word FlatMod.
'use strict';
const GAME = 'com.flatplay.demo.unity';
const libc = Process.getModuleByName('libc.so');
const write = new NativeFunction(Process.getModuleByName('liblog.so').getExportByName('__android_log_write'), 'int', ['int', 'pointer', 'pointer']);
const tag = Memory.allocUtf8String('FlatMod');
const anywhere = name => Module.getGlobalExportByName ? Module.getGlobalExportByName(name) : Module.findExportByName(null, name);  // since Frida 17, before
let held = 0, failed = 0;
function say(text) { write(4, tag, Memory.allocUtf8String(String(text).slice(0, 900))); }
function check(what, test) {
  try {
    if (test()) { held++; return true; }
    say('FAILED ' + what);
  } catch (e) { say('FAILED ' + what + ': ' + e + ' ' + (e.stack || '').replace(/\n/g, ' | ')); }
  failed++;
  return false;
}

say('Frida ' + Frida.version + ' with ' + Script.runtime + ' on ' + Process.arch + ', process ' + Process.id);
check('a function of the system', () => {
  const open = libc.getExportByName('open'), close = new NativeFunction(libc.getExportByName('close'), 'int', ['int']);
  let seen = 0;
  const watch = Interceptor.attach(open, { onEnter(args) { if (args[0].readUtf8String() === '/proc/self/maps') seen++; } });
  const file = new NativeFunction(open, 'int', ['pointer', 'int'])(Memory.allocUtf8String('/proc/self/maps'), 0);
  if (file >= 0) close(file);
  watch.detach();
  return file >= 0 && seen > 0;
});
check('functions by their names alone', () => ['glGetString', 'eglSwapBuffers', 'vkCreateInstance', 'AAssetManager_open', 'JNI_GetCreatedJavaVMs', 'open']
  .every(name => { const at = anywhere(name); if (!at || at.isNull()) say(name + ' is nowhere'); return at && !at.isNull(); }));
function files(when) {
  check('its settings by their place on a headset, ' + when, () => {
    const place = '/storage/emulated/0/Android/data/' + GAME + '/files/mod.json';
    File.writeAllText(place, '{"by":"mod"}');
    return JSON.parse(File.readAllText(place)).by === 'mod';
  });
  check('its settings in the game\'s own folder, ' + when, () => {
    const place = '/data/data/' + GAME + '/files/mod.txt';
    File.writeAllText(place, 'by mod');
    return File.readAllText(place) === 'by mod';
  });
}
files('at once');
let known = false;
function ownLibrary() {
  const own = Process.findModuleByName('libword.so');
  if (!own || known) return;
  known = true;
  check('the game\'s own library', () => {
    Interceptor.attach(own.getExportByName('Java_com_flatplay_demo_unity_Start_number'), { onLeave(answer) { answer.replace(ptr(8)); } });
    say('the library is at ' + own.path);
    return true;
  });
}
ownLibrary();
if (!known) Interceptor.attach(Process.getModuleByName('libdl.so').getExportByName('android_dlopen_ext'), {
  onEnter(args) { this.name = args[0].isNull() ? '' : args[0].readUtf8String(); },
  onLeave() { if (this.name.endsWith('/libword.so')) ownLibrary(); }
});
if (typeof Java !== 'undefined') check('Java', () => {
  if (!Java.available) return false;
  Java.perform(() => {
    check('a class of the game', () => {
      const start = Java.use(GAME + '.Start');
      start.word.implementation = function () { return 'changed by a mod, before: ' + this.word(); };
      return true;
    });
    check('a class of the system', () => {
      const screen = Java.use('android.app.Activity');
      screen.onResume.implementation = function () { say('a screen is in front: ' + this.getClass().getName()); return this.onResume(); };
      return true;
    });
    check('a class of its own', () => {
      const run = Java.registerClass({ name: 'mod.Run', implements: [Java.use('java.lang.Runnable')], methods: { run() { say('its own class runs'); } } });
      Java.use('java.lang.Thread').$new(run.$new()).start();
      return true;
    });
    const app = Java.use('android.app.ActivityThread').currentApplication();
    if (app !== null) check('the game\'s own name', () => app.getPackageName() === GAME);
  });
  return true;
});
setTimeout(() => {
  files('later');
  if (typeof Java !== 'undefined') Java.perform(() => check('Java code out of a file in the game\'s own folder', () => {
    const app = Java.use('android.app.ActivityThread').currentApplication(), place = '/data/data/' + GAME + '/files/mod.jar';
    say('the application: ' + app.getClass().getName() + ' of ' + app.getPackageName());
    File.writeAllBytes(place, File.readAllBytes(app.getPackageCodePath()));
    const code = Java.openClassFile(place);
    code.load();
    return code.getClassNames().indexOf(GAME + '.Answer') >= 0;
  }));
  if (typeof Java !== 'undefined') Java.perform(() => check('a file that Java opens, seen where a mod looks for it', () => {
    let seen = 0;
    const watch = Interceptor.attach(anywhere('open'), { onEnter(args) { if (args[0].readUtf8String().endsWith('/' + GAME + '/files/mod.txt')) seen++; } });
    Java.use('java.io.FileInputStream').$new('/data/data/' + GAME + '/files/mod.txt').close();
    watch.detach();
    return seen > 0;
  }));
}, 4000);
setTimeout(() => say(held + ' held, ' + failed + ' failed'), 9000);
