using System;
using System.Collections.Generic;
using UnityEngine;
using UnityEngine.UI;

namespace UltrawideFix
{
    // Screen-space UI on a screen wider than 16:9.
    //  * CanvasScaler "match width" -> "expand": UI keeps the size it has at 16:9 (scaled by height).
    //  * Layout: the game's UI is designed for a 1920-wide canvas. Elements anchored to the canvas
    //    corners/edges are re-anchored into the centred 16:9 area, so menus stay together in the
    //    middle. Elements stretched across the whole canvas (backgrounds, fades) keep the full width;
    //    their own children are handled the same way.
    //  * Gameplay HUD ("HUD" with KingMaskHUD) follows Config.Hud: edges / between / center.
    // Runs every frame after the animators (LateUpdate): some HUD panels animate their anchors.
    public sealed class UiFix
    {
        const float Ref169 = 16f / 9f;
        const int KindNormal = 0, KindHud = 1, KindFullscreenFx = 2, KindBossHud = 3;

        sealed class State
        {
            public Vector2 origMin, origMax;   // anchors the game set
            public Vector2 setMin, setMax;     // anchors we set last
            public Vector3 origScale, setScale;
            public int group = -1;             // HUD children: 0 left, 1 centre, 2 right
            public int kind;
            public MaskableGraphic[] graphics; // HUD children: everything to clip
            public int graphicsFrame;
            public RawImage raw;               // may show a cutscene video
        }

        // Render textures of the cutscene video players (filled by UltrawideBehaviour).
        public readonly HashSet<Texture> VideoTextures = new HashSet<Texture>();

        readonly Config cfg;
        readonly Dictionary<int, State> states = new Dictionary<int, State>();
        readonly HashSet<int> loggedScalers = new HashSet<int>();
        readonly HashSet<int> loggedHud = new HashSet<int>();
        readonly List<RectTransform> roots = new List<RectTransform>();
        readonly Vector3[] corners = new Vector3[4];
        int nextScan, burstUntil;
        bool fullPass;
        public Audit Audit;

        public UiFix(Config cfg) { this.cfg = cfg; }

        // After a scene load or a resolution change new canvases show up quickly: scan often for a while.
        public void RequestPass() { nextScan = 0; burstUntil = Time.frameCount + 300; }

        // Every frame the active part of the UI is laid out (animators move things every frame).
        // The canvas scan runs every few frames and then also lays out the inactive parts, so menus
        // are already in place when the game switches them on.
        public void Tick()
        {
            bool wide = UltrawideBehaviour.Wide;
            fullPass = false;
            if (Time.frameCount >= nextScan)
            {
                if (Audit != null) Audit.Begin(1);
                nextScan = Time.frameCount + (Time.frameCount < burstUntil ? 5 : 15);
                ScanCanvases(wide);
                if (states.Count > 20000) states.Clear();
                fullPass = true;
                if (Audit != null) Audit.End(1);
            }
            if (Audit != null) Audit.Begin(2);
            for (int i = 0; i < roots.Count; i++)
            {
                var rt = roots[i];
                if (rt == null) continue;
                if (!fullPass && !rt.gameObject.activeInHierarchy) continue;
                Layout(rt, wide);
            }
            if (Audit != null) Audit.End(2);
        }

        // Canvas is an engine type, so finding all of them is cheap (CanvasScaler is a script: finding
        // it would go through every script in the scene).
        void ScanCanvases(bool wide)
        {
            roots.Clear();
            foreach (var cv in UnityEngine.Object.FindObjectsOfType<Canvas>(true))
            {
                if (!cv.isRootCanvas || cv.renderMode == RenderMode.WorldSpace) continue;
                var sc = cv.GetComponent<CanvasScaler>();
                if (sc == null) continue;
                var rt = cv.transform as RectTransform;
                if (rt == null) continue;
                roots.Add(rt);
                if (wide) FixScaler(sc);
            }
        }

        void FixScaler(CanvasScaler sc)
        {
            if (sc.uiScaleMode != CanvasScaler.ScaleMode.ScaleWithScreenSize) return;
            if (sc.screenMatchMode != CanvasScaler.ScreenMatchMode.MatchWidthOrHeight || sc.matchWidthOrHeight >= 0.999f) return;
            float refAspect = sc.referenceResolution.x / Mathf.Max(1f, sc.referenceResolution.y);
            if (UltrawideBehaviour.ScreenAspect <= refAspect + 0.01f) return;
            sc.screenMatchMode = CanvasScaler.ScreenMatchMode.Expand;
            if (loggedScalers.Add(sc.GetInstanceID()))
                Log.Info("canvas " + UltrawideBehaviour.PathOf(sc.transform) + ": scale by height");
        }

        void Layout(RectTransform rt, bool wide)
        {
            Vector2 size = rt.rect.size;
            if (size.y < 1f) return;
            // the canvas has not caught up with a scaler or resolution change yet
            float aspect = UltrawideBehaviour.ScreenAspect;
            if (Mathf.Abs(size.x / size.y - aspect) > 0.01f) return;
            float W = size.x;
            float B = size.y * Ref169;
            float E = wide ? Mathf.Max(0f, W - B) : 0f;
            Walk(rt, W, B, E);
        }

