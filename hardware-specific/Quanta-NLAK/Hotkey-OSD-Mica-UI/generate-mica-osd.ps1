<#
.SYNOPSIS
    Generates Windows 11 Mica UI PNG assets for Hotkey OSD Driver.
.DESCRIPTION
    Renders all 93 OSDRC PNG files at their exact original pixel dimensions
    using WPF vector graphics, Segoe UI Variable typography, Segoe Fluent Icons,
    and Windows 11 Mica surface styling (translucent tinted backdrop, specular
    1px top-lit rim, soft elevation shadow, and Fluent accent indicators).
.PARAMETER Theme
    "Dark" (default) or "Light".
.PARAMETER AccentColor
    Hex color for active indicators, progress bars, and Mica background tinting (default: #60CDFF for Dark, #0067C0 for Light).
.PARAMETER UseSystemAccent
    Reads the current Windows 11 accent color from the registry and uses it for indicators and Mica background tinting.
.PARAMETER TransparentBackground
    Renders icons, progress bars, and labels on a 100% transparent background (ideal when paired with the Windhawk live DWM blur mod).
.PARAMETER OutputDir
    Target directory for generated PNGs (default: .\OSDRC).
#>
param(
    [ValidateSet("Dark", "Light")]
    [string]$Theme = "Dark",

    [string]$AccentColor = "",

    [switch]$UseSystemAccent,

    [switch]$TransparentBackground,

    [string]$OutputDir = ""
)

$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($OutputDir)) {
    $OutputDir = Join-Path $PSScriptRoot ($(if ($TransparentBackground) { "OSDRC-Transparent" } else { "OSDRC" }))
}

function Get-SystemAccentHex {
    param([bool]$ForDarkTheme)

    try {
        $exp = Get-ItemProperty -Path "HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\Accent" -ErrorAction Stop
        if ($exp.AccentPalette -and $exp.AccentPalette.Length -ge 16) {
            $p = $exp.AccentPalette
            # Index 2 (bytes 8..10) = Light1 (ideal for Dark mode contrast); Index 3 (bytes 12..14) = Primary (ideal for Light mode)
            $offset = if ($ForDarkTheme) { 8 } else { 12 }
            return "#{0:X2}{1:X2}{2:X2}" -f $p[$offset], $p[$offset + 1], $p[$offset + 2]
        }
    } catch {}

    try {
        $dwm = Get-ItemProperty -Path "HKCU:\Software\Microsoft\Windows\DWM" -ErrorAction Stop
        if ($null -ne $dwm.AccentColor) {
            $val = [uint32]$dwm.AccentColor
            $r = $val -band 0xFF
            $g = ($val -shr 8) -band 0xFF
            $b = ($val -shr 16) -band 0xFF
            return "#{0:X2}{1:X2}{2:X2}" -f $r, $g, $b
        }
    } catch {}

    return $null
}

if ($UseSystemAccent) {
    $sysAccent = Get-SystemAccentHex -ForDarkTheme ($Theme -eq "Dark")
    if ($sysAccent) {
        $AccentColor = $sysAccent
        Write-Host "Using Windows system accent color: $AccentColor" -ForegroundColor Cyan
    } else {
        Write-Warning "Could not read system accent color from registry; falling back to default."
    }
}

if ([string]::IsNullOrWhiteSpace($AccentColor)) {
    $AccentColor = if ($Theme -eq "Dark") { "#60CDFF" } else { "#0067C0" }
}

if (-not (Test-Path $OutputDir)) {
    New-Item -ItemType Directory -Path $OutputDir -Force | Out-Null
}

Add-Type -AssemblyName PresentationCore
Add-Type -AssemblyName PresentationFramework
Add-Type -AssemblyName WindowsBase

$csharpSource = @'
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Effects;
using System.Windows.Media.Imaging;

public class MicaOsdRenderer
{
    public bool IsDark { get; set; }
    public bool TransparentBg { get; set; }
    public Color Accent { get; set; }
    public string OutputDir { get; set; }

    private Color CardBaseTop;
    private Color CardBaseBottom;
    private Color MicaGlowTopLeft;
    private Color MicaGlowBottomRight;
    private Color BorderTop;
    private Color BorderBottom;
    private Color TextPrimary;
    private Color TextSecondary;
    private Color TrackBg;
    private Color StatusOn;
    private Color StatusOff;
    private Color StatusWarn;

    private Typeface UiFont;
    private Typeface UiFontSemiBold;
    private Typeface UiFontBold;
    private Typeface IconFont;

