using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text;
using UnityEngine;

[assembly: System.Reflection.AssemblyVersion("1.0.1.0")]
[assembly: System.Reflection.AssemblyTitle("Aeterna Noctis Ultrawide Fix")]

namespace UltrawideFix
{
    public enum HudMode { Edges, Between, Center }

    public sealed class Config
    {
        public bool Enabled = true;
        public HudMode Hud = HudMode.Edges;
        public float HudAspect;             // 0 = full screen width
        public bool ForceNativeResolution = true;
        public bool Log = true;
        public bool Debug;                  // F10 dump, extra logging
        public bool DumpWorld;              // dumps also list scene objects with renderers
        readonly Dictionary<string, string> values = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);

        public static Config Load(string path)
        {
            var c = new Config();
            if (!File.Exists(path)) return c;
            string section = "";
            foreach (var raw in File.ReadAllLines(path))
            {
                var line = raw.Trim();
                if (line.Length == 0 || line[0] == ';' || line[0] == '#') continue;
                if (line[0] == '[') { section = line.Trim('[', ']').Trim(); continue; }
                int eq = line.IndexOf('=');
                if (eq < 0) continue;
                c.values[section + "." + line.Substring(0, eq).Trim()] = line.Substring(eq + 1).Trim();
            }
            c.Enabled = c.Bool("Ultrawide.Enabled", true);
            var hud = c.Str("Ultrawide.Hud", "edges").ToLowerInvariant();
            c.Hud = hud.StartsWith("center") || hud.StartsWith("centre") || hud == "default" ? HudMode.Center
                  : hud.StartsWith("between") || hud.StartsWith("middle") ? HudMode.Between : HudMode.Edges;
            c.HudAspect = ParseAspect(c.Str("Ultrawide.HudAspect", "0"));
            c.ForceNativeResolution = c.Bool("Ultrawide.ForceNativeAspect", true);
            c.Log = c.Bool("Debug.Log", true);
            c.Debug = c.Bool("Debug.Debug", false);
            c.DumpWorld = c.Bool("Debug.DumpWorld", false);
            return c;
        }

        public string Str(string key, string def) { string v; return values.TryGetValue(key, out v) ? v : def; }
        public bool Bool(string key, bool def)
        {
            var v = Str(key, def ? "1" : "0").ToLowerInvariant();
            return v == "1" || v == "true" || v == "yes" || v == "on";
        }

        static float ParseAspect(string s)
        {
            s = s.Trim();
            int sep = s.IndexOfAny(new[] { ':', 'x', '/' });
            float a, b;
            if (sep > 0 && float.TryParse(s.Substring(0, sep), NumberStyles.Float, CultureInfo.InvariantCulture, out a)
                && float.TryParse(s.Substring(sep + 1), NumberStyles.Float, CultureInfo.InvariantCulture, out b) && b > 0)
                return a / b;
            return float.TryParse(s, NumberStyles.Float, CultureInfo.InvariantCulture, out a) ? a : 0f;
        }
    }

    public static class Log
    {
        static string path;
        static bool enabled;

        public static void Init(string file, bool on) { path = file; enabled = on; }

        public static void Info(string msg)
        {
            if (!enabled || path == null) return;
            try
            {
                using (var fs = new FileStream(path, FileMode.Append, FileAccess.Write, FileShare.ReadWrite | FileShare.Delete))
                using (var w = new StreamWriter(fs, new UTF8Encoding(false)))
                    w.WriteLine(DateTime.Now.ToString("HH:mm:ss.fff", CultureInfo.InvariantCulture) + " [f" + Time.frameCount + "] " + msg);
            }
            catch { }
        }

        public static void Error(string what, Exception e) { Info("ERROR " + what + ": " + e); }
    }

    public static class Entry
    {
        public static Config Cfg;
        public static string GameDir;
        public static string IniPath;
        static bool started;
        static DateTime iniTime;
        static float nextIniCheck;

        // HUD settings can be changed while the game runs: the ini is checked every two seconds.
        public static bool ReloadIfChanged()
        {
            if (Time.unscaledTime < nextIniCheck) return false;
            nextIniCheck = Time.unscaledTime + 2f;
            try
            {
                var t = File.Exists(IniPath) ? File.GetLastWriteTimeUtc(IniPath) : DateTime.MinValue;
                if (t == iniTime) return false;
                iniTime = t;
                var c = Config.Load(IniPath);
                Cfg.Hud = c.Hud;
                Cfg.HudAspect = c.HudAspect;
                Log.Info("ultrawide.ini reloaded: hud=" + Cfg.Hud + " hudAspect=" + Cfg.HudAspect.ToString(CultureInfo.InvariantCulture));
                return true;
            }
            catch (Exception e) { Log.Error("reload ini", e); return false; }
        }

        // Called once by the native loader (version.dll) on the main thread.
        public static void Init()
        {
            if (started) return;
            started = true;
            GameDir = Path.GetDirectoryName(Application.dataPath);
            IniPath = Path.Combine(GameDir, "ultrawide.ini");
            Cfg = Config.Load(IniPath);
            iniTime = File.Exists(IniPath) ? File.GetLastWriteTimeUtc(IniPath) : DateTime.MinValue;
            Log.Init(Path.Combine(GameDir, "ultrawide_log.txt"), Cfg.Log);
            Log.Info("UltrawideFix " + typeof(Entry).Assembly.GetName().Version + " | Unity " + Application.unityVersion
                     + " | game " + Application.version + " | enabled=" + Cfg.Enabled + " hud=" + Cfg.Hud
                     + " hudAspect=" + Cfg.HudAspect.ToString(CultureInfo.InvariantCulture));
            if (!Cfg.Enabled) return;
            try
            {
                var go = new GameObject("UltrawideFix");
                UnityEngine.Object.DontDestroyOnLoad(go);
                go.hideFlags = HideFlags.HideAndDontSave;
                go.AddComponent<UltrawideBehaviour>();
            }
            catch (Exception e) { Log.Error("Init", e); }
        }
    }
}