        // rt spans the whole canvas width: re-anchor its children.
        void Walk(RectTransform rt, float W, float B, float E)
        {
            float m = E / (2f * W);
            int n = rt.childCount;
            for (int i = 0; i < n; i++)
            {
                var c = rt.GetChild(i) as RectTransform;
                if (c == null) continue;
                if (!fullPass && !c.gameObject.activeSelf) continue;
                var s = Get(c);
                if (s.kind == KindHud) { Hud(c, s, W, B, E); continue; }
                if (s.kind == KindBossHud) { BossHud(c, s, W, B, E); continue; }
                bool video = s.raw != null && VideoTextures.Count > 0 && VideoTextures.Contains(s.raw.texture);
                if (s.origMin.x <= 0.001f && s.origMax.x >= 0.999f && !video) { Walk(c, W, B, E); continue; }
                Set(c, s, new Vector2(m + s.origMin.x * (1f - 2f * m), s.origMin.y),
                          new Vector2(m + s.origMax.x * (1f - 2f * m), s.origMax.y), s.origScale);
            }
        }

        // Distance (canvas units) from the screen's left edge to the left edge of the area the
        // gameplay HUD is laid out on.
        float HudInset(float B, float E)
        {
            float eHud = E;
            if (cfg.HudAspect > 0f) eHud = Mathf.Clamp(B / Ref169 * cfg.HudAspect - B, 0f, E);
            float lEdges = (E - eHud) * 0.5f, lCenter = E * 0.5f;
            return cfg.Hud == HudMode.Edges ? lEdges : cfg.Hud == HudMode.Center ? lCenter : (lEdges + lCenter) * 0.5f;
        }

        // The King's copy boss has a mirrored HUD of its own. Its parts sit in the 16:9 area like the
        // rest of the UI and then move outwards by as much as the player's HUD does, each to its side.
        void BossHud(RectTransform rt, State s, float W, float B, float E)
        {
            float outward = E > 0f ? E * 0.5f - HudInset(B, E) : 0f;
            if (s.origMin.x <= 0.001f && s.origMax.x >= 0.999f)
            {
                Set(rt, s, s.origMin, s.origMax, s.origScale);
                for (int i = 0; i < rt.childCount; i++)
                {
                    var c = rt.GetChild(i) as RectTransform;
                    if (c != null) SideShift(c, Get(c), W, E, outward);
                }
            }
            else SideShift(rt, s, W, E, outward);
        }

        void SideShift(RectTransform c, State s, float W, float E, float outward)
        {
            float m = E / (2f * W);
            float centre = (s.origMin.x + s.origMax.x) * 0.5f;
            float side = centre < 0.45f ? -1f : centre > 0.55f ? 1f : 0f;
            float d = side * outward / W;
            Set(c, s, new Vector2(m + s.origMin.x * (1f - 2f * m) + d, s.origMin.y),
                      new Vector2(m + s.origMax.x * (1f - 2f * m) + d, s.origMax.y), s.origScale);
        }

        // Gameplay HUD: a 1x1 rect anchored to the top-left corner, scaled up; everything (health,
        // skills, potions, currency, zone/quest texts on the right, popups in the middle) is laid out
        // inside it for a 1920-wide screen.
        void Hud(RectTransform hud, State s, float W, float B, float E)
        {
            float L = HudInset(B, E);

            // sort the children into left / centre / right while nothing is moved yet
            int n = hud.childCount;
            for (int i = 0; i < n; i++)
            {
                var c = hud.GetChild(i) as RectTransform;
                if (c == null) continue;
                var cs = Get(c);
                if (cs.group >= 0) continue;
                cs.group = Classify(c, hud, s);
                if (loggedHud.Add(c.GetInstanceID()))
                    Log.Info("hud " + c.name + ": " + (cs.group == 0 ? "left" : cs.group == 1 ? "centre" : "right"));
            }

            // root: shift by L (canvas units) from where the game anchors it
            if (E > 0f)
                Set(hud, s, new Vector2((s.origMin.x * B + L) / W, s.origMin.y),
                            new Vector2((s.origMax.x * B + L) / W, s.origMax.y), s.origScale);
            else
                Set(hud, s, s.origMin, s.origMax, s.origScale);

            float hudScale = Mathf.Abs(hud.localScale.x) < 1e-4f ? 1f : hud.localScale.x;
            float parentW = Mathf.Max(1e-4f, hud.rect.width);
            bool clip = E > 0f && L > 0.5f;
            for (int i = 0; i < n; i++)
            {
                var c = hud.GetChild(i) as RectTransform;
                if (c == null) continue;
                var cs = Get(c);
                float extra = E <= 0f ? 0f : cs.group == 1 ? E * 0.5f - L : cs.group == 2 ? E - 2f * L : 0f;
                float d = extra / hudScale / parentW;
                var scale = cs.origScale;
                if (cs.kind == KindFullscreenFx && E > 0f) scale.x *= W / B;   // full-screen vignette
                Set(c, cs, new Vector2(cs.origMin.x + d, cs.origMin.y), new Vector2(cs.origMax.x + d, cs.origMax.y), scale);
                if (cs.group != 1) Clip(c, cs, clip, cs.group == 0 ? -W * 0.5f + L : float.NegativeInfinity,
                                                     cs.group == 2 ? W * 0.5f - L : float.PositiveInfinity);
            }
        }