    private static Color BlendColor(Color baseCol, Color tint, double amount, byte alpha)
    {
        byte r = (byte)Math.Round(baseCol.R * (1.0 - amount) + tint.R * amount);
        byte g = (byte)Math.Round(baseCol.G * (1.0 - amount) + tint.G * amount);
        byte b = (byte)Math.Round(baseCol.B * (1.0 - amount) + tint.B * amount);
        return Color.FromArgb(alpha, r, g, b);
    }

    public MicaOsdRenderer(bool isDark, bool transparentBg, string accentHex, string outputDir)
    {
        IsDark = isDark;
        TransparentBg = transparentBg;
        Accent = (Color)ColorConverter.ConvertFromString(accentHex);
        OutputDir = outputDir;

        if (isDark)
        {
            // Windows 11 Dark Mica palette tinted with the chosen accent color
            CardBaseTop = BlendColor(Color.FromRgb(36, 38, 44), Accent, 0.09, 236);
            CardBaseBottom = BlendColor(Color.FromRgb(25, 27, 32), Accent, 0.05, 242);
            MicaGlowTopLeft = Color.FromArgb(56, Accent.R, Accent.G, Accent.B);
            MicaGlowBottomRight = Color.FromArgb(24, Accent.R, Accent.G, Accent.B);
            BorderTop = Color.FromArgb(54, 255, 255, 255);
            BorderBottom = Color.FromArgb(18, 255, 255, 255);
            TextPrimary = Color.FromArgb(245, 255, 255, 255);
            TextSecondary = Color.FromArgb(175, 220, 226, 235);
            TrackBg = Color.FromArgb(42, 255, 255, 255);
            StatusOn = Color.FromArgb(255, 108, 203, 95);
            StatusOff = Color.FromArgb(175, 160, 168, 180);
            StatusWarn = Color.FromArgb(255, 252, 225, 0);
        }
        else
        {
            // Windows 11 Light Mica palette tinted with the chosen accent color
            CardBaseTop = BlendColor(Color.FromRgb(248, 250, 253), Accent, 0.06, 236);
            CardBaseBottom = BlendColor(Color.FromRgb(236, 240, 246), Accent, 0.04, 242);
            MicaGlowTopLeft = Color.FromArgb(36, Accent.R, Accent.G, Accent.B);
            MicaGlowBottomRight = Color.FromArgb(18, Accent.R, Accent.G, Accent.B);
            BorderTop = Color.FromArgb(210, 255, 255, 255);
            BorderBottom = Color.FromArgb(45, 0, 0, 0);
            TextPrimary = Color.FromArgb(240, 24, 28, 34);
            TextSecondary = Color.FromArgb(180, 75, 85, 99);
            TrackBg = Color.FromArgb(32, 0, 0, 0);
            StatusOn = Color.FromArgb(255, 15, 123, 15);
            StatusOff = Color.FromArgb(175, 107, 114, 128);
            StatusWarn = Color.FromArgb(255, 157, 93, 0);
        }

        string uiFamilyName = FindFont("Segoe UI Variable Text", "Segoe UI");
        string uiDisplayName = FindFont("Segoe UI Variable Display", "Segoe UI");
        string iconFamilyName = FindFont("Segoe Fluent Icons", "Segoe MDL2 Assets");

        UiFont = new Typeface(new FontFamily(uiFamilyName), FontStyles.Normal, FontWeights.Normal, FontStretches.Normal);
        UiFontSemiBold = new Typeface(new FontFamily(uiDisplayName), FontStyles.Normal, FontWeights.SemiBold, FontStretches.Normal);
        UiFontBold = new Typeface(new FontFamily(uiDisplayName), FontStyles.Normal, FontWeights.Bold, FontStretches.Normal);
        IconFont = new Typeface(new FontFamily(iconFamilyName), FontStyles.Normal, FontWeights.Normal, FontStretches.Normal);
    }

    private string FindFont(string preferred, string fallback)
    {
        foreach (FontFamily ff in Fonts.SystemFontFamilies)
        {
            if (ff.Source.Equals(preferred, StringComparison.OrdinalIgnoreCase))
                return preferred;
        }
        return fallback;
    }

