#pragma once
// Draws a GlassIcons::Icon (src/glass-icons.h) with Direct2D exactly like its SVG, layer after layer: Plain shapes as
// they are, Out shapes cut out of their mask shapes, In shapes blurred together (feGaussianBlur stdDeviation 1.6 icon
// units) and clipped to their mask shapes; vertical gradients in icon units, strokes with round joins, a shape clipped
// to its own outline. Each blurred layer is kept as a bitmap per palette, size and DPI, so a repaint (hover, a fade)
// never blurs again. Without Direct2D 1.1 effects (old test hosts) In shapes are drawn unblurred, clipped the same way.
// Same technique as src/about-icons.h (the « À propos » tiles), generalised to the shapes the tinted boards use.
#include <windows.h>
#include <d2d1.h>
#include <d2d1_1.h>
#include <d2d1effects.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>
#include "svg-path.h"
#include "glass-icons.h"
#include "icon-tint.h"

namespace GlassIcons {

inline D2D1_COLOR_F ColorOf(Stop s, float alpha = 1) {
    return D2D1::ColorF(((s.rgb >> 16) & 255) / 255.f, ((s.rgb >> 8) & 255) / 255.f, (s.rgb & 255) / 255.f, s.alpha * alpha);
}
inline constexpr float blur = 1.6f;   // icon units

class Painter {
    template <class T> static void Drop(T*& p) { if (p) p->Release(); p = nullptr; }
    using Palette = IconTint::Palette;
    ID2D1RenderTarget* target_ = nullptr; ID2D1Factory* factory_ = nullptr; ID2D1StrokeStyle* round_ = nullptr;
    std::map<std::pair<const char*, bool>, ID2D1PathGeometry*> paths_;
    std::map<std::pair<const Layer*, bool>, ID2D1Geometry*> masks_;   // (layer, outside): its mask shapes, or all but them
    struct Frost { const Layer* layer = nullptr; Palette palette; float size = 0, dpi = 0; ID2D1Bitmap* bitmap = nullptr; };
    std::vector<Frost> frost_;
    bool frosted_ = false;
    static constexpr float margin = 6;   // icon units around the icon in a frost bitmap (> 3 sigma)
    void Bind(ID2D1RenderTarget* t) {
        if (t == target_) return;
        Release(); target_ = t; target_->AddRef(); t->GetFactory(&factory_);
        if (factory_) factory_->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND), nullptr, 0, &round_);
    }
    ID2D1PathGeometry* Path(const char* d, bool evenOdd) {
        if (!d || !factory_) return nullptr;
        auto& g = paths_[{d, evenOdd}]; if (!g) g = NativeChrome::DialogKit::SvgGeometry(factory_, d, evenOdd);
        return g;
    }
    // `a` combined with `b` into a new path geometry (nullptr on failure).
    ID2D1PathGeometry* Combine(ID2D1Geometry* a, ID2D1Geometry* b, D2D1_COMBINE_MODE mode) {
        ID2D1PathGeometry* g = nullptr; ID2D1GeometrySink* sink = nullptr;
        if (!a || !b || FAILED(factory_->CreatePathGeometry(&g)) || FAILED(g->Open(&sink))) { Drop(g); return nullptr; }
        const bool ok = SUCCEEDED(a->CombineWithGeometry(b, mode, nullptr, sink));
        sink->Close(); Drop(sink); if (!ok) Drop(g);
        return g;
    }
    // A layer's mask: the union of its mask shapes (In), or everything but them (Out: the SVG's white rect minus them).
    ID2D1Geometry* Mask(const Layer& layer, bool outside) {
        auto& g = masks_[{&layer, outside}]; if (g || !factory_) return g;
        ID2D1Geometry* inside = Path(layer.mask[0].d, layer.mask[0].evenOdd); if (!inside) return nullptr;
        ID2D1PathGeometry* both = nullptr;
        if (layer.mask[1].d) { both = Combine(inside, Path(layer.mask[1].d, layer.mask[1].evenOdd), D2D1_COMBINE_MODE_UNION); if (!both) return nullptr; inside = both; }
        if (!outside) { if (both) g = both; else { inside->AddRef(); g = inside; } return g; }
        ID2D1RectangleGeometry* all = nullptr;
        if (SUCCEEDED(factory_->CreateRectangleGeometry({-12, -12, 36, 36}, &all))) g = Combine(all, inside, D2D1_COMBINE_MODE_EXCLUDE);
        Drop(all); Drop(both);
        return g;
    }
    template <class F> void Layered(ID2D1RenderTarget* t, ID2D1Geometry* mask, float opacity, F&& draw) {
        ID2D1Layer* layer = nullptr;
        if ((!mask && opacity >= 1) || FAILED(t->CreateLayer(nullptr, &layer))) { draw(); return; }
        t->PushLayer(D2D1::LayerParameters(D2D1::InfiniteRect(), mask, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), opacity), layer);
        draw(); t->PopLayer(); Drop(layer);
    }
    void Brush(ID2D1RenderTarget* t, const Paint& p, const Palette& pal, ID2D1LinearGradientBrush** out) {
        *out = nullptr; if (p.role >= RoleCount) return;
        const D2D1_GRADIENT_STOP s[2] = {{0.f, ColorOf(pal.stop[p.role][0])}, {1.f, ColorOf(pal.stop[p.role][1])}};
        ID2D1GradientStopCollection* stops = nullptr;
        if (SUCCEEDED(t->CreateGradientStopCollection(s, 2, &stops))) t->CreateLinearGradientBrush(D2D1::LinearGradientBrushProperties({0, p.y1}, {0, p.y2}), stops, out);
        Drop(stops);
    }
    void DrawShape(ID2D1RenderTarget* t, const Shape& s, const Palette& pal) {
        auto* g = Path(s.d, s.evenOdd); if (!g) return;
        D2D1_MATRIX_3X2_F old; t->GetTransform(&old);
        const bool placed = s.k != 1 || s.tx != 0 || s.ty != 0;
        if (placed) t->SetTransform(D2D1::Matrix3x2F::Scale(s.k, s.k) * D2D1::Matrix3x2F::Translation(s.tx, s.ty) * old);
        Layered(t, s.clipSelf ? g : nullptr, 1, [&] {
            ID2D1LinearGradientBrush* fill = nullptr; Brush(t, s.fill, pal, &fill);
            if (fill) t->FillGeometry(g, fill);
            ID2D1LinearGradientBrush* stroke = nullptr; Brush(t, s.stroke, pal, &stroke);
            if (stroke && s.strokeWidth > 0) t->DrawGeometry(g, stroke, s.strokeWidth, round_);
            Drop(stroke); Drop(fill);
        });
        if (placed) t->SetTransform(old);
    }
    void DrawShapes(ID2D1RenderTarget* t, const Layer& layer, const Palette& pal) { for (const auto& s : layer.shapes) { if (!s.d) break; DrawShape(t, s, pal); } }
    // An In layer's shapes blurred, icon box + margin, at `size` DIP (nullptr: no Direct2D 1.1 effects here).
    // `transient` (an offscreen target of one frame, the profile button's swap): not cached, the caller releases it.
    ID2D1Bitmap* Frosted(ID2D1RenderTarget* t, const Layer& layer, const Palette& pal, float size, bool transient) {
        float dx = 0, dy = 0; t->GetDpi(&dx, &dy);
        if (!transient) for (auto& f : frost_) if (f.layer == &layer && f.palette == pal && f.size == size && f.dpi == dx) return f.bitmap;
        const float k = size / 24, extent = (24 + 2 * margin) * k;
        ID2D1BitmapRenderTarget* sharp = nullptr; ID2D1BitmapRenderTarget* soft = nullptr; ID2D1Bitmap* source = nullptr; ID2D1Bitmap* out = nullptr;
        ID2D1DeviceContext* dc = nullptr; ID2D1Effect* fx = nullptr;
        static const GUID gaussian{0x1feb6d69, 0x2fe6, 0x4ac9, {0x8c, 0x58, 0x1d, 0x7f, 0x93, 0xe7, 0xa6, 0xa5}};   // CLSID_D2D1GaussianBlur (no dxguid)
        if (SUCCEEDED(t->CreateCompatibleRenderTarget(D2D1::SizeF(extent, extent), &sharp))) {
            sharp->BeginDraw(); sharp->Clear(D2D1::ColorF(0, 0, 0, 0));
            sharp->SetTransform(D2D1::Matrix3x2F::Translation(margin, margin) * D2D1::Matrix3x2F::Scale(k, k));
            DrawShapes(sharp, layer, pal);
            if (SUCCEEDED(sharp->EndDraw()) && SUCCEEDED(sharp->GetBitmap(&source)) && SUCCEEDED(t->CreateCompatibleRenderTarget(D2D1::SizeF(extent, extent), &soft))
                && SUCCEEDED(soft->QueryInterface(__uuidof(ID2D1DeviceContext), reinterpret_cast<void**>(&dc))) && SUCCEEDED(dc->CreateEffect(gaussian, &fx))) {
                const float deviation = blur * k;   // DIP
                fx->SetInput(0, source);
                fx->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, reinterpret_cast<const BYTE*>(&deviation), sizeof(deviation));
                soft->BeginDraw(); soft->Clear(D2D1::ColorF(0, 0, 0, 0)); dc->DrawImage(fx); fx->SetInput(0, nullptr);
                if (SUCCEEDED(soft->EndDraw())) soft->GetBitmap(&out);
            }
        }
        Drop(fx); Drop(dc); Drop(source); Drop(soft); Drop(sharp);
        if (transient) return out;
        // Older DPIs go; a window shows a handful of icons and palettes at most (a colour being dragged makes more).
        for (auto it = frost_.begin(); it != frost_.end();) { if (it->dpi != dx || frost_.size() > 96) { Drop(it->bitmap); it = frost_.erase(it); } else ++it; }
        if (out) frost_.push_back({&layer, pal, size, dx, out});
        return out;
    }
