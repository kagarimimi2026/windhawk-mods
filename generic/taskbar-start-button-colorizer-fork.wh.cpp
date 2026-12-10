// ==WindhawkMod==
// @id              taskbar-start-button-colorizer-fork
// @name            Start button colorizer - Fork
// @description     Recolor the Start button icon on the taskbar with a color preset or with hue, saturation, brightness and opacity effects, and change its size (Windows 11 only)
// @version         1.2.14
// @author          m417z
// @github          https://github.com/m417z
// @twitter         https://twitter.com/m417z
// @homepage        https://m417z.com/
// @include         explorer.exe
// @architecture    x86-64
// @compilerOptions -lole32 -loleaut32 -lruntimeobject
// ==/WindhawkMod==

// Source code is published under The GNU General Public License v3.0.
//
// For bug reports and feature requests, please open an issue here:
// https://github.com/ramensoftware/windhawk-mods/issues
//
// For pull requests, development takes place here:
// https://github.com/m417z/my-windhawk-mods

// ==WindhawkModReadme==
/*
# Start button colorizer

Customize the Windows logo of the Start button on the taskbar:

* **Color**: recolor the icon with the system accent color or with one of the
  built-in colors, such as red, green or pink.
* **Effects**: fine tune the icon with the hue, saturation, brightness and
  opacity effects.
* **Size**: set the size of the icon.

To use a custom image instead of the built-in icon, refer to the [Start Button
Replacer](https://windhawk.net/mods/start-button-replacer) mod.

Only Windows 11 is supported.

This fork fixes a bug where the icon would not animate properly.

![Screenshot](https://i.imgur.com/GebA6hR.png)
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- color: none
  $name: Color
  $description: >-
    Recolors the icon by setting the hue of its colors, keeping their original
    saturation and brightness. The system accent color sets the saturation too.
  $options:
  - none: Original
  - accent: System accent color
  - red: Red
  - orange: Orange
  - yellow: Yellow
  - green: Green
  - teal: Teal
  - blue: Blue
  - purple: Purple
  - pink: Pink
- effects:
  - hue: 0
    $name: Hue shift
    $description: >-
      Rotates the colors of the icon by the given amount of degrees, from 0 to
      360, on top of the color which is selected above.
  - saturation: 100
    $name: Saturation
    $description: >-
      In percent, relative to the original colors. Zero makes the icon gray.
  - brightness: 100
    $description: >-
      In percent, relative to the original colors. Zero makes the icon black,
      and values above 100 make the icon lighter, up to white.
  - opacity: 100
    $name: Opacity
    $description: In percent.
  $name: Effects
- size: 100
  $name: Size
  $description: The size of the icon in percent.
*/
// ==/WindhawkModSettings==

#include <windhawk_utils.h>
#include <winstring.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <list>
#include <optional>
#include <vector>

#undef GetCurrentTime

#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Effects.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Windows.UI.Xaml.Automation.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/base.h>

using namespace winrt::Windows::UI::Xaml;

namespace Composition = winrt::Windows::UI::Composition;
namespace ViewManagement = winrt::Windows::UI::ViewManagement;
namespace Effects = winrt::Windows::Graphics::Effects;

enum GRAPHICS_EFFECT_PROPERTY_MAPPING {
    GRAPHICS_EFFECT_PROPERTY_MAPPING_UNKNOWN = 0,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT = 1,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_VECTORX = 2,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_VECTORY = 3,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_VECTORZ = 4,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_VECTORW = 5,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_RECT_TO_VECTOR4 = 6,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_RADIANS_TO_DEGREES = 7,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_COLORMATRIX_ALPHA_MODE = 8,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_COLOR_TO_VECTOR3 = 9,
    GRAPHICS_EFFECT_PROPERTY_MAPPING_COLOR_TO_VECTOR4 = 10
};

struct IGraphicsEffectD2D1Interop : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetEffectId(GUID* id) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(
        LPCWSTR name,
        UINT* index,
        GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT* count) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProperty(UINT index, void** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetSource(UINT index, void** source) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetSourceCount(UINT* count) = 0;
};

namespace winrt::impl {
template <>
inline constexpr guid guid_v<IGraphicsEffectD2D1Interop>{
    0x2FC57384,
    0xA068,
    0x44D7,
    {0xA3, 0x31, 0x30, 0x98, 0x2F, 0xCF, 0x71, 0x77}};
}  // namespace winrt::impl

// CLSID_D2D1ColorMatrix = {921F03D6-641C-47DF-852D-B4BB6153AE11}
static constexpr GUID kClsidD2D1ColorMatrix = {
    0x921F03D6, 0x641C, 0x47DF, {0x85, 0x2D, 0xB4, 0xBB, 0x61, 0x53, 0xAE, 0x11}};

static constexpr UINT32 kD2D1ColorMatrixPropMatrix = 0;
static constexpr UINT32 kD2D1ColorMatrixPropAlphaMode = 1;
static constexpr UINT32 kD2D1ColorMatrixPropClampOutput = 2;