    private void SaveVisual(string filename, int width, int height, Action<DrawingContext> drawAction)
    {
        DrawingVisual visual = new DrawingVisual();
        using (DrawingContext dc = visual.RenderOpen())
        {
            drawAction(dc);
        }

        RenderTargetBitmap rtb = new RenderTargetBitmap(width, height, 96, 96, PixelFormats.Pbgra32);
        rtb.Render(visual);

        PngBitmapEncoder encoder = new PngBitmapEncoder();
        encoder.Frames.Add(BitmapFrame.Create(rtb));

        string fullPath = Path.Combine(OutputDir, filename);
        using (FileStream fs = new FileStream(fullPath, FileMode.Create, FileAccess.Write))
        {
            encoder.Save(fs);
        }
    }

    private void DrawMicaCard(DrawingContext dc, Rect rect, double radius)
    {
        if (TransparentBg) return;

        // Soft outer elevation shadow
        Rect shadowRect = new Rect(rect.X, rect.Y + 2, rect.Width, rect.Height);
        SolidColorBrush shadowBrush = new SolidColorBrush(Color.FromArgb(IsDark ? (byte)75 : (byte)36, 0, 0, 0));
        dc.DrawRoundedRectangle(shadowBrush, null, shadowRect, radius, radius);

        // Base Mica gradient
        LinearGradientBrush baseBrush = new LinearGradientBrush(CardBaseTop, CardBaseBottom, new Point(0, 0), new Point(0, 1));
        dc.DrawRoundedRectangle(baseBrush, null, rect, radius, radius);

        // Wallpaper-sampled Mica ambient wash (top-left cool glow + bottom-right subtle tint)
        RadialGradientBrush topLeftWash = new RadialGradientBrush(MicaGlowTopLeft, Colors.Transparent);
        topLeftWash.Center = new Point(0.18, 0.15);
        topLeftWash.GradientOrigin = new Point(0.18, 0.15);
        topLeftWash.RadiusX = 0.85;
        topLeftWash.RadiusY = 0.85;
        dc.DrawRoundedRectangle(topLeftWash, null, rect, radius, radius);

        RadialGradientBrush bottomRightWash = new RadialGradientBrush(MicaGlowBottomRight, Colors.Transparent);
        bottomRightWash.Center = new Point(0.85, 0.88);
        bottomRightWash.GradientOrigin = new Point(0.85, 0.88);
        bottomRightWash.RadiusX = 0.75;
        bottomRightWash.RadiusY = 0.75;
        dc.DrawRoundedRectangle(bottomRightWash, null, rect, radius, radius);

        // 1px Windows 11 top-lit specular border
        LinearGradientBrush borderBrush = new LinearGradientBrush(BorderTop, BorderBottom, new Point(0, 0), new Point(0, 1));
        Pen borderPen = new Pen(borderBrush, 1.0);
        Rect borderRect = new Rect(rect.X + 0.5, rect.Y + 0.5, rect.Width - 1.0, rect.Height - 1.0);
        dc.DrawRoundedRectangle(null, borderPen, borderRect, radius - 0.5, radius - 0.5);
    }

    private FormattedText MakeText(string text, Typeface typeface, double size, Color color)
    {
        return new FormattedText(
            text,
            CultureInfo.InvariantCulture,
            FlowDirection.LeftToRight,
            typeface,
            size,
            new SolidColorBrush(color),
            1.0);
    }

    private void DrawCenteredText(DrawingContext dc, string text, Typeface typeface, double size, Color color, double cx, double cy)
    {
        FormattedText ft = MakeText(text, typeface, size, color);
        dc.DrawText(ft, new Point(cx - ft.Width / 2.0, cy - ft.Height / 2.0));
    }

    private void DrawStatusPill(DrawingContext dc, double cx, double cy, string label, Color dotColor, bool active)
    {
        FormattedText ft = MakeText(label, UiFontSemiBold, 11.5, active ? TextPrimary : TextSecondary);
        double pillW = Math.Max(46, ft.Width + 24);
        double pillH = 20;
        Rect pillRect = new Rect(cx - pillW / 2.0, cy - pillH / 2.0, pillW, pillH);

        Color bg = active
            ? Color.FromArgb(IsDark ? (byte)36 : (byte)22, dotColor.R, dotColor.G, dotColor.B)
            : Color.FromArgb(IsDark ? (byte)24 : (byte)16, 128, 136, 150);
        Color border = active
            ? Color.FromArgb(90, dotColor.R, dotColor.G, dotColor.B)
            : Color.FromArgb(40, 128, 136, 150);

        dc.DrawRoundedRectangle(new SolidColorBrush(bg), new Pen(new SolidColorBrush(border), 1.0), pillRect, 10, 10);

        // Status dot
        dc.DrawEllipse(new SolidColorBrush(dotColor), null, new Point(pillRect.X + 10, cy), 3.0, 3.0);

        // Label
        dc.DrawText(ft, new Point(pillRect.X + 17, cy - ft.Height / 2.0 - 0.5));
    }