public:
    ~Painter() { Release(); }
    Painter() = default;
    Painter(const Painter&) = delete; Painter& operator=(const Painter&) = delete;
    void Release() {
        for (auto& f : frost_) Drop(f.bitmap);
        frost_.clear();
        for (auto& g : masks_) Drop(g.second);
        masks_.clear();
        for (auto& g : paths_) Drop(g.second);
        paths_.clear();
        Drop(round_); Drop(factory_); Drop(target_);
    }
    bool FrostedForTest() const { return frosted_; }   // the last icon with an In layer used a real Gaussian blur
    // Draws `icon` in the colours `pal` (src/icon-tint.h) with its top-left at (left, top), `size` DIP square, at
    // `opacity` (a fade). `transient`: `t` is a short-lived offscreen target made from the bound one (same factory):
    // the caches stay bound to that one.
    void Draw(ID2D1RenderTarget* t, const Icon& icon, const Palette& pal, float left, float top, float size, float opacity = 1, bool transient = false) {
        if (!t || opacity <= .002f) return;
        if (transient && factory_) { ID2D1Factory* f = nullptr; t->GetFactory(&f); const bool same = f == factory_; Drop(f); transient = same; }
        else transient = false;
        if (!transient) Bind(t);
        D2D1_MATRIX_3X2_F old; t->GetTransform(&old);
        const float k = size / 24;
        const D2D1_MATRIX_3X2_F space = D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(left, top) * old;
        bool frosted = true, anyFrost = false;
        Layered(t, nullptr, std::min(opacity, 1.f), [&] {
            t->SetTransform(space);
            for (const auto& layer : icon.layers) {
                if (!layer.shapes[0].d) break;
                if (layer.mode == Plain) { DrawShapes(t, layer, pal); continue; }
                ID2D1Geometry* mask = Mask(layer, layer.mode == Out);
                if (!mask) continue;   // never draw a masked layer unmasked
                if (layer.mode == Out) { Layered(t, mask, 1, [&] { DrawShapes(t, layer, pal); }); continue; }
                anyFrost = true;
                ID2D1Bitmap* frost = Frosted(t, layer, pal, size, transient);
                frosted = frosted && frost != nullptr;
                Layered(t, mask, 1, [&] {
                    if (frost) { t->SetTransform(old); const float m = margin * k, e = (24 + 2 * margin) * k; t->DrawBitmap(frost, {left - m, top - m, left - m + e, top - m + e}, 1, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR); t->SetTransform(space); }
                    else DrawShapes(t, layer, pal);
                });
                if (transient) Drop(frost);
            }
            t->SetTransform(old);
        });
        if (anyFrost) frosted_ = frosted;
    }
    void Draw(ID2D1RenderTarget* t, const Icon& icon, const Palette& pal, D2D1_RECT_F box, float size, float opacity = 1, bool transient = false) {   // centred in `box`
        Draw(t, icon, pal, (box.left + box.right - size) / 2, (box.top + box.bottom - size) / 2, size, opacity, transient);
    }
};

} // namespace GlassIcons
