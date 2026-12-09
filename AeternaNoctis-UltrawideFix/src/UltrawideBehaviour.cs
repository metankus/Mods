using System;
using System.Collections;
using System.Collections.Generic;
using System.Reflection;
using UnityEngine;
using UnityEngine.SceneManagement;

namespace UltrawideFix
{
    public sealed class UltrawideBehaviour : MonoBehaviour
    {
        const float Aspect169 = 16f / 9f;
        Config cfg;
        UiFix ui;
        Audit audit;
        Camera[] cams = new Camera[16];
        readonly HashSet<int> loggedCams = new HashSet<int>();
        int lastW, lastH;
        int resRequestFrame = -1000;
        int nextCameraScan, cameraBurstUntil;
        static MethodInfo pc2dCalc;

        public static float ScreenAspect { get { return (float)Screen.width / Mathf.Max(1, Screen.height); } }
        public static bool Wide { get { return ScreenAspect > Aspect169 + 0.01f; } }

        public static string PathOf(Transform t)
        {
            var parts = new List<string>();
            for (; t != null; t = t.parent) parts.Add(t.name);
            parts.Reverse();
            return string.Join("/", parts.ToArray());
        }

        void Awake()
        {
            cfg = Entry.Cfg;
            ui = new UiFix(cfg);
            if (cfg.Debug) { audit = new Audit(); ui.Audit = audit; }
            SceneManager.sceneLoaded += OnSceneLoaded;
            pc2dCalc = typeof(Com.LuisPedroFonseca.ProCamera2D.ProCamera2D).GetMethod("CalculateScreenSize",
                BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic);
            Log.Info("display " + Display.main.systemWidth + "x" + Display.main.systemHeight + ", screen "
                     + Screen.width + "x" + Screen.height + " " + Screen.fullScreenMode);
        }

        void OnSceneLoaded(Scene s, LoadSceneMode mode)
        {
            Log.Info("scene loaded: " + s.name);
            try
            {
                // Runs after Awake and before Start: ScrFixedAspectRatio.Start would narrow the camera.
                foreach (var f in FindObjectsOfType<ScrFixedAspectRatio>(true)) f.enabled = false;
                nextCameraScan = 0; cameraBurstUntil = Time.frameCount + 600;
                ui.RequestPass();
                if (audit != null) audit.OnSceneLoaded();
            }
            catch (Exception e) { Log.Error("sceneLoaded", e); }
            if (cfg.Debug) StartCoroutine(DumpLater("scene_" + s.name, 3f));
        }

        IEnumerator DumpLater(string tag, float delay)
        {
            yield return new WaitForSecondsRealtime(delay);
            try { Log.Info("dump: " + Dump.Write(tag)); } catch (Exception e) { Log.Error("dump", e); }
        }

        void Update()
        {
            try
            {
                FixResolution();
                if (Screen.width != lastW || Screen.height != lastH)
                {
                    Log.Info("screen size " + Screen.width + "x" + Screen.height + " " + Screen.fullScreenMode);
                    lastW = Screen.width; lastH = Screen.height;
                    nextCameraScan = 0; cameraBurstUntil = Time.frameCount + 600;
                    ui.RequestPass();
                }
                FixGameViewport();
                if (Entry.ReloadIfChanged()) ui.RequestPass();
                if (audit != null) audit.Update();
                if (cfg.Debug && Input.GetKeyDown(KeyCode.F10))
                    Log.Info("dump: " + Dump.Write("key"));
            }
            catch (Exception e) { Log.Error("Update", e); }
        }

        void LateUpdate()
        {
            if (audit != null) audit.BeginTiming();
            if (audit != null) audit.Begin(3);
            try { FixGameViewport(); FixCameras(); } catch (Exception e) { Log.Error("cameras", e); }
            if (audit != null) audit.End(3);
            try { ui.Tick(); } catch (Exception e) { Log.Error("ui", e); }
            if (audit != null) { audit.EndTiming(); audit.LateTick(); }
        }

        // In fullscreen the game only offers 16:9 resolutions (and stores one of them). Keep the
        // chosen height and widen the width to the monitor's aspect ratio, so 2560x1440 becomes
        // 3440x1440 on a 21:9 monitor.
        void FixResolution()
        {
            if (!cfg.ForceNativeResolution) return;
            var mode = Screen.fullScreenMode;
            if (mode == FullScreenMode.Windowed) return;
            int dw = Display.main.systemWidth, dh = Display.main.systemHeight;
            if (dw <= 0 || dh <= 0) return;
            float da = (float)dw / dh;
            if (da <= Aspect169 + 0.01f) return;
            int h = Screen.height;
            if ((float)Screen.width / h >= da - 0.005f) return;
            if (Time.frameCount - resRequestFrame < 20) return;
            int w = h == dh ? dw : Mathf.RoundToInt(h * da) & ~1;
            resRequestFrame = Time.frameCount;
            Log.Info("resolution " + Screen.width + "x" + h + " -> " + w + "x" + h + " (" + mode + ")");
            Screen.SetResolution(w, h, mode);
        }