    private void DrawProgressBar(DrawingContext dc, double cx, double cy, double width, double height, double fraction)
    {
        fraction = Math.Max(0.0, Math.Min(1.0, fraction));
        Rect track = new Rect(cx - width / 2.0, cy - height / 2.0, width, height);
        dc.DrawRoundedRectangle(new SolidColorBrush(TrackBg), null, track, height / 2.0, height / 2.0);

        if (fraction > 0.0)
        {
            double fillW = Math.Max(height, width * fraction);
            Rect fill = new Rect(track.X, track.Y, fillW, height);

            Color accentLight = Color.FromArgb(255,
                (byte)Math.Min(255, Accent.R + 28),
                (byte)Math.Min(255, Accent.G + 20),
                (byte)Math.Min(255, Accent.B + 10));
            LinearGradientBrush fillBrush = new LinearGradientBrush(Accent, accentLight, new Point(0, 0), new Point(1, 0));
            dc.DrawRoundedRectangle(fillBrush, null, fill, height / 2.0, height / 2.0);
        }
    }

    private Rect CardBounds(int w, int h)
    {
        return new Rect(4, 3, w - 8, h - 8);
    }

    private void RenderGlyphCard(string filename, int w, int h, string glyph, double glyphSize, Color glyphColor, string title, string statusLabel, Color statusColor, bool active)
    {
        SaveVisual(filename, w, h, dc =>
        {
            Rect card = CardBounds(w, h);
            DrawMicaCard(dc, card, 14);

            double cx = w / 2.0;
            DrawCenteredText(dc, glyph, IconFont, glyphSize, glyphColor, cx, card.Y + 38);

            if (!string.IsNullOrEmpty(title))
            {
                DrawCenteredText(dc, title, UiFontSemiBold, 11.5, TextSecondary, cx, card.Y + 72);
                DrawStatusPill(dc, cx, card.Y + 97, statusLabel, statusColor, active);
            }
            else
            {
                DrawStatusPill(dc, cx, card.Y + 92, statusLabel, statusColor, active);
            }
        });
    }

    private void RenderLevelCard(string filename, int w, int h, string glyph, int level, int maxLevel, bool muted = false)
    {
        SaveVisual(filename, w, h, dc =>
        {
            Rect card = CardBounds(w, h);
            DrawMicaCard(dc, card, 14);

            double cx = w / 2.0;
            Color iconColor = muted ? Color.FromArgb(255, 255, 110, 120) : TextPrimary;
            DrawCenteredText(dc, glyph, IconFont, 40, iconColor, cx, card.Y + 40);

            if (muted)
            {
                DrawProgressBar(dc, cx, card.Y + 84, card.Width - 32, 6, 0.0);
                DrawCenteredText(dc, "Muted", UiFontSemiBold, 11.5, Color.FromArgb(255, 255, 130, 140), cx, card.Y + 104);
            }
            else
            {
                double frac = maxLevel > 0 ? (double)level / maxLevel : 0.0;
                DrawProgressBar(dc, cx, card.Y + 84, card.Width - 32, 6, frac);
                int pct = (int)Math.Round(frac * 100);
                DrawCenteredText(dc, pct + "%", UiFontSemiBold, 12, TextSecondary, cx, card.Y + 104);
            }
        });
    }

    private void RenderLockCard(string filename, int w, int h, string badgeText, bool isOn)
    {
        SaveVisual(filename, w, h, dc =>
        {
            Rect card = CardBounds(w, h);
            DrawMicaCard(dc, card, 14);
            double cx = w / 2.0;

            // Keycap-style badge
            Rect keyRect = new Rect(cx - 24, card.Y + 18, 48, 46);
            Color keyBg = isOn
                ? Color.FromArgb(IsDark ? (byte)45 : (byte)28, Accent.R, Accent.G, Accent.B)
                : Color.FromArgb(IsDark ? (byte)22 : (byte)14, 150, 160, 175);
            Color keyBorder = isOn
                ? Color.FromArgb(160, Accent.R, Accent.G, Accent.B)
                : Color.FromArgb(70, 150, 160, 175);

            dc.DrawRoundedRectangle(new SolidColorBrush(keyBg), new Pen(new SolidColorBrush(keyBorder), 1.5), keyRect, 10, 10);
            DrawCenteredText(dc, badgeText, UiFontBold, 20, isOn ? Accent : TextSecondary, cx, keyRect.Y + keyRect.Height / 2.0 - 1);

            string title = badgeText == "A" ? "Caps Lock" : (badgeText == "1" ? "Num Lock" : "Scroll Lock");
            DrawCenteredText(dc, title, UiFontSemiBold, 11.5, TextSecondary, cx, card.Y + 78);
            DrawStatusPill(dc, cx, card.Y + 102, isOn ? "ON" : "OFF", isOn ? Accent : StatusOff, isOn);
        });
    }