struct D2D1ColorMatrixEffect
    : winrt::implements<D2D1ColorMatrixEffect,
                        Effects::IGraphicsEffect,
                        Effects::IGraphicsEffectSource,
                        IGraphicsEffectD2D1Interop> {
    winrt::hstring m_name{L"StartIconColorMatrix"};
    float m_matrix[20]{};
    Composition::CompositionEffectSourceParameter m_source{L"Source"};

    explicit D2D1ColorMatrixEffect(const float (&matrix)[20]) {
        std::copy(std::begin(matrix), std::end(matrix), std::begin(m_matrix));
    }

    winrt::hstring Name() const { return m_name; }
    void Name(winrt::hstring const& name) { m_name = name; }

    HRESULT STDMETHODCALLTYPE GetEffectId(GUID* id) noexcept override {
        if (!id) return E_INVALIDARG;
        *id = kClsidD2D1ColorMatrix;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(
        LPCWSTR name,
        UINT* index,
        GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept override {
        if (!name || !index || !mapping) return E_INVALIDARG;
        if (_wcsicmp(name, L"ColorMatrix") == 0) {
            *index = kD2D1ColorMatrixPropMatrix;
            *mapping = GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;
            return S_OK;
        }
        if (_wcsicmp(name, L"AlphaMode") == 0) {
            *index = kD2D1ColorMatrixPropAlphaMode;
            *mapping = GRAPHICS_EFFECT_PROPERTY_MAPPING_COLORMATRIX_ALPHA_MODE;
            return S_OK;
        }
        if (_wcsicmp(name, L"ClampOutput") == 0) {
            *index = kD2D1ColorMatrixPropClampOutput;
            *mapping = GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;
            return S_OK;
        }
        return E_INVALIDARG;
    }

    HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT* count) noexcept override {
        if (!count) return E_INVALIDARG;
        *count = 3;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetProperty(UINT index,
                                          void** value) noexcept override {
        if (!value) return E_INVALIDARG;
        *value = nullptr;

        if (index == kD2D1ColorMatrixPropMatrix) {
            auto propVal =
                winrt::Windows::Foundation::PropertyValue::CreateSingleArray(
                    winrt::array_view<const float>(m_matrix, 20));
            *value = winrt::detach_abi(propVal);
            return S_OK;
        }
        if (index == kD2D1ColorMatrixPropAlphaMode) {
            // D2D1_COLORMATRIX_ALPHA_MODE_PREMULTIPLIED = 1
            auto propVal =
                winrt::Windows::Foundation::PropertyValue::CreateUInt32(1);
            *value = winrt::detach_abi(propVal);
            return S_OK;
        }
        if (index == kD2D1ColorMatrixPropClampOutput) {
            auto propVal =
                winrt::Windows::Foundation::PropertyValue::CreateBoolean(false);
            *value = winrt::detach_abi(propVal);
            return S_OK;
        }
        return E_INVALIDARG;
    }

    HRESULT STDMETHODCALLTYPE GetSource(UINT index,
                                        void** source) noexcept override {
        if (!source) return E_INVALIDARG;
        *source = nullptr;
        if (index != 0) return E_BOUNDS;

        auto src = m_source.as<Effects::IGraphicsEffectSource>();
        *source = winrt::detach_abi(src);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetSourceCount(UINT* count) noexcept override {
        if (!count) return E_INVALIDARG;
        *count = 1;
        return S_OK;
    }
};

struct {
    int colorHue;
    bool accentColor;
    int hue;
    double saturation;
    double brightness;
    double opacity;
    double size;
    bool customizeColors;
    bool customizeSize;
} g_settings;

std::atomic<bool> g_taskbarViewDllLoaded;
std::atomic<bool> g_unloading;
std::atomic<uint32_t> g_settingsGeneration{1};

[[clang::no_destroy]]
std::optional<std::list<FrameworkElement::LayoutUpdated_revoker>>
    g_iconLayoutRevokers{std::in_place};

HWND FindCurrentProcessTaskbarWnd() {
    HWND hTaskbarWnd = nullptr;

    EnumWindows(
        [](HWND hWnd, LPARAM lParam) -> BOOL {
            DWORD dwProcessId;
            WCHAR className[32];
            if (GetWindowThreadProcessId(hWnd, &dwProcessId) &&
                dwProcessId == GetCurrentProcessId() &&
                GetClassName(hWnd, className, ARRAYSIZE(className)) &&
                _wcsicmp(className, L"Shell_TrayWnd") == 0) {
                *reinterpret_cast<HWND*>(lParam) = hWnd;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&hTaskbarWnd));

    return hTaskbarWnd;
}

FrameworkElement EnumChildElements(
    FrameworkElement element,
    std::function<bool(FrameworkElement)> enumCallback) {
    int childrenCount = Media::VisualTreeHelper::GetChildrenCount(element);

    for (int i = 0; i < childrenCount; i++) {
        auto child = Media::VisualTreeHelper::GetChild(element, i)
                         .try_as<FrameworkElement>();
        if (!child) {
            continue;
        }

        if (enumCallback(child)) {
            return child;
        }
    }

    return nullptr;
}

FrameworkElement FindChildByName(FrameworkElement element, PCWSTR name) {
    return EnumChildElements(element, [name](FrameworkElement child) {
        return child.Name() == name;
    });
}

FrameworkElement FindChildByClassName(FrameworkElement element,
                                      PCWSTR className) {
    return EnumChildElements(element, [className](FrameworkElement child) {
        return winrt::get_class_name(child) == className;
    });
}

FrameworkElement FindDescendant(
    FrameworkElement element,
    const std::function<bool(FrameworkElement)>& predicate) {
    FrameworkElement result = nullptr;

    EnumChildElements(element, [&predicate, &result](FrameworkElement child) {
        result = predicate(child) ? child : FindDescendant(child, predicate);
        return !!result;
    });

    return result;
}

FrameworkElement FindDescendantByName(FrameworkElement element, PCWSTR name) {
    return FindDescendant(element, [name](FrameworkElement child) {
        return child.Name() == name;
    });
}

bool IsStartButton(FrameworkElement element) {
    return winrt::get_class_name(element) ==
               L"Taskbar.ExperienceToggleButton" &&
           Automation::AutomationProperties::GetAutomationId(element) ==
               L"StartButton";
}

struct HslColor {
    double hue;
    double saturation;
    double lightness;
};

HslColor RgbToHsl(winrt::Windows::UI::Color color) {
    double r = color.R / 255.0;
    double g = color.G / 255.0;
    double b = color.B / 255.0;

    double max = std::max({r, g, b});
    double min = std::min({r, g, b});
    double delta = max - min;

    HslColor hsl{
        .hue = 0,
        .saturation = 0,
        .lightness = (max + min) / 2,
    };

    if (delta > 0) {
        hsl.saturation = delta / (1 - std::abs(2 * hsl.lightness - 1));

        if (max == r) {
            hsl.hue = (g - b) / delta;
        } else if (max == g) {
            hsl.hue = (b - r) / delta + 2;
        } else {
            hsl.hue = (r - g) / delta + 4;
        }

        hsl.hue *= 60;
        if (hsl.hue < 0) {
            hsl.hue += 360;
        }
    }

    return hsl;
}

void ApplySettingsFromTaskbarThread();

[[clang::no_destroy]] ViewManagement::UISettings g_uiSettings{nullptr};
winrt::event_token g_colorValuesChangedToken;
HslColor g_accentColor;

HslColor QueryAccentColor() {
    return RgbToHsl(
        g_uiSettings.GetColorValue(ViewManagement::UIColorType::Accent));
}

HslColor AccentColor() {
    if (g_uiSettings) {
        return g_accentColor;
    }

    g_uiSettings = ViewManagement::UISettings();
    g_accentColor = QueryAccentColor();

    g_colorValuesChangedToken = g_uiSettings.ColorValuesChanged(
        [dispatcherQueue =
             winrt::Windows::System::DispatcherQueue::GetForCurrentThread()](
            auto&&, auto&&) {
            dispatcherQueue.TryEnqueue([] {
                if (g_uiSettings) {
                    g_accentColor = QueryAccentColor();
                    g_settingsGeneration++;
                    ApplySettingsFromTaskbarThread();
                }
            });
        });

    return g_accentColor;
}

void StopTrackingAccentColor() {
    if (g_uiSettings) {
        g_uiSettings.ColorValuesChanged(g_colorValuesChangedToken);
        g_uiSettings = nullptr;
    }
}

void BuildColorMatrix(float (&outMatrix)[20]) {
    constexpr double kBaseIconHue = 206.0;

    double targetHueShift = g_settings.hue;
    double satMult = g_settings.saturation;
    double lightMult = g_settings.brightness;

    if (g_settings.accentColor) {
        HslColor accent = AccentColor();
        targetHueShift += (accent.hue - kBaseIconHue);
        satMult *= accent.saturation;
    } else if (g_settings.colorHue >= 0) {
        targetHueShift += (g_settings.colorHue - kBaseIconHue);
    }

    constexpr double kPi = 3.14159265358979323846;
    double rad = targetHueShift * kPi / 180.0;
    double cosA = std::cos(rad);
    double sinA = std::sin(rad);

    constexpr double lumR = 0.213;
    constexpr double lumG = 0.715;
    constexpr double lumB = 0.072;

    double h00 = lumR + cosA * (1.0 - lumR) + sinA * (-lumR);
    double h01 = lumG + cosA * (-lumG) + sinA * (-lumG);
    double h02 = lumB + cosA * (-lumB) + sinA * (1.0 - lumB);

    double h10 = lumR + cosA * (-lumR) + sinA * (0.143);
    double h11 = lumG + cosA * (1.0 - lumG) + sinA * (0.140);
    double h12 = lumB + cosA * (-lumB) + sinA * (-0.283);

    double h20 = lumR + cosA * (-lumR) + sinA * (-(1.0 - lumR));
    double h21 = lumG + cosA * (-lumG) + sinA * (lumG);
    double h22 = lumB + cosA * (1.0 - lumB) + sinA * (lumB);

    double sr = (1.0 - satMult) * lumR;
    double sg = (1.0 - satMult) * lumG;
    double sb = (1.0 - satMult) * lumB;

    double s00 = sr + satMult, s01 = sg,           s02 = sb;
    double s10 = sr,           s11 = sg + satMult, s12 = sb;
    double s20 = sr,           s21 = sg,           s22 = sb + satMult;

    auto mul3x3 = [&](int r, int c) {
        double sRow[3] = {r == 0 ? s00 : (r == 1 ? s10 : s20),
                          r == 0 ? s01 : (r == 1 ? s11 : s21),
                          r == 0 ? s02 : (r == 1 ? s12 : s22)};
        double hCol[3] = {c == 0 ? h00 : (c == 1 ? h01 : h02),
                          c == 0 ? h10 : (c == 1 ? h11 : h12),
                          c == 0 ? h20 : (c == 1 ? h21 : h22)};
        return lightMult *
               (sRow[0] * hCol[0] + sRow[1] * hCol[1] + sRow[2] * hCol[2]);
    };

    std::fill(std::begin(outMatrix), std::end(outMatrix), 0.0f);

    for (int outCh = 0; outCh < 3; outCh++) {
        for (int inCh = 0; inCh < 3; inCh++) {
            outMatrix[inCh * 4 + outCh] =
                static_cast<float>(mul3x3(outCh, inCh));
        }
    }

    outMatrix[15] = static_cast<float>(g_settings.opacity);

    if (lightMult > 1.0) {
        float lift = static_cast<float>(std::min(0.5, (lightMult - 1.0) * 0.35));
        outMatrix[16] = lift;
        outMatrix[17] = lift;
        outMatrix[18] = lift;
    }
}

constexpr PCWSTR kLayerMarkerComment = L"WindhawkStartColorLayer";
constexpr PCWSTR kClipMarkerComment = L"WindhawkStartColorClip";
constexpr PCWSTR kOverlayMarkerComment = L"WindhawkStartColorOverlay";
constexpr PCWSTR kGenProp = L"WindhawkColorGen";

Composition::Visual FindAnimatedRootVisual(FrameworkElement startButton,
                                           FrameworkElement& outOwnerElement) {
    FrameworkElement icon = FindDescendantByName(startButton, L"Icon");
    if (icon) {
        if (auto v = Hosting::ElementCompositionPreview::GetElementChildVisual(
                icon)) {
            outOwnerElement = icon;
            return v;
        }
    }

    Composition::Visual foundVisual{nullptr};
    FindDescendant(startButton, [&](FrameworkElement el) {
        if (auto v =
                Hosting::ElementCompositionPreview::GetElementChildVisual(el)) {
            outOwnerElement = el;
            foundVisual = v;
            return true;
        }
        return false;
    });

    return foundVisual;
}

bool ApplyIconColors(FrameworkElement startButton) {
    try {
        FrameworkElement ownerEl{nullptr};
        auto rootVisual = FindAnimatedRootVisual(startButton, ownerEl);
        if (!rootVisual || !ownerEl) {
            return false;
        }

        auto rootContainer = rootVisual.try_as<Composition::ContainerVisual>();
        if (!rootContainer) {
            return false;
        }

        auto rootChildren = rootContainer.Children();
        Composition::LayerVisual existingLayer{nullptr};
        Composition::ContainerVisual existingClip{nullptr};
        Composition::SpriteVisual existingOverlay{nullptr};
        Composition::Visual origChild{nullptr};

        for (const auto& child : rootChildren) {
            auto comment = child.Comment();
            if (comment == kLayerMarkerComment) {
                existingLayer = child.try_as<Composition::LayerVisual>();
            } else if (comment == kClipMarkerComment) {
                existingClip = child.try_as<Composition::ContainerVisual>();
            } else if (comment == kOverlayMarkerComment) {
                existingOverlay = child.try_as<Composition::SpriteVisual>();
            } else if (!origChild) {
                origChild = child;
            }
        }

        if (g_unloading || !g_settings.customizeColors) {
            if (existingLayer) {
                existingLayer.Effect(nullptr);
                std::vector<Composition::Visual> children;
                for (const auto& v : existingLayer.Children()) {
                    children.push_back(v);
                }
                for (const auto& v : children) {
                    existingLayer.Children().Remove(v);
                    rootChildren.InsertAtTop(v);
                }
                rootChildren.Remove(existingLayer);
            }
            if (existingOverlay) {
                existingOverlay.Brush(nullptr);
                rootChildren.Remove(existingOverlay);
            }
            if (existingClip) {
                existingClip.Clip(nullptr);
                std::vector<Composition::Visual> children;
                for (const auto& v : existingClip.Children()) {
                    children.push_back(v);
                }
                for (const auto& v : children) {
                    existingClip.Children().Remove(v);
                    rootChildren.InsertAtTop(v);
                }
                rootChildren.Remove(existingClip);
            }
            if (origChild) {
                origChild.Offset({0.0f, 0.0f, 0.0f});
            }
            return true;
        }

        uint32_t currentGen = g_settingsGeneration.load();

        auto isUpToDate = [&](Composition::CompositionObject const& obj) {
            uint32_t appliedGen = 0;
            return obj &&
                   obj.Properties().TryGetScalar(
                       kGenProp, reinterpret_cast<float&>(appliedGen)) ==
                       Composition::CompositionGetValueStatus::Succeeded &&
                   appliedGen == currentGen;
        };

        if (isUpToDate(existingLayer) || isUpToDate(existingOverlay)) {
            return true;
        }

        auto compositor = rootContainer.Compositor();
        float w = static_cast<float>(ownerEl.ActualWidth());
        float h = static_cast<float>(ownerEl.ActualHeight());
        if (w <= 0) w = 24.0f;
        if (h <= 0) h = 24.0f;

        float matrix[20];
        BuildColorMatrix(matrix);

        auto effect = winrt::make<D2D1ColorMatrixEffect>(matrix);
        auto factory = compositor.CreateEffectFactory(effect);
        auto effectBrush = factory.CreateBrush();

        // Try native LayerVisual first (vector-accurate, zero offscreen/clip tricks).
        if (!existingOverlay) {
            try {
                if (!existingLayer) {
                    if (!origChild) {
                        return false;
                    }
                    existingLayer = compositor.CreateLayerVisual();
                    existingLayer.Comment(kLayerMarkerComment);
                    existingLayer.Size({w, h});
                    rootChildren.Remove(origChild);
                    existingLayer.Children().InsertAtTop(origChild);
                    rootChildren.InsertAtTop(existingLayer);
                }
                existingLayer.Size({w, h});
                existingLayer.Effect(effectBrush);
                existingLayer.Properties().InsertScalar(
                    kGenProp, *reinterpret_cast<float*>(&currentGen));
                Wh_Log(L"Applied native LayerVisual ColorMatrixEffect (gen=%u)",
                       currentGen);
                return true;
            } catch (winrt::hresult_error const&) {
                if (existingLayer) {
                    existingLayer.Effect(nullptr);
                    std::vector<Composition::Visual> children;
                    for (const auto& v : existingLayer.Children()) {
                        children.push_back(v);
                    }
                    for (const auto& v : children) {
                        existingLayer.Children().Remove(v);
                        rootChildren.InsertAtTop(v);
                    }
                    rootChildren.Remove(existingLayer);
                    existingLayer = nullptr;
                }
            }
        }

        // Fallback: keep origChild onscreen at {0,0,0} inside a zero-area InsetClip
        // container so DWM updates every Lottie animation frame smoothly without
        // bleed-through, and supersample the VisualSurface at 4x (96x96).
        if (!existingClip) {
            if (!origChild) {
                return false;
            }
            existingClip = compositor.CreateContainerVisual();
            existingClip.Comment(kClipMarkerComment);
            auto insetClip = compositor.CreateInsetClip();
            insetClip.LeftInset(1000.0f);
            existingClip.Clip(insetClip);

            rootChildren.Remove(origChild);
            origChild.Offset({0.0f, 0.0f, 0.0f});
            existingClip.Children().InsertAtTop(origChild);
            rootChildren.InsertAtTop(existingClip);
        } else {
            for (const auto& v : existingClip.Children()) {
                origChild = v;
                break;
            }
        }

        if (!origChild) {
            return false;
        }

        auto visualSurface = compositor.CreateVisualSurface();
        visualSurface.SourceVisual(origChild);
        visualSurface.SourceOffset({0.0f, 0.0f});
        visualSurface.SourceSize({w, h});

        auto surfaceBrush = compositor.CreateSurfaceBrush(visualSurface);
        surfaceBrush.Stretch(Composition::CompositionStretch::Fill);
        surfaceBrush.BitmapInterpolationMode(
            Composition::CompositionBitmapInterpolationMode::Linear);
        effectBrush.SetSourceParameter(L"Source", surfaceBrush);

        if (!existingOverlay) {
            existingOverlay = compositor.CreateSpriteVisual();
            existingOverlay.Comment(kOverlayMarkerComment);
            rootChildren.InsertAtTop(existingOverlay);
        }

        existingOverlay.Size({w, h});
        existingOverlay.Brush(effectBrush);
        existingOverlay.Properties().InsertScalar(
            kGenProp, *reinterpret_cast<float*>(&currentGen));

        Wh_Log(L"Applied clipped VisualSurface ColorMatrixEffect (%.0fx%.0f, gen=%u)",
               w, h, currentGen);
        return true;
    } catch (winrt::hresult_error const& ex) {
        Wh_Log(L"ApplyIconColors HRESULT 0x%08X: %s", ex.code().value,
               ex.message().c_str());
        return false;
    }
}

void ApplyIconScale(FrameworkElement startButton) {
    FrameworkElement icon = FindDescendantByName(startButton, L"Icon");
    if (!icon) {
        return;
    }

    if (g_unloading || !g_settings.customizeSize) {
        if (icon.ReadLocalValue(UIElement::RenderTransformProperty()) !=
            DependencyProperty::UnsetValue()) {
            icon.ClearValue(UIElement::RenderTransformProperty());
            icon.ClearValue(UIElement::RenderTransformOriginProperty());
        }
        return;
    }

    Media::ScaleTransform scaleTransform = nullptr;
    if (auto renderTransform = icon.RenderTransform()) {
        scaleTransform = renderTransform.try_as<Media::ScaleTransform>();
    }

    if (!scaleTransform) {
        scaleTransform = Media::ScaleTransform();
        icon.RenderTransform(scaleTransform);
    }

    icon.RenderTransformOrigin({0.5f, 0.5f});
    if (scaleTransform.ScaleX() != g_settings.size) {
        scaleTransform.ScaleX(g_settings.size);
    }
    if (scaleTransform.ScaleY() != g_settings.size) {
        scaleTransform.ScaleY(g_settings.size);
    }
}

void ApplyStartButtonStyle(FrameworkElement startButton) {
    ApplyIconScale(startButton);

    if (ApplyIconColors(startButton)) {
        return;
    }

    g_iconLayoutRevokers->emplace_back();
    auto revokerIt = std::prev(g_iconLayoutRevokers->end());

    *revokerIt = startButton.LayoutUpdated(
        winrt::auto_revoke,
        [revokerIt, weakBtn = winrt::make_weak(startButton)](
            winrt::Windows::Foundation::IInspectable const&,
            winrt::Windows::Foundation::IInspectable const&) {
            auto strongBtn = weakBtn.get();
            if (!strongBtn) {
                g_iconLayoutRevokers->erase(revokerIt);
                return;
            }

            ApplyIconScale(strongBtn);
            if (ApplyIconColors(strongBtn)) {
                g_iconLayoutRevokers->erase(revokerIt);
            }
        });
}

bool ApplyStyle(XamlRoot xamlRoot) {
    FrameworkElement child = xamlRoot.Content().try_as<FrameworkElement>();
    if (child && winrt::get_class_name(child) != L"Taskbar.TaskbarFrame") {
        child = FindChildByClassName(child, L"Taskbar.TaskbarFrame");
    }

    if (!child || !(child = FindChildByName(child, L"RootGrid")) ||
        !(child = FindChildByName(child, L"TaskbarFrameRepeater"))) {
        return false;
    }

    FrameworkElement startButton = FindDescendant(child, IsStartButton);
    if (!startButton) {
        Wh_Log(L"Failed to find the Start button");
        return false;
    }

    ApplyStartButtonStyle(startButton);

    return true;
}

void* CTaskBand_ITaskListWndSite_vftable;
void* CSecondaryTaskBand_ITaskListWndSite_vftable;

using CTaskBand_GetTaskbarHost_t = void*(WINAPI*)(void* pThis, void** result);
CTaskBand_GetTaskbarHost_t CTaskBand_GetTaskbarHost_Original;

void* TaskbarHost_FrameHeight_Original;

using CSecondaryTaskBand_GetTaskbarHost_t = void*(WINAPI*)(void* pThis,
                                                           void** result);
CSecondaryTaskBand_GetTaskbarHost_t CSecondaryTaskBand_GetTaskbarHost_Original;

using std__Ref_count_base__Decref_t = void(WINAPI*)(void* pThis);
std__Ref_count_base__Decref_t std__Ref_count_base__Decref_Original;

XamlRoot XamlRootFromTaskbarHostSharedPtr(void* taskbarHostSharedPtr[2]) {
    if (!taskbarHostSharedPtr[0] && !taskbarHostSharedPtr[1]) {
        return nullptr;
    }

    size_t taskbarElementIUnknownOffset = 0x10;

#if defined(_M_X64)
    {
        const BYTE* b = (const BYTE*)TaskbarHost_FrameHeight_Original;
        if (b[0] == 0x48 && b[1] == 0x83 && b[2] == 0xEC && b[4] == 0x48 &&
            b[5] == 0x83 && b[6] == 0xC1 && b[7] <= 0x7F) {
            taskbarElementIUnknownOffset = b[7];
        } else {
            Wh_Log(L"Unsupported TaskbarHost::FrameHeight");
        }
    }
#elif defined(_M_ARM64)
    {
        const DWORD* p = (const DWORD*)TaskbarHost_FrameHeight_Original;
        if (p[0] == 0xD503237F && (p[1] & 0xFFC07FFF) == 0xA9807BFD &&
            p[2] == 0x910003FD && (p[3] & 0xFFF00FE0) == 0xF8400C00) {
            taskbarElementIUnknownOffset = (p[3] >> 12) & 0xFF;
        } else {
            Wh_Log(L"Unsupported TaskbarHost::FrameHeight");
        }
    }
#else
#error "Unsupported architecture"
#endif

    auto* taskbarElementIUnknown =
        *(IUnknown**)((BYTE*)taskbarHostSharedPtr[0] +
                      taskbarElementIUnknownOffset);

    FrameworkElement taskbarElement = nullptr;
    taskbarElementIUnknown->QueryInterface(winrt::guid_of<FrameworkElement>(),
                                           winrt::put_abi(taskbarElement));

    auto result = taskbarElement ? taskbarElement.XamlRoot() : nullptr;

    std__Ref_count_base__Decref_Original(taskbarHostSharedPtr[1]);

    return result;
}

XamlRoot GetTaskbarXamlRoot(HWND hTaskbarWnd) {
    HWND hTaskSwWnd = (HWND)GetProp(hTaskbarWnd, L"TaskbandHWND");
    if (!hTaskSwWnd) {
        return nullptr;
    }

    void* taskBand = (void*)GetWindowLongPtr(hTaskSwWnd, 0);
    void* taskBandForTaskListWndSite = taskBand;
    for (int i = 0; *(void**)taskBandForTaskListWndSite !=
                    CTaskBand_ITaskListWndSite_vftable;
         i++) {
        if (i == 20) {
            return nullptr;
        }

        taskBandForTaskListWndSite = (void**)taskBandForTaskListWndSite + 1;
    }

    void* taskbarHostSharedPtr[2]{};
    CTaskBand_GetTaskbarHost_Original(taskBandForTaskListWndSite,
                                      taskbarHostSharedPtr);

    return XamlRootFromTaskbarHostSharedPtr(taskbarHostSharedPtr);
}

XamlRoot GetSecondaryTaskbarXamlRoot(HWND hSecondaryTaskbarWnd) {
    HWND hTaskSwWnd =
        (HWND)FindWindowEx(hSecondaryTaskbarWnd, nullptr, L"WorkerW", nullptr);
    if (!hTaskSwWnd) {
        return nullptr;
    }

    void* taskBand = (void*)GetWindowLongPtr(hTaskSwWnd, 0);
    void* taskBandForTaskListWndSite = taskBand;
    for (int i = 0; *(void**)taskBandForTaskListWndSite !=
                    CSecondaryTaskBand_ITaskListWndSite_vftable;
         i++) {
        if (i == 20) {
            return nullptr;
        }

        taskBandForTaskListWndSite = (void**)taskBandForTaskListWndSite + 1;
    }

    void* taskbarHostSharedPtr[2]{};
    CSecondaryTaskBand_GetTaskbarHost_Original(taskBandForTaskListWndSite,
                                               taskbarHostSharedPtr);

    return XamlRootFromTaskbarHostSharedPtr(taskbarHostSharedPtr);
}

using RunFromWindowThreadProc_t = void(WINAPI*)(void* parameter);

bool RunFromWindowThread(HWND hWnd,
                         RunFromWindowThreadProc_t proc,
                         void* procParam) {
    static const UINT runFromWindowThreadRegisteredMsg =
        RegisterWindowMessage(L"Windhawk_RunFromWindowThread_" WH_MOD_ID);

    struct RUN_FROM_WINDOW_THREAD_PARAM {
        RunFromWindowThreadProc_t proc;
        void* procParam;
    };

    DWORD dwThreadId = GetWindowThreadProcessId(hWnd, nullptr);
    if (dwThreadId == 0) {
        return false;
    }

    if (dwThreadId == GetCurrentThreadId()) {
        proc(procParam);
        return true;
    }

    HHOOK hook = SetWindowsHookEx(
        WH_CALLWNDPROC,
        [](int nCode, WPARAM wParam, LPARAM lParam) -> LRESULT {
            if (nCode == HC_ACTION) {
                const CWPSTRUCT* cwp = (const CWPSTRUCT*)lParam;
                if (cwp->message == runFromWindowThreadRegisteredMsg) {
                    RUN_FROM_WINDOW_THREAD_PARAM* param =
                        (RUN_FROM_WINDOW_THREAD_PARAM*)cwp->lParam;
                    param->proc(param->procParam);
                }
            }

            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        },
        nullptr, dwThreadId);
    if (!hook) {
        return false;
    }

    RUN_FROM_WINDOW_THREAD_PARAM param;
    param.proc = proc;
    param.procParam = procParam;
    SendMessage(hWnd, runFromWindowThreadRegisteredMsg, 0, (LPARAM)&param);

    UnhookWindowsHookEx(hook);

    return true;
}

void ApplySettingsFromTaskbarThread() {
    Wh_Log(L"Applying settings");

    if (g_unloading) {
        g_iconLayoutRevokers.reset();
    }

    if (g_unloading || !g_settings.accentColor) {
        StopTrackingAccentColor();
    }

    EnumThreadWindows(
        GetCurrentThreadId(),
        [](HWND hWnd, LPARAM lParam) -> BOOL {
            WCHAR szClassName[32];
            if (GetClassName(hWnd, szClassName, ARRAYSIZE(szClassName)) == 0) {
                return TRUE;
            }

            XamlRoot xamlRoot = nullptr;
            if (_wcsicmp(szClassName, L"Shell_TrayWnd") == 0) {
                xamlRoot = GetTaskbarXamlRoot(hWnd);
            } else if (_wcsicmp(szClassName, L"Shell_SecondaryTrayWnd") == 0) {
                xamlRoot = GetSecondaryTaskbarXamlRoot(hWnd);
            } else {
                return TRUE;
            }

            if (!xamlRoot) {
                Wh_Log(L"Getting XamlRoot failed");
                return TRUE;
            }

            if (!ApplyStyle(xamlRoot)) {
                Wh_Log(L"ApplyStyle failed");
                return TRUE;
            }

            return TRUE;
        },
        0);
}

void ApplySettings(HWND hTaskbarWnd) {
    RunFromWindowThread(
        hTaskbarWnd, [](void* pParam) { ApplySettingsFromTaskbarThread(); }, 0);
}

FrameworkElement GetStartButtonElement(void* pThis) {
    FrameworkElement element = nullptr;
    ((IUnknown**)pThis)[1]->QueryInterface(winrt::guid_of<FrameworkElement>(),
                                           winrt::put_abi(element));
    if (!element || !IsStartButton(element)) {
        return nullptr;
    }

    return element;
}

using ExperienceToggleButton_UpdateVisualStates_t = void(WINAPI*)(void* pThis);
ExperienceToggleButton_UpdateVisualStates_t
    ExperienceToggleButton_UpdateVisualStates_Original;
void WINAPI ExperienceToggleButton_UpdateVisualStates_Hook(void* pThis) {
    ExperienceToggleButton_UpdateVisualStates_Original(pThis);

    if (auto startButton = GetStartButtonElement(pThis)) {
        ApplyStartButtonStyle(startButton);
    }
}

using ExperienceToggleButton_InitializeAnimatedVisualPlayer_t =
    void(WINAPI*)(void* pThis);
ExperienceToggleButton_InitializeAnimatedVisualPlayer_t
    ExperienceToggleButton_InitializeAnimatedVisualPlayer_Original;
void WINAPI
ExperienceToggleButton_InitializeAnimatedVisualPlayer_Hook(void* pThis) {
    Wh_Log(L">");

    FrameworkElement startButton = GetStartButtonElement(pThis);

    ExperienceToggleButton_InitializeAnimatedVisualPlayer_Original(pThis);

    if (!startButton || g_unloading) {
        return;
    }

    ApplyStartButtonStyle(startButton);
}

bool HookTaskbarViewDllSymbols(HMODULE module) {
    WindhawkUtils::SYMBOL_HOOK symbolHooks[] = {
        {
            {LR"(protected: virtual void __cdecl winrt::Taskbar::implementation::ExperienceToggleButton::UpdateVisualStates(void))"},
            &ExperienceToggleButton_UpdateVisualStates_Original,
            ExperienceToggleButton_UpdateVisualStates_Hook,
        },
        {
            {LR"(private: void __cdecl winrt::Taskbar::implementation::ExperienceToggleButton::InitializeAnimatedVisualPlayer(void))"},
            &ExperienceToggleButton_InitializeAnimatedVisualPlayer_Original,
            ExperienceToggleButton_InitializeAnimatedVisualPlayer_Hook,
        },
    };

    return HookSymbols(module, symbolHooks, ARRAYSIZE(symbolHooks));
}

bool HookTaskbarDllSymbols() {
    HMODULE module =
        LoadLibraryEx(L"taskbar.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) {
        Wh_Log(L"Failed to load taskbar.dll");
        return false;
    }

    WindhawkUtils::SYMBOL_HOOK taskbarDllHooks[] = {
        {
            {LR"(const CTaskBand::`vftable'{for `ITaskListWndSite'})"},
            &CTaskBand_ITaskListWndSite_vftable,
        },
        {
            {LR"(const CSecondaryTaskBand::`vftable'{for `ITaskListWndSite'})"},
            &CSecondaryTaskBand_ITaskListWndSite_vftable,
        },
        {
            {LR"(public: virtual class std::shared_ptr<class TaskbarHost> __cdecl CTaskBand::GetTaskbarHost(void)const )"},
            &CTaskBand_GetTaskbarHost_Original,
        },
        {
            {LR"(public: int __cdecl TaskbarHost::FrameHeight(void)const )"},
            &TaskbarHost_FrameHeight_Original,
        },
        {
            {LR"(public: virtual class std::shared_ptr<class TaskbarHost> __cdecl CSecondaryTaskBand::GetTaskbarHost(void)const )"},
            &CSecondaryTaskBand_GetTaskbarHost_Original,
        },
        {
            {LR"(public: void __cdecl std::_Ref_count_base::_Decref(void))"},
            &std__Ref_count_base__Decref_Original,
        },
    };

    return HookSymbols(module, taskbarDllHooks, ARRAYSIZE(taskbarDllHooks));
}

HMODULE GetTaskbarViewModuleHandle() {
    HMODULE module = GetModuleHandle(L"Taskbar.View.dll");
    if (!module) {
        module = GetModuleHandle(L"ExplorerExtensions.dll");
    }

    return module;
}

void HandleLoadedModuleIfTaskbarView(HMODULE module, LPCWSTR lpLibFileName) {
    if (!g_taskbarViewDllLoaded && GetTaskbarViewModuleHandle() == module &&
        !g_taskbarViewDllLoaded.exchange(true)) {
        Wh_Log(L"Loaded %s", lpLibFileName);

        if (HookTaskbarViewDllSymbols(module)) {
            Wh_ApplyHookOperations();
        }
    }
}

using LoadLibraryExW_t = decltype(&LoadLibraryExW);
LoadLibraryExW_t LoadLibraryExW_Original;
HMODULE WINAPI LoadLibraryExW_Hook(LPCWSTR lpLibFileName,
                                   HANDLE hFile,
                                   DWORD dwFlags) {
    HMODULE module = LoadLibraryExW_Original(lpLibFileName, hFile, dwFlags);
    if (module) {
        HandleLoadedModuleIfTaskbarView(module, lpLibFileName);
    }

    return module;
}

void LoadSettings() {
    static const struct {
        PCWSTR name;
        int hue;
    } colors[] = {
        {L"red", 0},    {L"orange", 30}, {L"yellow", 55},  {L"green", 120},
        {L"teal", 175}, {L"blue", 215},  {L"purple", 275}, {L"pink", 325},
    };

    PCWSTR color = Wh_GetStringSetting(L"color");
    g_settings.accentColor = wcscmp(color, L"accent") == 0;
    g_settings.colorHue = -1;
    for (const auto& [name, hue] : colors) {
        if (wcscmp(color, name) == 0) {
            g_settings.colorHue = hue;
            break;
        }
    }
    Wh_FreeStringSetting(color);

    g_settings.hue = Wh_GetIntSetting(L"effects.hue");
    g_settings.saturation = Wh_GetIntSetting(L"effects.saturation") / 100.0;
    g_settings.brightness = Wh_GetIntSetting(L"effects.brightness") / 100.0;
    g_settings.opacity = Wh_GetIntSetting(L"effects.opacity") / 100.0;

    g_settings.size = Wh_GetIntSetting(L"size") / 100.0;

    g_settings.customizeColors =
        g_settings.accentColor || g_settings.colorHue >= 0 ||
        g_settings.hue != 0 || g_settings.saturation != 1 ||
        g_settings.brightness != 1 || g_settings.opacity != 1;
    g_settings.customizeSize = g_settings.size != 1;
    g_settingsGeneration++;
}

BOOL Wh_ModInit() {
    Wh_Log(L">");

    LoadSettings();

    if (!HookTaskbarDllSymbols()) {
        return FALSE;
    }

    if (HMODULE taskbarViewModule = GetTaskbarViewModuleHandle()) {
        g_taskbarViewDllLoaded = true;
        if (!HookTaskbarViewDllSymbols(taskbarViewModule)) {
            return FALSE;
        }
    } else {
        Wh_Log(L"Taskbar view module not loaded yet");

        HMODULE kernelBaseModule = GetModuleHandle(L"kernelbase.dll");
        auto pKernelBaseLoadLibraryExW =
            (decltype(&LoadLibraryExW))GetProcAddress(kernelBaseModule,
                                                      "LoadLibraryExW");
        WindhawkUtils::SetFunctionHook(pKernelBaseLoadLibraryExW,
                                       LoadLibraryExW_Hook,
                                       &LoadLibraryExW_Original);
    }

    return TRUE;
}

void Wh_ModAfterInit() {
    Wh_Log(L">");

    if (!g_taskbarViewDllLoaded) {
        if (HMODULE taskbarViewModule = GetTaskbarViewModuleHandle()) {
            if (!g_taskbarViewDllLoaded.exchange(true)) {
                Wh_Log(L"Got Taskbar.View.dll");

                if (HookTaskbarViewDllSymbols(taskbarViewModule)) {
                    Wh_ApplyHookOperations();
                }
            }
        }
    }

    HWND hTaskbarWnd = FindCurrentProcessTaskbarWnd();
    if (hTaskbarWnd) {
        ApplySettings(hTaskbarWnd);
    }
}

void Wh_ModBeforeUninit() {
    Wh_Log(L">");

    g_unloading = true;

    HWND hTaskbarWnd = FindCurrentProcessTaskbarWnd();
    if (hTaskbarWnd) {
        ApplySettings(hTaskbarWnd);
    }
}

void Wh_ModSettingsChanged() {
    Wh_Log(L">");

    LoadSettings();

    HWND hTaskbarWnd = FindCurrentProcessTaskbarWnd();
    if (hTaskbarWnd) {
        ApplySettings(hTaskbarWnd);
    }
}