        // Game 3.15 added ViewportAspectRatio (16:10 / Steam Deck support): in every LateUpdate it
        // puts each game camera whose rect is full screen into its static ViewportRect, a centred
        // 16:9 viewport on screens wider than 16:9. It runs after this behaviour, so resetting the
        // cameras alone is undone before rendering. On wide screens keep its ViewportRect at full
        // screen: then it leaves the cameras alone. It recomputes the rect only when the screen
        // size changes (one pillarboxed frame, fixed on the next one). Its Hor+ FOV factor is 1 on
        // wide screens, and on 16:10 / 4:3 screens it is left untouched. Older game versions don't
        // have the class (reflection, so the mod still runs on them).
        static readonly Rect FullRect = new Rect(0f, 0f, 1f, 1f);
        static bool vpResolved, vpLogged;
        static Func<Rect> vpGet;
        static Action<Rect> vpSet;

        static void FixGameViewport()
        {
            if (!vpResolved)
            {
                vpResolved = true;
                var t = typeof(ScrFixedAspectRatio).Assembly.GetType("ViewportAspectRatio");
                var p = t == null ? null : t.GetProperty("ViewportRect", BindingFlags.Static | BindingFlags.Public | BindingFlags.NonPublic);
                var g = p == null ? null : p.GetGetMethod(true);
                var s = p == null ? null : p.GetSetMethod(true);
                if (g != null && s != null)
                {
                    vpGet = (Func<Rect>)Delegate.CreateDelegate(typeof(Func<Rect>), g);
                    vpSet = (Action<Rect>)Delegate.CreateDelegate(typeof(Action<Rect>), s);
                }
                Log.Info(vpSet != null ? "game viewport limiter: ViewportAspectRatio found"
                                       : "game viewport limiter: " + (t == null ? "none (game before 3.15)" : "ViewportRect not found"));
            }
            if (vpSet == null || !Wide) return;
            var r = vpGet();
            if (r == FullRect) return;
            vpSet(FullRect);
            if (!vpLogged) { vpLogged = true; Log.Info("ViewportAspectRatio " + r + " -> full screen"); }
        }

        // ScrFixedAspectRatio and GameManager.AspectRatio() narrow the cameras to a centred 16:9
        // viewport (black bars). GameManager does it for every camera in the scene, including the
        // disabled render-to-texture ones of the volumetric light effects.
        void FixCameras()
        {
            if (!Wide) return;
            int n = Camera.allCamerasCount;
            if (n > cams.Length) cams = new Camera[n * 2];
            n = Camera.GetAllCameras(cams);
            for (int i = 0; i < n; i++) FixCamera(cams[i]);
            if (Time.frameCount >= nextCameraScan)
            {
                // GameManager narrows the render-texture cameras some frames after a scene load
                nextCameraScan = Time.frameCount + (Time.frameCount < cameraBurstUntil ? 15 : 90);
                foreach (var c in FindObjectsOfType<Camera>(true)) FixCamera(c);
                FixVideos();
            }
        }

        // Cutscene videos are 16:9. Drawn straight onto a camera they keep their shape (side bars);
        // rendered into a texture, UiFix keeps the RawImage showing it at 16:9.
        readonly HashSet<int> loggedVideos = new HashSet<int>();
        void FixVideos()
        {
            ui.VideoTextures.Clear();
            foreach (var v in FindObjectsOfType<UnityEngine.Video.VideoPlayer>(true))
            {
                var mode = v.renderMode;
                if (mode == UnityEngine.Video.VideoRenderMode.CameraFarPlane || mode == UnityEngine.Video.VideoRenderMode.CameraNearPlane)
                {
                    var ar = v.aspectRatio;
                    if (ar == UnityEngine.Video.VideoAspectRatio.Stretch || ar == UnityEngine.Video.VideoAspectRatio.FitHorizontally
                        || ar == UnityEngine.Video.VideoAspectRatio.FitOutside)
                    {
                        v.aspectRatio = UnityEngine.Video.VideoAspectRatio.FitInside;
                        if (loggedVideos.Add(v.GetInstanceID()))
                            Log.Info("video " + PathOf(v.transform) + ": " + ar + " -> FitInside");
                    }
                }
                else if (mode == UnityEngine.Video.VideoRenderMode.RenderTexture && v.targetTexture != null)
                {
                    ui.VideoTextures.Add(v.targetTexture);
                    if (loggedVideos.Add(v.GetInstanceID()))
                        Log.Info("video " + PathOf(v.transform) + ": renders to " + v.targetTexture.name);
                }
            }
        }

        void FixCamera(Camera c)
        {
            var r = c.rect;
            if (r.x == 0f && r.y == 0f && r.width == 1f && r.height == 1f) return;
            float w169 = Aspect169 / ScreenAspect;
            bool pillar = Mathf.Abs(r.height - 1f) < 0.002f && Mathf.Abs(r.y) < 0.002f
                          && Mathf.Abs(r.width - w169) < 0.004f && Mathf.Abs(r.x - (1f - r.width) * 0.5f) < 0.004f;
            if (!pillar && c.targetTexture == null && c.GetComponent<ScrFixedAspectRatio>() != null) pillar = r.width < 1f;
            if (!pillar) return;
            c.rect = new Rect(0f, 0f, 1f, 1f);
            if (loggedCams.Add(c.GetInstanceID()))
                Log.Info("camera " + PathOf(c.transform) + ": viewport " + r + " -> full screen");
            var pc = c.GetComponent<Com.LuisPedroFonseca.ProCamera2D.ProCamera2D>();
            if (pc != null && pc2dCalc != null) pc2dCalc.Invoke(pc, null);
        }
    }
}