    private void RenderDualWirelessCard(string filename, bool wifiOn, bool btOn)
    {
        int w = 304, h = 133;
        SaveVisual(filename, w, h, dc =>
        {
            Rect leftCard = new Rect(4, 3, 137, 125);
            Rect rightCard = new Rect(163, 3, 137, 125);

            DrawMicaCard(dc, leftCard, 14);
            DrawMicaCard(dc, rightCard, 14);

            double lx = leftCard.X + leftCard.Width / 2.0;
            DrawCenteredText(dc, "\uE701", IconFont, 36, wifiOn ? TextPrimary : TextSecondary, lx, leftCard.Y + 38);
            DrawCenteredText(dc, "Wi-Fi", UiFontSemiBold, 11.5, TextSecondary, lx, leftCard.Y + 72);
            DrawStatusPill(dc, lx, leftCard.Y + 97, wifiOn ? "ON" : "OFF", wifiOn ? Accent : StatusOff, wifiOn);

            double rx = rightCard.X + rightCard.Width / 2.0;
            DrawCenteredText(dc, "\uE702", IconFont, 36, btOn ? TextPrimary : TextSecondary, rx, rightCard.Y + 38);
            DrawCenteredText(dc, "Bluetooth", UiFontSemiBold, 11.5, TextSecondary, rx, rightCard.Y + 72);
            DrawStatusPill(dc, rx, rightCard.Y + 97, btOn ? "ON" : "OFF", btOn ? Accent : StatusOff, btOn);
        });
    }

    private void RenderMediaBar(string filename, int activeIndex)
    {
        // activeIndex: 0=play_pause, 1=stop, 2=prev, 3=next
        int w = 316, h = 40;
        SaveVisual(filename, w, h, dc =>
        {
            Rect card = new Rect(3, 2, w - 6, h - 5);
            DrawMicaCard(dc, card, 12);

            string[] glyphs = { "\uF5B0", "\uE71A", "\uE892", "\uE893" };
            double slotW = card.Width / 4.0;
            for (int i = 0; i < 4; i++)
            {
                double cx = card.X + slotW * i + slotW / 2.0;
                double cy = card.Y + card.Height / 2.0;
                bool isActive = (i == activeIndex);

                if (isActive)
                {
                    Rect pill = new Rect(cx - 26, cy - 12, 52, 24);
                    Color pillBg = Color.FromArgb(45, Accent.R, Accent.G, Accent.B);
                    Color pillBorder = Color.FromArgb(130, Accent.R, Accent.G, Accent.B);
                    dc.DrawRoundedRectangle(new SolidColorBrush(pillBg), new Pen(new SolidColorBrush(pillBorder), 1.0), pill, 8, 8);
                }

                Color c = isActive ? Accent : TextSecondary;
                DrawCenteredText(dc, glyphs[i], IconFont, 15, c, cx, cy);
            }
        });
    }

