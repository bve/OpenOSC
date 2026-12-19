#pragma once
#include "openosc/screenshot/bitmap_layout.hpp"
#include "openosc/ui/components/elements.hpp"
#include "openosc/ui/components/menu_palette.hpp"

namespace openosc::ui {
// A page of a file list (the screenshots, the DMM sessions): its names, an optional value a row, and
// what an empty list says.
struct ImageList {
    static constexpr unsigned Rows=5;
    const char *names[Rows]{};
    const char *values[Rows]{};
    unsigned visible=0,selected=0,first=0,total=0;
    // empty: what an empty list says (null: "No screenshots"); location: none, the screenshots' directory.
    const char *empty=nullptr, *location=nullptr;
    // A waveform file's thumbnail beside the rows (the AWG list): per column the lowest and highest
    // code (0..255, a 16th of the 12-bit code); `note` is what stands under or in place of it.
    struct Thumbnail {
        static constexpr unsigned Columns=112;
        bool shown=false;
        const uint8_t *low=nullptr,*high=nullptr;
        unsigned columns=0;
        const char *note=nullptr;
    } thumbnail;
};
class ImageBrowserView {
public:
    void list(lv_obj_t *parent,const MenuPalette &palette,const ImageList &images);
    // keys: the live keys in one line (SoftKeys::line), in the fitted view's header.
    void preview(lv_obj_t *parent,const MenuPalette &palette,const char *name,const uint16_t *pixels, bool fullSize = false, const char *keys = "");
private:
    lv_image_dsc_t bitmap_{};
    lv_point_precise_t curve_[2*ImageList::Thumbnail::Columns]{};
};
} // namespace openosc::ui
