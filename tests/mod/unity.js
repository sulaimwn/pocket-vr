// A mod for any Unity game, as players write them with frida-il2cpp-bridge: it slows the game down, fills it with green fog and keeps a file.
import "frida-il2cpp-bridge";
const write = new NativeFunction(Process.getModuleByName('liblog.so').getExportByName('__android_log_write'), 'int', ['int', 'pointer', 'pointer']);
const tag = Memory.allocUtf8String('FlatMod');
const say = text => { write(4, tag, Memory.allocUtf8String(String(text).slice(0, 900))); };
say('Frida ' + Frida.version + ' with ' + Script.runtime + ', process ' + Process.id);
Il2Cpp.perform(() => {
  try {
    say('Unity ' + Il2Cpp.unityVersion + ', ' + Il2Cpp.application.identifier + ' ' + Il2Cpp.application.version + ', ' + Il2Cpp.domain.assemblies.length + ' assemblies, at ' + Process.getModuleByName('libil2cpp.so').path);
    const place = Il2Cpp.application.dataPath + '/mod.txt';
    File.writeAllText(place, 'kept by the mod');
    say('its file: ' + File.readAllText(place) + ', at ' + place);
    const by_hand = '/sdcard/Android/data/' + Il2Cpp.application.identifier + '/files/mod.txt';
    say('the same by its place on a headset: ' + File.readAllText(by_hand));
    const core = Il2Cpp.domain.assembly('UnityEngine.CoreModule').image, time = core.class('UnityEngine.Time'), look = core.class('UnityEngine.RenderSettings');
    let frames = 0;
    core.class('UnityEngine.Time').method('get_deltaTime').implementation = function () { frames++; return this.method('get_deltaTime').invoke(); };
    const each = (what, act) => { try { say(what + ': ' + act()); } catch (e) { say(what + ' is not to be had: ' + e.message); } };
    let turns = 0;
    const again = setInterval(() => Il2Cpp.mainThread.schedule(() => {
      if (turns++ === 0) {
        each('on the game\'s main thread', () => Il2Cpp.currentThread !== null && Il2Cpp.currentThread.id === Il2Cpp.mainThread.id);
        each('a quarter of its speed', () => { time.method('set_timeScale').invoke(0.25); return time.method('get_timeScale').invoke(); });
        each('fog', () => { look.method('set_fog').invoke(true); return look.method('get_fog').invoke(); });
      }
      each('things hidden', () => {
        const all = Il2Cpp.gc.choose(core.class('UnityEngine.MeshRenderer')); let hidden = 0;
        for (const one of all) if (hidden < all.length / 2) { one.method('set_enabled').invoke(false); hidden++; }
        return hidden + ' of ' + all.length;
      });
      if (turns > 2) clearInterval(again);
    }).catch(e => say('FAILED on the main thread: ' + e)), 4000);
    setTimeout(() => say('the game asked ' + frames + ' times how long a frame took, through the mod'), 15000);
  } catch (e) { say('FAILED ' + e + ' ' + (e.stack || '').replace(/\n/g, ' | ')); }
});