    private void RenderShield911m(string filename, double glowIntensity, string label, bool active)
    {
        int w = 155, h = 134;
        SaveVisual(filename, w, h, dc =>
        {
            Rect card = CardBounds(w, h);
            DrawMicaCard(dc, card, 14);
            double cx = w / 2.0;
            double cy = card.Y + 46;

            // Ambient cyan/accent aura behind shield
            if (glowIntensity > 0.05)
            {
                byte alpha = (byte)(Math.Min(1.0, glowIntensity) * 110);
                RadialGradientBrush aura = new RadialGradientBrush(
                    Color.FromArgb(alpha, Accent.R, Accent.G, Accent.B),
                    Colors.Transparent);
                dc.DrawEllipse(aura, null, new Point(cx, cy), 42, 42);
            }

            // Sleek geometric shield
            StreamGeometry shieldGeo = new StreamGeometry();
            using (StreamGeometryContext ctx = shieldGeo.Open())
            {
                ctx.BeginFigure(new Point(cx, cy - 28), true, true);
                ctx.LineTo(new Point(cx + 22, cy - 15), true, true);
                ctx.BezierTo(new Point(cx + 24, cy + 8), new Point(cx + 12, cy + 24), new Point(cx, cy + 30), true, true);
                ctx.BezierTo(new Point(cx - 12, cy + 24), new Point(cx - 24, cy + 8), new Point(cx - 22, cy - 15), true, true);
            }
            shieldGeo.Freeze();

            LinearGradientBrush shieldFill = new LinearGradientBrush(
                IsDark ? Color.FromRgb(68, 76, 90) : Color.FromRgb(220, 226, 236),
                IsDark ? Color.FromRgb(32, 36, 44) : Color.FromRgb(180, 190, 205),
                new Point(0, 0), new Point(1, 1));
            Pen shieldBorder = new Pen(new SolidColorBrush(active ? Accent : TextSecondary), 1.5);
            dc.DrawGeometry(shieldFill, shieldBorder, shieldGeo);

            // Glowing T-visor inside shield
            Color visorColor = active
                ? Color.FromArgb((byte)(120 + 135 * glowIntensity), Accent.R, Accent.G, Accent.B)
                : TextSecondary;
            Pen visorPen = new Pen(new SolidColorBrush(visorColor), 2.5);
            visorPen.StartLineCap = PenLineCap.Round;
            visorPen.EndLineCap = PenLineCap.Round;
            dc.DrawLine(visorPen, new Point(cx - 14, cy - 4), new Point(cx + 14, cy - 4));
            dc.DrawLine(visorPen, new Point(cx, cy - 4), new Point(cx, cy + 19));

            DrawStatusPill(dc, cx, card.Y + 100, label, active ? Accent : StatusOff, active);
        });
    }

    private void RenderFanCard(string filename, bool isMax)
    {
        int w = 146, h = 134;
        SaveVisual(filename, w, h, dc =>
        {
            Rect card = CardBounds(w, h);
            DrawMicaCard(dc, card, 14);
            double cx = w / 2.0;
            double cy = card.Y + 42;

            Color bladeColor = isMax ? Accent : TextPrimary;
            // 4-blade modern fan icon
            for (int i = 0; i < 4; i++)
            {
                dc.PushTransform(new RotateTransform(i * 90 + (isMax ? 15 : 0), cx, cy));
                StreamGeometry blade = new StreamGeometry();
                using (StreamGeometryContext ctx = blade.Open())
                {
                    ctx.BeginFigure(new Point(cx, cy - 4), true, true);
                    ctx.BezierTo(new Point(cx + 14, cy - 10), new Point(cx + 18, cy - 26), new Point(cx + 2, cy - 26), true, true);
                    ctx.BezierTo(new Point(cx - 6, cy - 24), new Point(cx - 6, cy - 10), new Point(cx, cy - 4), true, true);
                }
                blade.Freeze();
                dc.DrawGeometry(new SolidColorBrush(Color.FromArgb(220, bladeColor.R, bladeColor.G, bladeColor.B)), null, blade);
                dc.Pop();
            }
            dc.DrawEllipse(new SolidColorBrush(CardBaseBottom), new Pen(new SolidColorBrush(bladeColor), 2.0), new Point(cx, cy), 5.5, 5.5);

            DrawCenteredText(dc, "Fan Speed", UiFontSemiBold, 11.5, TextSecondary, cx, card.Y + 78);
            DrawStatusPill(dc, cx, card.Y + 102, isMax ? "MAX" : "NORMAL", isMax ? Accent : StatusOn, true);
        });
    }

    private void RenderCpuCard(string filename, bool isOn)
    {
        int w = 146, h = 134;
        SaveVisual(filename, w, h, dc =>
        {
            Rect card = CardBounds(w, h);
            DrawMicaCard(dc, card, 14);
            double cx = w / 2.0;
            double cy = card.Y + 40;

            Color chipColor = isOn ? Accent : TextSecondary;
            Rect chip = new Rect(cx - 18, cy - 18, 36, 36);
            dc.DrawRoundedRectangle(
                new SolidColorBrush(Color.FromArgb(30, chipColor.R, chipColor.G, chipColor.B)),
                new Pen(new SolidColorBrush(chipColor), 2.0),
                chip, 6, 6);

            // Pins
            Pen pinPen = new Pen(new SolidColorBrush(chipColor), 1.8);
            for (int i = -1; i <= 1; i++)
            {
                double off = i * 9;
                dc.DrawLine(pinPen, new Point(cx + off, cy - 23), new Point(cx + off, cy - 18));
                dc.DrawLine(pinPen, new Point(cx + off, cy + 18), new Point(cx + off, cy + 23));
                dc.DrawLine(pinPen, new Point(cx - 23, cy + off), new Point(cx - 18, cy + off));
                dc.DrawLine(pinPen, new Point(cx + 18, cy + off), new Point(cx + 23, cy + off));
            }
            DrawCenteredText(dc, "CPU", UiFontBold, 11, chipColor, cx, cy);

            DrawCenteredText(dc, "Turbo Mode", UiFontSemiBold, 11.5, TextSecondary, cx, card.Y + 76);
            DrawStatusPill(dc, cx, card.Y + 100, isOn ? "ON" : "OFF", isOn ? Accent : StatusOff, isOn);
        });
    }

