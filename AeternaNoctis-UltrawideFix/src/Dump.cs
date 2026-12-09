using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text;
using UnityEngine;
using UnityEngine.SceneManagement;
using UnityEngine.UI;

namespace UltrawideFix
{
    // Debug helper: writes cameras, canvases (full UI tree), render textures and the scene roots to a file.
    public static class Dump
    {
        static int counter;
        static readonly CultureInfo Inv = CultureInfo.InvariantCulture;

        static string F(float f) { return f.ToString("0.###", Inv); }
        static string V(Vector2 v) { return "(" + F(v.x) + "," + F(v.y) + ")"; }
        static string V(Vector3 v) { return "(" + F(v.x) + "," + F(v.y) + "," + F(v.z) + ")"; }
        static string R(Rect r) { return "[" + F(r.x) + "," + F(r.y) + " " + F(r.width) + "x" + F(r.height) + "]"; }

        public static string Write(string tag)
        {
            var sb = new StringBuilder();
            sb.Append("dump ").Append(tag).Append(" frame ").Append(Time.frameCount)
              .Append(" screen ").Append(Screen.width).Append('x').Append(Screen.height)
              .Append(' ').Append(Screen.fullScreenMode)
              .Append(" display ").Append(Display.main.systemWidth).Append('x').Append(Display.main.systemHeight)
              .Append(" render ").Append(Display.main.renderingWidth).Append('x').Append(Display.main.renderingHeight)
              .Append('\n');
            for (int i = 0; i < SceneManager.sceneCount; i++)
            {
                var s = SceneManager.GetSceneAt(i);
                sb.Append("scene ").Append(s.name).Append(" loaded=").Append(s.isLoaded).Append(" roots=").Append(s.rootCount).Append('\n');
            }

            sb.Append("\n##### CAMERAS\n");
            foreach (var c in Resources.FindObjectsOfTypeAll<Camera>())
            {
                if (!c.gameObject.scene.IsValid()) continue;
                sb.Append(Path(c.transform)).Append(" active=").Append(c.isActiveAndEnabled)
                  .Append(" depth=").Append(F(c.depth)).Append(" rect=").Append(R(c.rect))
                  .Append(" ortho=").Append(c.orthographic).Append(" size=").Append(F(c.orthographicSize))
                  .Append(" fov=").Append(F(c.fieldOfView)).Append(" aspect=").Append(F(c.aspect))
                  .Append(" pos=").Append(V(c.transform.position))
                  .Append(" clear=").Append(c.clearFlags).Append(" bg=").Append(c.backgroundColor)
                  .Append(" mask=0x").Append(c.cullingMask.ToString("x"))
                  .Append(" rt=").Append(c.targetTexture ? c.targetTexture.name + " " + c.targetTexture.width + "x" + c.targetTexture.height : "-")
                  .Append(" pixel=").Append(R(c.pixelRect))
                  .Append("\n   comps: ").Append(Comps(c.gameObject)).Append('\n');
            }

            sb.Append("\n##### RENDER TEXTURES\n");
            foreach (var rt in Resources.FindObjectsOfTypeAll<RenderTexture>())
                sb.Append("  ").Append(rt.name).Append(' ').Append(rt.width).Append('x').Append(rt.height)
                  .Append(" fmt=").Append(rt.format).Append(" created=").Append(rt.IsCreated()).Append('\n');

            sb.Append("\n##### CANVASES\n");
            foreach (var cv in Resources.FindObjectsOfTypeAll<Canvas>())
            {
                if (!cv.gameObject.scene.IsValid() || !cv.isRootCanvas) continue;
                sb.Append("\n=== CANVAS ").Append(Path(cv.transform)).Append(" mode=").Append(cv.renderMode)
                  .Append(" active=").Append(cv.isActiveAndEnabled).Append(" order=").Append(cv.sortingOrder)
                  .Append(" cam=").Append(cv.worldCamera ? cv.worldCamera.name : "-")
                  .Append(" scale=").Append(F(cv.scaleFactor));
                var sc = cv.GetComponent<CanvasScaler>();
                if (sc) sb.Append(" scaler=").Append(sc.uiScaleMode).Append(" ref=").Append(V(sc.referenceResolution))
                          .Append(' ').Append(sc.screenMatchMode).Append(" match=").Append(F(sc.matchWidthOrHeight));
                sb.Append(" rect=").Append(R(((RectTransform)cv.transform).rect)).Append('\n');
                Tree(sb, cv.transform, 1);
            }

            sb.Append("\n##### VISIBLE TEXTS (screen px)\n");
            var corners = new Vector3[4];
            foreach (var tx in UnityEngine.Object.FindObjectsOfType<TMPro.TMP_Text>())
            {
                if (!tx.isActiveAndEnabled || string.IsNullOrEmpty(tx.text)) continue;
                var cv = tx.canvas;
                if (cv == null || cv.rootCanvas.renderMode == RenderMode.WorldSpace) continue;
                tx.rectTransform.GetWorldCorners(corners);
                var cam = cv.rootCanvas.renderMode == RenderMode.ScreenSpaceOverlay ? null : cv.rootCanvas.worldCamera;
                Vector2 p0 = RectTransformUtility.WorldToScreenPoint(cam, corners[0]);
                Vector2 p2 = RectTransformUtility.WorldToScreenPoint(cam, corners[2]);
                var txt = tx.text.Replace("\n", " ");
                if (txt.Length > 40) txt = txt.Substring(0, 40);
                sb.Append("  ").Append(V(p0)).Append('-').Append(V(p2)).Append(" \"").Append(txt).Append("\" ").Append(Path(tx.transform)).Append('\n');
            }

            sb.Append("\n##### SCENE ROOTS\n");
            var roots = new List<GameObject>();
            for (int i = 0; i < SceneManager.sceneCount; i++)
            {
                var s = SceneManager.GetSceneAt(i);
                if (s.isLoaded) roots.AddRange(s.GetRootGameObjects());
            }
            var probe = new GameObject("uw_probe");
            UnityEngine.Object.DontDestroyOnLoad(probe);
            roots.AddRange(probe.scene.GetRootGameObjects());
            UnityEngine.Object.Destroy(probe);
            foreach (var r in roots)
            {
                if (r == null || r.name == "uw_probe") continue;
                sb.Append(r.scene.name).Append(" | ").Append(r.name).Append(" active=").Append(r.activeSelf)
                  .Append(" children=").Append(r.transform.childCount).Append(" pos=").Append(V(r.transform.position))
                  .Append(" comps: ").Append(Comps(r)).Append('\n');
                if (Entry.Cfg.DumpWorld) World(sb, r.transform, 1); else Interesting(sb, r.transform, 1);
            }

            var file = System.IO.Path.Combine(Entry.GameDir, "ultrawide_dump_" + (++counter) + "_" + tag + ".txt");
            File.WriteAllText(file, sb.ToString());
            return file;
        }

