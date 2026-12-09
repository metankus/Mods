using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;
using Com.LuisPedroFonseca.ProCamera2D;
using UnityEngine;
using UnityEngine.Rendering;
using UnityEngine.UI;

namespace UltrawideFix
{
    // Debug-only checks for the usual ultrawide problems (Debug=1 in the ini). Everything goes to the log:
    //  * world renderers that fill the 16:9 view but end inside the wider one (camera overlays,
    //    backgrounds, particle fields sized for 16:9),
    //  * camera boundaries narrower than the wide view (rooms where the area outside shows),
    //  * UI graphics drawn outside the centred 16:9 area (off-screen parked panels) and full-width
    //    stretched 16:9 pictures,
    //  * the time the mod spends per frame.
    // F8 cycles test window shapes (32:9, 21:9 at 2560x1080, back to the monitor), F9 overrides the
    // King position the HUD mask shader gets.
    public sealed class Audit
    {
        static readonly CultureInfo Inv = CultureInfo.InvariantCulture;
        static string F(float f) { return f.ToString("0.##", Inv); }

        readonly HashSet<int> seenRenderers = new HashSet<int>();
        readonly HashSet<int> seenGraphics = new HashSet<int>();
        readonly HashSet<string> seenBounds = new HashSet<string>();
        readonly Vector3[] corners = new Vector3[4];
        int nextWorld, nextUi;
        string lastBounds = "";

        // ---- timing: 0 = whole LateUpdate, 1 = canvas scan, 2 = UI layout, 3 = cameras
        static readonly string[] SectionNames = { "total", "ui scan", "ui layout", "cameras" };
        readonly System.Diagnostics.Stopwatch[] sws = { new System.Diagnostics.Stopwatch(), new System.Diagnostics.Stopwatch(), new System.Diagnostics.Stopwatch(), new System.Diagnostics.Stopwatch() };
        readonly double[] secTotal = new double[4], secMax = new double[4];
        int frames;
        public void Begin(int i) { sws[i].Reset(); sws[i].Start(); }
        public void End(int i)
        {
            sws[i].Stop();
            double ms = sws[i].Elapsed.TotalMilliseconds;
            secTotal[i] += ms; if (ms > secMax[i]) secMax[i] = ms;
        }
        public void BeginTiming() { Begin(0); }
        public void EndTiming()
        {
            End(0);
            if (++frames < 600) return;
            var sb = new StringBuilder("audit timing (600 frames):");
            for (int i = 0; i < 4; i++)
            {
                sb.Append(' ').Append(SectionNames[i]).Append(" avg ").Append((secTotal[i] / frames).ToString("0.000", Inv))
                  .Append(" max ").Append(secMax[i].ToString("0.00", Inv)).Append(" ms;");
                secTotal[i] = 0; secMax[i] = 0;
            }
            Log.Info(sb.ToString());
            frames = 0;
        }

        // ---- HUD mask test
        int kingPreset = -1;
        static readonly Vector2[] KingPresets = { new Vector2(0.05f, 0.9f), new Vector2(0.15f, 0.9f), new Vector2(0.25f, 0.9f), new Vector2(0.35f, 0.9f), new Vector2(0.5f, 0.5f) };
        bool hooked;
        public void Update()
        {
            if (Input.GetKeyDown(KeyCode.F9))
            {
                kingPreset = kingPreset + 1 >= KingPresets.Length ? -1 : kingPreset + 1;
                Log.Info("audit king mask preset " + (kingPreset < 0 ? "off" : KingPresets[kingPreset].ToString()));
                if (!hooked) { RenderPipelineManager.beginCameraRendering += OnBeginCamera; hooked = true; }
            }
            if (Input.GetKeyDown(KeyCode.F8)) CycleWindow();
        }

        void OnBeginCamera(ScriptableRenderContext ctx, Camera cam)
        {
            if (kingPreset < 0) return;
            Shader.SetGlobalFloat("_KingPosX", KingPresets[kingPreset].x);
            Shader.SetGlobalFloat("_KingPosY", KingPresets[kingPreset].y);
        }