    private void RenderDockCard(string filename, bool docked)
    {
        int w = 146, h = 134;
        SaveVisual(filename, w, h, dc =>
        {
            Rect card = CardBounds(w, h);
            DrawMicaCard(dc, card, 14);
            double cx = w / 2.0;
            double cy = card.Y + 40;

            Color col = docked ? StatusOn : TextSecondary;
            // Laptop glyph from Segoe Fluent Icons
            DrawCenteredText(dc, "\uE7F8", IconFont, 38, col, cx, cy);
            DrawCenteredText(dc, "Dock", UiFontSemiBold, 11.5, TextSecondary, cx, card.Y + 76);
            DrawStatusPill(dc, cx, card.Y + 100, docked ? "DOCKED" : "UNDOCKED", col, docked);
        });
    }

    private void RenderWarningCard(string filename)
    {
        int w = 146, h = 134;
        SaveVisual(filename, w, h, dc =>
        {
            Rect card = CardBounds(w, h);
            DrawMicaCard(dc, card, 14);
            double cx = w / 2.0;

            DrawCenteredText(dc, "\uE7BA", IconFont, 36, StatusWarn, cx, card.Y + 34);
            DrawCenteredText(dc, "Warning", UiFontBold, 13, StatusWarn, cx, card.Y + 66);
            DrawCenteredText(dc, "Close all apps", UiFont, 11, TextPrimary, cx, card.Y + 86);
            DrawCenteredText(dc, "on HDD2", UiFontSemiBold, 11, TextSecondary, cx, card.Y + 103);
        });
    }

    private void Render3GCard(string filename, string status, Color statusColor, bool active)
    {
        int w = 146, h = 134;
        SaveVisual(filename, w, h, dc =>
        {
            Rect card = CardBounds(w, h);
            DrawMicaCard(dc, card, 14);
            double cx = w / 2.0;

            DrawCenteredText(dc, "3G", UiFontBold, 34, active ? TextPrimary : TextSecondary, cx, card.Y + 38);
            DrawCenteredText(dc, "Mobile Data", UiFontSemiBold, 11.5, TextSecondary, cx, card.Y + 74);
            DrawStatusPill(dc, cx, card.Y + 99, status, statusColor, active);
        });
    }