        // Children of scene roots that carry renderers worth knowing about for ultrawide
        // (sprites that follow the camera, big backgrounds, fades).
        static void Interesting(StringBuilder sb, Transform t, int depth)
        {
            if (depth > 6) return;
            for (int i = 0; i < t.childCount; i++)
            {
                var c = t.GetChild(i);
                var comps = Comps(c.gameObject);
                bool show = comps.Contains("Camera") || comps.Contains("ProCamera2D") || comps.Contains("Parallax")
                            || comps.Contains("Canvas") || comps.Contains("Fade") || comps.Contains("Letterbox") || comps.Contains("Volume");
                if (show)
                    sb.Append(new string(' ', depth * 2)).Append(c.name).Append(" active=").Append(c.gameObject.activeInHierarchy)
                      .Append(" pos=").Append(V(c.position)).Append(" scale=").Append(V(c.lossyScale)).Append(" comps: ").Append(comps).Append('\n');
                if (!comps.Contains("Canvas")) Interesting(sb, c, depth + 1);
            }
        }

        // Every object below a scene root, with renderer bounds (canvases are listed separately).
        static void World(StringBuilder sb, Transform t, int depth)
        {
            if (depth > 12) return;
            for (int i = 0; i < t.childCount; i++)
            {
                var c = t.GetChild(i);
                if (c is RectTransform && c.GetComponent<Canvas>() != null) continue;
                sb.Append(new string(' ', depth * 2)).Append(c.name).Append(c.gameObject.activeInHierarchy ? "" : " [off]")
                  .Append(" pos=").Append(V(c.position)).Append(" sc=").Append(V(c.lossyScale));
                var r = c.GetComponent<Renderer>();
                if (r != null)
                {
                    var b = r.bounds;
                    sb.Append(" bounds=").Append(V(b.min)).Append('-').Append(V(b.max)).Append(" layer=").Append(r.sortingLayerName).Append('/').Append(r.sortingOrder);
                    var sr = r as SpriteRenderer;
                    if (sr != null) sb.Append(" sprite=").Append(sr.sprite ? sr.sprite.name : "null").Append(" col=").Append(sr.color);
                    else if (r.sharedMaterial != null) sb.Append(" mat=").Append(r.sharedMaterial.name);
                }
                sb.Append(" {").Append(Comps(c.gameObject)).Append("}\n");
                World(sb, c, depth + 1);
            }
        }

        static void Tree(StringBuilder sb, Transform t, int depth)
        {
            for (int i = 0; i < t.childCount; i++)
            {
                var c = t.GetChild(i);
                sb.Append(new string(' ', depth * 2)).Append(c.name).Append(c.gameObject.activeSelf ? "" : " [off]");
                var rt = c as RectTransform;
                if (rt)
                    sb.Append(" a=").Append(V(rt.anchorMin)).Append('-').Append(V(rt.anchorMax)).Append(" pv=").Append(V(rt.pivot))
                      .Append(" pos=").Append(V(rt.anchoredPosition)).Append(" sd=").Append(V(rt.sizeDelta))
                      .Append(" size=").Append(V(rt.rect.size)).Append(" sc=").Append(V(rt.localScale));
                var img = c.GetComponent<Image>();
                if (img) sb.Append(" img=").Append(img.sprite ? img.sprite.name : "null").Append(" t=").Append(img.type)
                           .Append(img.preserveAspect ? " keepAspect" : "").Append(" col=").Append(img.color);
                var raw = c.GetComponent<RawImage>();
                if (raw) sb.Append(" raw=").Append(raw.texture ? raw.texture.name + " " + raw.texture.width + "x" + raw.texture.height : "null");
                sb.Append(" {").Append(Comps(c.gameObject)).Append("}\n");
                if (depth < 14) Tree(sb, c, depth + 1);
            }
        }

        static string Path(Transform t)
        {
            var parts = new List<string>();
            for (; t != null; t = t.parent) parts.Add(t.name);
            parts.Reverse();
            return string.Join("/", parts.ToArray());
        }

        static string Comps(GameObject go)
        {
            var names = new List<string>();
            foreach (var c in go.GetComponents<Component>())
            {
                if (c == null) { names.Add("null"); continue; }
                var n = c.GetType().Name;
                if (n == "Transform" || n == "RectTransform" || n == "CanvasRenderer") continue;
                var b = c as Behaviour;
                names.Add(b != null && !b.enabled ? n + "(off)" : n);
            }
            return string.Join(",", names.ToArray());
        }
    }
}