        int windowStep;
        void CycleWindow()
        {
            windowStep = (windowStep + 1) % 3;
            int dw = Display.main.systemWidth, dh = Display.main.systemHeight;
            if (windowStep == 1) Screen.SetResolution(dw, Mathf.RoundToInt(dw * 9f / 32f), FullScreenMode.Windowed);
            else if (windowStep == 2) Screen.SetResolution(2560, 1080, FullScreenMode.Windowed);
            else Screen.SetResolution(dw, dh, FullScreenMode.FullScreenWindow);
            Log.Info("audit window step " + windowStep);
        }

        public void OnSceneLoaded()
        {
            seenBounds.Clear();
            lastBounds = "";
        }

        public void LateTick()
        {
            if (!UltrawideBehaviour.Wide) return;
            if (Time.frameCount >= nextWorld) { nextWorld = Time.frameCount + 30; try { World(); } catch (Exception e) { Log.Error("audit world", e); } }
            if (Time.frameCount >= nextUi) { nextUi = Time.frameCount + 20; try { Ui(); } catch (Exception e) { Log.Error("audit ui", e); } }
        }

        // ---------------------------------------------------------------- world
        void World()
        {
            if (!ProCamera2D.Exists) return;
            var pc = ProCamera2D.Instance;
            if (pc == null) return;
            var cam = pc.GameCamera;
            if (cam == null || !cam.isActiveAndEnabled) return;
            Vector2 view = pc.ScreenSizeInWorldCoordinates;
            float aspect = cam.aspect;
            var cp = cam.transform.position;

            // camera boundaries
            var nb = pc.GetComponent<ProCamera2DNumericBoundaries>();
            if (nb != null && nb.UseNumericBoundaries && nb.UseLeftBoundary && nb.UseRightBoundary)
            {
                float bw = nb.RightBoundary - nb.LeftBoundary;
                float w169 = view.y * 16f / 9f;
                string key = F(nb.LeftBoundary) + ".." + F(nb.RightBoundary);
                if (key != lastBounds)
                {
                    lastBounds = key;
                    if (bw < view.x - 0.01f && seenBounds.Add(key))
                        Log.Info("audit narrow area x " + key + " width " + F(bw) + " (16:9 view " + F(w169) + ", wide view " + F(view.x)
                                 + ", " + (bw >= w169 - 0.01f ? "fits 16:9" : "narrower than 16:9 too") + ") cam x " + F(cp.x)
                                 + (nb.CurrentBoundariesTrigger != null ? " trigger " + UltrawideBehaviour.PathOf(nb.CurrentBoundariesTrigger.transform) : ""));
                }
            }

            foreach (var r in UnityEngine.Object.FindObjectsOfType<Renderer>())
            {
                if (!r.enabled || !r.isVisible) continue;
                if (seenRenderers.Contains(r.GetInstanceID())) continue;
                var b = r.bounds;
                float halfH, halfW;
                if (cam.orthographic) halfH = cam.orthographicSize;
                else
                {
                    float dist = Vector3.Dot(b.center - cp, cam.transform.forward);
                    if (dist <= cam.nearClipPlane) continue;
                    halfH = dist * Mathf.Tan(cam.fieldOfView * 0.5f * Mathf.Deg2Rad);
                }
                halfW = halfH * aspect;
                float half169 = halfH * 16f / 9f;
                float l = b.min.x - cp.x, rr = b.max.x - cp.x, bot = b.min.y - cp.y, top = b.max.y - cp.y;
                bool childOfCam = r.transform.IsChildOf(cam.transform);
                bool tall = bot <= -halfH * 0.9f && top >= halfH * 0.9f;
                bool covers169 = l <= -half169 * 0.97f && rr >= half169 * 0.97f;
                bool coversWide = l <= -halfW * 0.995f && rr >= halfW * 0.995f;
                bool wideish = (rr - l) >= half169 * 2f * 0.85f;
                if (coversWide) continue;
                if (!((tall && covers169) || (childOfCam && wideish))) continue;
                seenRenderers.Add(r.GetInstanceID());
                string what = r.GetType().Name;
                var sr = r as SpriteRenderer;
                if (sr != null) what += " sprite=" + (sr.sprite ? sr.sprite.name : "null") + " col=" + sr.color;
                else if (r.sharedMaterial != null) what += " mat=" + r.sharedMaterial.name;
                Log.Info("audit world edge: " + UltrawideBehaviour.PathOf(r.transform) + (childOfCam ? " [camera child]" : "")
                         + " x " + F(l / halfW) + ".." + F(rr / halfW) + " y " + F(bot / halfH) + ".." + F(top / halfH)
                         + " (view = -1..1, 16:9 = " + F(half169 / halfW) + ") " + what + " layer " + r.sortingLayerName + "/" + r.sortingOrder);
            }
        }