    public void RenderAll()
    {
        // Volume (145x133)
        for (int i = 0; i <= 25; i++)
        {
            string glyph = i == 0 ? "\uE74F" : (i < 9 ? "\uE993" : (i < 18 ? "\uE994" : "\uE995"));
            RenderLevelCard(string.Format("Vol_{0:D3}.png", i), 145, 133, glyph, i, 25, false);
        }
        RenderLevelCard("Mute.png", 145, 133, "\uE74F", 0, 25, true);

        // Brightness (146x134)
        for (int i = 0; i <= 10; i++)
        {
            RenderLevelCard(string.Format("Bri_{0:D3}.png", i), 146, 134, "\uE706", i, 10, false);
        }

        // Backlight (146x134)
        RenderGlyphCard("backlight_on.png", 146, 134, "\uE706", 38, Accent, "Backlight", "ON", Accent, true);
        RenderGlyphCard("backlight_off.png", 146, 134, "\uE706", 38, TextSecondary, "Backlight", "OFF", StatusOff, false);

        // Wi-Fi (145x133 & 146x134)
        RenderGlyphCard("WiFi_Enable.png", 145, 133, "\uE701", 38, TextPrimary, "Wi-Fi", "ON", Accent, true);
        RenderGlyphCard("WiFi_Disable.png", 145, 133, "\uE701", 38, TextSecondary, "Wi-Fi", "OFF", StatusOff, false);
        RenderGlyphCard("WiFi_NotExists.png", 146, 134, "\uE701", 38, TextSecondary, "Wi-Fi", "N/A", Color.FromArgb(255, 255, 130, 140), false);

        // Bluetooth (145x133 & 146x134)
        RenderGlyphCard("Bluetooth_Enable.png", 145, 133, "\uE702", 38, TextPrimary, "Bluetooth", "ON", Accent, true);
        RenderGlyphCard("Bluetooth_Disable.png", 145, 133, "\uE702", 38, TextSecondary, "Bluetooth", "OFF", StatusOff, false);
        RenderGlyphCard("Bluetooth_NotExists.png", 146, 134, "\uE702", 38, TextSecondary, "Bluetooth", "N/A", Color.FromArgb(255, 255, 130, 140), false);

        // Dual Wi-Fi + BT (304x133)
        RenderDualWirelessCard("wifi-off_bt-off.png", false, false);
        RenderDualWirelessCard("wifi-off_bt-on.png", false, true);
        RenderDualWirelessCard("wifi-on_bt-off.png", true, false);
        RenderDualWirelessCard("wifi-on_bt-on.png", true, true);

        // 3G (146x134)
        Render3GCard("3G_ON.png", "ON", Accent, true);
        Render3GCard("3G_OFF.png", "OFF", StatusOff, false);
        Render3GCard("3G_NotExists.png", "N/A", Color.FromArgb(255, 255, 130, 140), false);

        // Camera (146x134)
        RenderGlyphCard("camera_on.png", 146, 134, "\uE722", 38, TextPrimary, "Camera", "ON", Accent, true);
        RenderGlyphCard("camera_off.png", 146, 134, "\uE722", 38, TextSecondary, "Camera", "OFF", StatusOff, false);

        // Touchpad (146x134)
        RenderGlyphCard("touchpad_on.png", 146, 134, "\uEFA5", 38, TextPrimary, "Touchpad", "ON", Accent, true);
        RenderGlyphCard("touchpad_off.png", 146, 134, "\uEFA5", 38, TextSecondary, "Touchpad", "OFF", StatusOff, false);

        // Locks (146x134)
        RenderLockCard("CapsLock_ON.png", 146, 134, "A", true);
        RenderLockCard("CapsLock_OFF.png", 146, 134, "A", false);
        RenderLockCard("NumLock_ON.png", 146, 134, "1", true);
        RenderLockCard("NumLock_OFF.png", 146, 134, "1", false);
        RenderLockCard("ScrollLock_ON.png", 146, 134, "SCR", true);
        RenderLockCard("ScrollLock_OFF.png", 146, 134, "SCR", false);

        // Media controls (316x40)
        RenderMediaBar("play_pause.png", 0);
        RenderMediaBar("stop.png", 1);
        RenderMediaBar("prev.png", 2);
        RenderMediaBar("next.png", 3);

        // Fan & CPU & Dock & Warning (146x134)
        RenderFanCard("fan_max.png", true);
        RenderFanCard("fan_normal.png", false);
        RenderCpuCard("cpu_on.png", true);
        RenderCpuCard("cpu_off.png", false);
        RenderDockCard("dock_V.PNG", true);
        RenderDockCard("dock_X.PNG", false);
        RenderWarningCard("warning.png");

        // 911M (155x134) - note: original skips 05
        int[] breathIndices = { 0, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17 };
        foreach (int idx in breathIndices)
        {
            double phase = Math.Sin((idx / 17.0) * Math.PI);
            RenderShield911m(string.Format("911m_{0:D2}.png", idx), 0.25 + 0.75 * phase, "BREATH", true);
        }
        RenderShield911m("911m_on.png", 1.0, "ON", true);
        RenderShield911m("911m_off.png", 0.0, "OFF", false);
    }
}
'@

Add-Type -TypeDefinition $csharpSource -ReferencedAssemblies @(
    "PresentationCore",
    "PresentationFramework",
    "WindowsBase",
    "System.Xaml"
)

$isDark = ($Theme -eq "Dark")
$isTransparent = [bool]$TransparentBackground
$renderer = New-Object MicaOsdRenderer($isDark, $isTransparent, $AccentColor, $OutputDir)
$renderer.RenderAll()

$count = (Get-ChildItem -Path $OutputDir -Filter "*.png" | Measure-Object).Count
Write-Host "Generated $count Windows 11 Mica ($Theme) OSD PNGs in: $OutputDir" -ForegroundColor Cyan
