# Hotkey OSD Driver — Windows 11 Mica UI

A Windows 11 Mica / Fluent Design UI overhaul for **Hotkey OSD Driver** (`C:\Program Files (x86)\Hotkey OSD Driver`).

## Target Hardware & Driver Lineage
- **ODM Platform**: **Quanta Computer** `NLAK` / `NLA` series (Quanta `UW2` / `UW3` `WMI2` hotkey interface, e.g., **Casper Excalibur G770**, **Thunderobot 911M** lineage).
- **Software Stack**: I3D Technology / Dritek Launch Manager (`HotKeyOSD.exe` v`1.2.37.500`, `OSDUTL2.DLL`).

All **93 PNG assets** are regenerated at their exact original pixel dimensions (`145×133`, `146×134`, `155×134`, `304×133`, and `316×40`) using native WPF vector rendering, **Segoe UI Variable** typography, and **Segoe Fluent Icons**.

## Features
- **Live Windows 11 Blur (Windhawk Mod)**: Hooks `HotKeyOSD.exe` (`x86`) with `SetWindowCompositionAttribute` (`ACCENT_ENABLE_ACRYLICBLURBEHIND`) and `DWMWCP_ROUND` for real-time Acrylic/Mica blur, rounded corners, and zero keyboard latency.
- **Segoe Fluent Icons & Fluent Progress Bars**: Clean volume (`0–25`) and brightness (`0–10`) bars with percentage readouts, plus pill badges (`ON`, `OFF`, `MAX`, `NORMAL`, `BREATH`, `DOCKED`, `N/A`).
- **System Accent & Theme Support**: Automatically reads your Windows 11 Dark/Light theme and accent color, or lets you pick a custom hex accent color in Windhawk settings or via PowerShell.
- **Automatic Backup**: Installing always backs up your original `OSDRC` folder to `OSDRC.bak` before replacing any files.

## Files
- `hotkey-osd-mica.wh.cpp` — Windhawk mod targeting `HotKeyOSD.exe` (`x86`) for live Acrylic/Mica blur and dynamic accent recoloring.
- `OSDRC-Transparent/` — Transparent-background **Segoe Fluent Icons** PNGs designed for the Windhawk mod.
- `OSDRC/` — Standalone Dark Mica PNGs (with pre-rendered Mica card backgrounds, no Windhawk required).
- `generate-mica-osd.ps1` — WPF/C# asset generator (`-Theme`, `-AccentColor`, `-UseSystemAccent`, `-TransparentBackground`).
- `install-windhawk-fluent-icons.ps1` — One-click installer for `OSDRC-Transparent/` (backs up `OSDRC.bak` and restarts `HotKeyOSD.exe`).
- `install-mica-ui.ps1` — Installer for `OSDRC/` (or pass `-Transparent` for `OSDRC-Transparent/`).
- `restore-original-ui.ps1` — Restores the original `OSDRC` assets from `OSDRC.bak`.

---

## Usage

### Option A: Live Windhawk Blur + Segoe Fluent Icons (Recommended)
1. **Install the transparent Fluent icon assets**:
   Right-click `install-windhawk-fluent-icons.ps1` → **Run with PowerShell** (accept the UAC prompt).
   *(This backs up your original `OSDRC` folder to `OSDRC.bak` automatically.)*
2. **Load the Windhawk mod**:
   - Open **Windhawk** → click **Create a new mod**.
   - Paste the contents of `hotkey-osd-mica.wh.cpp` and click **Compile mod**.
3. **Customize in Windhawk**:
   Open the mod's **Settings** tab to configure:
   - **Backdrop Material**: `Acrylic Blur (Mica-like Tint)` or `Clear Acrylic Blur (More Transparent)`
   - **Backdrop Tint Opacity (`0–255`)**
   - **Theme Mode**: `Auto`, `Dark`, or `Light`
   - **Accent Color**: `Use Windows System Accent Color` or a custom hex color (e.g., `#60CDFF`)

### Option B: Standalone Static Mica PNGs (No Windhawk Required)
Right-click `install-mica-ui.ps1` → **Run with PowerShell**:
```powershell
.\install-mica-ui.ps1
```

To regenerate the PNGs with a different theme or accent color:
```powershell
# Match your current Windows 11 system accent color
.\generate-mica-osd.ps1 -UseSystemAccent

# Light Mica with system accent
.\generate-mica-osd.ps1 -Theme Light -UseSystemAccent

# Transparent background for Windhawk with a custom accent
.\generate-mica-osd.ps1 -TransparentBackground -AccentColor "#C4A7E7"
```

### Restore Original UI
1. Disable or remove the mod in **Windhawk** (if using Option A).
2. Run:
   ```powershell
   .\restore-original-ui.ps1
   ```