        // ---------------------------------------------------------------- UI
        void Ui()
        {
            float sw = Screen.width, sh = Screen.height;
            float x0 = (sw - sh * 16f / 9f) * 0.5f, x1 = sw - x0;
            foreach (var g in UnityEngine.Object.FindObjectsOfType<Graphic>())
            {
                if (!g.isActiveAndEnabled) continue;
                int id = g.GetInstanceID();
                if (seenGraphics.Contains(id)) continue;
                var cv = g.canvas;
                if (cv == null) continue;
                var root = cv.rootCanvas;
                if (root.renderMode == RenderMode.WorldSpace) continue;
                if (g.color.a < 0.02f || g.canvasRenderer.GetInheritedAlpha() < 0.02f || g.canvasRenderer.cull) continue;
                if (g.canvasRenderer.hasRectClipping) continue;
                var tmp = g as TMPro.TMP_Text;
                if (tmp != null && string.IsNullOrEmpty(tmp.text)) continue;
                var img = g as Image;
                if (img != null && img.sprite == null && g.GetType() == typeof(Image) && g.color.a < 0.02f) continue;

                g.rectTransform.GetWorldCorners(corners);
                Camera cam = root.renderMode == RenderMode.ScreenSpaceOverlay ? null : root.worldCamera;
                Vector2 a = RectTransformUtility.WorldToScreenPoint(cam, corners[0]);
                Vector2 c = RectTransformUtility.WorldToScreenPoint(cam, corners[2]);
                float minX = Mathf.Min(a.x, c.x), maxX = Mathf.Max(a.x, c.x), minY = Mathf.Min(a.y, c.y), maxY = Mathf.Max(a.y, c.y);
                if (maxX < 0f || minX > sw || maxY < 0f || minY > sh) continue;   // off screen
                float w = maxX - minX;

                if (w >= sw * 0.9f)
                {
                    // full width: only a problem when it is a 16:9 picture being stretched
                    float texAspect = 0f; string tex = null;
                    if (img != null && img.sprite != null && img.type == Image.Type.Simple && !img.preserveAspect)
                    { texAspect = img.sprite.rect.width / Mathf.Max(1f, img.sprite.rect.height); tex = img.sprite.name; }
                    var raw = g as RawImage;
                    if (raw != null && raw.texture != null) { texAspect = (float)raw.texture.width / Mathf.Max(1, raw.texture.height); tex = raw.texture.name; }
                    if (texAspect > 1.5f && texAspect < 2.0f && (maxY - minY) > sh * 0.5f)
                    {
                        seenGraphics.Add(id);
                        Log.Info("audit ui stretched: " + UltrawideBehaviour.PathOf(g.transform) + " " + tex + " aspect " + F(texAspect)
                                 + " screen " + F(minX) + ".." + F(maxX) + " x " + F(minY) + ".." + F(maxY) + " col " + g.color);
                    }
                    continue;
                }
                if (minX >= x0 - 2f && maxX <= x1 + 2f) continue;   // inside the 16:9 area
                seenGraphics.Add(id);
                Log.Info("audit ui outside 16:9: " + UltrawideBehaviour.PathOf(g.transform) + " " + g.GetType().Name
                         + (img != null && img.sprite != null ? " sprite=" + img.sprite.name : "")
                         + (tmp != null ? " text=\"" + Short(tmp.text) + "\"" : "")
                         + " screen x " + F(minX) + ".." + F(maxX) + " y " + F(minY) + ".." + F(maxY) + " (16:9 area " + F(x0) + ".." + F(x1) + ")");
            }
        }

        static string Short(string s)
        {
            s = s.Replace("\n", " ");
            return s.Length > 30 ? s.Substring(0, 30) : s;
        }
    }
}