        // Panels that slide in from outside the screen (currency on the left, zone and quest texts on
        // the right) rest just past the screen edge. With the HUD moved inwards that spot is on screen,
        // so the side groups are clipped at the edge of the area the HUD is laid out on, the way a
        // RectMask2D would. The rect is in root canvas space.
        void Clip(RectTransform c, State s, bool on, float minX, float maxX)
        {
            if (s.graphics == null || Time.frameCount - s.graphicsFrame > 120)
            {
                if (!on && s.graphics == null) return;
                s.graphics = c.GetComponentsInChildren<MaskableGraphic>(true);
                s.graphicsFrame = Time.frameCount;
            }
            const float Far = 100000f;
            float x0 = float.IsNegativeInfinity(minX) ? -Far : minX;
            float x1 = float.IsPositiveInfinity(maxX) ? Far : maxX;
            var rect = new Rect(x0, -Far, x1 - x0, 2f * Far);
            foreach (var g in s.graphics)
            {
                if (g == null) continue;
                var cr = g.canvasRenderer;
                if (on) { if (!cr.hasRectClipping || LastRect(g) != rect) { cr.EnableRectClipping(rect); clipRects[g.GetInstanceID()] = rect; } }
                else if (cr.hasRectClipping && clipRects.Remove(g.GetInstanceID())) cr.DisableRectClipping();
            }
        }

        readonly Dictionary<int, Rect> clipRects = new Dictionary<int, Rect>();
        Rect LastRect(Graphic g) { Rect r; return clipRects.TryGetValue(g.GetInstanceID(), out r) ? r : default(Rect); }

        // Where the element's graphics are on the 1920-wide layout (HUD root at its original place).
        int Classify(RectTransform c, RectTransform hud, State hudState)
        {
            var canvasRt = hud.parent as RectTransform;
            float minX = float.MaxValue, maxX = float.MinValue;
            foreach (var g in c.GetComponentsInChildren<Graphic>(true))
            {
                g.rectTransform.GetWorldCorners(corners);
                for (int k = 0; k < 4; k++)
                {
                    float x = canvasRt.InverseTransformPoint(corners[k]).x;
                    minX = Mathf.Min(minX, x); maxX = Mathf.Max(maxX, x);
                }
            }
            if (minX > maxX) minX = maxX = canvasRt.InverseTransformPoint(c.position).x;
            float shift = (hud.anchorMin.x - hudState.origMin.x) * canvasRt.rect.width;   // our current root shift
            float W = canvasRt.rect.width, B = canvasRt.rect.height * Ref169;
            // canvas-local x -> x on the 1920 layout
            float cx = (minX + maxX) * 0.5f - shift + W * 0.5f;
            return cx < B / 3f ? 0 : cx > B * 2f / 3f ? 2 : 1;
        }

        State Get(RectTransform c)
        {
            State s;
            int id = c.GetInstanceID();
            if (!states.TryGetValue(id, out s))
            {
                s = new State { origMin = c.anchorMin, origMax = c.anchorMax, setMin = c.anchorMin, setMax = c.anchorMax,
                                origScale = c.localScale, setScale = c.localScale, raw = c.GetComponent<RawImage>() };
                string name = c.name;
                if (name == "HUD" && c.GetComponent<KingMaskHUD>() != null) s.kind = KindHud;
                else if (name == "LastHeartEffects") s.kind = KindFullscreenFx;
                else if (c.GetComponent<KingCopyBossHUD>() != null)
                {
                    s.kind = KindBossHud;
                    Log.Info("boss hud " + UltrawideBehaviour.PathOf(c));
                }
                states[id] = s;
                return s;
            }
            // the game (or an animator) changed the anchors or scale: take them as the new originals
            Vector2 mn = c.anchorMin, mx = c.anchorMax;
            if (!Approx(mn, s.setMin) || !Approx(mx, s.setMax))
            {
                s.origMin = mn; s.origMax = mx; s.setMin = mn; s.setMax = mx;
            }
            Vector3 sc = c.localScale;
            if ((sc - s.setScale).sqrMagnitude > 1e-8f) { s.origScale = sc; s.setScale = sc; }
            return s;
        }

        static void Set(RectTransform c, State s, Vector2 min, Vector2 max, Vector3 scale)
        {
            if (!Approx(c.anchorMin, min) || !Approx(c.anchorMax, max))
            {
                c.anchorMin = min;
                c.anchorMax = max;
            }
            if ((c.localScale - scale).sqrMagnitude > 1e-8f) c.localScale = scale;
            s.setMin = min; s.setMax = max; s.setScale = scale;
        }

        static bool Approx(Vector2 a, Vector2 b) { return Mathf.Abs(a.x - b.x) < 1e-5f && Mathf.Abs(a.y - b.y) < 1e-5f; }
    }
}
